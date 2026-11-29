#include "server/pch.hh"

#include "server/world/layer_op_jittered_zoom.hh"

#include "server/world/layer_op_map.hh"

static std::int32_t layered_jittered_pick(std::int32_t corner, std::int32_t east, std::int32_t south, std::int32_t south_east,
    std::uint64_t random, int x, int z)
{
    if(corner == east && corner == south && corner == south_east) {
        return corner;
    }

    // Vanilla's zoom keeps the corner of the 2x2 block and lets the other cells take a neighbour
    auto even_x = 0 == (x & 1);
    auto even_z = 0 == (z & 1);

    if(even_x && even_z) {
        return corner;
    }

    auto keep_corner = 0 == (random & 1);

    if(even_x) {
        if(keep_corner) {
            return corner;
        }

        return south;
    }

    if(even_z) {
        if(keep_corner) {
            return corner;
        }

        return east;
    }

    return utils::layered_majority(corner, east, south, south_east, random);
}

template<>
bool LayerOp<JitteredZoomOp>::parse(LayeredDef& definition, const LayeredStack& stack, ryml::ConstNodeRef child, std::string_view where)
{
    return true;
}

template<>
void LayerOp<JitteredZoomOp>::evaluate(const LayerContext& context, std::int64_t x, std::int64_t z, std::int32_t& cell)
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

    cell = layered_jittered_pick(corner, east, south, south_east, random, x, z);
}

void JitteredZoomOp::register_layer_op(void)
{
    layer_op_map::add<JitteredZoomOp>("jittered_zoom", 2, 1);
}
