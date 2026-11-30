#include "server/pch.hh"

#include "server/world/layer_op_constant.hh"

#include "core/utils/yaml.hh"

#include "shared/world/biome_registry.hh"

#include "server/world/layer_op_map.hh"

struct ConstantOpState final {
    biome_id_type biome { BIOME_ID_NULL };
};

template<>
bool LayerOp<ConstantOp>::parse(LayeredDef& definition, const LayeredStack& stack, ryml::ConstNodeRef child, std::string_view where)
{
    auto biome_text = utils::parse_string(child, "biome");

    if(!biome_text.has_value()) {
        msg::log_error("{}: layer {} needs a biome; the world is skipped", where, definition.id);
        return false;
    }

    auto identifier = Identifier::from_string(biome_text.value());
    auto biome = biome_registry::find(identifier);

    if(biome == BIOME_ID_NULL) {
        msg::log_error("{}: layer {} has unknown biome {}; the world is skipped", where, definition.id, identifier.full_string());
        return false;
    }

    auto state = std::make_shared<ConstantOpState>();
    state->biome = biome;

    definition.params = std::move(state);

    return true;
}

template<>
void LayerOp<ConstantOp>::evaluate(const LayerContext& context, std::int64_t x, std::int64_t z, std::int32_t& cell)
{
    auto state = static_cast<ConstantOpState*>(context.layer.params.get());

    assert(state);

    cell = static_cast<std::int32_t>(state->biome);
}

template<>
std::uint8_t LayerOp<ConstantOp>::output(std::uint8_t input)
{
    return LAYER_DOMAIN_BIOME;
}

void ConstantOp::register_layer_op(void)
{
    layer_op_map::add<ConstantOp>("constant", 1, 0, true, true);
}
