#ifndef C4B7D2E9_8C51_4A2F_9D63_1E7A5C0B4F28
#define C4B7D2E9_8C51_4A2F_9D63_1E7A5C0B4F28

namespace utils
{
std::optional<std::vector<std::byte>> compress(std::span<const std::byte> data);
std::optional<std::vector<std::byte>> decompress(std::span<const std::byte> data, std::size_t size);
} // namespace utils

#endif /* C4B7D2E9_8C51_4A2F_9D63_1E7A5C0B4F28 */
