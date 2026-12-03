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

static void save_pair(const std::filesystem::path& path, const ed25519::pair_type& pair, std::error_code& error)
{
    auto encoded = encode_pair(pair);

    utils::write_file(path, encoded, error);

    if(error) {
        return;
    }

    seal_file(path);
}

static void load_provided(const std::filesystem::path& path)
{
    std::vector<std::byte> source;

    std::error_code error;
    utils::read_file(path, source, error);
    vx::throw_if_fmt(static_cast<bool>(error), "{}: read failed: {}", path.generic_string(), error.message());

    auto decoded = decode_pair(source, s_pair);
    vx::throw_if_not_fmt(decoded, "{}: invalid keypair", path.generic_string());
}

static void load_stored(const std::filesystem::path& path, std::error_code& error)
{
    std::error_code exists_error;

    if(!std::filesystem::exists(path, exists_error)) {
        error = std::make_error_code(std::errc::no_such_file_or_directory);
        return;
    }

    if(exists_error) {
        error = exists_error;
        return;
    }

    std::vector<std::byte> source;

    utils::read_file(path, source, error);

    if(error) {
        return;
    }

    if(!decode_pair(source, s_pair)) {
        error = std::make_error_code(std::errc::invalid_argument);
        return;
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

        std::error_code error;
        load_stored(s_path, error);

        if(error) {
            msg::log_warning("{}: {}", s_path.generic_string(), error.message());
            msg::log_warning("{}: generating a new identity", s_path.generic_string());

            auto seed = ed25519::generate_seed();
            s_pair = ed25519::generate_pair(seed);

            save_pair(s_path, s_pair, error);
            vx::throw_if_fmt(static_cast<bool>(error), "{}: {}", s_path.generic_string(), error.message());
        }
    }

    s_value = utils::crc64(s_pair.first);

    if(s_is_provided) {
        msg::log_info("loaded provided identity from {}", s_path.generic_string());
    }
    else {
        msg::log_info("loaded local identity from {}", s_path.generic_string());
    }
}

void identity::import_file(const std::filesystem::path& source_path, std::error_code& error)
{
    if(s_is_provided) {
        error = std::make_error_code(std::errc::operation_not_permitted);
        return;
    }

    std::vector<std::byte> source;

    utils::read_file(source_path, source, error);

    if(error) {
        return;
    }

    ed25519::pair_type imported;

    if(!decode_pair(source, imported)) {
        error = std::make_error_code(std::errc::invalid_argument);
        return;
    }

    save_pair(s_path, imported, error);

    if(error) {
        return;
    }

    s_pair = imported;
    s_value = utils::crc64(s_pair.first);

    msg::log_info("imported identity from {}", source_path.generic_string());
}

void identity::export_file(const std::filesystem::path& target_path, std::error_code& error)
{
    if(s_is_provided) {
        error = std::make_error_code(std::errc::operation_not_permitted);
        return;
    }

    auto encoded = encode_pair(s_pair);

    utils::write_file(target_path, encoded, error);

    if(error) {
        return;
    }

    seal_file(target_path);
}
