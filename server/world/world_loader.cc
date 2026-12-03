#include "server/pch.hh"

#include "server/world/world_loader.hh"

#include "core/core.hh"
#include "core/exception.hh"
#include "core/utils/filesystem.hh"

#include "shared/world/weather.hh"
#include "shared/world/weather_registry.hh"
#include "shared/world/world_definition.hh"

#include "server/world/world_parser.hh"

constexpr static std::string_view CONFIG_FILE = "worlds.yml";
constexpr static std::string_view DEFAULT_FILE = "defaults/worlds.yml";

static std::string load_default(void)
{
    std::error_code error;

    std::string source;
    auto default_path = core::base_root / DEFAULT_FILE;
    utils::read_file(default_path, source, error);
    vx::throw_if_fmt(static_cast<bool>(error), "{}: unable to read the default world configuration: {}", default_path.generic_string(),
        error.message());

    auto user_path = core::user_root / CONFIG_FILE;
    utils::write_file(user_path, source, error);
    vx::throw_if_fmt(static_cast<bool>(error), "{}: unable to write the default world configuration: {}", user_path.generic_string(),
        error.message());

    return source;
}

static ryml::Tree parse_config(const std::string& source, std::string_view where)
{
    auto filename = c4::csubstr(where.data(), where.size());

    return ryml::parse_in_arena(filename, c4::to_csubstr(source));
}

static bool is_valid_directory(std::string_view value)
{
    if(value.empty() || value == "." || value == "..") {
        return false;
    }

    for(auto character : value) {
        auto allowed = false;
        allowed = allowed || std::isalnum(static_cast<unsigned char>(character));
        allowed = allowed || character == '_';
        allowed = allowed || character == '-';
        allowed = allowed || character == '.';

        if(!allowed) {
            return false;
        }
    }

    return true;
}

static void resolve_weather(ServerWorldDefinition* definition, std::string_view where)
{
    definition->weather.clear();

    for(const auto& name : definition->weather_names) {
        auto weather = weather_registry::find(name);

        if(weather == WEATHER_ID_NULL) {
            msg::log_warning("{}: unknown weather {}; the entry is ignored", where, name.full_string());
            continue;
        }

        definition->weather.push_back(weather);
    }
}

std::vector<std::shared_ptr<ServerWorldDefinition>> world_loader::load(void)
{
    auto config_path = core::user_root / CONFIG_FILE;
    auto path_text = config_path.generic_string();
    std::string source;

    if(!utils::read_file(config_path, source)) {
        msg::log_warning("{}: unable to read the world configuration; the default is required", path_text);

        source = load_default();
    }

    auto tree = parse_config(source, path_text);
    auto root = tree.rootref();
    auto readable = root.readable();
    vx::throw_if_not_fmt(readable, "{}: malformed YAML", path_text);

    auto is_map = root.is_map();
    vx::throw_if_not_fmt(is_map, "{}: expected a mapping of worlds", path_text);

    std::vector<std::shared_ptr<ServerWorldDefinition>> parsed;
    vx::hash_set<std::string> names;

    for(auto child : root.children()) {
        auto key = child.key();
        auto name = std::string(key.str, key.len);
        auto where = std::format("{}: {}", path_text, name);

        if(!is_valid_directory(name)) {
            msg::log_warning("{}: invalid world name; the entry is ignored", where);
            continue;
        }

        if(!child.is_map()) {
            msg::log_warning("{}: must be a mapping; the entry is ignored", where);
            continue;
        }

        if(names.contains(name)) {
            msg::log_warning("{}: duplicate world name; the entry is ignored", where);
            continue;
        }

        names.emplace(name);

        auto item = world_parser::parse_world(name, child, where);

        if(item == nullptr) {
            continue;
        }

        parsed.push_back(std::move(item));
    }

    auto parsed_empty = parsed.empty();
    vx::throw_if_fmt(parsed_empty, "{}: no worlds are defined", path_text);

    auto marked_default = false;

    for(std::size_t i = 0; i < parsed.size(); ++i) {
        if(!parsed[i]->is_default) {
            continue;
        }

        if(!marked_default) {
            marked_default = true;
            continue;
        }

        msg::log_warning("{}: {} is also marked as default; the mark is ignored", path_text, parsed[i]->name);

        parsed[i]->is_default = false;
    }

    if(!marked_default) {
        auto& first = parsed.front();

        msg::log_warning("{}: no world is marked as default; {} is used", path_text, first->name);

        first->is_default = true;
    }

    std::vector<std::shared_ptr<ServerWorldDefinition>> result;
    result.reserve(parsed.size());

    for(auto& item : parsed) {
        auto where = std::format("{}: {}", path_text, item->name);

        resolve_weather(item.get(), where);

        result.push_back(std::move(item));
    }

    auto result_empty = result.empty();
    vx::throw_if_fmt(result_empty, "{}: no worlds could be loaded", path_text);

    auto has_default = std::any_of(result.begin(), result.end(), [](const std::shared_ptr<ServerWorldDefinition>& item) {
        return item->is_default;
    });

    if(!has_default) {
        auto& first = result.front();

        msg::log_warning("{}: the default world was skipped; {} is used", path_text, first->name);

        first->is_default = true;
    }

    return result;
}
