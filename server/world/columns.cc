#include "server/pch.hh"

#include "server/world/columns.hh"

#include "core/buffer.hh"
#include "core/utils/modulo.hh"

#include "shared/globals.hh"
#include "shared/utils/coord.hh"
#include "shared/world/block_registry.hh"
#include "shared/world/world.hh"

#include "server/constant.hh"
#include "server/utils/column.hh"
#include "server/world/chunk_loader.hh"
#include "server/world/world.hh"

constexpr static std::string_view SLICES_SUBDIR = "slice";

static bool is_surface(World* world, const BlockPos& pos)
{
    auto definition = block_registry::find_definition(world->get_block(pos));
    return definition && !definition->replaceable && !definition->fluid;
}

static bool is_liquid(World* world, const BlockPos& pos)
{
    auto definition = block_registry::find_definition(world->get_block(pos));
    return definition && definition->fluid;
}

static BlockPos::value_type find_surface(World* world, const BlockPos& origin, BlockPos::value_type from)
{
    auto& definition = world->definition();

    for(auto y = from; y >= definition.min_y; --y) {
        if(is_surface(world, BlockPos(origin.x(), y, origin.z()))) {
            return y;
        }
    }

    return Column::UNSET;
}

static BlockPos::value_type find_liquid(World* world, const BlockPos& origin, BlockPos::value_type surface, BlockPos::value_type from)
{
    auto& definition = world->definition();

    for(auto y = from; y > surface && y >= definition.min_y; --y) {
        if(is_liquid(world, BlockPos(origin.x(), y, origin.z()))) {
            return y;
        }
    }

    return Column::UNSET;
}

static void recompute(World* world, const BlockPos& bpos, Column& column)
{
    auto y = bpos.y();

    if(is_surface(world, bpos)) {
        if(column.surface_y == Column::UNSET || y > column.surface_y) {
            column.surface_y = y;
        }
    }
    else if(y == column.surface_y) {
        column.surface_y = find_surface(world, bpos, y - 1);
    }

    if(is_liquid(world, bpos)) {
        auto above_surface = column.surface_y == Column::UNSET || y > column.surface_y;

        if(above_surface && (column.liquid_y == Column::UNSET || y > column.liquid_y)) {
            column.liquid_y = y;
        }
    }
    else if(y == column.liquid_y) {
        column.liquid_y = find_liquid(world, bpos, column.surface_y, y - 1);
    }

    if(column.liquid_y != Column::UNSET && column.liquid_y <= column.surface_y) {
        column.liquid_y = find_liquid(world, bpos, column.surface_y, column.surface_y + 1);
    }
}

static void on_block_update(const BlockUpdateEvent& event)
{
    auto world = static_cast<ServerWorld*>(event.world());
    world->columns().touch(event.bpos());
}

ColumnUpdateEvent::ColumnUpdateEvent(World* world, const BlockPosXZ& pos, const Column& column)
    : m_world(world), m_pos(pos), m_column(column)
{
    assert(world);
}

void WorldColumns::init(ServerWorld* world)
{
    m_world = world;

    std::error_code error;
    std::filesystem::create_directories(world->root() / SLICES_SUBDIR, error);
}

void WorldColumns::encode(const ColumnSlice& columns, const BiomeSlice& biomes, WriteBuffer& buffer)
{
    for(auto& column : columns) {
        Column::encode(column, buffer);
    }

    BiomeSlice::encode(biomes, buffer);
}

bool WorldColumns::decode(ReadBuffer& buffer, ColumnSlice& columns, BiomeSlice& biomes)
{
    // The payload carries no header of its own, so a short slot has to be
    // rejected here: reading past its end would hand back zeros as heights
    if(!buffer.has_records(static_cast<std::uint32_t>(constant::CHUNK_AREA), COLUMN_BYTES)) {
        return false;
    }

    for(auto& column : columns) {
        Column::decode(column, buffer);
    }

    BiomeSlice::decode(biomes, buffer);
    return true;
}

void WorldColumns::apply(const ChunkPosXZ& cpos, const ColumnSlice& columns)
{
    auto& chunk = m_chunks[cpos];
    chunk.columns = columns;
    chunk.dirty = false;
    m_dirty.erase(cpos);
}

WorldColumns::Chunk& WorldColumns::ensure(const ChunkPosXZ& cpos)
{
    ZoneScopedN("columns::ensure");

    auto it = m_chunks.find(cpos);

    if(it != m_chunks.cend()) {
        return it->second;
    }

    auto& chunk = m_chunks[cpos];

    // The load task fills this cache, so a miss means the chunk
    // was never requested and the generator answers instead of the disk
    auto data = utils::column_probe(m_world, cpos);
    chunk.columns = data->columns;
    chunk.dirty = true;

    return chunk;
}

const WorldColumns::Chunk& WorldColumns::get(const ChunkPosXZ& cpos)
{
    return ensure(cpos);
}

const Column* WorldColumns::find(const BlockPosXZ& bpos) const
{
    auto it = m_chunks.find(utils::to_chunk_xz(bpos));

    if(it == m_chunks.cend()) {
        return nullptr;
    }

    auto lpos = utils::to_local_xz(bpos);
    auto index = utils::to_index_xz(lpos);
    return &it->second.columns[index];
}

void WorldColumns::erase(const ChunkPosXZ& cpos)
{
    auto it = m_chunks.find(cpos);

    if(it == m_chunks.cend()) {
        return;
    }

    if(it->second.dirty) {
        chunk_loader::save_columns(m_world, cpos, it->second.columns);
        it->second.dirty = false;
    }

    m_dirty.erase(cpos);

    for(auto update = m_updates.begin(); update != m_updates.end();) {
        if(utils::to_chunk_xz(update->first) == cpos) {
            update = m_updates.erase(update);
        }
        else {
            update = std::next(update);
        }
    }

    m_chunks.erase(it);
}

void WorldColumns::touch(const BlockPos& bpos)
{
    auto cpos = ChunkPosXZ(bpos.x() >> constant::CHUNK_SIZE_LOG2, bpos.z() >> constant::CHUNK_SIZE_LOG2);
    auto lx = static_cast<std::size_t>(utils::mod_signed<BlockPos::value_type>(bpos.x(), constant::CHUNK_SIZE));
    auto lz = static_cast<std::size_t>(utils::mod_signed<BlockPos::value_type>(bpos.z(), constant::CHUNK_SIZE));
    auto index = lx + lz * constant::CHUNK_SIZE;

    auto& chunk = ensure(cpos);
    auto& old = chunk.columns[index];

    auto column = old;
    recompute(m_world, bpos, column);

    if(old.surface_y == column.surface_y && old.liquid_y == column.liquid_y) {
        return;
    }

    old = column;
    chunk.dirty = true;

    m_dirty.insert(cpos);
    m_updates.insert_or_assign(BlockPosXZ(bpos.x(), bpos.z()), std::move(column));
}

void WorldColumns::flush(void)
{
    for(const auto& [pos, column] : m_updates) {
        globals::dispatcher.trigger(ColumnUpdateEvent(m_world, pos, column));
    }

    m_updates.clear();

    for(const auto& cpos : m_dirty) {
        auto it = m_chunks.find(cpos);

        if(it == m_chunks.cend()) {
            continue;
        }

        chunk_loader::save_columns(m_world, cpos, it->second.columns);
        it->second.dirty = false;
    }

    m_dirty.clear();
}

void WorldColumns::save(void)
{
    flush();

    for(auto& [cpos, chunk] : m_chunks) {
        if(!chunk.dirty) {
            continue;
        }

        chunk_loader::save_columns(m_world, cpos, chunk.columns);
        chunk.dirty = false;
    }
}

void columns::init(void)
{
    globals::dispatcher.sink<BlockUpdateEvent>().connect<&on_block_update>();
}

void columns::shutdown(void)
{
    globals::dispatcher.sink<BlockUpdateEvent>().disconnect<&on_block_update>();
}
