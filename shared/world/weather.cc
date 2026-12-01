#include "shared/pch.hh"

#include "shared/world/weather.hh"

#include "core/utils/modulo.hh"

#include "shared/constant.hh"
#include "shared/world/weather_registry.hh"

constexpr static std::int64_t CLIMATE_A_CELL = 1536;
constexpr static std::int64_t CLIMATE_B_CELL = 1024;
constexpr static float SCORE_FLOOR = 1.0e-4f; // Keeps a sample that lands on a target finite
constexpr static float WIND_SPEED_MIN = 0.8f;
constexpr static float WIND_SPEED_MAX = 2.4f;
constexpr static float FORCE_MIN_SHARE = 0.5f;

// Sub-block fixed point for the wind, so a long session keeps the drift exact
constexpr static std::int64_t WIND_Q = INT64_C(1) << 20;

constexpr static std::uint64_t FORCE_HORIZON_TICKS = 7 * 24 * 60 * 60 * constant::FIXED_TICKRATE;

constexpr static std::uint64_t SALT_A = UINT64_C(0xA1B2C3D4E5F60718);
constexpr static std::uint64_t SALT_B = UINT64_C(0x1122334455667788);
constexpr static std::uint64_t SALT_ANGLE = UINT64_C(0x0F1E2D3C4B5A6978);
constexpr static std::uint64_t SALT_SPEED = UINT64_C(0x8877665544332211);
constexpr static std::uint64_t SALT_STAR = UINT64_C(0x5EED5EED5EED5EED);

static std::uint64_t splitmix64(std::uint64_t value)
{
    value += UINT64_C(0x9E3779B97F4A7C15);
    value = (value ^ (value >> 30U)) * UINT64_C(0xBF58476D1CE4E5B9);
    value = (value ^ (value >> 27U)) * UINT64_C(0x94D049BB133111EB);

    return value ^ (value >> 31U);
}

// The high 24 bits are enough for a float and keep the result in [0, 1)
static float unit_float(std::uint64_t value)
{
    return static_cast<float>(value >> 40U) / static_cast<float>(UINT32_C(1) << 24U);
}

static bool is_allowed(const WeatherTypeDefinition& def, std::span<const weather_type_id> allowed)
{
    if(def.id == WEATHER_ID_NULL) {
        return false;
    }

    if(allowed.empty()) {
        return true;
    }

    return std::ranges::contains(allowed, def.id);
}

static float score_of(const WeatherTypeDefinition& def, float a, float b)
{
    auto da = a - def.target.x();
    auto db = b - def.target.y();
    auto weight = std::max(def.weight, 1.0f);

    return std::max((da * da + db * db) / weight, SCORE_FLOOR);
}

static float share_of(const WeatherTypeDefinition& def, float a, float b)
{
    auto score = score_of(def, a, b);

    return 1.0f / (score * score * score);
}

static std::uint32_t lattice_hash(std::int64_t x, std::int64_t z, std::uint32_t seed)
{
    auto h = static_cast<std::uint64_t>(x) * UINT64_C(0x9E3779B97F4A7C15);
    h ^= static_cast<std::uint64_t>(z) * UINT64_C(0xC2B2AE3D27D4EB4F);
    h ^= static_cast<std::uint64_t>(seed) * UINT64_C(0x165667B19E3779F9);
    h ^= h >> 33U;
    h *= UINT64_C(0xFF51AFD7ED558CCD);
    h ^= h >> 33U;

    return static_cast<std::uint32_t>(h >> 32U);
}

static float lattice_sample(std::int64_t x, std::int64_t z, std::uint32_t seed)
{
    return static_cast<float>(lattice_hash(x, z, seed) & UINT32_C(0xFFFFFF)) / static_cast<float>(UINT32_C(0xFFFFFF));
}

static float smooth(float value)
{
    return value * value * (3.0f - 2.0f * value);
}

std::uint32_t weather::star_seed(std::uint64_t weather_seed)
{
    return static_cast<std::uint32_t>(splitmix64(weather_seed ^ SALT_STAR) >> 32U);
}

WeatherPoint weather::to_point(const ChunkPos& cpos, const Eigen::Vector3f& local)
{
    auto block_x = std::floor(local.x());
    auto block_z = std::floor(local.z());

    auto chunk_x = static_cast<std::int64_t>(cpos.x()) * static_cast<std::int64_t>(constant::CHUNK_SIZE);
    auto chunk_z = static_cast<std::int64_t>(cpos.z()) * static_cast<std::int64_t>(constant::CHUNK_SIZE);

    WeatherPoint result;
    result.x = chunk_x + static_cast<std::int64_t>(block_x);
    result.z = chunk_z + static_cast<std::int64_t>(block_z);
    result.fx = local.x() - block_x;
    result.fz = local.z() - block_z;
    return result;
}

WeatherPoint weather::delta(const WeatherPoint& a, const WeatherPoint& b)
{
    WeatherPoint result;
    result.x = a.x - b.x;
    result.z = a.z - b.z;
    result.fx = a.fx - b.fx;
    result.fz = a.fz - b.fz;
    return result;
}

WeatherAxis weather::axis(BlockPos::value_type block, float sub, BlockPos::value_type cell_size)
{
    auto whole = std::floor(sub);
    block += static_cast<BlockPos::value_type>(whole);

    auto rem = utils::mod_signed<BlockPos::value_type>(block, cell_size);

    WeatherAxis result;
    result.cell = (block - rem) / cell_size;
    result.frac = (static_cast<float>(rem) + (sub - whole)) / static_cast<float>(cell_size);
    return result;
}

float weather::noise(const WeatherAxis& axis_x, const WeatherAxis& axis_z, std::uint32_t seed)
{
    auto ux = smooth(axis_x.frac);
    auto uz = smooth(axis_z.frac);

    auto a = lattice_sample(axis_x.cell, axis_z.cell, seed);
    auto b = lattice_sample(axis_x.cell + 1, axis_z.cell, seed);
    auto c = lattice_sample(axis_x.cell, axis_z.cell + 1, seed);
    auto d = lattice_sample(axis_x.cell + 1, axis_z.cell + 1, seed);

    auto top = a * (1.0f - ux) + b * ux;
    auto bottom = c * (1.0f - ux) + d * ux;

    return top * (1.0f - uz) + bottom * uz;
}

float weather::cell(std::int64_t x, std::int64_t z, std::uint32_t seed)
{
    return lattice_sample(x, z, seed);
}

void WeatherState::reseed(std::uint64_t weather_seed)
{
    m_seed = weather_seed;
    m_seed_a = static_cast<std::uint32_t>(splitmix64(weather_seed ^ SALT_A));
    m_seed_b = static_cast<std::uint32_t>(splitmix64(weather_seed ^ SALT_B));

    auto angle = unit_float(splitmix64(weather_seed ^ SALT_ANGLE)) * std::numbers::pi_v<float> * 2.0f;
    auto speed = WIND_SPEED_MIN + (WIND_SPEED_MAX - WIND_SPEED_MIN) * unit_float(splitmix64(weather_seed ^ SALT_SPEED));

    m_wind_direction = Eigen::Vector2f(std::cos(angle), std::sin(angle));
    m_wind_speed = speed;

    auto scale = static_cast<float>(WIND_Q) / static_cast<float>(constant::FIXED_TICKRATE);

    m_wind_qx = static_cast<std::int64_t>(std::lround(m_wind_direction.x() * speed * scale));
    m_wind_qz = static_cast<std::int64_t>(std::lround(m_wind_direction.y() * speed * scale));
}

WeatherPoint WeatherState::drift(std::uint64_t weather_tick) const
{
    // The product overflows only past a tick count no machine reaches
    auto ticks = static_cast<std::int64_t>(weather_tick);
    auto qx = m_wind_qx * ticks;
    auto qz = m_wind_qz * ticks;

    auto rem_x = utils::mod_signed<std::int64_t>(qx, WIND_Q);
    auto rem_z = utils::mod_signed<std::int64_t>(qz, WIND_Q);

    WeatherPoint result;
    result.x = (qx - rem_x) / WIND_Q;
    result.z = (qz - rem_z) / WIND_Q;
    result.fx = static_cast<float>(rem_x) / static_cast<float>(WIND_Q);
    result.fz = static_cast<float>(rem_z) / static_cast<float>(WIND_Q);
    return result;
}

WeatherPoint WeatherState::field_of(const WeatherPoint& point, std::uint64_t weather_tick) const
{
    return weather::delta(point, drift(weather_tick));
}

Eigen::Vector2f WeatherState::wind_direction(void) const
{
    return m_wind_direction;
}

float WeatherState::wind_speed(void) const
{
    return m_wind_speed;
}

weather_type_id WeatherState::type_at(std::span<const weather_type_id> allowed, const WeatherPoint& point, std::uint64_t weather_tick) const
{
    auto field = field_of(point, weather_tick);

    auto a = climate_a_in_field(field);
    auto b = climate_b_in_field(field);

    auto best = WEATHER_ID_NULL;
    auto best_score = std::numeric_limits<float>::max();

    for(const auto& def : weather_registry::all_definitions()) {
        if(!is_allowed(def, allowed)) {
            continue;
        }

        auto score = score_of(def, a, b);

        if(score < best_score) {
            best_score = score;
            best = def.id;
        }
    }

    return best;
}

float WeatherState::coverage_of(std::span<const weather_type_id> allowed, weather_type_id type, const WeatherPoint& point,
    std::uint64_t weather_tick) const
{
    auto def = weather_registry::find_definition(type);

    if(def == nullptr) {
        return 0.0f;
    }

    auto share = share_at(allowed, type, point, weather_tick);
    auto intensity = std::clamp(def->intensity, 0.0f, 1.0f);

    return std::clamp(share * intensity, 0.0f, 1.0f);
}

float WeatherState::coverage(std::span<const weather_type_id> allowed, const WeatherPoint& point, std::uint64_t weather_tick) const
{
    return coverage_of(allowed, type_at(allowed, point, weather_tick), point, weather_tick);
}

WeatherBlend WeatherState::blend(std::span<const weather_type_id> allowed, const WeatherPoint& point, std::uint64_t weather_tick) const
{
    WeatherBlend result {};
    result.sky_tint = Eigen::Vector3f::Ones();
    result.sky_visibility = 1.0f;
    result.light_scale = 1.0f;

    auto field = field_of(point, weather_tick);

    auto a = climate_a_in_field(field);
    auto b = climate_b_in_field(field);

    auto total = 0.0f;

    for(const auto& def : weather_registry::all_definitions()) {
        if(is_allowed(def, allowed)) {
            total += share_of(def, a, b);
        }
    }

    if(total <= 0.0f) {
        return result;
    }

    Eigen::Vector3f tint = Eigen::Vector3f::Zero();
    auto visibility = 0.0f;
    auto light = 0.0f;
    auto coverage = 0.0f;

    for(const auto& def : weather_registry::all_definitions()) {
        if(!is_allowed(def, allowed)) {
            continue;
        }

        // The sky follows how much of the point the type owns; intensity
        // only says how strong the type is where it does cover the point
        auto amount = share_of(def, a, b) / total;

        tint += def.sky_tint * amount;
        visibility += def.sky_visibility * amount;
        light += def.light_scale * amount;
        coverage += amount * std::clamp(def.intensity, 0.0f, 1.0f);
    }

    // The shares add up to one, so the color is already an average;
    // only the coverage still has to be clamped to a single layer
    coverage = std::min(coverage, 1.0f);

    result.coverage = coverage;
    result.sky_tint = tint;
    result.sky_visibility = std::clamp(visibility, 0.0f, 1.0f);
    result.light_scale = light;

    return result;
}

float WeatherState::coverage_in_field(std::span<const weather_type_id> allowed, weather_type_id type, const WeatherPoint& point) const
{
    auto def = weather_registry::find_definition(type);

    if(def == nullptr) {
        return 0.0f;
    }

    auto share = share_in_field(allowed, type, point);
    auto intensity = std::clamp(def->intensity, 0.0f, 1.0f);

    return std::clamp(share * intensity, 0.0f, 1.0f);
}

std::optional<std::uint64_t> WeatherState::solve_force(std::span<const weather_type_id> allowed, weather_type_id type,
    const WeatherPoint& point, std::uint64_t from_tick) const
{
    if(weather_registry::find_definition(type) == nullptr) {
        return std::nullopt;
    }

    auto last_tick = from_tick + FORCE_HORIZON_TICKS;

    for(auto tick = from_tick; tick < last_tick; tick += constant::FIXED_TICKRATE) {
        if(type_at(allowed, point, tick) != type) {
            continue;
        }

        if(share_at(allowed, type, point, tick) < FORCE_MIN_SHARE) {
            continue;
        }

        return tick;
    }

    return std::nullopt;
}

float WeatherState::climate_a_in_field(const WeatherPoint& point) const
{
    auto axis_x = weather::axis(point.x, point.fx, CLIMATE_A_CELL);
    auto axis_z = weather::axis(point.z, point.fz, CLIMATE_A_CELL);

    return weather::noise(axis_x, axis_z, m_seed_a);
}

float WeatherState::climate_b_in_field(const WeatherPoint& point) const
{
    auto axis_x = weather::axis(point.x, point.fx, CLIMATE_B_CELL);
    auto axis_z = weather::axis(point.z, point.fz, CLIMATE_B_CELL);

    return weather::noise(axis_x, axis_z, m_seed_b);
}

float WeatherState::share_in_field(std::span<const weather_type_id> allowed, weather_type_id type, const WeatherPoint& point) const
{
    auto a = climate_a_in_field(point);
    auto b = climate_b_in_field(point);

    auto total = 0.0f;
    auto own = 0.0f;

    for(const auto& def : weather_registry::all_definitions()) {
        if(!is_allowed(def, allowed)) {
            continue;
        }

        auto share = share_of(def, a, b);
        total += share;

        if(def.id == type) {
            own = share;
        }
    }

    if(total <= 0.0f) {
        return 0.0f;
    }

    return own / total;
}

float WeatherState::share_at(std::span<const weather_type_id> allowed, weather_type_id type, const WeatherPoint& point,
    std::uint64_t weather_tick) const
{
    return share_in_field(allowed, type, field_of(point, weather_tick));
}
