#ifndef A1F6C2D8_3B94_4E07_9C51_2D8A6F4B1E37
#define A1F6C2D8_3B94_4E07_9C51_2D8A6F4B1E37

constexpr static std::int32_t LAYERED_OCEAN = -1;
constexpr static std::int32_t LAYERED_DEEP_OCEAN = -2;
constexpr static std::int32_t LAYERED_RIVER = -3;
constexpr static std::int32_t LAYERED_BEACH = -4;
constexpr static std::int32_t LAYERED_LAND = 0;

struct LayeredRect final {
    std::int64_t x { 0 };
    std::int64_t z { 0 };
    std::int64_t w { 0 };
    std::int64_t h { 0 };
};

namespace utils
{
std::int64_t layered_floor_div(std::int64_t value, int divisor);
std::size_t layered_index(const LayeredRect& rect, std::int64_t x, std::int64_t z);
std::size_t layered_parent_index(const LayeredRect& rect, std::int64_t x, std::int64_t z);
std::uint64_t layered_hash(std::uint64_t seed, std::uint64_t salt, std::int64_t x, std::int64_t z);
std::uint64_t layered_chunk_seed(std::uint64_t seed, std::int64_t x, std::int64_t z);
float layered_value_noise(std::uint64_t seed, std::uint64_t salt, std::int64_t x, std::int64_t z, int cell_size);
std::int32_t layered_majority(std::int32_t a, std::int32_t b, std::int32_t c, std::int32_t d, std::uint64_t tie);
bool layered_is_ocean(std::int32_t value);
} // namespace utils

#endif /* A1F6C2D8_3B94_4E07_9C51_2D8A6F4B1E37 */
