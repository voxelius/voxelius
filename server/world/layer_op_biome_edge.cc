#include "server/pch.hh"

#include "server/world/layer_op_biome_edge.hh"

#include "server/world/layer_op_map.hh"

constexpr static int LAYERED_EDGE_RADIUS = 4;
constexpr static int LAYERED_EDGE_NOISE_CELL = 8;

template<>
bool LayerOp<BiomeEdgeOp>::parse(LayeredDef& definition, const LayeredStack& stack, ryml::ConstNodeRef child, std::string_view where)
{
    return true;
}

template<>
void LayerOp<BiomeEdgeOp>::evaluate(const LayerContext& context, std::int64_t x, std::int64_t z, std::int32_t& cell)
{
    auto noise_x = utils::layered_value_noise(context.seed, context.layer.salt, x, z, LAYERED_EDGE_NOISE_CELL);
    auto noise_z = utils::layered_value_noise(context.seed, context.layer.salt ^ UINT64_C(0xD1B54A32D192ED03), x, z,
        LAYERED_EDGE_NOISE_CELL);
    auto offset_x = static_cast<int>((noise_x - 0.5f) * 2.0f * static_cast<float>(LAYERED_EDGE_RADIUS));
    auto offset_z = static_cast<int>((noise_z - 0.5f) * 2.0f * static_cast<float>(LAYERED_EDGE_RADIUS));
    auto index = utils::layered_parent_index(context.parent_rect, x + offset_x, z + offset_z);

    cell = context.parent[index];
}

void BiomeEdgeOp::register_layer_op(void)
{
    layer_op_map::add<BiomeEdgeOp>("biome_edge", 1, LAYERED_EDGE_RADIUS);
}
