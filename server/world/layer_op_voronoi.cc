#include "server/pch.hh"

#include "server/world/layer_op_voronoi.hh"

#include "server/world/layer_op_map.hh"

template<>
bool LayerOp<VoronoiOp>::parse(LayeredDef& definition, const LayeredStack& stack, ryml::ConstNodeRef child, std::string_view where)
{
    if(definition.scale != 1) {
        msg::log_error("{}: layer {} needs a parent at 1:4; the world is skipped", where, definition.id);
        return false;
    }

    return true;
}

template<>
void LayerOp<VoronoiOp>::evaluate(const LayerContext& context, std::int64_t x, std::int64_t z, std::int32_t& cell)
{
    auto cell_x = utils::layered_floor_div(x, 4);
    auto cell_z = utils::layered_floor_div(z, 4);
    auto best_distance = std::numeric_limits<std::int64_t>::max();
    auto best_hash = UINT64_MAX;
    auto own_index = utils::layered_parent_index(context.parent_rect, cell_x, cell_z);
    auto best_value = context.parent[own_index];

    for(auto dz = -1; dz <= 1; dz += 1) {
        for(auto dx = -1; dx <= 1; dx += 1) {
            auto candidate_x = cell_x + dx;
            auto candidate_z = cell_z + dz;
            auto hash = utils::layered_hash(context.seed, context.layer.salt, candidate_x, candidate_z);
            auto jitter_x = static_cast<int>(hash % 5) - 2;
            auto jitter_z = static_cast<int>((hash >> 8) % 5) - 2;
            auto center_x = candidate_x * 4 + 2 + jitter_x;
            auto center_z = candidate_z * 4 + 2 + jitter_z;
            auto distance_x = center_x - x;
            auto distance_z = center_z - z;
            auto distance = distance_x * distance_x + distance_z * distance_z;

            if(distance > best_distance || (distance == best_distance && hash >= best_hash)) {
                continue;
            }

            auto candidate_index = utils::layered_parent_index(context.parent_rect, candidate_x, candidate_z);

            best_distance = distance;
            best_hash = hash;
            best_value = context.parent[candidate_index];
        }
    }

    cell = best_value;
}

void VoronoiOp::register_layer_op(void)
{
    layer_op_map::add<VoronoiOp>("voronoi", 4, 1);
}
