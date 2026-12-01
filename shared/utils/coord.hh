#ifndef B1F3492F_30A1_43E0_BD73_F36814AF8F72
#define B1F3492F_30A1_43E0_BD73_F36814AF8F72

#include "shared/coord.hh"

namespace utils
{
ChunkPos to_chunk(const BlockPos& bpos);
ChunkPosXZ to_chunk_xz(const BlockPosXZ& bpos);
} // namespace utils

namespace utils
{
LocalPos to_local(const BlockPos& bpos);
LocalPos to_local(std::size_t index);
LocalPosXZ to_local_xz(const BlockPosXZ& bpos);
LocalPosXZ to_local_xz(std::size_t index);
} // namespace utils

namespace utils
{
BlockPos to_block(const ChunkPos& cpos);
BlockPos to_block(const ChunkPos& cpos, const LocalPos& lpos);
BlockPosXZ to_block_xz(const ChunkPosXZ& cpos);
BlockPosXZ to_block_xz(const ChunkPosXZ& cpos, const LocalPosXZ& lpos);
} // namespace utils

namespace utils
{
std::size_t to_index(const LocalPos& lpos);
std::size_t to_index_xz(const LocalPosXZ& lpos);
} // namespace utils

namespace utils
{
Eigen::Vector3f to_relative(const ChunkPos& pivot_cpos, const ChunkPos& cpos, const Eigen::Vector3f& fvec);
Eigen::Vector3f to_relative(const ChunkPos& pivot_cpos, const Eigen::Vector3f& pivot_fvec, const ChunkPos& cpos);
Eigen::Vector3f to_relative(const ChunkPos& pivot_cpos, const Eigen::Vector3f& pivot_fvec, const ChunkPos& cpos,
    const Eigen::Vector3f& fvec);
} // namespace utils

namespace utils
{
LocalPos wrap_local(const LocalPos& lpos);
LocalPosXZ wrap_local_xz(const LocalPosXZ& lpos);
} // namespace utils

#endif /* B1F3492F_30A1_43E0_BD73_F36814AF8F72 */
