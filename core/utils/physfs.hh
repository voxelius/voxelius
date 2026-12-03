#ifndef E1FF7339_64B7_4D12_827C_C538D783C402
#define E1FF7339_64B7_4D12_827C_C538D783C402

namespace utils
{
void read_file_vfs(const char* path, std::string& buffer, std::error_code& error);
void read_file_vfs(const char* path, std::vector<std::byte>& buffer, std::error_code& error);
void read_file_vfs(const char* path, std::istringstream& stream, std::error_code& error);
} // namespace utils

namespace utils
{
bool read_file_vfs(const char* path, std::string& buffer);
bool read_file_vfs(const char* path, std::vector<std::byte>& buffer);
bool read_file_vfs(const char* path, std::istringstream& stream);
} // namespace utils

namespace utils
{
std::error_code physfs_error_code(PHYSFS_ErrorCode code);

// PhysFS clears the stored code when it is read, so capture the code first when both are needed
std::string_view physfs_error(void);
} // namespace utils

#endif /* E1FF7339_64B7_4D12_827C_C538D783C402 */
