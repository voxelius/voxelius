#include "client/pch.hh"

#include "client/world/chunk_visibility.hh"

#include "shared/constant.hh"
#include "shared/globals.hh"
#include "shared/net/packet_world.hh"
#include "shared/net/protocol.hh"
#include "shared/utils/view.hh"
#include "shared/world/chunk.hh"
#include "shared/world/world.hh"

#include "client/camera.hh"
#include "client/globals.hh"
#include "client/net/session.hh"
#include "client/world/chunk_mesher.hh"
#include "client/world/columns.hh"

constexpr static std::size_t REQUESTS_PER_TICK = 128;
constexpr static std::size_t REQUESTS_PER_TICK_MIN = 8;
constexpr static std::size_t REQUEST_BACKLOG_LIMIT = 2048;
constexpr static std::uint16_t MAX_CHUNK_BUDGET = 256;

// Blocks in one fixed tick; a fall or a boat stays far below this, a teleport does not
constexpr static float TELEPORT_DISTANCE = 64.0f;

static ChunkAlignedBox s_bounds_curr;
static Eigen::Vector3f s_last_position;
static bool s_has_last_position;

static ChunkAlignedBox empty_box(void)
{
    return ChunkAlignedBox(ChunkPos::Ones(), ChunkPos::Zero());
}

void chunk_visibility::fixed_update_late(void)
{
    ZoneScoped;

    static std::vector<ChunkPos> to_remove;

    if(session::state != SESSION_INGAME) {
        s_bounds_curr = empty_box();
        s_has_last_position = false;
        return;
    }

    auto position = client_camera::chunk.cast<float>() * static_cast<float>(constant::CHUNK_SIZE) + client_camera::local;
    auto teleported = s_has_last_position && (position - s_last_position).norm() > TELEPORT_DISTANCE;

    s_last_position = position;
    s_has_last_position = true;

    // The queued meshes belong to the area the player just left
    if(teleported) {
        chunk_mesher::reset();
    }

    auto radius = static_cast<ChunkPos::value_type>(client_camera::view_distance.value());
    auto view = utils::view_box(client_camera::chunk, radius);
    auto interest = utils::interest_box(client_camera::chunk, radius);

    s_bounds_curr = view;

    auto budget = REQUESTS_PER_TICK;

    if(!teleported) {
        auto backlog = std::min(chunk_mesher::backlog, REQUEST_BACKLOG_LIMIT);
        budget = REQUESTS_PER_TICK - (REQUESTS_PER_TICK - REQUESTS_PER_TICK_MIN) * backlog / REQUEST_BACKLOG_LIMIT;
    }

    budget = std::min<std::size_t>(budget, MAX_CHUNK_BUDGET);

    packet::World_Request packet;
    packet.view = view;
    packet.interest = interest;
    packet.chunk_budget = static_cast<std::uint16_t>(budget);
    protocol::send(packet, globals::peer);

    auto& chunk_registry = globals::world->chunk_registry();
    auto chunks = chunk_registry.view<ChunkComponent>();

    to_remove.clear();

    for(const auto [entity, component] : chunks.each()) {
        if(s_bounds_curr.contains(component.position)) {
            continue;
        }

        to_remove.push_back(component.position);
    }

    for(const auto& cpos : to_remove) {
        globals::world->remove_chunk(cpos);
    }

    // A precip column is cached per XZ, so the prune needs the interest box on its own
    if(!to_remove.empty()) {
        columns::prune(interest);
    }
}
