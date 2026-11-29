#include "server/pch.hh"

#include "server/world/layer_op_smooth.hh"

#include "server/world/layer_op_map.hh"

template<>
bool LayerOp<SmoothOp>::parse(LayeredDef& definition, const LayeredStack& stack, ryml::ConstNodeRef child, std::string_view where)
{
    return true;
}

template<>
void LayerOp<SmoothOp>::evaluate(const LayerContext& context, std::int64_t x, std::int64_t z, std::int32_t& cell)
{
    std::array<std::int32_t, 9> values {};
    auto center_index = utils::layered_parent_index(context.parent_rect, x, z);
    auto center = context.parent[center_index];

    for(auto dz = -1; dz <= 1; dz += 1) {
        for(auto dx = -1; dx <= 1; dx += 1) {
            auto parent_index = utils::layered_parent_index(context.parent_rect, x + dx, z + dz);
            auto values_index = static_cast<std::size_t>((dz + 1) * 3 + dx + 1);
            values[values_index] = context.parent[parent_index];
        }
    }

    auto best = center;
    auto best_count = 0;

    for(auto value : values) {
        auto count = 0;

        for(auto other : values) {
            if(other == value) {
                count += 1;
            }
        }

        if(count > best_count) {
            best = value;
            best_count = count;
        }
    }

    cell = best;
}

void SmoothOp::register_layer_op(void)
{
    layer_op_map::add<SmoothOp>("smooth");
}
