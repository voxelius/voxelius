#include "server/pch.hh"

#include "server/world/layer_op_river_mix.hh"

#include "server/world/layer_op_map.hh"

template<>
bool LayerOp<RiverMixOp>::parse(LayeredDef& definition, const LayeredStack& stack, ryml::ConstNodeRef child, std::string_view where)
{
    if(definition.parent2 < 0) {
        msg::log_error("{}: layer {} needs a parent2; the world is skipped", where, definition.id);
        return false;
    }

    return true;
}

template<>
void LayerOp<RiverMixOp>::evaluate(const LayerContext& context, std::int64_t x, std::int64_t z, std::int32_t& cell)
{
    auto index = utils::layered_parent_index(context.parent_rect, x, z);
    auto center = context.parent[index];
    auto river = context.parent2[index];

    if(utils::layered_is_ocean(center)) {
        cell = center;
    }
    else if(river) {
        cell = LAYERED_RIVER;
    }
    else {
        cell = center;
    }
}

void RiverMixOp::register_layer_op(void)
{
    layer_op_map::add<RiverMixOp>("river_mix");
}
