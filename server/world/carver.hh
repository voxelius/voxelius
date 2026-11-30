#ifndef E56A0F14_F4CF_4C4C_B4EB_178EE3674333
#define E56A0F14_F4CF_4C4C_B4EB_178EE3674333

#include "shared/coord.hh"
#include "shared/world/block_storage.hh"
#include "shared/world/column.hh"

class ServerWorld;
struct WorldDefinition;

template<typename T>
struct Carver final {
    static std::shared_ptr<void> create_state(ryml::ConstNodeRef settings, const WorldDefinition& definition, std::string_view where);
    static void carve(void* state, ServerWorld* world, const ChunkPos& pos, BlockStorage& blocks, const ColumnSlice& columns);
};

#endif /* E56A0F14_F4CF_4C4C_B4EB_178EE3674333 */
