#include "shared/pch.hh"

#include "shared/mod_loader.hh"

#include "core/config/map.hh"
#include "core/core.hh"
#include "core/exception.hh"
#include "core/utils/filesystem.hh"
#include "core/utils/physfs.hh"

#include "shared/constant.hh"
#include "shared/entity/class_registry.hh"
#include "shared/entity/required_class.hh"
#include "shared/world/actor_registry.hh"
#include "shared/world/biome_registry.hh"
#include "shared/world/block_registry.hh"
#include "shared/world/fluid_registry.hh"
#include "shared/world/precip_registry.hh"
#include "shared/world/tint_registry.hh"
#include "shared/world/weather_registry.hh"

constexpr static std::string_view MOD_EXTENSION = ".vmod";

static std::vector<ModContext> s_mods;
static std::vector<library_opener> s_libraries;

static bool has_mod_extension(const std::filesystem::path& path)
{
    auto extension = path.extension().string();

    std::ranges::transform(extension, extension.begin(), [](unsigned char character) {
        return static_cast<char>(std::tolower(character));
    });

    return extension == MOD_EXTENSION;
}

static std::optional<ModInfo> parse_modinfo(std::istringstream& stream)
{
    config::Map map;
    map.load(stream);

    return ModInfo::parse(map);
}

static std::vector<ModInfo> discover_mods(void)
{
    std::error_code error;

    std::vector<ModInfo> result;
    std::unordered_set<std::string> registered;

    auto entries = PHYSFS_enumerateFiles("/");
    vx::throw_if_fmt(entries == nullptr, "mods: {}", utils::physfs_error());

    for(std::size_t i = 0; entries[i]; ++i) {
        auto name = std::string(entries[i]);
        auto modinfo_path = std::format("{}/modinfo.conf", name);

        if(!PHYSFS_exists(modinfo_path.c_str())) {
            continue;
        }

        std::istringstream stream;
        utils::read_file_vfs(modinfo_path.c_str(), stream, error);

        if(error) {
            msg::log_error("{}: unable to read modinfo.conf", name);
            continue;
        }

        auto info = parse_modinfo(stream);

        if(!info.has_value()) {
            msg::log_error("{}: malformed modinfo.conf", name);
            continue;
        }

        if(info->name != name) {
            msg::log_warning("{}: mod name {} does not match the mount point; ignored", name, info->name);
            continue;
        }

        auto emplaced = registered.emplace(info->name);

        if(!emplaced.second) {
            msg::log_error("{}: mod name {} is already used; ignored", name, info->name);
            continue;
        }

        result.emplace_back(std::move(info.value()));
    }

    PHYSFS_freeList(entries);

    std::filesystem::directory_iterator iterator(core::mods_root, error);

    if(error) {
        msg::log_warning("{}: {}", core::mods_root.generic_string(), error.message());
        return result;
    }

    std::size_t temp_index = 0;

    for(const auto& entry : iterator) {
        auto is_directory = entry.is_directory(error);

        if(error) {
            msg::log_warning("{}: {}", entry.path().generic_string(), error.message());
            continue;
        }

        if(!is_directory && !has_mod_extension(entry.path())) {
            continue;
        }

        std::istringstream stream;

        if(is_directory) {
            auto modinfo_path = entry.path() / "modinfo.conf";

            if(!std::filesystem::exists(modinfo_path)) {
                continue;
            }

            utils::read_file(modinfo_path, stream, error);
        }
        else {
            auto temp_point = std::format("__vmod_{}", temp_index);
            temp_index += 1;

            while(PHYSFS_exists(temp_point.c_str())) {
                temp_point = std::format("__vmod_{}", temp_index);
                temp_index += 1;
            }

            auto path_text = entry.path().u8string();

            if(!PHYSFS_mount(reinterpret_cast<const char*>(path_text.c_str()), temp_point.c_str(), true)) {
                msg::log_warning("{}: {}", entry.path().generic_string(), utils::physfs_error());
                continue;
            }

            auto modinfo_vfs = std::format("{}/modinfo.conf", temp_point);
            utils::read_file_vfs(modinfo_vfs.c_str(), stream, error);

            if(!PHYSFS_unmount(reinterpret_cast<const char*>(path_text.c_str()))) {
                msg::log_warning("{}: {}", entry.path().generic_string(), utils::physfs_error());
                continue;
            }
        }

        if(error) {
            msg::log_error("{}: unable to read modinfo.conf", entry.path().generic_string());
            continue;
        }

        auto info = parse_modinfo(stream);

        if(!info.has_value()) {
            msg::log_error("{}: malformed modinfo.conf", entry.path().generic_string());
            continue;
        }

        if(!registered.emplace(info->name).second) {
            msg::log_error("{}: mod name {} is already used; ignored", entry.path().generic_string(), info->name);
            continue;
        }

        if(PHYSFS_exists(info->name.c_str())) {
            msg::log_warning("{}: mod name {} shadows content; ignored", entry.path().generic_string(), info->name);
            registered.erase(info->name);
            continue;
        }

        auto path_text = entry.path().u8string();

        if(!PHYSFS_mount(reinterpret_cast<const char*>(path_text.c_str()), info->name.c_str(), true)) {
            msg::log_warning("{}: {}", entry.path().generic_string(), utils::physfs_error());
            registered.erase(info->name);
            continue;
        }

        result.emplace_back(std::move(info.value()));
    }

    return result;
}

static std::vector<ModInfo> resolve_load_order(std::vector<ModInfo> mods)
{
    vx::hash_map<std::string, ModInfo*> map;
    vx::hash_map<std::string, ModVersion> versions;

    for(auto& info : mods) {
        map.insert_or_assign(info.name, &info);
        versions.insert_or_assign(info.name, ModVersion(info.version));
    }

    std::unordered_set<std::string> resolved;
    std::unordered_set<std::string> remaining;

    for(const auto& info : mods) {
        remaining.insert(info.name);
    }

    for(const auto& info : mods) {
        for(const auto& conflict : info.conflicts) {
            auto it = versions.find(conflict.first);

            if(it == versions.cend()) {
                continue;
            }

            if(conflict.second == ModVersion {} || it->second <= conflict.second) {
                msg::log_error("{}: conflicts with {}", info.name, conflict.first);
                remaining.erase(info.name);
                break;
            }
        }
    }

    std::vector<ModInfo> result;
    result.reserve(mods.size());

    auto hard_satisfied = [&](const ModInfo* info) {
        return std::all_of(info->hard_depends.cbegin(), info->hard_depends.cend(), [&](const auto& dep) {
            return resolved.contains(dep.first) && versions.at(dep.first) >= dep.second;
        });
    };

    auto soft_satisfied = [&](const ModInfo* info) {
        return std::all_of(info->soft_depends.cbegin(), info->soft_depends.cend(), [&](const auto& dep) {
            return resolved.contains(dep.first) && versions.at(dep.first) >= dep.second;
        });
    };

    while(remaining.size()) {
        std::vector<std::string> ready;
        ready.reserve(remaining.size());

        for(const auto& name : remaining) {
            const auto info = map.at(name);

            if(hard_satisfied(info) && soft_satisfied(info)) {
                ready.push_back(name);
            }
        }

        if(ready.empty()) {
            for(const auto& name : remaining) {
                if(hard_satisfied(map.at(name))) {
                    ready.push_back(name);
                }
            }
        }

        if(ready.empty()) {
            break;
        }

        std::sort(ready.begin(), ready.end());

        for(const auto& name : ready) {
            auto info = map.at(name);
            result.push_back(std::move(*info));
            resolved.insert(name);
            remaining.erase(name);
        }
    }

    std::vector<std::string> unresolved(remaining.begin(), remaining.end());
    std::sort(unresolved.begin(), unresolved.end());

    for(const auto& name : unresolved) {
        auto info = map.at(name);
        auto reported = false;

        for(const auto& dep : info->hard_depends) {
            if(resolved.contains(dep.first)) {
                continue;
            }

            if(versions.contains(dep.first)) {
                msg::log_error("{}: dependency {} was not loaded", name, dep.first);
            }
            else {
                msg::log_error("{}: missing dependency {}", name, dep.first);
            }

            reported = true;
            break;
        }

        if(!reported) {
            msg::log_error("{}: dependency cycle", name);
        }
    }

    return result;
}

void mod_loader::detail::add_library(library_opener opener)
{
    assert(s_mods.empty());

    s_libraries.push_back(std::move(opener));
}

void mod_loader::init(void)
{
    auto mods = resolve_load_order(discover_mods());
    auto libraries = std::span<const library_opener>(s_libraries);

    s_mods.clear();
    s_mods.reserve(mods.size());

    std::unordered_set<std::string> failed;

    for(auto& info : mods) {
        auto blocked = std::any_of(info.hard_depends.cbegin(), info.hard_depends.cend(), [&](const auto& dep) {
            return failed.contains(dep.first);
        });

        if(blocked) {
            msg::log_warning("{}: a hard dependency failed to load", info.name);
            failed.insert(info.name);
            continue;
        }

        auto name = info.name;
        auto& ctx = s_mods.emplace_back(std::move(info));

        if(!ctx.initialize(libraries)) {
            vx::throw_if(name == constant::BUILTIN_NAME_SPACE, "you have met a terrible fate, haven't you?");
            failed.insert(name);
            continue;
        }

        tint_registry::commit(ctx);
        fluid_registry::commit(ctx);
        block_registry::commit(ctx);
        biome_registry::commit(ctx);
        precip_registry::commit(ctx);
        weather_registry::commit(ctx);
        class_registry::commit(ctx);
        actor_registry::commit(ctx);
    }

    fluid_registry::resolve_tints();

    biome_registry::resolve_palettes();
    biome_registry::resolve_features();
    biome_registry::resolve_tint_colors();

    required_class::resolve();
}

void mod_loader::shutdown(void)
{
    s_mods.clear();

    class_registry::purge();
    weather_registry::purge();
    precip_registry::purge();
    biome_registry::purge();
    block_registry::purge();
    actor_registry::purge();
    fluid_registry::purge();
    tint_registry::purge();
}

std::span<const ModContext> mod_loader::all(void)
{
    return s_mods;
}

const ModContext* mod_loader::find(std::string_view name_space)
{
    for(const auto& ctx : s_mods) {
        if(ctx.name_space() == name_space) {
            return &ctx;
        }
    }

    return nullptr;
}
