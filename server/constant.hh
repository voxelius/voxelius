#ifndef FE82A250_A03D_48F6_8A3F_759CAE21E519
#define FE82A250_A03D_48F6_8A3F_759CAE21E519

#include "shared/constant.hh"

namespace constant
{
constexpr static std::size_t REGION_SIZE = 8;
constexpr static std::size_t REGION_SIZE_LOG2 = 3;
constexpr static std::size_t REGION_AREA = REGION_SIZE * REGION_SIZE;
constexpr static std::size_t REGION_VOLUME = REGION_SIZE * REGION_SIZE * REGION_SIZE;
} // namespace constant

namespace constant
{
constexpr static std::uint16_t REGION_FORMAT_VERSION = 1;
} // namespace constant

namespace constant
{
constexpr static std::uint32_t REGION_CHUNK_MAGIC = 0x584F565A;  // ZVOX
constexpr static std::uint32_t REGION_ENTITY_MAGIC = 0x544E455A; // ZENT
constexpr static std::uint32_t REGION_COLUMN_MAGIC = 0x4C4F435A; // ZCOL
} // namespace constant

namespace constant
{
constexpr static std::uint32_t CHUNK_PAYLOAD_VERSION = 1;
constexpr static std::uint32_t ENTITY_PAYLOAD_VERSION = 1;
constexpr static std::uint32_t COLUMN_PAYLOAD_VERSION = 1;
} // namespace constant

#endif /* FE82A250_A03D_48F6_8A3F_759CAE21E519 */
