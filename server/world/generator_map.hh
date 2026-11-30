#ifndef F0A5E0C4_0C55_4A0B_9A3B_0F5D1A7B2C11
#define F0A5E0C4_0C55_4A0B_9A3B_0F5D1A7B2C11

#include "server/world/generator.hh"

struct GeneratorDefinition final {
    entt::delegate<std::shared_ptr<void>(ryml::ConstNodeRef settings, const WorldDefinition& def, std::string_view where)> create_state;
    entt::delegate<void(ServerWorld* world, const ChunkPosXZ& pos, ColumnData& out)> sample_column;
    entt::delegate<bool(ServerWorld* world, const ChunkPos& pos, BlockStorage& blocks)> generate_blocks;
    entt::delegate<block_id_type(ServerWorld* world, const BlockPosXZ& pos)> surface_block;
    entt::delegate<void(ServerWorld* world, const ChunkPosXZ& pos)> evict_column;
};

namespace generator_map::detail
{
void add(std::string_view name, GeneratorDefinition definition);
} // namespace generator_map::detail

namespace generator_map
{
template<typename T>
void add(std::string_view name);
} // namespace generator_map

namespace generator_map
{
const GeneratorDefinition* find(std::string_view name);
} // namespace generator_map

template<typename T>
void generator_map::add(std::string_view name)
{
    GeneratorDefinition definition {};
    definition.create_state.connect<&Generator<T>::create_state>();
    definition.sample_column.connect<&Generator<T>::sample_column>();
    definition.generate_blocks.connect<&Generator<T>::generate_blocks>();
    definition.surface_block.connect<&Generator<T>::surface_block>();

    if constexpr(requires { &Generator<T>::evict_column; }) {
        definition.evict_column.connect<&Generator<T>::evict_column>();
    }

    detail::add(name, definition);
}

#endif /* F0A5E0C4_0C55_4A0B_9A3B_0F5D1A7B2C11 */
