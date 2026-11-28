#include "server/pch.hh"

#include "server/world/biome_source_constant.hh"

#include "core/utils/yaml.hh"

#include "shared/world/biome_registry.hh"

#include "server/world/biome_source_map.hh"
#include "server/world/world.hh"

struct ConstantBiomeSourceState final {
    biome_id_type biome { BIOME_ID_NULL };
};

template<>
std::shared_ptr<void> BiomeSource<ConstantBiomeSource>::create_state(ryml::ConstNodeRef settings, const WorldDefinition& definition,
    std::string_view where)
{
    auto biome_node = utils::find_child(settings, "biome");

    if(biome_node.invalid()) {
        msg::log_error("{}: a constant biome source needs a biome; the world is skipped", where);
        return nullptr;
    }

    auto biome_text = utils::parse_string(biome_node);

    if(!biome_text.has_value()) {
        msg::log_error("{}: biome must be a string; the world is skipped", where);
        return nullptr;
    }

    auto biome_name = Identifier::from_string(biome_text.value());
    auto biome = biome_registry::find(biome_name);

    if(biome == BIOME_ID_NULL) {
        msg::log_error("{}: unknown biome {}; the world is skipped", where, biome_name.full_string());
        return nullptr;
    }

    auto state = std::make_shared<ConstantBiomeSourceState>();
    state->biome = biome;

    return state;
}

template<>
void BiomeSource<ConstantBiomeSource>::fill(ServerWorld* world, [[maybe_unused]] const ChunkPosXZ& cpos, BiomeChunk& out)
{
    auto state = static_cast<ConstantBiomeSourceState*>(world->biome_source_state());

    assert(state);

    out.blocks.fill(state->biome);
    out.cells.fill(state->biome);
}

void ConstantBiomeSource::register_source(void)
{
    biome_source_map::add<ConstantBiomeSource>("constant");
}
