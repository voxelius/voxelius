#include "server/pch.hh"

#include "server/world/generator_superflat.hh"

#include "core/utils/yaml.hh"

#include "shared/constant.hh"
#include "shared/utils/coord.hh"
#include "shared/world/biome_registry.hh"
#include "shared/world/block_registry.hh"
#include "shared/world/world.hh"

#include "server/utils/column.hh"
#include "server/world/generator_map.hh"
#include "server/world/world.hh"

struct SuperflatSettings final {
    BlockPos::value_type surface_y { 0 };
    BlockPos::value_type filler_depth { 3 };
};

struct SuperflatState final {
    SuperflatSettings settings;
};

template<>
std::shared_ptr<void> Generator<SuperflatGenerator>::create_state(ryml::ConstNodeRef settings, const WorldDefinition& definition,
    std::string_view where)
{
    SuperflatSettings values;
    SuperflatSettings defaults;

    if(auto value = utils::parse_integer<long long>(settings, "surface_y")) {
        values.surface_y = static_cast<BlockPos::value_type>(value.value());
    }

    if(auto value = utils::parse_integer<long long>(settings, "filler_depth")) {
        values.filler_depth = static_cast<BlockPos::value_type>(value.value());
    }

    if(values.surface_y < definition.min_y || values.surface_y > definition.max_y) {
        msg::log_warning("{}: surface_y is outside the world height; it is clamped", where);
        values.surface_y = std::clamp(values.surface_y, definition.min_y, definition.max_y);
    }

    if(values.filler_depth < 0) {
        msg::log_warning("{}: filler_depth is invalid; the default is used", where);
        values.filler_depth = defaults.filler_depth;
    }

    auto headroom = static_cast<std::uint64_t>(values.surface_y) - static_cast<std::uint64_t>(definition.min_y);

    if(static_cast<std::uint64_t>(values.filler_depth) > headroom) {
        msg::log_warning("{}: filler_depth reaches below the world; it is clamped", where);
        values.filler_depth = static_cast<BlockPos::value_type>(headroom);
    }

    auto state = std::make_shared<SuperflatState>();
    state->settings = values;

    return state;
}

template<>
void Generator<SuperflatGenerator>::sample_column(ServerWorld* world, const ChunkPosXZ& pos, ColumnData& out)
{
    auto state = static_cast<SuperflatState*>(world->generator_state());

    assert(state);

    auto chunk = world->sample_biomes(pos);

    out = {};

    Column column {};
    column.surface_y = state->settings.surface_y;
    out.columns.fill(column);

    for(std::size_t i = 0; i < constant::CHUNK_AREA; ++i) {
        auto biome = chunk->blocks[i];
        auto biome_def = biome_registry::find_definition(biome);

        if(biome_def == nullptr) {
            continue;
        }

        out.materials[i].top = biome_def->palette_land_surface.cached;
        out.materials[i].filler = biome_def->palette_land_filler.cached;
        out.materials[i].base = biome_def->palette_base.cached;
    }
}

template<>
bool Generator<SuperflatGenerator>::generate_blocks(ServerWorld* world, const ChunkPos& pos, BlockStorage& blocks)
{
    auto& definition = world->definition();
    auto min_y = definition.min_y >> constant::CHUNK_SIZE_LOG2;
    auto max_y = definition.max_y >> constant::CHUNK_SIZE_LOG2;

    if(pos.y() < min_y || pos.y() > max_y) {
        return false;
    }

    auto state = static_cast<SuperflatState*>(world->generator_state());

    assert(state);

    auto data = utils::column_probe(world, ChunkPosXZ(pos.x(), pos.z()));

    auto surface_y = state->settings.surface_y;
    auto filler_depth = state->settings.filler_depth;

    for(std::size_t i = 0; i < constant::CHUNK_VOLUME; ++i) {
        auto lpos = utils::to_local(i);
        auto bpos = utils::to_block(pos, lpos);
        auto y = bpos.y();

        if(y > surface_y) {
            continue;
        }

        auto column_index = utils::to_index_xz(LocalPosXZ(lpos.x(), lpos.z()));
        auto& material = data->materials[column_index];

        if(y == surface_y) {
            blocks.set(i, material.top);
        }
        else if(y >= surface_y - filler_depth) {
            blocks.set(i, material.filler);
        }
        else {
            blocks.set(i, material.base);
        }
    }

    return true;
}

template<>
block_id_type Generator<SuperflatGenerator>::surface_block(ServerWorld* world, const BlockPosXZ& pos)
{
    auto data = utils::column_probe(world, ChunkPosXZ(pos.x() >> constant::CHUNK_SIZE_LOG2, pos.y() >> constant::CHUNK_SIZE_LOG2));
    auto index = utils::to_index_xz(utils::to_local_xz(pos));

    return data->materials[index].top;
}

void SuperflatGenerator::register_generator(void)
{
    generator_map::add<SuperflatGenerator>("superflat");
}
