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

    auto& parent2 = stack.layers[static_cast<std::size_t>(definition.parent2)];

    if(0 == (parent2.domain & LAYER_DOMAIN_CLASS)) {
        msg::log_error("{}: layer {} needs a parent2 that produces land classes; the world is skipped", where, definition.id);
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

template<>
std::uint8_t LayerOp<RiverMixOp>::output(std::uint8_t input)
{
    return input | LAYER_DOMAIN_RIVER;
}

void RiverMixOp::register_layer_op(void)
{
    layer_op_map::add<RiverMixOp>("river_mix");
}
