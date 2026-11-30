#include "server/pch.hh"

#include "server/world/layer_op_river_init.hh"

#include "server/world/layer_op_map.hh"

constexpr static std::uint64_t RIVER_INIT_RANGE = 299999;

template<>
bool LayerOp<RiverInitOp>::parse(LayeredDef& definition, const LayeredStack& stack, ryml::ConstNodeRef child, std::string_view where)
{
    return true;
}

template<>
void LayerOp<RiverInitOp>::evaluate(const LayerContext& context, std::int64_t x, std::int64_t z, std::int32_t& cell)
{
    auto center_index = utils::layered_parent_index(context.parent_rect, x, z);
    auto center = context.parent[center_index];
    auto chunk_seed = utils::layered_chunk_seed(context.seed ^ context.layer.salt, x, z);

    if(center >= LAYERED_LAND) {
        cell = 2 + static_cast<std::int32_t>(chunk_seed % RIVER_INIT_RANGE);
    }
    else {
        cell = 0;
    }
}

template<>
std::uint8_t LayerOp<RiverInitOp>::output(std::uint8_t input)
{
    return LAYER_DOMAIN_CLASS;
}

void RiverInitOp::register_layer_op(void)
{
    layer_op_map::add<RiverInitOp>("river_init");
}
