#include "server/pch.hh"

#include "server/world/layer_op_continent.hh"

#include "server/world/layer_op_map.hh"

constexpr static int LAYERED_CONTINENT_SCALE = 2048;
constexpr static int LAYERED_CONTINENT_CELL_SIZE = 2;
constexpr static float LAYERED_OCEAN_THRESHOLD = 0.45f;

template<>
bool LayerOp<ContinentOp>::parse(LayeredDef& definition, const LayeredStack& stack, ryml::ConstNodeRef child, std::string_view where)
{
    if(definition.scale == 0) {
        definition.scale = LAYERED_CONTINENT_SCALE;
    }

    return true;
}

template<>
void LayerOp<ContinentOp>::evaluate(const LayerContext& context, std::int64_t x, std::int64_t z, std::int32_t& cell)
{
    auto value = utils::layered_value_noise(context.seed, context.layer.salt, x, z, LAYERED_CONTINENT_CELL_SIZE);

    if(value < LAYERED_OCEAN_THRESHOLD) {
        cell = LAYERED_OCEAN;
    }
    else {
        cell = LAYERED_LAND;
    }
}

template<>
std::uint8_t LayerOp<ContinentOp>::output(std::uint8_t input)
{
    return LAYER_DOMAIN_CLASS | LAYER_DOMAIN_OCEAN;
}

void ContinentOp::register_layer_op(void)
{
    layer_op_map::add<ContinentOp>("continent", 1, 0, true);
}
