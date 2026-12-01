#ifndef E4B7A1C5_9D2F_4A63_8C1B_7F5E3A9D2C68
#define E4B7A1C5_9D2F_4A63_8C1B_7F5E3A9D2C68

#include "shared/constant.hh"
#include "shared/world/block.hh"
#include "shared/world/column.hh"

struct SurfaceMaterial final {
    block_id_type top { BLOCK_ID_NULL };
    block_id_type filler { BLOCK_ID_NULL };
    block_id_type base { BLOCK_ID_NULL };
    block_id_type fluid { BLOCK_ID_NULL };
};

struct ColumnData final {
    ColumnSlice columns {};
    std::array<std::uint8_t, constant::CHUNK_AREA> surface_depths {};
    std::array<std::uint8_t, constant::CHUNK_AREA> bedrock {};
    std::array<SurfaceMaterial, constant::CHUNK_AREA> materials {};
    std::vector<float> density;
    int levels { 0 };
};

#endif /* E4B7A1C5_9D2F_4A63_8C1B_7F5E3A9D2C68 */
