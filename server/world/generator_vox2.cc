#include "server/pch.hh"

#include "server/world/generator_vox2.hh"

#include "core/utils/interpolation.hh"
#include "core/utils/yaml.hh"

#include "shared/constant.hh"
#include "shared/utils/coord.hh"
#include "shared/world/biome_registry.hh"
#include "shared/world/block_registry.hh"
#include "shared/world/heightmap.hh"

#include "server/utils/climate.hh"
#include "server/utils/heightmap.hh"
#include "server/world/biome_source.hh"
#include "server/world/generator_map.hh"
#include "server/world/noise_cache_2d.hh"
#include "server/world/world.hh"

constexpr static int CELL_SIZE = 4;
constexpr static int VERTICAL_RESOLUTION = 8;
constexpr static int GRID_SIZE = static_cast<int>(constant::CHUNK_SIZE) / CELL_SIZE + 1;
constexpr static int MAX_OCTAVES = 16;
constexpr static int INTERPOLATION_OCTAVES = 8;
constexpr static int RELIEF_RADIUS = 3;
constexpr static int BEDROCK_DEPTH = 4;

// FastNoiseLite perlin with unit gradients stays inside +-sqrt(3)/2, and the
// octave weights 2^0..2^15 sum to 65535, so the density noise never leaves this
constexpr static float PERLIN_OUTPUT_BOUND = 0.9f;
constexpr static float OCTAVE_WEIGHT_SUM = 65535.0f;

constexpr static BlockPos::value_type MAX_WORLD_HEIGHT = 4096; // Keeps a column of 25 x 513 floats under 64 KiB

constexpr static float MIN_BIOME_DEPTH = -1.8f;
constexpr static float MOUNTAIN_EDGE = 0.15f;

constexpr static float NOISE_WEIGHT_SCALE = 10.0f;
constexpr static float WEIGHT_OFFSET = 0.2f;
constexpr static float WEIGHT_DEPTH_BIAS = 2.0f;
constexpr static float DEPTH_TERM_SHIFT = 0.125f;
constexpr static float DEPTH_TERM_SCALE = 0.265625f;
constexpr static float SCALE_TERM_FACTOR = 96.0f;
constexpr static float SCALE_TERM_SHIFT = 0.9f;
constexpr static float SCALE_TERM_BIAS = 0.1f;
constexpr static float NOISE_FREQUENCY = 684.412f;
constexpr static float NOISE_STRETCH_XZ = 80.0f;
constexpr static float NOISE_STRETCH_Y = 160.0f;
constexpr static float NOISE_PRECISION = 3.3554432E7f;
constexpr static float REFERENCE_SEA_LEVEL = 63.0f;
constexpr static float REFERENCE_HEIGHT = 256.0f;

constexpr static std::array SURFACE_OFFSETS = {
    std::make_pair<int, int>(1, 0),
    std::make_pair<int, int>(-1, 0),
    std::make_pair<int, int>(0, 1),
    std::make_pair<int, int>(0, -1),
};

constexpr static std::uint64_t SALT_BIOMES = UINT64_C(0xA54FF53A5F1D36F1);
constexpr static std::uint64_t SALT_DENSITY = UINT64_C(0x6A09E667F3BCC909);
constexpr static std::uint64_t SALT_STREAM = UINT64_C(0x9E3779B97F4A7C15);

static_assert(constant::CHUNK_SIZE % CELL_SIZE == 0);
static_assert(OCTAVE_WEIGHT_SUM == static_cast<float>((1 << MAX_OCTAVES) - 1));
static_assert(BIOME_CELL_BORDER >= RELIEF_RADIUS);

struct BiomeShape final {
    float depth { 0.1f };
    float scale { 0.2f };
};

struct Vox2TerrainSample final {
    float ridge { 0.0f };
    float temperature { 0.5f };
};

struct Vox2Settings final {
    BlockPos::value_type min_y { -128 };
    BlockPos::value_type max_y { 127 };
    BlockPos::value_type sea_level { 0 };
    BlockPos::value_type surface_depth { 4 };
    BlockPos::value_type snow_line { 48 };
    float snow_temperature { 0.2f };
    float density_factor { 1.0f };
    float density_offset { -0.46875f };
    float noise_amplitude { 1.0f };
    float ridge_mountain { 0.55f };
    float ridge_hills { 0.35f };
    float mountain_depth { 1.0f };
    float mountain_scale { 0.5f };
    float hills_depth { 0.45f };
    float hills_scale { 0.3f };
};

struct Vox2SurfaceMaterial final {
    block_id_type top { BLOCK_ID_NULL };
    block_id_type filler { BLOCK_ID_NULL };
    block_id_type base { BLOCK_ID_NULL };
    block_id_type fluid { BLOCK_ID_NULL };
};

struct Vox2SurfaceRange final {
    bool enabled { false };
    int min { 0 };
    int max { 0 };
};

struct Vox2SurfaceOverride final {
    std::vector<biome_id_type> biomes;
    Vox2SurfaceRange y;
    Vox2SurfaceRange height_above_sea;
    Vox2SurfaceRange water_depth;
    Vox2SurfaceRange slope;
    Vox2SurfaceMaterial material;
};

struct Vox2SurfaceContext final {
    biome_id_type biome { BIOME_ID_NULL };
    BlockPos::value_type surface_y { Column::UNSET };
    BlockPos::value_type sea_level { 0 };
    BlockPos::value_type liquid_y { Column::UNSET };
    int slope { 0 };
};

struct Vox2CellTerm final {
    float depth_term { 0.0f };
    float scale_term { 0.0f };
};

struct Vox2State final {
    Vox2Settings settings;
    std::vector<BiomeShape> shapes;
    std::vector<Vox2SurfaceOverride> surface_overrides;
    block_id_type fallback { BLOCK_ID_NULL };
    block_id_type bedrock { BLOCK_ID_NULL };
    std::once_flag seed_once;

    std::unique_ptr<NoiseCache2D_4x4> ridge;
    std::unique_ptr<NoiseCache2D_4x4> temperature;

    std::array<fnl_state, MAX_OCTAVES> lower;
    std::array<fnl_state, MAX_OCTAVES> upper;
    std::array<fnl_state, INTERPOLATION_OCTAVES> interpolation;
};

static float maintain_precision(float value)
{
    return value - std::floor(value / NOISE_PRECISION + 0.5f) * NOISE_PRECISION;
}

static fnl_state make_climate_state(std::mt19937_64& seeder, fnl_noise_type type, fnl_fractal_type fractal, float frequency, int octaves)
{
    auto state = fnlCreateState();
    state.seed = static_cast<int>(seeder() & 0x7FFFFFFF);
    state.noise_type = type;
    state.fractal_type = fractal;
    state.frequency = frequency;
    state.octaves = octaves;

    return state;
}

static void seed_field(std::span<fnl_state> states, std::uint64_t seed, int stream)
{
    std::mt19937_64 random(seed ^ (static_cast<std::uint64_t>(stream) * SALT_STREAM));

    for(auto& state : states) {
        state = fnlCreateState();
        state.seed = static_cast<int>(random() & 0x7FFFFFFF);
        state.noise_type = FNL_NOISE_PERLIN;
        state.fractal_type = FNL_FRACTAL_NONE;
        state.frequency = 1.0f;
        state.octaves = 1;
    }
}

static float field_sample(std::span<fnl_state> states, int octave, float x, float y, float z)
{
    auto index = static_cast<std::size_t>(octave);
    auto& state = states[index];
    auto sample_x = static_cast<FNLfloat>(x);
    auto sample_y = static_cast<FNLfloat>(y);
    auto sample_z = static_cast<FNLfloat>(z);

    return fnlGetNoise3D(&state, sample_x, sample_y, sample_z);
}

static void apply_relief(const Vox2Settings& settings, const Vox2TerrainSample& sample, float& depth, float& scale)
{
    auto hill = utils::smoothstep(settings.ridge_hills * 0.5f, settings.ridge_mountain, sample.ridge);
    auto mountain = utils::smoothstep(settings.ridge_mountain, settings.ridge_mountain + MOUNTAIN_EDGE, sample.ridge);

    depth = std::lerp(depth, settings.hills_depth, hill);
    scale = std::lerp(scale, settings.hills_scale, hill);
    depth = std::lerp(depth, settings.mountain_depth, mountain);
    scale = std::lerp(scale, settings.mountain_scale, mountain);
}

static BlockPos::value_type parse_integer_or(ryml::ConstNodeRef settings, std::string_view key, BlockPos::value_type fallback,
    std::string_view where)
{
    auto node = utils::find_child(settings, key);

    if(node.invalid()) {
        return fallback;
    }

    auto value = utils::parse_integer<long long>(node);

    if(!value.has_value()) {
        msg::log_warning("{}: {} is invalid; the default is used", where, key);
        return fallback;
    }

    return static_cast<BlockPos::value_type>(value.value());
}

static float parse_float_or(ryml::ConstNodeRef settings, std::string_view key, float fallback, std::string_view where)
{
    auto node = utils::find_child(settings, key);

    if(node.invalid()) {
        return fallback;
    }

    auto value = utils::parse_arithmetic<float>(node);

    if(!value.has_value()) {
        msg::log_warning("{}: {} is invalid; the default is used", where, key);
        return fallback;
    }

    return value.value();
}

static block_id_type pick(block_id_type value, block_id_type fallback)
{
    if(value == BLOCK_ID_NULL) {
        return fallback;
    }

    return value;
}

static BiomeShape shape_at(const Vox2State* state, biome_id_type biome)
{
    if(biome < state->shapes.size()) {
        return state->shapes[biome];
    }

    return {};
}

static std::optional<Vox2SurfaceRange> parse_surface_range(ryml::ConstNodeRef node, std::string_view where)
{
    if(node.invalid()) {
        return std::nullopt;
    }

    Vox2SurfaceRange range;

    if(node.is_seq()) {
        std::vector<int> values;

        for(auto child : node.children()) {
            auto value = utils::parse_integer<long long>(child);

            if(!value.has_value()) {
                msg::log_warning("{}: surface range must contain integers; the rule is ignored", where);
                return std::nullopt;
            }

            values.push_back(static_cast<int>(value.value()));
        }

        if(values.size() != 2) {
            msg::log_warning("{}: surface range must contain two values; the rule is ignored", where);
            return std::nullopt;
        }

        range.min = values[0];
        range.max = values[1];
    }
    else {
        auto value = utils::parse_integer<long long>(node);

        if(!value.has_value()) {
            msg::log_warning("{}: surface range must be an integer or a pair; the rule is ignored", where);
            return std::nullopt;
        }

        range.min = static_cast<int>(value.value());
        range.max = range.min;
    }

    if(range.min > range.max) {
        msg::log_warning("{}: surface range is reversed; the rule is ignored", where);
        return std::nullopt;
    }

    range.enabled = true;

    return range;
}

static block_id_type parse_surface_block(ryml::ConstNodeRef parent, std::string_view key, std::string_view where)
{
    auto text = utils::parse_string(parent, key);

    if(!text.has_value()) {
        return BLOCK_ID_NULL;
    }

    auto identifier = Identifier::from_string(text.value());
    auto block = block_registry::find(identifier);

    if(block == BLOCK_ID_NULL) {
        msg::log_warning("{}: unknown block {}; the override field is ignored", where, text.value());
    }

    return block;
}

static bool parse_surface_override(ryml::ConstNodeRef node, Vox2SurfaceOverride& result, std::string_view where)
{
    auto when = utils::find_child(node, "when");

    if(!when.invalid() && !when.is_map()) {
        msg::log_warning("{}: when must be a mapping; the override is ignored", where);
        return false;
    }

    if(!when.invalid()) {
        if(auto biomes = utils::find_child(when, "biome"); !biomes.invalid()) {
            if(!biomes.is_seq()) {
                msg::log_warning("{}: biome must be a sequence; the override is ignored", where);
                return false;
            }

            for(auto child : biomes.children()) {
                auto text = utils::parse_string(child);

                if(!text.has_value()) {
                    msg::log_warning("{}: biome entries must be strings; the entry is ignored", where);
                    continue;
                }

                auto identifier = Identifier::from_string(text.value());
                auto biome = biome_registry::find(identifier);

                if(biome == BIOME_ID_NULL) {
                    msg::log_warning("{}: unknown biome {}; the entry is ignored", where, text.value());
                    continue;
                }

                result.biomes.push_back(biome);
            }

            if(result.biomes.empty()) {
                msg::log_warning("{}: no usable biomes; the override is ignored", where);
                return false;
            }
        }

        auto parse_condition = [&](std::string_view key, Vox2SurfaceRange& range) {
            auto node = utils::find_child(when, key);

            if(node.invalid()) {
                return true;
            }

            auto condition_where = std::format("{}.{}", where, key);
            auto value = parse_surface_range(node, condition_where);

            if(!value.has_value()) {
                return false;
            }

            range = value.value();

            return true;
        };

        auto parsed = parse_condition("y", result.y);

        parsed = parse_condition("height_above_sea", result.height_above_sea) && parsed;
        parsed = parse_condition("water_depth", result.water_depth) && parsed;
        parsed = parse_condition("slope", result.slope) && parsed;

        if(!parsed) {
            return false;
        }
    }

    result.material.top = parse_surface_block(node, "top", where);
    result.material.filler = parse_surface_block(node, "filler", where);
    result.material.base = parse_surface_block(node, "base", where);
    result.material.fluid = parse_surface_block(node, "fluid", where);

    auto empty = true;
    empty = empty && result.material.top == BLOCK_ID_NULL;
    empty = empty && result.material.filler == BLOCK_ID_NULL;
    empty = empty && result.material.base == BLOCK_ID_NULL;
    empty = empty && result.material.fluid == BLOCK_ID_NULL;

    if(empty) {
        msg::log_warning("{}: override has no material fields; it is ignored", where);
        return false;
    }

    return true;
}

static void parse_surface_overrides(ryml::ConstNodeRef settings, std::vector<Vox2SurfaceOverride>& overrides, std::string_view where)
{
    auto surface = utils::find_child(settings, "surface");

    if(surface.invalid()) {
        return;
    }

    if(!surface.is_map()) {
        msg::log_warning("{}: surface must be a mapping; the defaults are used", where);
        return;
    }

    auto rules = utils::find_child(surface, "overrides");

    if(rules.invalid()) {
        return;
    }

    if(!rules.is_seq()) {
        msg::log_warning("{}: surface.overrides must be a sequence; the defaults are used", where);
        return;
    }

    auto index = 0;

    for(auto child : rules.children()) {
        auto rule_where = std::format("{}.surface.overrides[{}]", where, index);
        index += 1;

        if(!child.is_map()) {
            msg::log_warning("{}: override must be a mapping; it is ignored", rule_where);
            continue;
        }

        Vox2SurfaceOverride rule;

        if(parse_surface_override(child, rule, rule_where)) {
            overrides.push_back(std::move(rule));
        }
    }
}

static bool surface_range_matches(const Vox2SurfaceRange& range, int value)
{
    return !range.enabled || (value >= range.min && value <= range.max);
}

static Vox2SurfaceMaterial resolve_surface(const Vox2State* state, const Vox2SurfaceContext& context, const Vox2TerrainSample& sample,
    const BiomeShape& shape)
{
    auto& settings = state->settings;
    auto surface_y = context.surface_y;
    auto definition = biome_registry::find_definition(context.biome);
    auto shore_surface = BLOCK_ID_NULL;
    auto shore_filler = BLOCK_ID_NULL;
    Vox2SurfaceMaterial result {};

    if(definition) {
        result.top = definition->palette_land_surface.cached;
        result.filler = definition->palette_land_filler.cached;
        result.base = definition->palette_base.cached;
        result.fluid = definition->palette_fluid.cached;
        shore_surface = definition->palette_shore_surface.cached;
        shore_filler = definition->palette_shore_filler.cached;
    }

    result.base = pick(result.base, result.filler);
    result.filler = pick(result.filler, result.top);
    result.top = pick(result.top, result.base);

    result.base = pick(result.base, state->fallback);
    result.filler = pick(result.filler, result.base);
    result.top = pick(result.top, result.filler);
    shore_surface = pick(shore_surface, result.top);
    shore_filler = pick(shore_filler, result.filler);

    if(shape.depth > 0.0f && sample.ridge >= settings.ridge_mountain) {
        result.top = result.base;
        result.filler = result.base;
    }

    if(surface_y != Column::UNSET && (surface_y >= settings.snow_line || sample.temperature < settings.snow_temperature)) {
        auto snow = BLOCK_ID_NULL;

        if(definition) {
            snow = definition->palette_snow_surface.cached;
        }

        result.top = pick(snow, result.top);
    }

    if(surface_y != Column::UNSET && surface_y < settings.sea_level) {
        result.top = shore_filler;
    }

    if(surface_y == Column::UNSET) {
        return result;
    }

    auto height_above_sea = static_cast<int>(surface_y - context.sea_level);
    auto water_depth = 0;

    if(context.liquid_y != Column::UNSET) {
        water_depth = std::max(0, static_cast<int>(context.liquid_y - surface_y));
    }

    for(auto& rule : state->surface_overrides) {
        if(!rule.biomes.empty() && !std::ranges::contains(rule.biomes, context.biome)) {
            continue;
        }

        if(!surface_range_matches(rule.y, static_cast<int>(surface_y))) {
            continue;
        }

        if(!surface_range_matches(rule.height_above_sea, height_above_sea)) {
            continue;
        }

        if(!surface_range_matches(rule.water_depth, water_depth)) {
            continue;
        }

        if(!surface_range_matches(rule.slope, context.slope)) {
            continue;
        }

        result.top = pick(rule.material.top, result.top);
        result.filler = pick(rule.material.filler, result.filler);
        result.base = pick(rule.material.base, result.base);
        result.fluid = pick(rule.material.fluid, result.fluid);
        break;
    }

    return result;
}

static int bedrock_depth(std::uint64_t seed, BlockPos::value_type x, BlockPos::value_type z)
{
    auto value = static_cast<std::uint64_t>(x) * UINT64_C(0x9E3779B97F4A7C15);
    value ^= static_cast<std::uint64_t>(z) * UINT64_C(0xC2B2AE3D27D4EB4F);
    value ^= seed;
    value ^= value >> 33;
    value *= UINT64_C(0xFF51AFD7ED558CCD);
    value ^= value >> 33;

    return 1 + static_cast<int>(value % static_cast<std::uint64_t>(BEDROCK_DEPTH));
}

static void seed_state(Vox2State* state, std::uint64_t seed)
{
    std::call_once(state->seed_once, [state, seed] {
        std::mt19937_64 seeder(seed ^ SALT_BIOMES);

        auto ridge = make_climate_state(seeder, FNL_NOISE_OPENSIMPLEX2, FNL_FRACTAL_RIDGED, 0.0046f, 4);
        auto temperature = make_climate_state(seeder, FNL_NOISE_OPENSIMPLEX2S, FNL_FRACTAL_FBM, 0.00042f, 3);

        state->bedrock = block_registry::find(Identifier::from_parts(constant::BUILTIN_NAME_SPACE, "bedrock"));
        state->fallback = block_registry::find(Identifier::from_parts(constant::BUILTIN_NAME_SPACE, "stone"));

        state->ridge = std::make_unique<NoiseCache2D_4x4>(ridge);
        state->temperature = std::make_unique<NoiseCache2D_4x4>(temperature);

        auto density_seed = seed ^ SALT_DENSITY;

        seed_field(state->lower, density_seed, 1);
        seed_field(state->upper, density_seed, 2);
        seed_field(state->interpolation, density_seed, 3);
    });
}

static Vox2TerrainSample sample_terrain(Vox2State* state, BlockPos::value_type block_x, BlockPos::value_type block_z)
{
    auto pos = BlockPosXZ(block_x, block_z);

    Vox2TerrainSample result {};

    result.ridge = std::clamp(state->ridge->get_slow(pos), 0.0f, 1.0f);
    result.temperature = utils::normalize_01(state->temperature->get_slow(pos));

    return result;
}

static Vox2TerrainSample sample_cells(Vox2State* state, int cell_x, int cell_z)
{
    return sample_terrain(state, cell_x * CELL_SIZE, cell_z * CELL_SIZE);
}

static float sample_noise(Vox2State* state, float x, float y, float z)
{
    auto lower_sum = 0.0f;
    auto upper_sum = 0.0f;
    auto interpolation_sum = 0.0f;
    auto octave_scale = 1.0f;
    auto scale = NOISE_FREQUENCY;
    auto horizontal_stretch = scale / NOISE_STRETCH_XZ;
    auto vertical_stretch = scale / NOISE_STRETCH_Y;

    for(auto octave = 0; octave < MAX_OCTAVES; octave += 1) {
        auto local_x = maintain_precision(x * scale * octave_scale);
        auto local_y = maintain_precision(y * scale * octave_scale);
        auto local_z = maintain_precision(z * scale * octave_scale);

        lower_sum += field_sample(state->lower, octave, local_x, local_y, local_z) / octave_scale;
        upper_sum += field_sample(state->upper, octave, local_x, local_y, local_z) / octave_scale;

        if(octave < INTERPOLATION_OCTAVES) {
            auto stretched_x = maintain_precision(x * horizontal_stretch * octave_scale);
            auto stretched_y = maintain_precision(y * vertical_stretch * octave_scale);
            auto stretched_z = maintain_precision(z * horizontal_stretch * octave_scale);

            interpolation_sum += field_sample(state->interpolation, octave, stretched_x, stretched_y, stretched_z) / octave_scale;
        }

        octave_scale /= 2.0f;
    }

    auto delta = std::clamp((interpolation_sum / 10.0f + 1.0f) / 2.0f, 0.0f, 1.0f);
    auto value = std::lerp(lower_sum / 512.0f, upper_sum / 512.0f, delta);

    return value * state->settings.noise_amplitude;
}

static std::size_t column_index(int levels, int cell_x, int cell_z, int level)
{
    return static_cast<std::size_t>((cell_z * GRID_SIZE + cell_x) * (levels + 1) + level);
}

static float column_density(std::span<const float> values, const Vox2Settings& settings, int levels, int local_x, BlockPos::value_type y,
    int local_z)
{
    if(y < settings.min_y || y > settings.max_y) {
        return 0.0f;
    }

    auto at = [values, levels](int cell_x, int cell_z, int level) {
        auto index = column_index(levels, cell_x, cell_z, level);

        return values[index];
    };

    auto cell_x = local_x / CELL_SIZE;
    auto cell_z = local_z / CELL_SIZE;
    auto fraction_x = static_cast<float>(local_x % CELL_SIZE) / CELL_SIZE;
    auto fraction_z = static_cast<float>(local_z % CELL_SIZE) / CELL_SIZE;
    auto level = static_cast<int>((y - settings.min_y) / VERTICAL_RESOLUTION);
    auto fraction_y = static_cast<float>((y - settings.min_y) % VERTICAL_RESOLUTION) / VERTICAL_RESOLUTION;

    auto low_a = at(cell_x, cell_z, level) * (1.0f - fraction_x) + at(cell_x + 1, cell_z, level) * fraction_x;
    auto low_b = at(cell_x, cell_z + 1, level) * (1.0f - fraction_x) + at(cell_x + 1, cell_z + 1, level) * fraction_x;
    auto high_a = at(cell_x, cell_z, level + 1) * (1.0f - fraction_x) + at(cell_x + 1, cell_z, level + 1) * fraction_x;
    auto high_b = at(cell_x, cell_z + 1, level + 1) * (1.0f - fraction_x) + at(cell_x + 1, cell_z + 1, level + 1) * fraction_x;

    auto low = low_a * (1.0f - fraction_y) + high_a * fraction_y;
    auto high = low_b * (1.0f - fraction_y) + high_b * fraction_y;

    return low * (1.0f - fraction_z) + high * fraction_z;
}

static float density_zero_y(const Vox2Settings& settings, float depth_term)
{
    auto offset = (settings.density_offset + depth_term) / settings.density_factor;

    return (1.0f + offset) * (REFERENCE_HEIGHT * 0.5f) + static_cast<float>(settings.sea_level) - REFERENCE_SEA_LEVEL;
}

static biome_id_type cell_at(const BiomeChunk& chunk, int cell_x, int cell_z)
{
    auto x = static_cast<std::size_t>(cell_x + BIOME_CELL_BORDER);
    auto z = static_cast<std::size_t>(cell_z + BIOME_CELL_BORDER);
    auto index = z * BIOME_CELL_GRID + x;

    return chunk.cells[index];
}

static int surface_slope(const ColumnSlice& columns, int local_x, int local_z)
{
    auto& column = columns[static_cast<std::size_t>(local_z) * constant::CHUNK_SIZE + static_cast<std::size_t>(local_x)];

    if(!column.is_valid()) {
        return 0;
    }

    auto slope = 0;

    for(auto& offset : SURFACE_OFFSETS) {
        auto x = local_x + offset.first;
        auto z = local_z + offset.second;

        auto inside = true;
        inside = inside && x >= 0 && z >= 0;
        inside = inside && x < static_cast<int>(constant::CHUNK_SIZE);
        inside = inside && z < static_cast<int>(constant::CHUNK_SIZE);

        if(!inside) {
            continue;
        }

        auto& neighbor = columns[static_cast<std::size_t>(z) * constant::CHUNK_SIZE + static_cast<std::size_t>(x)];

        if(neighbor.is_valid()) {
            slope = std::max(slope, std::abs(static_cast<int>(column.surface_y - neighbor.surface_y)));
        }
    }

    return slope;
}

static int surface_slope(ServerWorld* world, const BlockPosXZ& pos)
{
    auto& column = utils::heightmap_probe_slow(world, pos);

    if(!column.is_valid()) {
        return 0;
    }

    auto slope = 0;

    for(auto& offset : SURFACE_OFFSETS) {
        auto neighbor_pos = BlockPosXZ(pos.x() + offset.first, pos.y() + offset.second);
        auto& neighbor = utils::heightmap_probe_slow(world, neighbor_pos);

        if(neighbor.is_valid()) {
            slope = std::max(slope, std::abs(static_cast<int>(column.surface_y - neighbor.surface_y)));
        }
    }

    return slope;
}

static ColumnSlice build_column(Vox2State* state, int chunk_x, int chunk_z, const BiomeChunk& chunk)
{
    auto& settings = state->settings;
    auto levels = static_cast<int>((settings.max_y - settings.min_y + 1) / VERTICAL_RESOLUTION);
    std::vector<float> values(static_cast<std::size_t>(GRID_SIZE * GRID_SIZE * (levels + 1)));
    std::array<Vox2CellTerm, static_cast<std::size_t>(GRID_SIZE * GRID_SIZE)> terms {};
    auto noise_bound = OCTAVE_WEIGHT_SUM * PERLIN_OUTPUT_BOUND / 512.0f * settings.noise_amplitude;
    auto zero_low = std::numeric_limits<float>::max();
    auto zero_high = std::numeric_limits<float>::lowest();
    auto rise = 0.0f;

    // The coarse grid, the relief weights and the density terms reproduce
    // the vanilla surface generator; the numbers are not free to change
    for(auto cell_z = 0; cell_z < GRID_SIZE; cell_z += 1) {
        for(auto cell_x = 0; cell_x < GRID_SIZE; cell_x += 1) {
            auto center_biome = cell_at(chunk, cell_x, cell_z);
            auto center_sample = sample_cells(state, chunk_x * CELL_SIZE + cell_x, chunk_z * CELL_SIZE + cell_z);
            auto center_shape = shape_at(state, center_biome);
            auto center_depth = std::max(center_shape.depth, MIN_BIOME_DEPTH);
            auto center_scale = center_shape.scale;

            if(center_shape.depth > 0.0f) {
                apply_relief(settings, center_sample, center_depth, center_scale);
            }

            auto depth_sum = 0.0f;
            auto scale_sum = 0.0f;
            auto weight_sum = 0.0f;

            for(auto dz = -RELIEF_RADIUS; dz <= RELIEF_RADIUS; dz += 1) {
                for(auto dx = -RELIEF_RADIUS; dx <= RELIEF_RADIUS; dx += 1) {
                    auto sample = sample_cells(state, chunk_x * CELL_SIZE + cell_x + dx, chunk_z * CELL_SIZE + cell_z + dz);
                    auto biome = cell_at(chunk, cell_x + dx, cell_z + dz);
                    auto shape = shape_at(state, biome);
                    auto depth = std::max(shape.depth, MIN_BIOME_DEPTH);
                    auto scale = shape.scale;

                    if(shape.depth > 0.0f) {
                        apply_relief(settings, sample, depth, scale);
                    }

                    auto weight = NOISE_WEIGHT_SCALE / std::sqrt(static_cast<float>(dx * dx + dz * dz) + WEIGHT_OFFSET);
                    weight /= depth + WEIGHT_DEPTH_BIAS;

                    if(depth > center_depth) {
                        weight *= 0.5f;
                    }

                    depth_sum += depth * weight;
                    scale_sum += scale * weight;
                    weight_sum += weight;
                }
            }

            auto average_depth = depth_sum / weight_sum;
            auto average_scale = scale_sum / weight_sum;
            auto depth_term = (average_depth * 0.5f - DEPTH_TERM_SHIFT) * DEPTH_TERM_SCALE;
            auto scale_term = SCALE_TERM_FACTOR / (average_scale * SCALE_TERM_SHIFT + SCALE_TERM_BIAS);
            auto zero_y = density_zero_y(settings, depth_term);
            auto cell_rise = noise_bound * (REFERENCE_HEIGHT * 0.5f) / (scale_term * settings.density_factor);
            auto& term = terms[cell_z * GRID_SIZE + cell_x];

            term.depth_term = depth_term;
            term.scale_term = scale_term;

            zero_low = std::min(zero_low, zero_y);
            zero_high = std::max(zero_high, zero_y);
            rise = std::max(rise, cell_rise);
        }
    }

    // Above the zero crossing the noise competes with one scale term and below it
    // with four, so the solid side needs a quarter of the margin. Every column
    // mixes four neighbouring cells, so the band covers the whole chunk
    auto band_low = zero_low - rise * 0.25f;
    auto band_high = zero_high + rise;
    auto keep_low = static_cast<int>(std::floor((band_low - static_cast<float>(settings.min_y)) / VERTICAL_RESOLUTION)) - 1;
    auto keep_high = static_cast<int>(std::ceil((band_high - static_cast<float>(settings.min_y)) / VERTICAL_RESOLUTION)) + 1;

    keep_low = std::clamp(keep_low, 0, levels);
    keep_high = std::clamp(keep_high, 0, levels);

    for(auto cell_z = 0; cell_z < GRID_SIZE; cell_z += 1) {
        for(auto cell_x = 0; cell_x < GRID_SIZE; cell_x += 1) {
            auto& term = terms[cell_z * GRID_SIZE + cell_x];
            auto noise_x = static_cast<float>(chunk_x * CELL_SIZE + cell_x);
            auto noise_z = static_cast<float>(chunk_z * CELL_SIZE + cell_z);

            for(auto y_index = 0; y_index <= levels; y_index += 1) {
                auto noise = 0.0f;

                // Outside the band the bias fixes the sign on its own: the noise
                // cannot flip it, so the surface cannot cross zero there
                if(y_index >= keep_low && y_index <= keep_high) {
                    noise = sample_noise(state, noise_x, static_cast<float>(y_index), noise_z);
                }

                auto y = static_cast<float>(settings.min_y + y_index * VERTICAL_RESOLUTION);
                auto virtual_y = y - static_cast<float>(settings.sea_level) + REFERENCE_SEA_LEVEL;
                auto base = 1.0f - 2.0f * virtual_y / REFERENCE_HEIGHT;
                auto density_bias = base * settings.density_factor + settings.density_offset + term.depth_term;
                auto density = density_bias * term.scale_term;

                if(density > 0.0f) {
                    noise += density * 4.0f;
                }
                else {
                    noise += density;
                }

                auto index = column_index(levels, cell_x, cell_z, y_index);
                values[index] = noise;
            }
        }
    }

    ColumnSlice columns {};

    for(std::size_t i = 0; i < constant::CHUNK_AREA; ++i) {
        auto lpos = utils::to_local_xz(i);
        auto surface = Column::UNSET;

        for(auto y = settings.max_y; y >= settings.min_y; --y) {
            if(column_density(values, settings, levels, lpos.x(), y, lpos.y()) > 0.0f) {
                surface = y;
                break;
            }
        }

        if(surface == Column::UNSET) {
            surface = settings.sea_level - 1;
        }

        columns[i].surface_y = surface;
    }

    for(std::size_t i = 0; i < constant::CHUNK_AREA; ++i) {
        auto& column = columns[i];

        if(column.surface_y == Column::UNSET || column.surface_y < settings.sea_level) {
            column.liquid_y = settings.sea_level;
        }
        else {
            column.liquid_y = Column::UNSET;
        }
    }

    return columns;
}

static void parse_biome_shape(ryml::ConstNodeRef node, BiomeShape& shape, std::string_view where)
{
    if(auto depth = utils::parse_arithmetic<float>(node, "depth")) {
        if(std::isfinite(depth.value())) {
            shape.depth = std::clamp(depth.value(), -4.0f, 4.0f);
        }
        else {
            msg::log_warning("{}: depth is not finite; the default is used", where);
        }
    }

    if(auto scale = utils::parse_arithmetic<float>(node, "scale")) {
        if(std::isfinite(scale.value())) {
            shape.scale = std::clamp(scale.value(), 0.0f, 4.0f);
        }
        else {
            msg::log_warning("{}: scale is not finite; the default is used", where);
        }
    }
}

static void parse_biome_shapes(ryml::ConstNodeRef settings, std::vector<BiomeShape>& shapes, std::string_view where)
{
    auto node = utils::find_child(settings, "biome_shapes");

    if(node.invalid()) {
        return;
    }

    if(!node.is_map()) {
        msg::log_warning("{}: biome_shapes must be a mapping; the defaults are used", where);
        return;
    }

    auto shapes_where = std::format("{}.biome_shapes", where);
    auto default_shape = BiomeShape {};

    for(auto child : node.children()) {
        auto key = child.key();
        auto name = std::string_view(key.str, key.len);

        if(name != "*") {
            continue;
        }

        parse_biome_shape(child, default_shape, std::format("{}.*", shapes_where));

        for(auto& shape : shapes) {
            shape = default_shape;
        }
    }

    for(auto child : node.children()) {
        auto key = child.key();
        auto name = std::string_view(key.str, key.len);

        if(name == "*") {
            continue;
        }

        auto identifier = Identifier::from_string(name);
        auto biome = biome_registry::find(identifier);

        if(biome == BIOME_ID_NULL) {
            msg::log_warning("{}: unknown biome {}; the shape is ignored", shapes_where, name);
            continue;
        }

        if(biome >= shapes.size()) {
            continue;
        }

        auto shape = shapes[biome];
        parse_biome_shape(child, shape, std::format("{}: {}", shapes_where, name));
        shapes[biome] = shape;
    }
}

template<>
std::shared_ptr<void> Generator<Vox2Generator>::create_state(ryml::ConstNodeRef settings, const WorldDefinition& definition,
    std::string_view where)
{
    auto values = Vox2Settings {};
    auto defaults = Vox2Settings {};

    values.sea_level = parse_integer_or(settings, "sea_level", values.sea_level, where);
    values.surface_depth = parse_integer_or(settings, "surface_depth", values.surface_depth, where);
    values.snow_line = parse_integer_or(settings, "snow_line", values.snow_line, where);
    values.snow_temperature = parse_float_or(settings, "snow_temperature", values.snow_temperature, where);
    values.density_factor = parse_float_or(settings, "density_factor", values.density_factor, where);
    values.density_offset = parse_float_or(settings, "density_offset", values.density_offset, where);
    values.noise_amplitude = parse_float_or(settings, "noise_amplitude", values.noise_amplitude, where);
    values.ridge_mountain = parse_float_or(settings, "ridge_mountain", values.ridge_mountain, where);
    values.ridge_hills = parse_float_or(settings, "ridge_hills", values.ridge_hills, where);
    values.mountain_depth = parse_float_or(settings, "mountain_depth", values.mountain_depth, where);
    values.mountain_scale = parse_float_or(settings, "mountain_scale", values.mountain_scale, where);
    values.hills_depth = parse_float_or(settings, "hills_depth", values.hills_depth, where);
    values.hills_scale = parse_float_or(settings, "hills_scale", values.hills_scale, where);

    auto height = definition.max_y - definition.min_y + 1;

    if(height <= 0 || height > MAX_WORLD_HEIGHT) {
        msg::log_error("{}: the world height must be at most {} blocks; the world is skipped", where, MAX_WORLD_HEIGHT);
        return nullptr;
    }

    auto min_aligned = definition.min_y % 16 == 0;
    auto max_aligned = (definition.max_y + 1) % 16 == 0;

    if(!min_aligned || !max_aligned) {
        msg::log_error("{}: min_y and max_y must be aligned to 16-block chunks; the world is skipped", where);
        return nullptr;
    }

    if(values.sea_level < definition.min_y || values.sea_level > definition.max_y) {
        msg::log_warning("{}: sea_level is outside the world height; it is clamped", where);
        values.sea_level = std::clamp(values.sea_level, definition.min_y, definition.max_y);
    }

    if(values.surface_depth < 0 || values.surface_depth > 16) {
        msg::log_warning("{}: surface_depth is invalid; the default is used", where);
        values.surface_depth = defaults.surface_depth;
    }

    if(values.snow_line < definition.min_y || values.snow_line > definition.max_y) {
        msg::log_warning("{}: snow_line is outside the world height; it is clamped", where);
        values.snow_line = std::clamp(values.snow_line, definition.min_y, definition.max_y);
    }

    if(!std::isfinite(values.density_factor) || values.density_factor <= 0.0f) {
        msg::log_warning("{}: density_factor is invalid; the default is used", where);
        values.density_factor = defaults.density_factor;
    }

    if(!std::isfinite(values.density_offset)) {
        msg::log_warning("{}: density_offset is invalid; the default is used", where);
        values.density_offset = defaults.density_offset;
    }

    if(!std::isfinite(values.noise_amplitude) || values.noise_amplitude <= 0.0f || values.noise_amplitude > 16.0f) {
        msg::log_warning("{}: noise_amplitude is invalid; the default is used", where);
        values.noise_amplitude = defaults.noise_amplitude;
    }

    if(!std::isfinite(values.snow_temperature)) {
        msg::log_warning("{}: snow_temperature is invalid; the default is used", where);
        values.snow_temperature = defaults.snow_temperature;
    }

    values.min_y = definition.min_y;
    values.max_y = definition.max_y;

    auto state = std::make_shared<Vox2State>();
    state->settings = values;
    state->shapes.assign(biome_registry::all_definitions().size(), BiomeShape {});
    parse_biome_shapes(settings, state->shapes, where);
    parse_surface_overrides(settings, state->surface_overrides, where);

    return state;
}

template<>
ColumnSlice Generator<Vox2Generator>::sample_heightmap(ServerWorld* world, const ChunkPosXZ& pos)
{
    auto state = static_cast<Vox2State*>(world->generator_state());

    assert(state);

    seed_state(state, world->seed);

    auto& chunk = world->sample_biomes(pos);

    return build_column(state, pos.x(), pos.y(), chunk);
}

template<>
bool Generator<Vox2Generator>::generate_blocks(ServerWorld* world, const ChunkPos& pos, BlockStorage& blocks, BiomeSlice& biomes)
{
    auto& definition = world->definition();
    auto min_section = definition.min_y >> constant::CHUNK_SIZE_LOG2;
    auto max_section = definition.max_y >> constant::CHUNK_SIZE_LOG2;

    if(pos.y() < min_section || pos.y() > max_section) {
        return false;
    }

    auto state = static_cast<Vox2State*>(world->generator_state());

    assert(state);

    seed_state(state, world->seed);

    auto cpos_xz = ChunkPosXZ(pos.x(), pos.z());
    auto& settings = state->settings;

    auto& columns = utils::heightmap_probe(world, cpos_xz);

    std::array<Vox2SurfaceMaterial, constant::CHUNK_AREA> materials {};
    std::array<BlockPos::value_type, constant::CHUNK_AREA> surfaces {};
    std::array<int, constant::CHUNK_AREA> bedrock_depths {};

    for(std::size_t i = 0; i < constant::CHUNK_AREA; ++i) {
        auto lpos = utils::to_local_xz(i);
        auto bpos = utils::to_block_xz(cpos_xz, lpos);
        auto surface = columns[i].surface_y;
        auto sample = sample_terrain(state, bpos.x(), bpos.y());

        Vox2SurfaceContext context;
        context.biome = biomes[i];
        context.surface_y = surface;
        context.sea_level = settings.sea_level;
        context.liquid_y = columns[i].liquid_y;
        context.slope = surface_slope(columns, static_cast<int>(lpos.x()), static_cast<int>(lpos.y()));

        surfaces[i] = surface;
        bedrock_depths[i] = bedrock_depth(world->seed, bpos.x(), bpos.y());
        materials[i] = resolve_surface(state, context, sample, shape_at(state, biomes[i]));
    }

    for(std::size_t i = 0; i < constant::CHUNK_VOLUME; ++i) {
        auto lpos = utils::to_local(i);
        auto y = utils::to_block(pos, lpos).y();
        auto column_index = utils::to_index_xz(LocalPosXZ(lpos.x(), lpos.z()));
        auto surface = surfaces[column_index];
        auto& material = materials[column_index];

        if(state->bedrock && y - settings.min_y < bedrock_depths[column_index]) {
            blocks.set(i, state->bedrock);
            continue;
        }

        if(surface == Column::UNSET || y > surface) {
            if(y > settings.sea_level) {
                continue;
            }

            if(material.fluid) {
                blocks.set(i, material.fluid);
            }

            continue;
        }

        auto material_id = material.base;

        if(y == surface) {
            material_id = material.top;
        }
        else if(surface - y <= settings.surface_depth) {
            material_id = material.filler;
        }

        blocks.set(i, pick(material_id, state->fallback));
    }

    return true;
}

template<>
block_id_type Generator<Vox2Generator>::surface_block(ServerWorld* world, const BlockPosXZ& pos, const Column& column)
{
    auto state = static_cast<Vox2State*>(world->generator_state());

    assert(state);

    seed_state(state, world->seed);

    auto biome = world->biome_at(pos);
    auto sample = sample_terrain(state, pos.x(), pos.y());

    Vox2SurfaceContext context;
    context.biome = biome;
    context.surface_y = column.surface_y;
    context.sea_level = state->settings.sea_level;
    context.liquid_y = column.liquid_y;
    context.slope = surface_slope(world, pos);

    auto material = resolve_surface(state, context, sample, shape_at(state, biome));

    return material.top;
}

void Vox2Generator::register_generator(void)
{
    generator_map::add<Vox2Generator>("vox2");
}
