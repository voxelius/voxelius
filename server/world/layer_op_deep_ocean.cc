#include "server/pch.hh"

#include "server/world/layer_op_deep_ocean.hh"

#include "server/world/layer_op_map.hh"

// The shallow ocean keeps this many blocks between the land and the deep ocean
constexpr static int LAYERED_DEEP_SHELF_BLOCKS = 32;

template<>
bool LayerOp<DeepOceanOp>::parse(LayeredDef& definition, const LayeredStack& stack, ryml::ConstNodeRef child, std::string_view where)
{
    definition.border = std::max(1, LAYERED_DEEP_SHELF_BLOCKS / definition.scale);

    return true;
}

template<>
void LayerOp<DeepOceanOp>::evaluate(const LayerContext& context, std::int64_t x, std::int64_t z, std::int32_t& cell)
{
    auto center_index = utils::layered_parent_index(context.parent_rect, x, z);
    auto center = context.parent[center_index];

    if(center != LAYERED_OCEAN) {
        cell = center;
        return;
    }

    auto margin = context.layer.border;
    auto deep = true;

    for(auto dz = -margin; dz <= margin; dz += 1) {
        for(auto dx = -margin; dx <= margin; dx += 1) {
            if(dx == 0 && dz == 0) {
                continue;
            }

            auto neighbour_index = utils::layered_parent_index(context.parent_rect, x + dx, z + dz);
            auto neighbour = context.parent[neighbour_index];

            if(!utils::layered_is_ocean(neighbour)) {
                deep = false;
            }
        }
    }

    cell = deep ? LAYERED_DEEP_OCEAN : LAYERED_OCEAN;
}

template<>
std::uint8_t LayerOp<DeepOceanOp>::output(std::uint8_t input)
{
    if(0 == (input & LAYER_DOMAIN_OCEAN)) {
        return input;
    }

    return input | LAYER_DOMAIN_DEEP_OCEAN;
}

void DeepOceanOp::register_layer_op(void)
{
    layer_op_map::add<DeepOceanOp>("deep_ocean");
}
