#include "core/pch.hh"

#include "core/utils/filesystem.hh"

template<typename T>
requires std::is_same_v<T, std::string> || std::is_same_v<T, std::vector<std::byte>>
static bool read_file_impl(const std::filesystem::path& path, T& buffer)
{
    auto stream = std::ifstream(path, std::ios::in | std::ios::binary);

    if(!stream.is_open()) {
        msg::log_warning("{}: open failed", path.generic_string());
        return false;
    }

    stream.seekg(0, std::ios::end);
    auto length = stream.tellg();
    stream.seekg(0, std::ios::beg);

    if(length == 0) {
        buffer.clear();
        stream.close();
        return true;
    }

    if(length < 0) {
        msg::log_warning("{}: tellg failed", path.generic_string());
        stream.close();
        return false;
    }

    buffer.resize(static_cast<std::size_t>(length));
    stream.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(buffer.size()));

    if(!stream.good()) {
        msg::log_warning("{}: read failed", path.generic_string());
        return false;
    }

    stream.close();

    return true;
}

template<typename T>
requires std::is_same_v<T, std::string_view> || std::is_same_v<T, std::span<const std::byte>>
static bool write_file_impl(const std::filesystem::path& path, T buffer)
{
    std::filesystem::path parent = path.parent_path();
    std::filesystem::path scratch = path;
    scratch.replace_extension(std::format("{}.tmp", path.extension().string()));

    std::error_code error;
    std::filesystem::create_directories(parent, error);

    if(error) {
        msg::log_warning("{}: create_directories: {}", parent.generic_string(), error.message());
    }

    auto stream = std::ofstream(scratch, std::ios::out | std::ios::binary);

    if(!stream.is_open()) {
        msg::log_warning("{}: open failed", scratch.generic_string());
        return false;
    }

    if(!buffer.empty()) {
        stream.write(reinterpret_cast<const char*>(buffer.data()), static_cast<std::size_t>(buffer.size()));
    }

    if(!stream.good()) {
        stream.close();
        msg::log_warning("{}: write failed", scratch.generic_string());
        std::filesystem::remove(scratch, error);
        return false;
    }

    stream.close();

    if(!stream.good()) {
        msg::log_warning("{}: flush failed", scratch.generic_string());
        std::filesystem::remove(scratch, error);
        return false;
    }

    std::filesystem::rename(scratch, path, error);

    if(error) {
        msg::log_warning("{}: rename failed: {}", scratch.generic_string(), error.message());
        std::filesystem::remove(scratch, error);
        return false;
    }

    return true;
}

bool utils::read_file(const std::filesystem::path& path, std::string& buffer)
{
    return read_file_impl(path, buffer);
}

bool utils::read_file(const std::filesystem::path& path, std::vector<std::byte>& buffer)
{
    return read_file_impl(path, buffer);
}

bool utils::read_file(const std::filesystem::path& path, std::istringstream& stream)
{
    thread_local std::string buffer;

    stream.clear();
    buffer.clear();

    if(read_file(path, buffer)) {
        stream.str(buffer);
        return true;
    }

    return false;
}

bool utils::write_file(const std::filesystem::path& path, std::string_view buffer)
{
    return write_file_impl(path, buffer);
}

bool utils::write_file(const std::filesystem::path& path, std::span<const std::byte> buffer)
{
    return write_file_impl(path, buffer);
}
