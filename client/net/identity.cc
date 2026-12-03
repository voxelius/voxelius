#include "client/pch.hh"

#include "client/net/identity.hh"

#include "core/buffer.hh"
#include "core/cmdline.hh"
#include "core/core.hh"
#include "core/cvar/host.hh"
#include "core/exception.hh"
#include "core/msg/log.hh"
#include "core/utils/crc64.hh"
#include "core/utils/filesystem.hh"

constexpr static std::string_view STORE_FILE = "keypair.dat";
constexpr static std::size_t PAIR_SIZE = sizeof(ed25519::pair_type);
constexpr static std::string_view VALIDATION_MESSAGE = "voxelius identity";

static_assert(PAIR_SIZE == sizeof(ed25519::pkey_type) + sizeof(ed25519::skey_type));

static bool s_is_provided;
static ed25519::pair_type s_pair;
static std::filesystem::path s_path;
static std::uint64_t s_value;

const bool& identity::is_provided = s_is_provided;
const ed25519::pair_type& identity::pair = s_pair;
const std::filesystem::path& identity::path = s_path;
const std::uint64_t& identity::value = s_value;

static bool validate_pair(const ed25519::pair_type& pair)
{
    auto message = std::as_bytes(std::span(VALIDATION_MESSAGE));
    auto signature = ed25519::sign(pair, message);
    return ed25519::verify(pair.first, message, signature);
}

static bool decode_pair(std::span<const std::byte> source, ed25519::pair_type& pair)
{
    if(PAIR_SIZE == source.size()) {
        ReadBuffer buffer(source);
        buffer.read_bytes(pair.first);
        buffer.read_bytes(pair.second);
        return validate_pair(pair);
    }

    return false;
}

static std::vector<std::byte> encode_pair(const ed25519::pair_type& pair)
{
    WriteBuffer buffer;
    buffer.write_bytes(pair.first);
    buffer.write_bytes(pair.second);
    return buffer.take();
}

static void seal_file(const std::filesystem::path& path)
{
    std::error_code error;
    auto perms = std::filesystem::perms::owner_read | std::filesystem::perms::owner_write;
    std::filesystem::permissions(path, perms, std::filesystem::perm_options::replace, error);

    if(error) {
        msg::log_warning("{}: permissions: {}", path.generic_string(), error.message());
    }
}

static bool save_pair(const std::filesystem::path& path, const ed25519::pair_type& pair)
{
    auto encoded = encode_pair(pair);

    if(utils::write_file(path, encoded)) {
        seal_file(path);
        return true;
    }

    return false;
}

static void load_provided(const std::filesystem::path& path)
{
    std::vector<std::byte> source;

    auto read_ok = utils::read_file(path, source);
    vx::throw_if_not_fmt(read_ok, "{}: read failed", path.generic_string());

    auto decoded = decode_pair(source, s_pair);
    vx::throw_if_not_fmt(decoded, "{}: invalid keypair", path.generic_string());
}

static void load_stored(const std::filesystem::path& path)
{
    std::error_code error;

    if(std::filesystem::exists(path, error)) {
        std::vector<std::byte> source;

        auto read_ok = utils::read_file(path, source);
        vx::throw_if_not_fmt(read_ok, "{}: read failed", path.generic_string());

        auto decoded = decode_pair(source, s_pair);
        vx::throw_if_not_fmt(decoded, "{}: invalid keypair", path.generic_string());
    }
    else {
        auto seed = ed25519::generate_seed();
        s_pair = ed25519::generate_pair(seed);

        auto save_ok = save_pair(path, s_pair);
        vx::throw_if_not_fmt(save_ok, "{}: write failed", path.generic_string());
    }
}

static cvar::status cmd_whoami(const cvar::Context&, std::span<const std::string_view>)
{
    msg::log_info("public key: {}", ed25519::export_pkey(identity::pair.first));
    msg::log_info("identity: {}", identity::value);

    return cvar::status::OK;
}

void identity::init(void)
{
    auto& whoami_binding = cvar::bind_cmd("whoami");
    whoami_binding.set_help("Print your public key and identity");
    whoami_binding.connect<&cmd_whoami>();

    if(auto keypair_arg = cmdline::value("keypair")) {
        s_is_provided = true;
        s_path = std::filesystem::absolute(keypair_arg.value());
        load_provided(s_path);
    }
    else {
        s_is_provided = false;
        s_path = core::user_root / STORE_FILE;
        load_stored(s_path);
    }

    s_value = utils::crc64(s_pair.first);

    if(s_is_provided) {
        msg::log_info("loaded provided identity from {}", s_path.generic_string());
    }
    else {
        msg::log_info("loaded local identity from {}", s_path.generic_string());
    }
}

std::expected<void, std::error_code> identity::import_file(const std::filesystem::path& source_path)
{
    if(s_is_provided) {
        return std::unexpected(std::make_error_code(std::errc::operation_not_permitted));
    }

    std::vector<std::byte> source;

    if(!utils::read_file(source_path, source)) {
        return std::unexpected(std::make_error_code(std::errc::io_error));
    }

    ed25519::pair_type imported;

    if(!decode_pair(source, imported)) {
        return std::unexpected(std::make_error_code(std::errc::invalid_argument));
    }

    if(!save_pair(s_path, imported)) {
        return std::unexpected(std::make_error_code(std::errc::io_error));
    }

    s_pair = imported;
    s_value = utils::crc64(s_pair.first);

    msg::log_info("imported identity from {}", source_path.generic_string());

    return {};
}

std::expected<void, std::error_code> identity::export_file(const std::filesystem::path& target_path)
{
    if(s_is_provided) {
        return std::unexpected(std::make_error_code(std::errc::operation_not_permitted));
    }

    auto encoded = encode_pair(s_pair);

    if(!utils::write_file(target_path, encoded)) {
        return std::unexpected(std::make_error_code(std::errc::io_error));
    }

    seal_file(target_path);

    return {};
}
