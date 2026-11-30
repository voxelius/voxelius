#include "server/pch.hh"

#include "server/world/layer_op_shore.hh"

#include "server/world/layer_op_map.hh"

template<>
bool LayerOp<ShoreOp>::parse(LayeredDef& definition, const LayeredStack& stack, ryml::ConstNodeRef child, std::string_view where)
{
    return true;
}

template<>
void LayerOp<ShoreOp>::evaluate(const LayerContext& context, std::int64_t x, std::int64_t z, std::int32_t& cell)
{
    auto center_index = utils::layered_parent_index(context.parent_rect, x, z);
    auto center = context.parent[center_index];

    if(center < LAYERED_LAND) {
        cell = center;
        return;
    }

    auto coast = false;

    for(auto& offset : LAYERED_CROSS) {
        auto neighbour_index = utils::layered_parent_index(context.parent_rect, x + offset.first, z + offset.second);
        auto neighbour = context.parent[neighbour_index];

        if(neighbour < LAYERED_LAND) {
            coast = true;
        }
    }

    cell = coast ? LAYERED_BEACH : center;
}

template<>
std::uint8_t LayerOp<ShoreOp>::output(std::uint8_t input)
{
    return input | LAYER_DOMAIN_BEACH;
}

void ShoreOp::register_layer_op(void)
{
    layer_op_map::add<ShoreOp>("shore");
}
