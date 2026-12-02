#include "client/pch.hh"

#include "client/net/session.hh"

#include "core/buffer.hh"
#include "core/cmdline.hh"
#include "core/core.hh"
#include "core/cvar/host.hh"
#include "core/cvar/string.hh"
#include "core/exception.hh"
#include "core/msg/log.hh"
#include "core/utils/crc64.hh"
#include "core/utils/epoch.hh"
#include "core/utils/filesystem.hh"
#include "core/utils/string.hh"
#include "core/version.hh"

#include "shared/constant.hh"
#include "shared/entity/class_registry.hh"
#include "shared/globals.hh"
#include "shared/net/packet_auth.hh"
#include "shared/net/packet_session.hh"
#include "shared/net/protocol.hh"
#include "shared/world/biome_map.hh"
#include "shared/world/biome_registry.hh"
#include "shared/world/block_registry.hh"
#include "shared/world/fluid_registry.hh"
#include "shared/world/lighting.hh"
#include "shared/world/precip_registry.hh"
#include "shared/world/tint_registry.hh"
#include "shared/world/weather.hh"
#include "shared/world/weather_registry.hh"
#include "shared/world/world.hh"

#include "client/fog.hh"
#include "client/globals.hh"
#include "client/gui/container.hh"
#include "client/gui/text_box.hh"
#include "client/net/host.hh"
#include "client/net/replication.hh"
#include "client/settings.hh"
#include "client/video.hh"
#include "client/world/cloud_renderer.hh"
#include "client/world/columns.hh"
#include "client/world/skybox.hh"

constexpr static std::string_view KEYPAIR_PATH = "keypair.dat";

session_state session::state;
std::uint64_t session::identity;
std::uint16_t session::client_id;
std::string session::assigned_username;

static cvar::String s_desired_username { "player" };
static gui::TextBox s_desired_username_gui;
static ed25519::pair_type s_auth_pair;
static std::uint64_t s_pending_invite;

static bool read_keypair(const std::filesystem::path& path, ed25519::pair_type& pair)
{
    std::vector<std::byte> source;

    if(utils::read_file(path, source)) {
        ReadBuffer buffer(source);
        buffer.read_bytes(pair.first);
        buffer.read_bytes(pair.second);

        return true;
    }

    return false;
}

static void set_state(session_state state)
{
    session::state = state;

    globals::dispatcher.trigger(SessionStateEvent(state, packet::Session_Disconnect::UNSPECIFIED));
}

static void reset_session(void)
{
    session::state = SESSION_DISCONNECTED;
    session::identity = UINT64_MAX;
    session::client_id = UINT16_MAX;
    session::assigned_username.clear();

    s_pending_invite = 0;
}

static void handle_disconnect(std::uint32_t reason)
{
    auto& registry = globals::world->registry();

    replication::clear();

    if(session::state) {
        reset_session();

        host::disconnect();

        globals::dispatcher.trigger(SessionStateEvent(SESSION_DISCONNECTED, reason));
    }

    registry.clear();

    globals::player = entt::null;

    if(globals::world) {
        globals::world->purge();
        globals::world->set_weather_seed(0);
    }

    columns::clear();

    fog::reset();
    skybox::reset();
    cloud_renderer::reset(false);
    lighting::reset(globals::world);

    video::update_window_title();
}

static void on_host_connect(const HostConnectEvent& event)
{
    set_state(SESSION_AUTHENTICATING);

    packet::Auth_Request request {};
    request.version_major = version::major;
    request.version_minor = version::minor;
    request.version_patch = version::patch;
    request.pkey = s_auth_pair.first;
    request.invite_code = s_pending_invite;
    request.biomes_hash = biome_registry::checksum();
    request.blocks_hash = block_registry::checksum();
    request.fluids_hash = fluid_registry::checksum();
    request.tints_hash = tint_registry::checksum();
    request.ents_hash = class_registry::checksum();
    request.weather_hash = weather_registry::checksum();
    request.precip_hash = precip_registry::checksum();

    auto desired_username = s_desired_username.value();

    if(utils::is_whitespace(desired_username)) {
        request.username = std::string("player");
    }
    else {
        request.username = std::string(desired_username);
    }

    auto& enet_event = event.event();
    protocol::send(request, enet_event.peer);
}

static void on_host_disconnect(const HostDisconnectEvent&)
{
    if(session::state) {
        globals::dispatcher.trigger(SessionErrorEvent(packet::Session_Disconnect::UNSPECIFIED));

        handle_disconnect(packet::Session_Disconnect::UNSPECIFIED);
    }
}

static void on_auth_challenge(const packet::Auth_Challenge& packet)
{
    auto timestamp_sec = utils::epoch_seconds();
    auto timestamp_min = timestamp_sec / 60;
    auto timestamp_str = std::to_string(timestamp_min);

    std::vector<std::byte> nonce;

    auto challenge_size = packet.nonce.size();
    auto nonce_size = challenge_size + timestamp_str.size();

    nonce.resize(nonce_size);
    std::memcpy(nonce.data(), packet.nonce.data(), challenge_size);
    std::memcpy(nonce.data() + challenge_size, timestamp_str.data(), timestamp_str.size());

    packet::Auth_Response response {};
    response.signature = ed25519::sign(s_auth_pair, nonce);
    protocol::send(response, packet.peer);
}

static void on_auth_admission(const packet::Auth_Admission& packet)
{
    session::identity = packet.identity;
    session::client_id = packet.client_id;
    session::assigned_username = packet.username;

    set_state(SESSION_SPAWNING);
}

static void on_session_disconnect(const packet::Session_Disconnect& packet)
{
    globals::dispatcher.trigger(SessionErrorEvent(packet.reason));

    handle_disconnect(packet.reason);
}

static cvar::status cmd_whoami(const cvar::Context&, std::span<const std::string_view>)
{
    msg::log_info("public key: {}", ed25519::export_pkey(s_auth_pair.first));
    msg::log_info("identity: {}", utils::crc64(s_auth_pair.first));
    return cvar::status::OK;
}

void session::init(void)
{
    auto& net_username_binding = cvar::bind_var(s_desired_username, "net_username");
    net_username_binding.set_help("Name sent to the server");
    net_username_binding.set_flags(FCVAR_ARCHIVE);

    s_desired_username_gui.enable_tooltip();
    s_desired_username_gui.set_flags(ImGuiInputTextFlags_CharsNoBlank);
    s_desired_username_gui.bind("net_username");
    s_desired_username_gui.set_callback([](auto data) {
        if(data->BufTextLen >= static_cast<int>(constant::USERNAME_MAX_LENGTH)) {
            return 1;
        }

        if(data->EventChar >= 128) {
            return 1;
        }

        auto character = static_cast<unsigned char>(data->EventChar);
        auto is_allowed = false;

        if(data->CursorPos > 0) {
            is_allowed = is_allowed || std::isalnum(character);
            is_allowed = is_allowed || character == '_';
        }
        else {
            is_allowed = is_allowed || std::isalpha(character);
        }

        return is_allowed ? 0 : 1;
    });

    settings::general.add_child(s_desired_username_gui, 3);

    auto& whoami_binding = cvar::bind_cmd("whoami");
    whoami_binding.set_help("Print your public key and identity");
    whoami_binding.connect<&cmd_whoami>();

    if(auto keypair_arg = cmdline::value("keypair")) {
        auto keypair_path = std::filesystem::absolute(keypair_arg.value());
        auto keypair_ok = read_keypair(keypair_path, s_auth_pair);
        vx::throw_if_not_fmt(keypair_ok, "{}: read failed", keypair_path.generic_string());
    }
    else {
        auto keypair_path = core::user_root / KEYPAIR_PATH;
        auto keypair_ok = read_keypair(keypair_path, s_auth_pair);

        if(!keypair_ok) {
            auto seed = ed25519::generate_seed();
            s_auth_pair = ed25519::generate_pair(seed);

            WriteBuffer buffer;
            buffer.write_bytes(s_auth_pair.first);
            buffer.write_bytes(s_auth_pair.second);

            auto bytes = std::span<const std::byte>(buffer.data(), buffer.size());
            utils::write_file(keypair_path, bytes);
        }
    }

    globals::dispatcher.sink<HostConnectEvent>().connect<&on_host_connect>();
    globals::dispatcher.sink<HostDisconnectEvent>().connect<&on_host_disconnect>();
    globals::dispatcher.sink<packet::Auth_Challenge>().connect<&on_auth_challenge>();
    globals::dispatcher.sink<packet::Auth_Admission>().connect<&on_auth_admission>();
    globals::dispatcher.sink<packet::Session_Disconnect>().connect<&on_session_disconnect>();
}

void session::shutdown(void)
{
    if(state) {
        disconnect(packet::Session_Disconnect::CLIENT_SHUTDOWN);
    }
}

void session::connect(std::string_view host, std::uint16_t port, std::uint64_t invite)
{
    if(state == SESSION_DISCONNECTED) {
        s_pending_invite = invite;

        if(host::connect(host, port)) {
            set_state(SESSION_CONNECTING);
        }
        else {
            globals::dispatcher.trigger(SessionErrorEvent(packet::Session_Disconnect::UNSPECIFIED));

            handle_disconnect(packet::Session_Disconnect::UNSPECIFIED);
        }
    }
}

void session::disconnect(std::uint32_t reason)
{
    // A user-initiated disconnect returns to the menu without an error; every
    // other reason is a failure the player has to see
    if(reason != packet::Session_Disconnect::CLIENT_DISCONNECT && reason != packet::Session_Disconnect::CLIENT_SHUTDOWN) {
        globals::dispatcher.trigger(SessionErrorEvent(reason));
    }

    if(state && globals::peer) {
        packet::Session_Disconnect packet {};
        packet.reason = reason;
        protocol::send(packet, globals::peer);
    }

    handle_disconnect(reason);
}

void session::notify_spawned(void)
{
    if(state == SESSION_SPAWNING) {
        set_state(SESSION_INGAME);
    }

    video::update_window_title();
}
