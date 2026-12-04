#ifndef C4F8A1D6_7E2B_4A90_B3C5_9D1E6F2A8B47
#define C4F8A1D6_7E2B_4A90_B3C5_9D1E6F2A8B47

#include "shared/world/biome_slice.hh"
#include "shared/world/column.hh"

class ServerWorld;
class World;
class ReadBuffer;
class WriteBuffer;

class ColumnUpdateEvent final {
public:
    ColumnUpdateEvent(World* world, const BlockPosXZ& pos, const Column& column);

    constexpr World* world(void) const;
    constexpr const BlockPosXZ& pos(void) const;
    constexpr const Column& column(void) const;

private:
    World* m_world;
    BlockPosXZ m_pos;
    Column m_column;
};

class WorldColumns final {
public:
    struct Chunk final {
        ColumnSlice columns;
        bool dirty { false };
    };

    constexpr static std::uint32_t PAYLOAD_VERSION = 1;
    constexpr static std::size_t COLUMN_BYTES = 2 * sizeof(std::int32_t);

    static void encode(const ColumnSlice& columns, const BiomeSlice& biomes, WriteBuffer& buffer);
    static bool decode(ReadBuffer& buffer, ColumnSlice& columns, BiomeSlice& biomes);

    WorldColumns(void) = default;

    WorldColumns(const WorldColumns& other) = delete;
    WorldColumns& operator=(const WorldColumns& other) = delete;

    void init(ServerWorld* world);
    void save(void);

    void flush(void);
    void erase(const ChunkPosXZ& cpos);

    const Chunk& get(const ChunkPosXZ& cpos);
    const Column* find(const BlockPosXZ& bpos) const;

    void touch(const BlockPos& bpos);
    void apply(const ChunkPosXZ& cpos, const ColumnSlice& columns);

private:
    Chunk& ensure(const ChunkPosXZ& cpos);

    ServerWorld* m_world { nullptr };
    vx::hash_map<ChunkPosXZ, Chunk> m_chunks;
    vx::hash_set<ChunkPosXZ> m_dirty;
    vx::hash_map<BlockPosXZ, Column> m_updates;
};

namespace columns
{
void init(void);
void shutdown(void);
} // namespace columns

constexpr World* ColumnUpdateEvent::world(void) const
{
    return m_world;
}

constexpr const BlockPosXZ& ColumnUpdateEvent::pos(void) const
{
    return m_pos;
}

constexpr const Column& ColumnUpdateEvent::column(void) const
{
    return m_column;
}

#endif /* C4F8A1D6_7E2B_4A90_B3C5_9D1E6F2A8B47 */
