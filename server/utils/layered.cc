#include "server/pch.hh"

#include "server/utils/layered.hh"

static std::uint64_t layered_mix(std::uint64_t value)
{
    value ^= value >> 30;
    value *= UINT64_C(0xBF58476D1CE4E5B9);
    value ^= value >> 27;
    value *= UINT64_C(0x94D049BB133111EB);
    value ^= value >> 31;

    return value;
}

static std::uint64_t layered_step_seed(std::uint64_t seed, std::uint64_t salt)
{
    return seed * UINT64_C(6364136223846793005) + salt + UINT64_C(1442695040888963407);
}

static float layered_unit_value(std::uint64_t value)
{
    return static_cast<float>(value >> 11) * (1.0f / 9007199254740992.0f);
}

static float layered_smoothstep(float value)
{
    return value * value * (3.0f - 2.0f * value);
}

std::int64_t utils::layered_floor_div(std::int64_t value, int divisor)
{
    auto quotient = value / divisor;
    auto remainder = value % divisor;

    if(remainder < 0) {
        quotient -= 1;
    }

    return quotient;
}

std::size_t utils::layered_index(const LayeredRect& rect, std::int64_t x, std::int64_t z)
{
    auto local_x = static_cast<std::size_t>(x - rect.x);
    auto local_z = static_cast<std::size_t>(z - rect.z);

    return local_z * static_cast<std::size_t>(rect.w) + local_x;
}

std::size_t utils::layered_parent_index(const LayeredRect& rect, std::int64_t x, std::int64_t z)
{
    return layered_index(rect, x, z);
}

std::uint64_t utils::layered_hash(std::uint64_t seed, std::uint64_t salt, std::int64_t x, std::int64_t z)
{
    auto value = seed ^ salt;
    value ^= static_cast<std::uint64_t>(x) * UINT64_C(0x9E3779B97F4A7C15);
    value ^= static_cast<std::uint64_t>(z) * UINT64_C(0xC2B2AE3D27D4EB4F);

    return layered_mix(value);
}

std::uint64_t utils::layered_chunk_seed(std::uint64_t seed, std::int64_t x, std::int64_t z)
{
    return layered_hash(layered_step_seed(seed, UINT64_C(0x165667B19E3779F9)), UINT64_C(0), x, z);
}

float utils::layered_value_noise(std::uint64_t seed, std::uint64_t salt, std::int64_t x, std::int64_t z, int cell_size)
{
    auto x0 = layered_floor_div(x, cell_size);
    auto z0 = layered_floor_div(z, cell_size);
    auto x1 = x0 + 1;
    auto z1 = z0 + 1;
    auto fx = static_cast<float>(x - x0 * cell_size) / static_cast<float>(cell_size);
    auto fz = static_cast<float>(z - z0 * cell_size) / static_cast<float>(cell_size);
    auto sx = layered_smoothstep(fx);
    auto sz = layered_smoothstep(fz);
    auto v00 = layered_unit_value(layered_hash(seed, salt, x0, z0));
    auto v10 = layered_unit_value(layered_hash(seed, salt, x1, z0));
    auto v01 = layered_unit_value(layered_hash(seed, salt, x0, z1));
    auto v11 = layered_unit_value(layered_hash(seed, salt, x1, z1));
    auto top = v00 + (v10 - v00) * sx;
    auto bottom = v01 + (v11 - v01) * sx;

    return top + (bottom - top) * sz;
}

std::int32_t utils::layered_majority(std::int32_t a, std::int32_t b, std::int32_t c, std::int32_t d, std::uint64_t tie)
{
    std::array<std::int32_t, 4> values { a, b, c, d };
    auto best = values[0];
    auto best_count = 0;

    for(auto value : values) {
        auto count = 0;

        for(auto other : values) {
            if(other == value) {
                count += 1;
            }
        }

        if(count > best_count) {
            best = value;
            best_count = count;
        }
    }

    if(best_count > 1) {
        return best;
    }

    return values[static_cast<std::size_t>(tie % values.size())];
}

bool utils::layered_is_ocean(std::int32_t value)
{
    return value == LAYERED_OCEAN || value == LAYERED_DEEP_OCEAN;
}
