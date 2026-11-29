#include "server/pch.hh"

#include "server/world/world_parser.hh"

#include "core/identifier.hh"
#include "core/utils/yaml.hh"

#include "shared/world/world_definition.hh"

#include "server/world/biome_source_map.hh"
#include "server/world/generator_map.hh"

constexpr static std::size_t COLOR_COMPONENTS = 3;
constexpr static std::size_t SPAWN_COMPONENTS = 3;

static std::string join_path(std::string_view where, std::string_view key)
{
    return std::format("{}.{}", where, key);
}

static void warn_default(std::string_view where, std::string_view key, std::string_view expected)
{
    msg::log_warning("{}: {} must be {}; the default is used", where, key, expected);
}

static void warn_ignored(std::string_view where, std::string_view key, std::string_view expected)
{
    msg::log_warning("{}: {} must be {}; the value is ignored", where, key, expected);
}

static bool is_namespaced_identifier(const Identifier& identifier)
{
    return identifier.is_valid() && !identifier.name_space().empty() && !identifier.value().empty();
}

static std::optional<std::string_view> parse_string(ryml::ConstNodeRef object, std::string_view where, const char* key)
{
    auto node = utils::find_child(object, key);

    if(node.invalid()) {
        return std::nullopt;
    }

    auto text = utils::parse_string(node);

    if(!text.has_value()) {
        warn_default(where, key, "a string");
        return std::nullopt;
    }

    return text;
}

static std::optional<double> parse_number(ryml::ConstNodeRef object, std::string_view where, const char* key)
{
    auto node = utils::find_child(object, key);

    if(node.invalid()) {
        return std::nullopt;
    }

    auto value = utils::parse_arithmetic<double>(node);

    if(!value.has_value()) {
        warn_default(where, key, "a number");
        return std::nullopt;
    }

    return value;
}

static std::optional<long long> parse_integer(ryml::ConstNodeRef object, std::string_view where, const char* key)
{
    auto node = utils::find_child(object, key);

    if(node.invalid()) {
        return std::nullopt;
    }

    auto value = utils::parse_integer<long long>(node);

    if(!value.has_value()) {
        warn_default(where, key, "an integer");
        return std::nullopt;
    }

    return value;
}

static bool parse_bool(ryml::ConstNodeRef object, std::string_view where, const char* key, bool fallback)
{
    auto node = utils::find_child(object, key);

    if(node.invalid()) {
        return fallback;
    }

    auto value = utils::parse_boolean(node);

    if(!value.has_value()) {
        warn_default(where, key, "a boolean");
        return fallback;
    }

    return value.value();
}

static ryml::ConstNodeRef parse_array(ryml::ConstNodeRef object, std::string_view where, const char* key)
{
    auto node = utils::find_child(object, key);

    if(node.invalid()) {
        return {};
    }

    if(!node.is_seq()) {
        warn_default(where, key, "an array");
        return {};
    }

    return node;
}

static ryml::ConstNodeRef parse_object(ryml::ConstNodeRef object, std::string_view where, const char* key)
{
    auto node = utils::find_child(object, key);

    if(node.invalid()) {
        return {};
    }

    if(!node.is_map()) {
        warn_default(where, key, "an object");
        return {};
    }

    return node;
}

static std::optional<Eigen::Vector3f> parse_color(ryml::ConstNodeRef object, std::string_view where, const char* key)
{
    auto array = parse_array(object, where, key);

    if(array.invalid()) {
        return std::nullopt;
    }

    auto color = Eigen::Vector3f(0.0f, 0.0f, 0.0f);

    std::size_t index = 0;

    for(auto child : array.children()) {
        if(index >= COLOR_COMPONENTS) {
            warn_ignored(where, key, "three numbers");
            return std::nullopt;
        }

        auto number = utils::parse_arithmetic<double>(child);

        if(!number.has_value()) {
            warn_ignored(where, key, "three numbers");
            return std::nullopt;
        }

        color[static_cast<Eigen::Index>(index)] = static_cast<float>(number.value());
        index += 1;
    }

    if(index != COLOR_COMPONENTS) {
        warn_ignored(where, key, "three numbers");
        return std::nullopt;
    }

    return color;
}

static std::optional<BlockPos> parse_block_pos(ryml::ConstNodeRef object, std::string_view where, const char* key)
{
    auto array = parse_array(object, where, key);

    if(array.invalid()) {
        return std::nullopt;
    }

    auto pos = BlockPos(0, 0, 0);

    std::size_t index = 0;

    for(auto child : array.children()) {
        if(index >= SPAWN_COMPONENTS) {
            warn_default(where, key, "three integers");
            return std::nullopt;
        }

        auto integer = utils::parse_integer<long long>(child);

        if(!integer.has_value()) {
            warn_default(where, key, "three integers");
            return std::nullopt;
        }

        pos[static_cast<Eigen::Index>(index)] = static_cast<BlockPos::value_type>(integer.value());
        index += 1;
    }

    if(index != SPAWN_COMPONENTS) {
        warn_default(where, key, "three integers");
        return std::nullopt;
    }

    return pos;
}

static std::optional<WorldVisuals::Sky::Gradient> parse_gradient(ryml::ConstNodeRef object, std::string_view where)
{
    auto horizon = parse_color(object, where, "horizon");
    auto zenith = parse_color(object, where, "zenith");

    if(!horizon.has_value() || !zenith.has_value()) {
        msg::log_warning("{}: incomplete gradient; the visual is ignored", where);
        return std::nullopt;
    }

    WorldVisuals::Sky::Gradient gradient;
    gradient.horizon = horizon.value();
    gradient.zenith = zenith.value();

    return gradient;
}

static std::optional<WorldVisuals::Sky> parse_sky(ryml::ConstNodeRef object, std::string_view where)
{
    auto day = parse_object(object, where, "day");
    auto night = parse_object(object, where, "night");
    auto twilight = parse_number(object, where, "twilight_height");

    if(day.invalid() || night.invalid() || !twilight.has_value()) {
        msg::log_warning("{}: incomplete sky; the visual is ignored", where);
        return std::nullopt;
    }

    auto day_gradient = parse_gradient(day, join_path(where, "day"));
    auto night_gradient = parse_gradient(night, join_path(where, "night"));

    if(!day_gradient.has_value() || !night_gradient.has_value()) {
        return std::nullopt;
    }

    WorldVisuals::Sky sky;
    sky.day = day_gradient.value();
    sky.night = night_gradient.value();
    sky.twilight_height = static_cast<float>(twilight.value());

    return sky;
}

static std::optional<WorldVisuals::Sun> parse_sun(ryml::ConstNodeRef object, std::string_view where)
{
    auto tilt = parse_number(object, where, "tilt");

    if(!tilt.has_value()) {
        msg::log_warning("{}: sun needs a tilt; the visual is ignored", where);
        return std::nullopt;
    }

    WorldVisuals::Sun sun;
    sun.tilt = static_cast<float>(tilt.value());

    return sun;
}

static std::optional<WorldVisuals::Moon> parse_moon(ryml::ConstNodeRef object, std::string_view where)
{
    auto color = parse_color(object, where, "color");

    if(!color.has_value()) {
        msg::log_warning("{}: moon needs a color; the visual is ignored", where);
        return std::nullopt;
    }

    WorldVisuals::Moon moon;
    moon.color = color.value();

    return moon;
}

static std::optional<WorldVisuals::Stars> parse_stars(ryml::ConstNodeRef object, std::string_view where)
{
    auto count = parse_integer(object, where, "count");

    if(!count.has_value()) {
        msg::log_warning("{}: stars need a count; the visual is ignored", where);
        return std::nullopt;
    }

    if(count.value() < 0) {
        warn_ignored(where, "count", "non-negative");
        return std::nullopt;
    }

    if(count.value() > static_cast<long long>(std::numeric_limits<std::uint32_t>::max())) {
        warn_ignored(where, "count", "within the 32-bit range");
        return std::nullopt;
    }

    WorldVisuals::Stars stars;
    stars.count = static_cast<std::uint32_t>(count.value());

    return stars;
}

static void parse_visuals(ryml::ConstNodeRef object, WorldVisuals& visuals, std::string_view where)
{
    auto sky = parse_object(object, where, "sky");

    if(!sky.invalid()) {
        auto value = parse_sky(sky, join_path(where, "sky"));

        if(value.has_value()) {
            visuals.sky = std::move(value.value());
        }
    }

    auto sun = parse_object(object, where, "sun");

    if(!sun.invalid()) {
        auto value = parse_sun(sun, join_path(where, "sun"));

        if(value.has_value()) {
            visuals.sun = std::move(value.value());
        }
    }

    auto moon = parse_object(object, where, "moon");

    if(!moon.invalid()) {
        auto value = parse_moon(moon, join_path(where, "moon"));

        if(value.has_value()) {
            visuals.moon = std::move(value.value());
        }
    }

    auto stars = parse_object(object, where, "stars");

    if(!stars.invalid()) {
        auto value = parse_stars(stars, join_path(where, "stars"));

        if(value.has_value()) {
            visuals.stars = std::move(value.value());
        }
    }

    auto clouds = parse_object(object, where, "clouds");

    if(!clouds.invalid()) {
        visuals.clouds = WorldVisuals::Clouds {};
    }
}

static bool parse_biome_source(ServerWorldDefinition* result, ryml::ConstNodeRef object, std::string_view where)
{
    auto source = parse_object(object, where, "biome_source");

    if(source.invalid()) {
        msg::log_error("{}: biome_source is required; the world is skipped", where);
        return false;
    }

    auto source_where = join_path(where, "biome_source");
    auto type = parse_string(source, source_where, "type");

    if(!type.has_value()) {
        msg::log_error("{}: biome_source needs a type; the world is skipped", source_where);
        return false;
    }

    auto definition = biome_source_map::find(type.value());

    if(definition == nullptr) {
        msg::log_error("{}: unknown biome source {}; the world is skipped", source_where, type.value());
        return false;
    }

    auto state = definition->create_state(source, *result, source_where);

    if(state == nullptr) {
        return false;
    }

    result->biome_source = definition;
    result->biome_source_state = std::move(state);

    return true;
}

std::shared_ptr<ServerWorldDefinition> world_parser::parse_world(std::string_view name, ryml::ConstNodeRef object, std::string_view where)
{
    auto generator_name = parse_string(object, where, "generator");

    if(!generator_name.has_value() || generator_name->empty()) {
        msg::log_error("{}: generator is required; the world is skipped", where);
        return nullptr;
    }

    auto result = std::make_shared<ServerWorldDefinition>();
    result->name = std::string(name);
    result->generator_name = std::string(generator_name.value());

    result->is_default = parse_bool(object, where, "default", false);
    result->decorations = parse_bool(object, where, "decorations", true);

    if(auto min_y = parse_integer(object, where, "min_y")) {
        result->min_y = static_cast<BlockPos::value_type>(min_y.value());
    }

    if(auto max_y = parse_integer(object, where, "max_y")) {
        result->max_y = static_cast<BlockPos::value_type>(max_y.value());
    }

    if(result->min_y > result->max_y) {
        msg::log_warning("{}: min_y is greater than max_y; the default height is used", where);

        result->min_y = -64;
        result->max_y = 255;
    }

    result->spawn = BlockPos(0, 32, 0);

    if(auto spawn = parse_block_pos(object, where, "spawn")) {
        result->spawn = spawn.value();
    }

    auto weather = parse_array(object, where, "weather");

    if(!weather.invalid()) {
        std::size_t index = 0;

        for(auto entry : weather.children()) {
            auto entry_where = std::format("{}.weather[{}]", where, index);
            auto text = utils::parse_string(entry);

            if(!text.has_value()) {
                warn_ignored(entry_where, "the entry", "a string");
                index += 1;
                continue;
            }

            auto entry_name = Identifier::from_string(text.value());

            if(!is_namespaced_identifier(entry_name)) {
                warn_ignored(entry_where, "the entry", "a namespaced identifier");
                index += 1;
                continue;
            }

            result->weather_names.push_back(entry_name);
            index += 1;
        }
    }

    auto visuals = parse_object(object, where, "visuals");

    if(!visuals.invalid()) {
        parse_visuals(visuals, result->visuals, join_path(where, "visuals"));
    }

    if(!parse_biome_source(result.get(), object, where)) {
        return nullptr;
    }

    auto generator = generator_map::find(result->generator_name);

    if(generator == nullptr) {
        msg::log_error("{}: unknown generator {}; the world is skipped", where, result->generator_name);
        return nullptr;
    }

    auto settings = parse_object(object, where, "generator_settings");
    auto settings_where = std::format("{}.generator_settings", where);
    auto state = generator->create_state(settings, *result, settings_where);

    if(state == nullptr) {
        return nullptr;
    }

    result->generator = generator;
    result->generator_state = std::move(state);

    return result;
}
