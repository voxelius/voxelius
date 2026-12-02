#ifndef E1FF7339_64B7_4D12_827C_C538D783C402
#define E1FF7339_64B7_4D12_827C_C538D783C402

namespace utils
{
bool read_file_vfs(const char* path, std::string& buffer);
bool read_file_vfs(const char* path, std::vector<std::byte>& buffer);
bool read_file_vfs(const char* path, std::istringstream& stream);
} // namespace utils

namespace utils
{
std::string_view physfs_error(void);
} // namespace utils

#endif /* E1FF7339_64B7_4D12_827C_C538D783C402 */
