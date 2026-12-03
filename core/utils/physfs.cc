#include "core/pch.hh"

#include "core/utils/physfs.hh"

template<typename T>
requires std::is_same_v<T, std::string> || std::is_same_v<T, std::vector<std::byte>>
static void read_file_impl(const char* path, T& buffer, std::error_code& error)
{
    auto file = PHYSFS_openRead(path);

    if(file == nullptr) {
        auto code = PHYSFS_getLastErrorCode();
        msg::log_warning("{}: {}", path, PHYSFS_getErrorByCode(code));
        error = utils::physfs_error_code(code);
        return;
    }

    auto length = PHYSFS_fileLength(file);

    if(length == 0) {
        buffer.clear();
        PHYSFS_close(file);
        error.clear();
        return;
    }

    if(length < 0) {
        auto code = PHYSFS_getLastErrorCode();
        msg::log_warning("{}: {}", path, PHYSFS_getErrorByCode(code));
        error = utils::physfs_error_code(code);
        PHYSFS_close(file);
        return;
    }

    buffer.resize(static_cast<std::size_t>(length));

    auto bytes_read = PHYSFS_readBytes(file, buffer.data(), static_cast<PHYSFS_uint64>(buffer.size()));

    if(bytes_read < 0) {
        auto code = PHYSFS_getLastErrorCode();
        msg::log_warning("{}: {}", path, PHYSFS_getErrorByCode(code));
        error = utils::physfs_error_code(code);
        PHYSFS_close(file);
        return;
    }

    if(bytes_read != buffer.size()) {
        msg::log_warning("{}: read {} bytes, expected {}", path, bytes_read, buffer.size());
        error = std::make_error_code(std::errc::io_error);
        PHYSFS_close(file);
        return;
    }

    PHYSFS_close(file);
    error.clear();
}

void utils::read_file_vfs(const char* path, std::string& buffer, std::error_code& error)
{
    read_file_impl(path, buffer, error);
}

void utils::read_file_vfs(const char* path, std::vector<std::byte>& buffer, std::error_code& error)
{
    read_file_impl(path, buffer, error);
}

void utils::read_file_vfs(const char* path, std::istringstream& stream, std::error_code& error)
{
    thread_local std::string buffer;

    stream.clear();
    buffer.clear();

    read_file_impl(path, buffer, error);

    if(error) {
        return;
    }

    stream.str(buffer);
}

bool utils::read_file_vfs(const char* path, std::string& buffer)
{
    std::error_code error;
    read_file_vfs(path, buffer, error);
    return !error;
}

bool utils::read_file_vfs(const char* path, std::vector<std::byte>& buffer)
{
    std::error_code error;
    read_file_vfs(path, buffer, error);
    return !error;
}

bool utils::read_file_vfs(const char* path, std::istringstream& stream)
{
    std::error_code error;
    read_file_vfs(path, stream, error);
    return !error;
}

std::error_code utils::physfs_error_code(PHYSFS_ErrorCode code)
{
    switch(code) {
        case PHYSFS_ERR_NOT_FOUND:
            return std::make_error_code(std::errc::no_such_file_or_directory);

        case PHYSFS_ERR_PERMISSION:
            return std::make_error_code(std::errc::permission_denied);

        case PHYSFS_ERR_OUT_OF_MEMORY:
            return std::make_error_code(std::errc::not_enough_memory);

        case PHYSFS_ERR_NO_SPACE:
            return std::make_error_code(std::errc::no_space_on_device);

        case PHYSFS_ERR_CORRUPT:
            return std::make_error_code(std::errc::invalid_argument);

        default:
            return std::make_error_code(std::errc::io_error);
    }
}

std::string_view utils::physfs_error(void)
{
    return PHYSFS_getErrorByCode(PHYSFS_getLastErrorCode());
}
