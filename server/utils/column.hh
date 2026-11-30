#ifndef D2E4F6A8_1C3B_4D5E_9F7A_2B4C6D8E1F51
#define D2E4F6A8_1C3B_4D5E_9F7A_2B4C6D8E1F51

#include "shared/coord.hh"

#include "server/world/column_data.hh"

class ServerWorld;

namespace utils
{
class ColumnView final {
public:
    explicit ColumnView(ServerWorld* world, const BlockAlignedBoxXZ& bounds);

    Column at(BlockPos::value_type x, BlockPos::value_type z) const;

private:
    constexpr static std::size_t MAX_SLICES = 4;

    ServerWorld* m_world;
    std::array<ChunkPosXZ, MAX_SLICES> m_positions {};
    std::array<std::shared_ptr<const ColumnData>, MAX_SLICES> m_slices {};
    std::size_t m_count { 0 };
};
} // namespace utils

namespace utils
{
Column column_probe_slow(ServerWorld* world, const BlockPosXZ& pos);
std::shared_ptr<const ColumnData> column_probe(ServerWorld* world, const ChunkPosXZ& pos);
} // namespace utils

#endif /* D2E4F6A8_1C3B_4D5E_9F7A_2B4C6D8E1F51 */
