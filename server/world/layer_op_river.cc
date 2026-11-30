#include "server/pch.hh"

#include "server/world/layer_op_river.hh"

#include "server/world/layer_op_map.hh"

static std::int32_t layered_river_curve(std::int32_t value)
{
    // The vanilla river layer compares only the parity of the noise value
    if(value >= 2) {
        return 2 + (value & 1);
    }

    return value;
}

template<>
bool LayerOp<RiverOp>::parse(LayeredDef& definition, const LayeredStack& stack, ryml::ConstNodeRef child, std::string_view where)
{
    return true;
}

template<>
void LayerOp<RiverOp>::evaluate(const LayerContext& context, std::int64_t x, std::int64_t z, std::int32_t& cell)
{
    auto center_index = utils::layered_parent_index(context.parent_rect, x, z);
    auto center = context.parent[center_index];

    if(center == 0) {
        cell = 0;
        return;
    }

    auto curve = layered_river_curve(center);
    auto edge = false;

    for(auto& offset : LAYERED_CROSS) {
        auto neighbour_index = utils::layered_parent_index(context.parent_rect, x + offset.first, z + offset.second);
        auto neighbour = context.parent[neighbour_index];

        // The ocean is not a river source;
        // otherwise every coast becomes a channel
        if(neighbour == 0) {
            continue;
        }

        if(layered_river_curve(neighbour) != curve) {
            edge = true;
        }
    }

    cell = edge ? 1 : 0;
}

template<>
std::uint8_t LayerOp<RiverOp>::output(std::uint8_t input)
{
    return LAYER_DOMAIN_CLASS;
}

void RiverOp::register_layer_op(void)
{
    layer_op_map::add<RiverOp>("river");
}
