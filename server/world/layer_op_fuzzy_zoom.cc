#include "server/pch.hh"

#include "server/world/layer_op_fuzzy_zoom.hh"

#include "server/world/layer_op_map.hh"

template<>
bool LayerOp<FuzzyZoomOp>::parse(LayeredDef& definition, const LayeredStack& stack, ryml::ConstNodeRef child, std::string_view where)
{
    return true;
}

template<>
void LayerOp<FuzzyZoomOp>::evaluate(const LayerContext& context, std::int64_t x, std::int64_t z, std::int32_t& cell)
{
    auto parent_x = utils::layered_floor_div(x, 2);
    auto parent_z = utils::layered_floor_div(z, 2);
    auto index = utils::layered_parent_index(context.parent_rect, parent_x, parent_z);
    auto row = static_cast<std::size_t>(context.parent_rect.w);
    auto corner = context.parent[index];
    auto east = context.parent[index + 1];
    auto south = context.parent[index + row];
    auto south_east = context.parent[index + row + 1];
    auto random = utils::layered_hash(context.seed, context.layer.salt, x, z);

    cell = utils::layered_majority(corner, east, south, south_east, random);
}

void FuzzyZoomOp::register_layer_op(void)
{
    layer_op_map::add<FuzzyZoomOp>("fuzzy_zoom", 2, 1);
}
