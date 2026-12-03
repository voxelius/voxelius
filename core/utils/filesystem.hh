#ifndef DA63B45B_4B9E_4A6C_B763_CE17564D87BE
#define DA63B45B_4B9E_4A6C_B763_CE17564D87BE

namespace utils
{
void read_file(const std::filesystem::path& path, std::string& buffer, std::error_code& error);
void read_file(const std::filesystem::path& path, std::vector<std::byte>& buffer, std::error_code& error);
void read_file(const std::filesystem::path& path, std::istringstream& stream, std::error_code& error);
} // namespace utils

namespace utils
{
bool read_file(const std::filesystem::path& path, std::string& buffer);
bool read_file(const std::filesystem::path& path, std::vector<std::byte>& buffer);
bool read_file(const std::filesystem::path& path, std::istringstream& stream);
} // namespace utils

namespace utils
{
void write_file(const std::filesystem::path& path, std::string_view buffer, std::error_code& error);
void write_file(const std::filesystem::path& path, std::span<const std::byte> buffer, std::error_code& error);
} // namespace utils

namespace utils
{
bool write_file(const std::filesystem::path& path, std::string_view buffer);
bool write_file(const std::filesystem::path& path, std::span<const std::byte> buffer);
} // namespace utils

#endif /* DA63B45B_4B9E_4A6C_B763_CE17564D87BE */
