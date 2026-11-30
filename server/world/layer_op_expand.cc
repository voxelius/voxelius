#include "server/pch.hh"

#include "server/world/layer_op_expand.hh"

#include "server/world/layer_op_map.hh"

template<>
bool LayerOp<ExpandOp>::parse(LayeredDef& definition, const LayeredStack& stack, ryml::ConstNodeRef child, std::string_view where)
{
    return true;
}

template<>
void LayerOp<ExpandOp>::evaluate(const LayerContext& context, std::int64_t x, std::int64_t z, std::int32_t& cell)
{
    auto center_index = utils::layered_parent_index(context.parent_rect, x, z);
    auto center = context.parent[center_index];
    auto expanded = 0;

    if(center) {
        expanded = 1;
    }

    for(auto& offset : LAYERED_CROSS) {
        auto neighbour_index = utils::layered_parent_index(context.parent_rect, x + offset.first, z + offset.second);
        auto neighbour = context.parent[neighbour_index];

        if(neighbour) {
            expanded = 1;
        }
    }

    cell = expanded;
}

template<>
std::uint8_t LayerOp<ExpandOp>::output(std::uint8_t input)
{
    return LAYER_DOMAIN_CLASS;
}

void ExpandOp::register_layer_op(void)
{
    layer_op_map::add<ExpandOp>("expand");
}
