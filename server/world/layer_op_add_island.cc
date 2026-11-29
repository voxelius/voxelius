#include "server/pch.hh"

#include "server/world/layer_op_add_island.hh"

#include "server/world/layer_op_map.hh"

constexpr static int LAYERED_ISLAND_PERCENT = 8;

template<>
bool LayerOp<AddIslandOp>::parse(LayeredDef& definition, const LayeredStack& stack, ryml::ConstNodeRef child, std::string_view where)
{
    return true;
}

template<>
void LayerOp<AddIslandOp>::evaluate(const LayerContext& context, std::int64_t x, std::int64_t z, std::int32_t& cell)
{
    auto center_index = utils::layered_parent_index(context.parent_rect, x, z);
    auto center = context.parent[center_index];
    auto hash = utils::layered_hash(context.seed, context.layer.salt, x, z);

    if(center == LAYERED_OCEAN && hash % 100 < LAYERED_ISLAND_PERCENT) {
        cell = LAYERED_LAND;
    }
    else {
        cell = center;
    }
}

void AddIslandOp::register_layer_op(void)
{
    layer_op_map::add<AddIslandOp>("add_island");
}
