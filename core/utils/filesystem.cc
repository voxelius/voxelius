#include "core/pch.hh"

#include "core/utils/filesystem.hh"

static std::error_code open_error(const std::filesystem::path& path)
{
    std::error_code result;
    auto status = std::filesystem::status(path, result);

    if(result) {
        return result;
    }

    if(std::filesystem::is_directory(status)) {
        return std::make_error_code(std::errc::is_a_directory);
    }

    return std::make_error_code(std::errc::io_error);
}

template<typename T>
requires std::is_same_v<T, std::string> || std::is_same_v<T, std::vector<std::byte>>
static void read_file_impl(const std::filesystem::path& path, T& buffer, std::error_code& error)
{
    auto stream = std::ifstream(path, std::ios::in | std::ios::binary);

    if(!stream.is_open()) {
        msg::log_warning("{}: open failed", path.generic_string());
        error = open_error(path);
        return;
    }

    stream.seekg(0, std::ios::end);
    auto length = stream.tellg();
    stream.seekg(0, std::ios::beg);

    if(length == 0) {
        buffer.clear();
        stream.close();
        error.clear();
        return;
    }

    if(length < 0) {
        msg::log_warning("{}: tellg failed", path.generic_string());
        error = std::make_error_code(std::errc::io_error);
        stream.close();
        return;
    }

    buffer.resize(static_cast<std::size_t>(length));
    stream.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(buffer.size()));

    if(!stream.good()) {
        msg::log_warning("{}: read failed", path.generic_string());
        error = std::make_error_code(std::errc::io_error);
        return;
    }

    stream.close();
    error.clear();
}

template<typename T>
requires std::is_same_v<T, std::string_view> || std::is_same_v<T, std::span<const std::byte>>
static void write_file_impl(const std::filesystem::path& path, T buffer, std::error_code& error)
{
    std::filesystem::path parent = path.parent_path();
    std::filesystem::path scratch = path;
    scratch.replace_extension(std::format("{}.tmp", path.extension().string()));

    std::error_code directory_error;
    std::filesystem::create_directories(parent, directory_error);

    if(directory_error) {
        msg::log_warning("{}: create_directories: {}", parent.generic_string(), directory_error.message());
    }

    auto stream = std::ofstream(scratch, std::ios::out | std::ios::binary);

    if(!stream.is_open()) {
        msg::log_warning("{}: open failed", scratch.generic_string());
        error = std::make_error_code(std::errc::io_error);
        return;
    }

    if(!buffer.empty()) {
        stream.write(reinterpret_cast<const char*>(buffer.data()), static_cast<std::size_t>(buffer.size()));
    }

    if(!stream.good()) {
        stream.close();
        msg::log_warning("{}: write failed", scratch.generic_string());
        std::filesystem::remove(scratch, directory_error);
        error = std::make_error_code(std::errc::io_error);
        return;
    }

    stream.close();

    if(!stream.good()) {
        msg::log_warning("{}: flush failed", scratch.generic_string());
        std::filesystem::remove(scratch, directory_error);
        error = std::make_error_code(std::errc::io_error);
        return;
    }

    std::filesystem::rename(scratch, path, error);

    if(error) {
        msg::log_warning("{}: rename failed: {}", scratch.generic_string(), error.message());
        std::filesystem::remove(scratch, directory_error);
        return;
    }

    error.clear();
}

void utils::read_file(const std::filesystem::path& path, std::string& buffer, std::error_code& error)
{
    read_file_impl(path, buffer, error);
}

void utils::read_file(const std::filesystem::path& path, std::vector<std::byte>& buffer, std::error_code& error)
{
    read_file_impl(path, buffer, error);
}

void utils::read_file(const std::filesystem::path& path, std::istringstream& stream, std::error_code& error)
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

bool utils::read_file(const std::filesystem::path& path, std::string& buffer)
{
    std::error_code error;
    read_file(path, buffer, error);
    return !error;
}

bool utils::read_file(const std::filesystem::path& path, std::vector<std::byte>& buffer)
{
    std::error_code error;
    read_file(path, buffer, error);
    return !error;
}

bool utils::read_file(const std::filesystem::path& path, std::istringstream& stream)
{
    std::error_code error;
    read_file(path, stream, error);
    return !error;
}

void utils::write_file(const std::filesystem::path& path, std::string_view buffer, std::error_code& error)
{
    write_file_impl(path, buffer, error);
}

void utils::write_file(const std::filesystem::path& path, std::span<const std::byte> buffer, std::error_code& error)
{
    write_file_impl(path, buffer, error);
}

bool utils::write_file(const std::filesystem::path& path, std::string_view buffer)
{
    std::error_code error;
    write_file(path, buffer, error);
    return !error;
}

bool utils::write_file(const std::filesystem::path& path, std::span<const std::byte> buffer)
{
    std::error_code error;
    write_file(path, buffer, error);
    return !error;
}
