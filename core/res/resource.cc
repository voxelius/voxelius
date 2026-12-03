#include "core/pch.hh"

#include "core/exception.hh"
#include "core/res/resource.hh"
#include "core/threading.hh"

struct ResourceEntry final {
    std::shared_ptr<const void> handle;
    std::uint32_t first_flags;
};

struct Loader final {
    entt::delegate<std::expected<const void*, std::error_code>(const std::string&, std::uint32_t)> load;
    entt::delegate<void(const void*)> unload;

    vx::hash_map<std::string, ResourceEntry> resources;
    std::vector<std::shared_ptr<const void>> cache;
    std::string debug_name;
};

static vx::hash_map<entt::id_type, std::unique_ptr<Loader>> s_loaders;

void res::detail::register_loader(entt::id_type type, LoaderInfo&& info)
{
    assert(threading::main_thread_id == std::this_thread::get_id());

    vx::throw_if_not_fmt(static_cast<bool>(info.load), "{}: missing load", info.debug_name);
    vx::throw_if_not_fmt(static_cast<bool>(info.unload), "{}: missing unload", info.debug_name);
    vx::throw_if_fmt(s_loaders.contains(type), "loader already registered for <{}>", info.debug_name);

    auto loader = std::make_unique<Loader>();
    loader->load = std::move(info.load);
    loader->unload = std::move(info.unload);
    loader->debug_name = std::move(info.debug_name);

    msg::log_debug("registering new loader for <{}> ({:04X})", loader->debug_name, type);

    s_loaders.insert_or_assign(type, std::move(loader));
}

std::expected<std::shared_ptr<const void>, std::error_code> res::detail::load(entt::id_type type, std::string_view path,
    std::uint32_t flags)
{
    assert(threading::main_thread_id == std::this_thread::get_id());

    auto full_path = std::string(path);

    auto loader = s_loaders.find(type);

    if(loader == s_loaders.cend()) {
        msg::log_warning("no loader present for {:04X}", type);
        return std::unexpected(std::make_error_code(std::errc::operation_not_supported));
    }

    auto found = loader->second->resources.find(full_path);

    if(found == loader->second->resources.cend()) {
        auto raw = loader->second->load(full_path, flags);

        if(!raw.has_value()) {
            return std::unexpected(raw.error());
        }

        ResourceEntry entry;
        entry.handle = std::shared_ptr<const void>(raw.value(), [](const void* ptr) { /* empty */ });
        entry.first_flags = flags;

        auto loaded = loader->second->resources.insert_or_assign(full_path, std::move(entry));

        if(flags & RESFLAG_CACHE) {
            loader->second->cache.push_back(loaded.first->second.handle);
        }

        return loaded.first->second.handle;
    }

    // The cache is keyed by path alone, so this hands back the variant that was
    // loaded first; the flags of this request have no effect on the result
    if(found->second.first_flags != flags) {
        msg::log_warning("{}: cached with flags {:08X}, requested with {:08X}", full_path, found->second.first_flags, flags);
    }

    return found->second.handle;
}

std::shared_ptr<const void> res::detail::find(entt::id_type type, std::string_view path)
{
    assert(threading::main_thread_id == std::this_thread::get_id());

    auto full_path = std::string(path);

    auto loader = s_loaders.find(type);

    if(loader == s_loaders.cend()) {
        msg::log_warning("no loader present for {:04X}", type);
        return nullptr;
    }

    auto found = loader->second->resources.find(full_path);

    if(found == loader->second->resources.cend()) {
        return nullptr;
    }

    return found->second.handle;
}

void res::soft_purge(bool include_cached)
{
    assert(threading::main_thread_id == std::this_thread::get_id());

    for(const auto& it : s_loaders) {
        auto& loader = it.second;

        if(include_cached) {
            // Normally soft_purge is called after every frame is rendered,
            // but it also may be called whenever we disconnect, so certain
            // cached resources might need to be freed; calling hard_purge
            // is also not an option specifically because it doesn't care
            // about use_count and very unpleasant things (UAF) might happen
            loader->cache.clear();
        }

        auto iter = loader->resources.begin();

        while(iter != loader->resources.end()) {
            if(iter->second.handle.use_count() <= 1) {
                msg::log_debug("releasing {}<{}>", iter->first, loader->debug_name);

                loader->unload(iter->second.handle.get());

                iter = loader->resources.erase(iter);
            }
            else {
                iter = std::next(iter);
            }
        }
    }
}

void res::hard_purge(void)
{
    assert(threading::main_thread_id == std::this_thread::get_id());

    for(auto& outer : s_loaders) {
        auto& loader = outer.second;

        loader->cache.clear();

        for(auto& inner : loader->resources) {
            auto& path = inner.first;
            auto& handle = inner.second.handle;

            if(handle.use_count() > 1) {
                msg::log_warning("zombie resource: {}<{}> use_count={}", path, loader->debug_name, handle.use_count());
            }

            msg::log_debug("releasing {}<{}>", path, loader->debug_name);

            loader->unload(handle.get());
        }

        loader->resources.clear();
    }
}
