#ifndef H56A0F142_F4CF_4C4C_B4EB_178EE3674333
#define H56A0F142_F4CF_4C4C_B4EB_178EE3674333

#include "shared/coord.hh"
#include "shared/world/block_storage.hh"
#include "shared/world/heightmap.hh"

class ServerWorld;
struct WorldDefinition;

template<typename T>
struct Carver final {
    static std::shared_ptr<void> create_state(ryml::ConstNodeRef settings, const WorldDefinition& definition, std::string_view where);
    static void carve(void* state, ServerWorld* world, const ChunkPos& pos, BlockStorage& blocks, const ColumnSlice& columns);
    static void adjust_columns(void* state, ServerWorld* world, ColumnSlice& columns) = delete;
};

#endif /* H56A0F142_F4CF_4C4C_B4EB_178EE3674333 */
