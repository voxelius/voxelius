#include "server/pch.hh"

#include "server/world/biome_source.hh"

#include "core/utils/yaml.hh"

#include "shared/world/biome_registry.hh"

#include "server/world/layer_op.hh"
#include "server/world/layer_op_map.hh"
#include "server/world/world.hh"

static std::optional<layered_symbol> layered_symbol_from_name(std::string_view name)
{
    if(name == "ocean") {
        return layered_symbol::OCEAN;
    }

    if(name == "deep_ocean") {
        return layered_symbol::DEEP_OCEAN;
    }

    if(name == "river") {
        return layered_symbol::RIVER;
    }

    if(name == "beach") {
        return layered_symbol::BEACH;
    }

    return std::nullopt;
}

static int layered_find_layer(const LayeredStack& stack, std::string_view id)
{
    for(std::size_t i = 0; i < stack.layers.size(); ++i) {
        if(stack.layers[i].id == id) {
            return static_cast<int>(i);
        }
    }

    return -1;
}

static int layered_find_table(const LayeredStack& stack, std::string_view id)
{
    for(std::size_t i = 0; i < stack.tables.size(); ++i) {
        if(stack.tables[i].id == id) {
            return static_cast<int>(i);
        }
    }

    return -1;
}

static bool layered_parse_stack(ryml::ConstNodeRef settings, LayeredStack& stack, std::uint64_t& seed_salt, std::string_view where)
{
    if(auto seed_salt_value = utils::parse_integer<long long>(settings, "seed_salt")) {
        seed_salt = static_cast<std::uint64_t>(seed_salt_value.value());
    }

    auto biomes = utils::find_child(settings, "biomes");

    if(!biomes.invalid() && !biomes.is_map()) {
        msg::log_error("{}: biome_source biomes must be a mapping; the world is skipped", where);
        return false;
    }

    if(!biomes.invalid()) {
        for(auto child : biomes.children()) {
            auto key = child.key();
            auto name = std::string_view(key.str, key.len);
            auto symbol = layered_symbol_from_name(name);

            if(!symbol.has_value()) {
                continue;
            }

            auto text = utils::parse_string(child);

            if(!text.has_value()) {
                msg::log_error("{}: biome source symbol {} must be a string; the world is skipped", where, name);
                return false;
            }

            auto identifier = Identifier::from_string(text.value());
            auto biome = biome_registry::find(identifier);

            if(biome == BIOME_ID_NULL) {
                msg::log_error("{}: unknown biome {} for symbol {}; the world is skipped", where, text.value(), name);
                return false;
            }

            auto index = static_cast<std::size_t>(symbol.value());
            stack.symbols[index] = biome;
        }

        for(std::size_t i = 0; i < LAYERED_SYMBOL_COUNT; ++i) {
            if(stack.symbols[i] != BIOME_ID_NULL) {
                continue;
            }

            msg::log_error("{}: biome_source needs the ocean, deep_ocean, river and beach symbols; the world is skipped", where);
            return false;
        }
    }

    auto tables = utils::find_child(settings, "tables");

    if(!tables.invalid() && !tables.is_map()) {
        msg::log_error("{}: biome_source tables must be a mapping; the world is skipped", where);
        return false;
    }

    if(!tables.invalid()) {
        for(auto child : tables.children()) {
            auto key = child.key();
            LayeredTable table;
            table.id = std::string(key.str, key.len);

            if(!child.is_seq()) {
                msg::log_error("{}: biome source table {} must be a sequence; the world is skipped", where, table.id);
                return false;
            }

            for(auto item : child.children()) {
                auto text = utils::parse_string(item);

                if(!text.has_value()) {
                    msg::log_error("{}: biome source table {} contains a non-string; the world is skipped", where, table.id);
                    return false;
                }

                auto identifier = Identifier::from_string(text.value());
                auto biome = biome_registry::find(identifier);

                if(biome == BIOME_ID_NULL) {
                    msg::log_error("{}: unknown biome {} in table {}; the world is skipped", where, text.value(), table.id);
                    return false;
                }

                table.values.push_back(biome);
            }

            if(table.values.empty()) {
                msg::log_error("{}: biome source table {} is empty; the world is skipped", where, table.id);
                return false;
            }

            stack.tables.push_back(std::move(table));
        }
    }

    auto layers = utils::find_child(settings, "layers");

    if(layers.invalid() || !layers.is_seq()) {
        msg::log_error("{}: biome_source needs a layers sequence; the world is skipped", where);
        return false;
    }

    for(auto child : layers.children()) {
        if(!child.is_map()) {
            msg::log_error("{}: every biome source layer must be a mapping; the world is skipped", where);
            return false;
        }

        auto id_text = utils::parse_string(child, "id");

        if(!id_text.has_value() || id_text->empty()) {
            msg::log_error("{}: every biome source layer needs an id; the world is skipped", where);
            return false;
        }

        auto id = std::string(id_text.value());

        if(layered_find_layer(stack, id) >= 0) {
            msg::log_error("{}: duplicate biome source layer {}; the world is skipped", where, id);
            return false;
        }

        auto op_text = utils::parse_string(child, "op");

        if(!op_text.has_value()) {
            msg::log_error("{}: biome source layer {} needs an op; the world is skipped", where, id);
            return false;
        }

        auto op = layer_op_map::find(op_text.value());

        if(op == nullptr) {
            msg::log_error("{}: biome source layer {} has unknown op {}; the world is skipped", where, id, op_text.value());
            return false;
        }

        LayeredDef definition;
        definition.id = id;
        definition.op = op;

        if(auto salt = utils::parse_integer<long long>(child, "salt")) {
            definition.salt = static_cast<std::uint64_t>(salt.value());
        }

        if(auto parent_text = utils::parse_string(child, "parent")) {
            definition.parent = layered_find_layer(stack, parent_text.value());

            if(definition.parent < 0) {
                msg::log_error("{}: biome source layer {} has unknown parent {}; the world is skipped", where, id, parent_text.value());
                return false;
            }
        }

        if(auto parent2_text = utils::parse_string(child, "parent2")) {
            definition.parent2 = layered_find_layer(stack, parent2_text.value());

            if(definition.parent2 < 0) {
                msg::log_error("{}: biome source layer {} has unknown parent2 {}; the world is skipped", where, id, parent2_text.value());
                return false;
            }
        }

        if(auto table_text = utils::parse_string(child, "table")) {
            definition.table = layered_find_table(stack, table_text.value());

            if(definition.table < 0) {
                msg::log_error("{}: biome source layer {} has unknown table {}; the world is skipped", where, id, table_text.value());
                return false;
            }
        }

        if(op->root) {
            if(definition.parent >= 0) {
                msg::log_error("{}: biome source layer {} is a root and cannot have a parent; the world is skipped", where, id);
                return false;
            }

            if(auto scale = utils::parse_integer<long long>(child, "scale")) {
                definition.scale = static_cast<int>(scale.value());
            }
        }
        else {
            if(definition.parent < 0) {
                msg::log_error("{}: biome source layer {} needs a parent; the world is skipped", where, id);
                return false;
            }

            auto& parent = stack.layers[static_cast<std::size_t>(definition.parent)];

            if(parent.scale <= 0 || parent.scale % op->ratio) {
                msg::log_error("{}: biome source layer {} cannot scale parent {}; the world is skipped", where, id, parent.id);
                return false;
            }

            definition.scale = parent.scale / op->ratio;
        }

        definition.border = op->border;

        if(!op->parse(definition, stack, child, where)) {
            return false;
        }

        if(!op->scale_free && definition.scale < 1) {
            msg::log_error("{}: biome source layer {} needs a scale; the world is skipped", where, id);
            return false;
        }

        if(definition.parent2 >= 0) {
            auto& parent2 = stack.layers[static_cast<std::size_t>(definition.parent2)];

            if(parent2.scale != definition.scale) {
                msg::log_error("{}: biome source layer {} mixes layers with different scales; the world is skipped", where, id);
                return false;
            }
        }

        stack.layers.push_back(std::move(definition));
    }

    auto scale4_text = utils::parse_string(settings, "scale4");

    if(!scale4_text.has_value()) {
        msg::log_error("{}: biome_source needs scale4; the world is skipped", where);
        return false;
    }

    stack.scale4 = layered_find_layer(stack, scale4_text.value());

    if(stack.scale4 < 0) {
        msg::log_error("{}: biome_source scale4 must name a layer; the world is skipped", where);
        return false;
    }

    auto& scale4_layer = stack.layers[static_cast<std::size_t>(stack.scale4)];

    if(!scale4_layer.op->scale_free && scale4_layer.scale != 4) {
        msg::log_error("{}: biome_source scale4 must name a layer at 1:4; the world is skipped", where);
        return false;
    }

    if(auto scale1_text = utils::parse_string(settings, "scale1")) {
        stack.scale1 = layered_find_layer(stack, scale1_text.value());

        if(stack.scale1 < 0) {
            msg::log_error("{}: biome_source scale1 must name a layer; the world is skipped", where);
            return false;
        }

        auto& scale1_layer = stack.layers[static_cast<std::size_t>(stack.scale1)];

        if(!scale1_layer.op->scale_free && scale1_layer.scale != 1) {
            msg::log_error("{}: biome_source scale1 must name a layer at 1:1; the world is skipped", where);
            return false;
        }
    }

    return true;
}

static biome_id_type layered_biome_id(const LayeredStack& stack, std::int32_t value)
{
    if(value == LAYERED_OCEAN) {
        return stack.symbols[static_cast<std::size_t>(layered_symbol::OCEAN)];
    }

    if(value == LAYERED_DEEP_OCEAN) {
        return stack.symbols[static_cast<std::size_t>(layered_symbol::DEEP_OCEAN)];
    }

    if(value == LAYERED_RIVER) {
        return stack.symbols[static_cast<std::size_t>(layered_symbol::RIVER)];
    }

    if(value == LAYERED_BEACH) {
        return stack.symbols[static_cast<std::size_t>(layered_symbol::BEACH)];
    }

    if(value >= 0) {
        return static_cast<biome_id_type>(value);
    }

    return BIOME_ID_NULL;
}

static bool layered_is_biome_value(std::int32_t value)
{
    if(value >= LAYERED_BEACH && value < LAYERED_LAND) {
        return true;
    }

    auto count = static_cast<std::int32_t>(biome_registry::all_definitions().size());

    return value > LAYERED_LAND && value < count;
}

static std::int32_t layered_nearest_biome(const LayeredRect& rect, const std::vector<std::int32_t>& values, std::int64_t x, std::int64_t z)
{
    auto limit = std::max(rect.w, rect.h);

    for(auto radius = 1; radius <= limit; radius += 1) {
        for(auto dz = -radius; dz <= radius; dz += 1) {
            auto dz_edge = dz == -radius || dz == radius;

            for(auto dx = -radius; dx <= radius; dx += 1) {
                auto dx_edge = dx == -radius || dx == radius;
                auto on_ring = dx_edge || dz_edge;

                if(on_ring) {
                    auto neighbour_x = x + dx;
                    auto neighbour_z = z + dz;

                    if(neighbour_x < rect.x || neighbour_x >= rect.x + rect.w) {
                        continue;
                    }

                    if(neighbour_z < rect.z || neighbour_z >= rect.z + rect.h) {
                        continue;
                    }

                    auto neighbour_index = utils::layered_index(rect, neighbour_x, neighbour_z);
                    auto value = values[neighbour_index];

                    if(layered_is_biome_value(value)) {
                        return value;
                    }
                }
            }
        }
    }

    return LAYERED_LAND;
}

// A layer can leave a cell with a marker instead of a biome;
// take the closest real biome so no unknown id reaches the slice
static void layered_repair_values(const LayeredRect& rect, std::vector<std::int32_t>& values)
{
    auto patches = std::vector<std::pair<std::size_t, std::int32_t>>();

    for(auto z = rect.z; z < rect.z + rect.h; ++z) {
        for(auto x = rect.x; x < rect.x + rect.w; ++x) {
            auto index = utils::layered_index(rect, x, z);
            auto value = values[index];

            if(layered_is_biome_value(value)) {
                continue;
            }

            auto neighbour = layered_nearest_biome(rect, values, x, z);

            if(layered_is_biome_value(neighbour)) {
                patches.emplace_back(index, neighbour);
            }
        }
    }

    for(auto& patch : patches) {
        values[patch.first] = patch.second;
    }
}

static void layered_evaluate(const LayeredStack& stack, std::uint64_t seed, int layer_index, const LayeredRect& rect,
    std::vector<std::int32_t>& out)
{
    assert(layer_index >= 0 && layer_index < static_cast<int>(stack.layers.size()));

    auto& layer = stack.layers[static_cast<std::size_t>(layer_index)];
    auto& op = *layer.op;

    out.resize(static_cast<std::size_t>(rect.w) * static_cast<std::size_t>(rect.h));

    LayeredRect parent_rect;
    parent_rect.x = utils::layered_floor_div(std::int64_t(rect.x), op.ratio) - layer.border;
    parent_rect.z = utils::layered_floor_div(std::int64_t(rect.z), op.ratio) - layer.border;
    parent_rect.w = utils::layered_floor_div(std::int64_t(rect.x) + rect.w - 1, op.ratio) + layer.border - parent_rect.x + 1;
    parent_rect.h = utils::layered_floor_div(std::int64_t(rect.z) + rect.h - 1, op.ratio) + layer.border - parent_rect.z + 1;

    std::vector<std::int32_t> parent;
    std::vector<std::int32_t> parent2;

    if(layer.parent >= 0) {
        layered_evaluate(stack, seed, layer.parent, parent_rect, parent);
    }

    if(layer.parent2 >= 0) {
        layered_evaluate(stack, seed, layer.parent2, parent_rect, parent2);
    }

    LayerContext context { stack, layer, seed, rect, parent_rect, parent, parent2 };

    for(auto z = rect.z; z < rect.z + rect.h; ++z) {
        for(auto x = rect.x; x < rect.x + rect.w; ++x) {
            auto index = utils::layered_index(rect, x, z);
            auto& cell = out[index];

            op.evaluate(context, x, z, cell);
        }
    }
}

std::optional<BiomeSourceState> biome_source::create_state(ryml::ConstNodeRef settings, std::string_view where)
{
    auto state = BiomeSourceState {};

    if(!layered_parse_stack(settings, state.stack, state.seed_salt, where)) {
        return std::nullopt;
    }

    return state;
}

void biome_source::fill(ServerWorld* world, const ChunkPosXZ& cpos, BiomeChunk& out)
{
    auto state = world->biome_source_state();

    assert(state);

    auto seed = world->seed ^ state->seed_salt;

    auto origin_x = static_cast<std::int64_t>(cpos.x()) * BIOME_CELL_SIZE - BIOME_CELL_BORDER;
    auto origin_z = static_cast<std::int64_t>(cpos.y()) * BIOME_CELL_SIZE - BIOME_CELL_BORDER;
    LayeredRect cell_rect;
    cell_rect.x = origin_x;
    cell_rect.z = origin_z;
    cell_rect.w = BIOME_CELL_GRID;
    cell_rect.h = BIOME_CELL_GRID;

    std::vector<std::int32_t> cells;
    layered_evaluate(state->stack, seed, state->stack.scale4, cell_rect, cells);
    layered_repair_values(cell_rect, cells);

    for(std::size_t i = 0; i < cells.size(); ++i) {
        out.cells[i] = layered_biome_id(state->stack, cells[i]);
    }

    if(state->stack.scale1 >= 0) {
        LayeredRect block_rect;
        block_rect.x = static_cast<std::int64_t>(cpos.x()) * static_cast<std::int64_t>(constant::CHUNK_SIZE);
        block_rect.z = static_cast<std::int64_t>(cpos.y()) * static_cast<std::int64_t>(constant::CHUNK_SIZE);
        block_rect.w = static_cast<int>(constant::CHUNK_SIZE);
        block_rect.h = static_cast<int>(constant::CHUNK_SIZE);

        std::vector<std::int32_t> blocks;
        layered_evaluate(state->stack, seed, state->stack.scale1, block_rect, blocks);
        layered_repair_values(block_rect, blocks);

        for(std::size_t i = 0; i < constant::CHUNK_AREA; ++i) {
            out.blocks[i] = layered_biome_id(state->stack, blocks[i]);
        }

        return;
    }

    for(auto z = 0; z < static_cast<int>(constant::CHUNK_SIZE); ++z) {
        for(auto x = 0; x < static_cast<int>(constant::CHUNK_SIZE); ++x) {
            auto cell_x = BIOME_CELL_BORDER + x / BIOME_CELL_SIZE;
            auto cell_z = BIOME_CELL_BORDER + z / BIOME_CELL_SIZE;
            auto index = static_cast<std::size_t>(z) * constant::CHUNK_SIZE + static_cast<std::size_t>(x);
            auto cell_index = static_cast<std::size_t>(cell_z) * BIOME_CELL_GRID + static_cast<std::size_t>(cell_x);

            out.blocks[index] = out.cells[cell_index];
        }
    }
}
