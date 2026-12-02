#include "core/pch.hh"

#include "core/utils/physfs.hh"

template<typename T>
requires std::is_same_v<T, std::string> || std::is_same_v<T, std::vector<std::byte>>
static bool read_file_impl(const char* path, T& buffer)
{
    auto file = PHYSFS_openRead(path);

    if(file == nullptr) {
        msg::log_warning("{}: {}", path, utils::physfs_error());
        return false;
    }

    auto length = PHYSFS_fileLength(file);

    if(length == 0) {
        buffer.clear();
        PHYSFS_close(file);
        return true;
    }

    if(length < 0) {
        msg::log_warning("{}: {}", path, utils::physfs_error());
        PHYSFS_close(file);
        return false;
    }

    buffer.resize(static_cast<std::size_t>(length));

    auto bytes_read = PHYSFS_readBytes(file, buffer.data(), static_cast<PHYSFS_uint64>(buffer.size()));

    if(bytes_read < 0) {
        msg::log_warning("{}: {}", path, utils::physfs_error());
        PHYSFS_close(file);
        return false;
    }

    if(bytes_read != buffer.size()) {
        msg::log_warning("{}: read {} bytes, expected {}", path, bytes_read, buffer.size());
        PHYSFS_close(file);
        return false;
    }

    PHYSFS_close(file);

    return true;
}

bool utils::read_file_vfs(const char* path, std::string& buffer)
{
    return read_file_impl(path, buffer);
}

bool utils::read_file_vfs(const char* path, std::vector<std::byte>& buffer)
{
    return read_file_impl(path, buffer);
}

bool utils::read_file_vfs(const char* path, std::istringstream& stream)
{
    thread_local std::string buffer;

    if(read_file_vfs(path, buffer)) {
        stream.str(buffer);
        return true;
    }

    return false;
}

std::string_view utils::physfs_error(void)
{
    return PHYSFS_getErrorByCode(PHYSFS_getLastErrorCode());
}
