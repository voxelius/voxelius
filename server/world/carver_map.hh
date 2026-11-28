#ifndef B3C5D7E9_F1A2_4B6C_8D0E_2F4A6C8E0B13
#define B3C5D7E9_F1A2_4B6C_8D0E_2F4A6C8E0B13

#include "server/world/carver.hh"

struct CarverDefinition final {
    std::shared_ptr<void> (*create_state)(ryml::ConstNodeRef settings, const WorldDefinition& definition, std::string_view where);
    void (*carve)(void* state, ServerWorld* world, const ChunkPos& pos, BlockStorage& blocks, const ColumnSlice& columns);
    void (*adjust_columns)(void* state, ServerWorld* world, ColumnSlice& columns);
};

namespace carver_map::detail
{
void add(std::string_view name, CarverDefinition definition);
} // namespace carver_map::detail

namespace carver_map
{
template<typename T>
void add(std::string_view name);
} // namespace carver_map

namespace carver_map
{
const CarverDefinition* find(std::string_view name);
} // namespace carver_map

template<typename T>
void carver_map::add(std::string_view name)
{
    CarverDefinition definition {};
    definition.create_state = &Carver<T>::create_state;
    definition.carve = &Carver<T>::carve;

    if constexpr(requires { &Carver<T>::adjust_columns; }) {
        definition.adjust_columns = &Carver<T>::adjust_columns;
    }

    detail::add(name, definition);
}

#endif /* B3C5D7E9_F1A2_4B6C_8D0E_2F4A6C8E0B13 */
