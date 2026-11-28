#ifndef H89BA831E_ACF5_4DA0_8731_62375F4B6BD3
#define H89BA831E_ACF5_4DA0_8731_62375F4B6BD3

#include "server/world/biome_source.hh"

struct BiomeSourceDefinition final {
    std::shared_ptr<void> (*create_state)(ryml::ConstNodeRef settings, const WorldDefinition& definition, std::string_view where);
    void (*fill)(ServerWorld* world, const ChunkPosXZ& cpos, BiomeChunk& out);
};

namespace biome_source_map::detail
{
void add(std::string_view name, BiomeSourceDefinition definition);
} // namespace biome_source_map::detail

namespace biome_source_map
{
template<typename T>
void add(std::string_view name);
} // namespace biome_source_map

namespace biome_source_map
{
const BiomeSourceDefinition* find(std::string_view name);
} // namespace biome_source_map

template<typename T>
void biome_source_map::add(std::string_view name)
{
    BiomeSourceDefinition definition {};
    definition.create_state = &BiomeSource<T>::create_state;
    definition.fill = &BiomeSource<T>::fill;

    detail::add(name, definition);
}

#endif /* H89BA831E_ACF5_4DA0_8731_62375F4B6BD3 */
