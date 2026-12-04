#include "server/pch.hh"

#include "server/world/chunk_loader.hh"

#include "core/buffer.hh"
#include "core/threading.hh"

#include "shared/constant.hh"
#include "shared/globals.hh"
#include "shared/world/biome_slice.hh"
#include "shared/world/chunk.hh"
#include "shared/world/world.hh"

#include "server/entity/entity_loader.hh"
#include "server/universe.hh"
#include "server/utils/column.hh"
#include "server/world/columns.hh"
#include "server/world/generator_map.hh"
#include "server/world/regions.hh"
#include "server/world/world.hh"
#include "server/world/worldgen.hh"

constexpr static std::uint32_t CHUNK_PAYLOAD_VERSION = 1;
constexpr static std::uint32_t ENTITY_PAYLOAD_VERSION = 1;

class LoadTask final : public Task {
public:
    LoadTask(std::shared_ptr<World> world, ChunkPos pos);
    virtual ~LoadTask(void) override;
    virtual void process(void) override;
    virtual void finalize(void) override;

private:
    std::shared_ptr<World> m_world;
    ChunkPos m_pos;
    Chunk::Snapshot m_snapshot;
    ColumnSlice m_columns;
    std::unique_ptr<BiomeSlice> m_biomes;
    ReadBuffer m_entities;
    bool m_columns_valid { false };
    bool m_found { false };
};

class SaveTask final : public Task {
public:
    SaveTask(std::shared_ptr<World> world, ChunkPos pos, Chunk::Snapshot snapshot);
    virtual ~SaveTask(void) override = default;
    virtual void process(void) override;
    virtual void finalize(void) override;

private:
    std::shared_ptr<World> m_world;
    ChunkPos m_pos;
    Chunk::Snapshot m_snapshot;
};

static vx::hash_map<const World*, vx::hash_set<ChunkPos>> s_pending;
static vx::hash_map<const World*, vx::hash_set<ChunkPos>> s_saving;
static vx::hash_map<const World*, vx::hash_set<ChunkPos>> s_deferred;

static void write_chunk(const World* world, const ChunkPos& pos, const Chunk::Snapshot& snapshot)
{
    WriteBuffer buffer;
    Chunk::encode_dat(snapshot, buffer);

    auto payload = std::span(buffer.data(), buffer.size());
    std::error_code error;
    regions::chunk().write(world, pos, CHUNK_PAYLOAD_VERSION, payload, error);

    if(error) {
        msg::log_warning("chunk {},{}: {}", pos.x(), pos.z(), error.message());
    }
}

static void finish_save(const std::shared_ptr<World>& world, const ChunkPos& pos)
{
    auto world_ptr = world.get();

    s_saving[world_ptr].erase(pos);

    if(s_deferred[world_ptr].erase(pos)) {
        chunk_loader::request(world, pos);
    }
}

static void on_chunk_update(const ChunkUpdateEvent& event)
{
    auto world = event.world();
    auto& chunk_registry = world->chunk_registry();
    auto chunk = event.chunk();

    chunk_registry.emplace_or_replace<ChunkDirtyMarker>(chunk->entity());
}

static void on_block_update(const BlockUpdateEvent& event)
{
    auto world = event.world();
    auto& chunk_registry = world->chunk_registry();
    auto chunk = event.chunk();

    chunk_registry.emplace_or_replace<ChunkDirtyMarker>(chunk->entity());
}

static void on_chunk_light(const ChunkLightUpdateEvent& event)
{
    // The light lives in the chunk snapshot, so a chunk whose light changed
    // has to be saved even when its blocks did not
    auto world = event.world();
    auto chunk = world->find_chunk(event.pos());

    if(chunk) {
        auto& chunk_registry = world->chunk_registry();
        chunk_registry.emplace_or_replace<ChunkDirtyMarker>(chunk->entity());
    }
}

LoadTask::LoadTask(std::shared_ptr<World> world, ChunkPos pos) : m_world(std::move(world)), m_pos(std::move(pos))
{
    // empty
}

LoadTask::~LoadTask(void)
{
    auto world_ptr = m_world.get();
    s_pending[world_ptr].erase(m_pos);
}

void LoadTask::process(void)
{
    ZoneScopedN("chunk_loader::load");

    auto world_ptr = m_world.get();
    std::uint32_t version = 0;
    ReadBuffer buffer;
    std::error_code error;
    regions::chunk().read(world_ptr, m_pos, version, buffer, error);

    if(error) {
        msg::log_warning("chunk {},{}: {}", m_pos.x(), m_pos.z(), error.message());
        return;
    }

    if(version != CHUNK_PAYLOAD_VERSION) {
        return;
    }

    if(!buffer.empty()) {
        Chunk::decode_dat(m_snapshot, buffer);
        m_found = true;
    }

    std::uint32_t entity_version = 0;
    std::error_code entity_error;
    regions::entity().read(world_ptr, m_pos, entity_version, m_entities, entity_error);

    if(entity_error || entity_version != ENTITY_PAYLOAD_VERSION) {
        m_entities.reset(std::span<const std::byte> {});
    }

    auto server_world = static_cast<ServerWorld*>(world_ptr);

    auto cpos_xz = ChunkPosXZ(m_pos.x(), m_pos.z());
    std::uint32_t column_version = 0;
    ReadBuffer column_buffer;
    std::error_code column_error;
    regions::column().read(world_ptr, cpos_xz, column_version, column_buffer, column_error);

    auto columns_loaded = false;
    BiomeSlice biome_local {};

    if(!column_error && column_version == WorldColumns::PAYLOAD_VERSION) {
        columns_loaded = WorldColumns::decode(column_buffer, m_columns, biome_local);

        if(columns_loaded && biome_local.has_any()) {
            m_biomes = std::make_unique<BiomeSlice>(std::move(biome_local));
        }
    }

    if(!columns_loaded) {
        auto data = utils::column_probe(server_world, cpos_xz);
        m_columns = data->columns;
    }

    m_columns_valid = true;
}

void LoadTask::finalize(void)
{
    ZoneScopedN("chunk_loader::load_finalize");

    auto world_ptr = m_world.get();
    auto cpos_xz = ChunkPosXZ(m_pos.x(), m_pos.z());

    if(m_biomes) {
        m_world->insert_biomes(cpos_xz, std::move(*m_biomes));
        m_biomes.reset();
    }

    if(m_columns_valid) {
        auto server_world = std::static_pointer_cast<ServerWorld>(m_world);
        server_world->columns().apply(cpos_xz, m_columns);
        m_columns_valid = false;
    }

    if(m_found) {
        auto chunk = m_world->create_chunk(m_pos);
        chunk->restore(std::move(m_snapshot), globals::current_tick);

        // Not ChunkUpdateEvent: loaded-from-disk chunks are identical
        // to what's saved and must NOT be marked ChunkDirtyMarker
        globals::dispatcher.trigger(ChunkReadyEvent(world_ptr, m_pos, chunk));

        entity_loader::decode(world_ptr, m_entities);
        m_entities.reset(std::span<const std::byte> {});
    }
    else {
        worldgen::request(m_world, m_pos);
    }
}

SaveTask::SaveTask(std::shared_ptr<World> world, ChunkPos pos, Chunk::Snapshot snapshot)
    : m_world(std::move(world)), m_pos(std::move(pos)), m_snapshot(std::move(snapshot))
{
    // empty
}

void SaveTask::process(void)
{
    ZoneScopedN("chunk_loader::save");

    auto world_ptr = m_world.get();
    write_chunk(world_ptr, m_pos, m_snapshot);
}

void SaveTask::finalize(void)
{
    finish_save(m_world, m_pos);
}

void chunk_loader::init(void)
{
    globals::dispatcher.sink<ChunkUpdateEvent>().connect<&on_chunk_update>();
    globals::dispatcher.sink<BlockUpdateEvent>().connect<&on_block_update>();
    globals::dispatcher.sink<ChunkLightUpdateEvent>().connect<&on_chunk_light>();
}

void chunk_loader::shutdown(void)
{
    // Unloading submits saves to the pool; without this they are still
    // queued when the pool is cancelled and the chunks are lost
    threading::wait();

    for(const auto& world : universe::worlds()) {
        auto world_ptr = world.get();
        auto& chunk_registry = world->chunk_registry();
        auto view = chunk_registry.view<ChunkComponent, ChunkDirtyMarker>();

        for(auto [entity, component] : view.each()) {
            auto snapshot = component.ptr->snapshot(globals::current_tick);
            write_chunk(world_ptr, component.position, snapshot);
        }
    }

    regions::flush();
}

void chunk_loader::fixed_update(void)
{
    regions::fixed_update();
}

void chunk_loader::request(const std::shared_ptr<World>& world, const ChunkPos& pos)
{
    assert(world);

    if(world->find_chunk(pos)) {
        return;
    }

    auto world_ptr = world.get();
    auto& pending = s_pending[world_ptr];

    if(pending.contains(pos)) {
        return;
    }

    auto& saving = s_saving[world_ptr];

    if(saving.contains(pos)) {
        s_deferred[world_ptr].emplace(pos);
        return;
    }

    pending.emplace(pos);

    threading::submit<LoadTask>(world, pos);
}

bool chunk_loader::pending(World* world, const ChunkPos& pos)
{
    assert(world);

    return s_pending[world].contains(pos) || s_saving[world].contains(pos);
}

bool chunk_loader::save(const std::shared_ptr<World>& world, const ChunkPos& pos)
{
    assert(world);

    auto chunk = world->find_chunk(pos);

    if(chunk == nullptr) {
        return false;
    }

    auto entity = chunk->entity();
    auto& chunk_registry = world->chunk_registry();

    if(chunk_registry.all_of<ChunkDirtyMarker>(entity)) {
        chunk_registry.remove<ChunkDirtyMarker>(entity);

        auto world_ptr = world.get();
        s_saving[world_ptr].emplace(pos);

        threading::submit<SaveTask>(world, pos, chunk->snapshot(globals::current_tick));
        return true;
    }

    return false;
}

void chunk_loader::save_entities(const std::shared_ptr<World>& world, const ChunkPos& pos, std::span<const std::byte> payload)
{
    assert(world);

    auto world_ptr = world.get();
    std::error_code error;
    regions::entity().write(world_ptr, pos, ENTITY_PAYLOAD_VERSION, payload, error);

    if(error) {
        msg::log_warning("entities {},{}: {}", pos.x(), pos.z(), error.message());
    }
}

void chunk_loader::save_columns(World* world, const ChunkPosXZ& pos, const ColumnSlice& columns)
{
    assert(world);

    auto& biomes = world->biomes(pos);

    WriteBuffer buffer;
    WorldColumns::encode(columns, biomes, buffer);

    auto payload = std::span(buffer.data(), buffer.size());
    std::error_code error;
    regions::column().write(world, pos, WorldColumns::PAYLOAD_VERSION, payload, error);

    if(error) {
        msg::log_warning("columns {},{}: {}", pos.x(), pos.y(), error.message());
    }
}
