#include "client/pch.hh"

#include "client/world/cloud_field.hh"

#include "shared/constant.hh"
#include "shared/world/weather.hh"
#include "shared/world/weather_registry.hh"

constexpr static int CLOUD_COLUMN_MAX_VOXELS = 16;
constexpr static int CLOUD_COLUMN_MAX_STEP = 2;
constexpr static float CLOUD_SHADE_VARIATION = 0.16f; // Enough to break a deck into blocks, small enough that no cube stands out

// The deck reaches no further than this, whatever
// r_cloud_range says; the rings tile the range below it
constexpr static float CLOUD_MAX_RADIUS_BLOCKS = static_cast<float>(constant::CHUNK_SIZE * cloud_field::MAX_RANGE_CHUNKS);

constexpr static CloudRing CLOUD_RINGS[] = {
    { 8.0f, 4.0f, static_cast<float>(constant::CHUNK_SIZE * 32) },
    { 32.0f, 8.0f, static_cast<float>(constant::CHUNK_SIZE * 96) },
    { 128.0f, 16.0f, CLOUD_MAX_RADIUS_BLOCKS },
};

constexpr static float CLOUD_FINE_CELL_BLOCKS = CLOUD_RINGS[0].cell;

// A cell has to cover a whole number of blocks for its index to stay exact
static BlockPos::value_type cell_size_of(float blocks)
{
    return std::max<BlockPos::value_type>(std::llround(blocks), 1);
}

static float cell_coverage(const CloudDeck& deck, const WeatherPoint& point)
{
    auto step = deck.cell * 0.25f;
    auto state = *deck.state;

    auto sample = [&](float dx, float dz) {
        auto shifted = point;
        shifted.fx += dx;
        shifted.fz += dz;

        return state.coverage_in_field(deck.allowed, deck.type, shifted);
    };

    auto a = sample(-step, -step);
    auto b = sample(step, -step);
    auto c = sample(-step, step);
    auto d = sample(step, step);

    return (a + b + c + d) * 0.25f;
}

static float column_coverage(const CloudDeck& deck, const WeatherPoint& point)
{
    if(deck.cell > CLOUD_RINGS[0].cell) {
        return cell_coverage(deck, point);
    }

    return deck.state->coverage_in_field(deck.allowed, deck.type, point);
}

static float shell_hash(std::int64_t x, std::int64_t y, std::int64_t z, std::uint32_t seed)
{
    auto h = static_cast<std::uint64_t>(x) * UINT64_C(0x9E3779B97F4A7C15);
    h ^= static_cast<std::uint64_t>(y) * UINT64_C(0xC2B2AE3D27D4EB4F);
    h ^= static_cast<std::uint64_t>(z) * UINT64_C(0x165667B19E3779F9);
    h ^= static_cast<std::uint64_t>(seed) * UINT64_C(0x27D4EB2F165667C5);
    h ^= h >> 33U;
    h *= UINT64_C(0xFF51AFD7ED558CCD);
    h ^= h >> 33U;

    return static_cast<float>(h & UINT32_C(0xFFFFFF)) / static_cast<float>(UINT32_C(0xFFFFFF));
}

static float shell_noise(const WeatherAxis& axis_x, float cell_y, const WeatherAxis& axis_z, std::uint32_t seed)
{
    auto x0 = axis_x.cell;
    auto z0 = axis_z.cell;
    auto y0 = static_cast<std::int64_t>(std::floor(cell_y));

    auto fx = axis_x.frac;
    auto fy = cell_y - static_cast<float>(y0);
    auto fz = axis_z.frac;

    fx = fx * fx * (3.0f - 2.0f * fx);
    fy = fy * fy * (3.0f - 2.0f * fy);
    fz = fz * fz * (3.0f - 2.0f * fz);

    auto a = shell_hash(x0, y0, z0, seed) * (1.0f - fy) + shell_hash(x0, y0 + 1, z0, seed) * fy;
    auto b = shell_hash(x0 + 1, y0, z0, seed) * (1.0f - fy) + shell_hash(x0 + 1, y0 + 1, z0, seed) * fy;
    auto c = shell_hash(x0, y0, z0 + 1, seed) * (1.0f - fy) + shell_hash(x0, y0 + 1, z0 + 1, seed) * fy;
    auto d = shell_hash(x0 + 1, y0, z0 + 1, seed) * (1.0f - fy) + shell_hash(x0 + 1, y0 + 1, z0 + 1, seed) * fy;

    auto top = a * (1.0f - fx) + b * fx;
    auto bottom = c * (1.0f - fx) + d * fx;

    return top * (1.0f - fz) + bottom * fz;
}

static void add_group(weather_type_id type, const CloudBody& body, float camera_y, std::vector<CloudGroup>& out)
{
    if(body.coverage <= 0.02f) {
        return;
    }

    CloudGroup group {};
    group.type = type;
    group.body = body;
    group.distance = std::abs(body.height - camera_y);

    out.push_back(group);
}

std::span<const CloudRing> cloud_field::rings(void)
{
    return CLOUD_RINGS;
}

float cloud_field::max_radius_blocks(void)
{
    return CLOUD_MAX_RADIUS_BLOCKS;
}

float cloud_field::fine_cell_blocks(void)
{
    return CLOUD_FINE_CELL_BLOCKS;
}

CloudDeck cloud_field::make_deck(const CloudInput& input, const CloudGroup& group, const CloudRing& ring)
{
    CloudDeck deck {};
    deck.type = group.type;
    deck.body = group.body;
    deck.cell = ring.cell;
    deck.height = ring.height;

    auto camera = weather::to_point(input.chunk, input.local);

    deck.state = &input.state;
    deck.allowed = input.allowed;
    deck.anchor = input.anchor;
    deck.field = weather::delta(camera, input.drift);

    deck.scale = std::max(group.body.scale, 8.0f);
    deck.max_levels = std::clamp(static_cast<int>(group.body.thickness / deck.height), 1, CLOUD_COLUMN_MAX_VOXELS);
    deck.opacity = std::clamp(group.body.opacity, 0.05f, 1.0f);
    deck.shadow = group.body.shadow_color;
    deck.lit = group.body.lit_color;
    deck.side = (deck.shadow + deck.lit) * 0.5f;

    return deck;
}

CloudColumn cloud_field::sample_column(const CloudDeck& deck, std::int64_t cell_x, std::int64_t cell_z)
{
    auto ring_cell = cell_size_of(deck.cell);
    auto scale_cell = cell_size_of(deck.scale);
    auto clump_cell = cell_size_of(deck.scale * 2.0f);
    auto shell_cell = cell_size_of(deck.scale * 0.55f);

    WeatherPoint cell_point;
    cell_point.x = cell_x * ring_cell + ring_cell / 2;
    cell_point.z = cell_z * ring_cell + ring_cell / 2;

    // The field is sampled in its own frame, so a cell keeps its
    // answer at every rebuild however far the front has drifted.
    // Going through world space and subtracting the drift again
    // would round differently each time and flip cubes near a threshold
    auto field = weather::delta(cell_point, deck.anchor);

    auto coverage = column_coverage(deck, field) * deck.body.coverage;

    if(coverage <= 0.02f) {
        return CloudColumn {};
    }

    auto column_x = weather::axis(field.x, field.fx, ring_cell);
    auto column_z = weather::axis(field.z, field.fz, ring_cell);
    auto mass_x = weather::axis(field.x, field.fx, scale_cell);
    auto mass_z = weather::axis(field.z, field.fz, scale_cell);
    auto clump_x = weather::axis(field.x, field.fx, clump_cell);
    auto clump_z = weather::axis(field.z, field.fz, clump_cell);

    auto clump = weather::noise(clump_x, clump_z, deck.body.seed + 5);
    auto mass = weather::noise(mass_x, mass_z, deck.body.seed);
    auto clump_weight = 0.45f + 0.30f * std::clamp(coverage, 0.0f, 1.0f);
    auto density = clump * clump_weight + mass * (1.0f - clump_weight);

    auto threshold = 0.894f - std::clamp(coverage, 0.0f, 1.0f) * 0.714f;
    auto headroom = density - threshold;

    auto open = 1.0f - std::clamp(coverage, 0.0f, 1.0f);
    auto seam = 1.0f - std::clamp(headroom / 0.18f, 0.0f, 1.0f);
    auto bias = weather::cell(column_x.cell, column_z.cell, deck.body.seed + 17) - 0.5f;
    auto value = headroom + bias * 0.5f * std::max(open, seam * 0.4f);

    if(value <= 0.0f) {
        return CloudColumn {};
    }

    auto rise = std::clamp(value / 0.30f, 0.0f, 1.0f);
    auto shell_height = deck.body.height + deck.body.thickness * 0.5f;
    auto shell_axis_x = weather::axis(field.x, field.fx, shell_cell);
    auto shell_axis_z = weather::axis(field.z, field.fz, shell_cell);
    auto shell_level = shell_height / static_cast<float>(shell_cell);
    auto shell = shell_noise(shell_axis_x, shell_level, shell_axis_z, deck.body.seed + 73);
    auto dome = deck.body.thickness * (0.30f + 0.70f * rise) * (0.72f + 0.56f * shell);
    auto levels = std::clamp(static_cast<int>(std::lround(dome / deck.height)), 1, deck.max_levels);

    // The underside steps up into the volume here and there, so the deck reads
    // as a volume from below, but never past the body's own slab: a deck that
    // grew past it would fight the body above it for the same pixels
    auto step_max = std::min(CLOUD_COLUMN_MAX_STEP, levels - 1);
    auto step = static_cast<int>(std::lround(clump * static_cast<float>(step_max)));

    auto shade = 1.0f + (weather::cell(column_x.cell, column_z.cell, deck.body.seed + 41) - 0.5f) * CLOUD_SHADE_VARIATION;

    CloudColumn column {};
    column.bottom = static_cast<std::int16_t>(step);
    column.top = static_cast<std::int16_t>(levels);
    column.shade = shade;

    return column;
}

void cloud_field::collect_groups(float camera_y, std::vector<CloudGroup>& out)
{
    for(const auto& def : weather_registry::all_definitions()) {
        if(def.id == WEATHER_ID_NULL) {
            continue;
        }

        add_group(def.id, def.cloud, camera_y, out);
    }
}
