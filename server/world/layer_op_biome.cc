#include "server/pch.hh"

#include "server/world/layer_op_biome.hh"

#include "server/world/layer_op_map.hh"

template<>
bool LayerOp<BiomeOp>::parse(LayeredDef& definition, const LayeredStack& stack, ryml::ConstNodeRef child, std::string_view where)
{
    if(definition.table < 0) {
        msg::log_error("{}: layer {} needs a table; the world is skipped", where, definition.id);
        return false;
    }

    return true;
}

template<>
void LayerOp<BiomeOp>::evaluate(const LayerContext& context, std::int64_t x, std::int64_t z, std::int32_t& cell)
{
    auto center_index = utils::layered_parent_index(context.parent_rect, x, z);
    auto center = context.parent[center_index];

    if(center < LAYERED_LAND) {
        cell = center;
        return;
    }

    auto& table = context.stack.tables[static_cast<std::size_t>(context.layer.table)];
    auto index = utils::layered_hash(context.seed, context.layer.salt, x, z) % table.values.size();

    cell = static_cast<std::int32_t>(table.values[index]);
}

void BiomeOp::register_layer_op(void)
{
    layer_op_map::add<BiomeOp>("biome");
}
