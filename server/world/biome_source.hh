#ifndef C7F0995D_4FEF_4188_91F0_E5AAF2323143
#define C7F0995D_4FEF_4188_91F0_E5AAF2323143

#include "shared/constant.hh"

#include "shared/coord.hh"
#include "shared/world/biome.hh"
#include "shared/world/biome_slice.hh"

class ServerWorld;
struct WorldDefinition;

constexpr static int BIOME_CELL_SIZE = 4;
constexpr static int BIOME_CELL_BORDER = 3;
constexpr static int BIOME_CELLS_PER_CHUNK = static_cast<int>(constant::CHUNK_SIZE) / BIOME_CELL_SIZE;
constexpr static int BIOME_CELL_GRID = BIOME_CELLS_PER_CHUNK + 1 + 2 * BIOME_CELL_BORDER;
constexpr static int BIOME_CELL_AREA = BIOME_CELL_GRID * BIOME_CELL_GRID;

static_assert(constant::CHUNK_SIZE % BIOME_CELL_SIZE == 0);

using BiomeCells = std::array<biome_id_type, BIOME_CELL_AREA>;

struct BiomeChunk final {
    BiomeSlice blocks;
    BiomeCells cells;
};

template<typename T>
struct BiomeSource final {
    static std::shared_ptr<void> create_state(ryml::ConstNodeRef settings, const WorldDefinition& definition, std::string_view where);
    static void fill(ServerWorld* world, const ChunkPosXZ& cpos, BiomeChunk& out);
};

#endif /* C7F0995D_4FEF_4188_91F0_E5AAF2323143 */
