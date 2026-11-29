#include "server/pch.hh"

#include "server/world/layer_op_remove_ocean.hh"

#include "server/world/layer_op_map.hh"

template<>
bool LayerOp<RemoveOceanOp>::parse(LayeredDef& definition, const LayeredStack& stack, ryml::ConstNodeRef child, std::string_view where)
{
    return true;
}

template<>
void LayerOp<RemoveOceanOp>::evaluate(const LayerContext& context, std::int64_t x, std::int64_t z, std::int32_t& cell)
{
    auto center_index = utils::layered_parent_index(context.parent_rect, x, z);
    auto center = context.parent[center_index];

    if(center != LAYERED_OCEAN) {
        cell = center;
        return;
    }

    auto land_neighbours = 0;

    for(auto dz = -1; dz <= 1; dz += 1) {
        for(auto dx = -1; dx <= 1; dx += 1) {
            if(dx == 0 && dz == 0) {
                continue;
            }

            auto index = utils::layered_parent_index(context.parent_rect, x + dx, z + dz);
            auto neighbour = context.parent[index];

            if(neighbour == LAYERED_LAND) {
                land_neighbours += 1;
            }
        }
    }

    if(land_neighbours >= 4) {
        cell = LAYERED_LAND;
    }
    else {
        cell = LAYERED_OCEAN;
    }
}

void RemoveOceanOp::register_layer_op(void)
{
    layer_op_map::add<RemoveOceanOp>("remove_ocean");
}
