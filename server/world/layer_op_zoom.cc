#include "server/pch.hh"

#include "server/world/layer_op_zoom.hh"

#include "server/world/layer_op_map.hh"

template<>
bool LayerOp<ZoomOp>::parse(LayeredDef& definition, const LayeredStack& stack, ryml::ConstNodeRef child, std::string_view where)
{
    return true;
}

template<>
void LayerOp<ZoomOp>::evaluate(const LayerContext& context, std::int64_t x, std::int64_t z, std::int32_t& cell)
{
    auto parent_x = utils::layered_floor_div(x, 2);
    auto parent_z = utils::layered_floor_div(z, 2);

    auto index = utils::layered_parent_index(context.parent_rect, parent_x, parent_z);

    cell = context.parent[index];
}

void ZoomOp::register_layer_op(void)
{
    layer_op_map::add<ZoomOp>("zoom", 2, 0);
}
