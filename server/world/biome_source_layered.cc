#include "server/pch.hh"

#include "server/world/biome_source_layered.hh"

#include "core/utils/yaml.hh"

#include "shared/world/biome_registry.hh"

#include "server/world/biome_source_map.hh"
#include "server/world/world.hh"

constexpr static std::int32_t LAYERED_OCEAN = -1;
constexpr static std::int32_t LAYERED_DEEP_OCEAN = -2;
constexpr static std::int32_t LAYERED_RIVER = -3;
constexpr static std::int32_t LAYERED_BEACH = -4;
constexpr static std::int32_t LAYERED_LAND = 0;
constexpr static int LAYERED_CONTINENT_SCALE = 2048;
constexpr static int LAYERED_CONTINENT_CELL_SIZE = 2;
constexpr static int LAYERED_ISLAND_PERCENT = 8;
constexpr static float LAYERED_OCEAN_THRESHOLD = 0.45f;
constexpr static int LAYERED_EDGE_RADIUS = 4;
constexpr static int LAYERED_EDGE_NOISE_CELL = 8;
constexpr static std::size_t LAYERED_SYMBOL_COUNT = 4;
constexpr static std::uint64_t RIVER_INIT_RANGE = 299999;

// The shallow ocean keeps this many blocks between the land and the deep ocean
constexpr static int LAYERED_DEEP_SHELF_BLOCKS = 32;

constexpr static std::array LAYERED_CROSS = {
    std::make_pair<int, int>(1, 0),
    std::make_pair<int, int>(-1, 0),
    std::make_pair<int, int>(0, 1),
    std::make_pair<int, int>(0, -1),
};

enum class layered_op : std::uint8_t {
    CONTINENT,
    FUZZY_ZOOM,
    JITTERED_ZOOM,
    ADD_ISLAND,
    ZOOM,
    REMOVE_OCEAN,
    DEEP_OCEAN,
    BIOME,
    SMOOTH,
    EXPAND,
    SHORE,
    RIVER_INIT,
    RIVER,
    RIVER_MIX,
    VORONOI,
    BIOME_EDGE,
};

enum class layered_symbol : std::size_t {
    OCEAN,
    DEEP_OCEAN,
    RIVER,
    BEACH,
};

struct LayeredTable final {
    std::string id;
    std::vector<biome_id_type> values;
};

struct LayeredDef final {
    std::string id;
    layered_op op { layered_op::CONTINENT };
    std::uint64_t salt { 0 };
    int parent { -1 };
    int parent2 { -1 };
    int table { -1 };
    int scale { 0 };
};

struct LayeredStack final {
    std::vector<LayeredDef> layers;
    std::vector<LayeredTable> tables;
    std::array<biome_id_type, LAYERED_SYMBOL_COUNT> symbols {};
    int scale4 { -1 };
    int scale1 { -1 };
};

struct LayeredRect final {
    int x { 0 };
    int z { 0 };
    int w { 0 };
    int h { 0 };
};

struct LayeredSourceState final {
    LayeredStack stack;
    std::uint64_t seed_salt { 0 };
    std::uint64_t seed { 0 };
    std::once_flag seed_once;
};

static std::optional<layered_op> layered_op_from_name(std::string_view name)
{
    if(name == "continent") {
        return layered_op::CONTINENT;
    }

    if(name == "fuzzy_zoom") {
        return layered_op::FUZZY_ZOOM;
    }

    if(name == "jittered_zoom") {
        return layered_op::JITTERED_ZOOM;
    }

    if(name == "add_island") {
        return layered_op::ADD_ISLAND;
    }

    if(name == "zoom") {
        return layered_op::ZOOM;
    }

    if(name == "remove_ocean") {
        return layered_op::REMOVE_OCEAN;
    }

    if(name == "deep_ocean") {
        return layered_op::DEEP_OCEAN;
    }

    if(name == "biome") {
        return layered_op::BIOME;
    }

    if(name == "smooth") {
        return layered_op::SMOOTH;
    }

    if(name == "expand") {
        return layered_op::EXPAND;
    }

    if(name == "shore") {
        return layered_op::SHORE;
    }

    if(name == "river_init") {
        return layered_op::RIVER_INIT;
    }

    if(name == "river") {
        return layered_op::RIVER;
    }

    if(name == "river_mix") {
        return layered_op::RIVER_MIX;
    }

    if(name == "voronoi") {
        return layered_op::VORONOI;
    }

    if(name == "biome_edge") {
        return layered_op::BIOME_EDGE;
    }

    return std::nullopt;
}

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

static bool layered_is_zoom(layered_op op)
{
    return op == layered_op::ZOOM || op == layered_op::FUZZY_ZOOM || op == layered_op::JITTERED_ZOOM;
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

    if(biomes.invalid() || !biomes.is_map()) {
        msg::log_error("{}: biome_source needs a biomes mapping; the world is skipped", where);
        return false;
    }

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

    auto tables = utils::find_child(settings, "tables");

    if(tables.invalid() || !tables.is_map()) {
        msg::log_error("{}: biome_source needs a tables mapping; the world is skipped", where);
        return false;
    }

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

        auto op = layered_op_from_name(op_text.value());

        if(!op.has_value()) {
            msg::log_error("{}: biome source layer {} has unknown op {}; the world is skipped", where, id, op_text.value());
            return false;
        }

        LayeredDef definition;
        definition.id = id;
        definition.op = op.value();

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

        if(definition.op == layered_op::CONTINENT) {
            if(definition.parent >= 0) {
                msg::log_error("{}: biome source layer {} is a root and cannot have a parent; the world is skipped", where, id);
                return false;
            }

            definition.scale = LAYERED_CONTINENT_SCALE;
        }
        else {
            if(definition.parent < 0) {
                msg::log_error("{}: biome source layer {} needs a parent; the world is skipped", where, id);
                return false;
            }

            auto& parent = stack.layers[static_cast<std::size_t>(definition.parent)];

            if(definition.op == layered_op::VORONOI) {
                if(parent.scale != 4) {
                    msg::log_error("{}: biome source layer {} needs a parent at 1:4; the world is skipped", where, id);
                    return false;
                }

                definition.scale = 1;
            }
            else if(layered_is_zoom(definition.op)) {
                if(parent.scale <= 1 || parent.scale % 2) {
                    msg::log_error("{}: biome source layer {} cannot zoom parent {}; the world is skipped", where, id, parent.id);
                    return false;
                }

                definition.scale = parent.scale / 2;
            }
            else {
                definition.scale = parent.scale;
            }
        }

        if(definition.op == layered_op::BIOME && definition.table < 0) {
            msg::log_error("{}: biome source layer {} needs a table; the world is skipped", where, id);
            return false;
        }

        if(definition.op == layered_op::RIVER_MIX) {
            if(definition.parent2 < 0) {
                msg::log_error("{}: biome source layer {} needs a parent2; the world is skipped", where, id);
                return false;
            }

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

    if(stack.scale4 < 0 || stack.layers[static_cast<std::size_t>(stack.scale4)].scale != 4) {
        msg::log_error("{}: biome_source scale4 must name a layer at 1:4; the world is skipped", where);
        return false;
    }

    if(auto scale1_text = utils::parse_string(settings, "scale1")) {
        stack.scale1 = layered_find_layer(stack, scale1_text.value());

        if(stack.scale1 < 0 || stack.layers[static_cast<std::size_t>(stack.scale1)].scale != 1) {
            msg::log_error("{}: biome_source scale1 must name a layer at 1:1; the world is skipped", where);
            return false;
        }
    }

    return true;
}

static int layered_floor_div(int value, int divisor)
{
    auto quotient = value / divisor;
    auto remainder = value % divisor;

    if(remainder < 0) {
        quotient -= 1;
    }

    return quotient;
}

static std::uint64_t layered_mix(std::uint64_t value)
{
    value ^= value >> 30;
    value *= UINT64_C(0xBF58476D1CE4E5B9);
    value ^= value >> 27;
    value *= UINT64_C(0x94D049BB133111EB);
    value ^= value >> 31;

    return value;
}

static std::uint64_t layered_hash(std::uint64_t seed, std::uint64_t salt, int x, int z)
{
    auto value = seed ^ salt;
    value ^= static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) * UINT64_C(0x9E3779B97F4A7C15);
    value ^= static_cast<std::uint64_t>(static_cast<std::uint32_t>(z)) * UINT64_C(0xC2B2AE3D27D4EB4F);

    return layered_mix(value);
}

static std::uint64_t layered_step_seed(std::uint64_t seed, std::uint64_t salt)
{
    return seed * UINT64_C(6364136223846793005) + salt + UINT64_C(1442695040888963407);
}

static std::uint64_t layered_chunk_seed(std::uint64_t seed, int x, int z)
{
    return layered_hash(layered_step_seed(seed, UINT64_C(0x165667B19E3779F9)), UINT64_C(0), x, z);
}

static bool layered_is_ocean(std::int32_t value)
{
    return value == LAYERED_OCEAN || value == LAYERED_DEEP_OCEAN;
}

static std::int32_t layered_river_curve(std::int32_t value)
{
    // The vanilla river layer compares only the parity of the noise value
    if(value >= 2) {
        return 2 + (value & 1);
    }

    return value;
}

static std::size_t layered_index(const LayeredRect& rect, int x, int z)
{
    auto local_x = static_cast<std::size_t>(x - rect.x);
    auto local_z = static_cast<std::size_t>(z - rect.z);

    return local_z * static_cast<std::size_t>(rect.w) + local_x;
}

static std::size_t layered_parent_index(const LayeredRect& rect, int x, int z)
{
    return layered_index(rect, x, z);
}

static LayeredRect layered_zoom_parent(const LayeredRect& rect, int border)
{
    auto min_x = layered_floor_div(rect.x, 2);
    auto min_z = layered_floor_div(rect.z, 2);
    auto max_x = layered_floor_div(rect.x + rect.w - 1, 2) + border;
    auto max_z = layered_floor_div(rect.z + rect.h - 1, 2) + border;

    LayeredRect result;
    result.x = min_x;
    result.z = min_z;
    result.w = max_x - min_x + 1;
    result.h = max_z - min_z + 1;

    return result;
}

static float layered_unit_value(std::uint64_t value)
{
    return static_cast<float>(value >> 11) * (1.0f / 9007199254740992.0f);
}

static float layered_smoothstep(float value)
{
    return value * value * (3.0f - 2.0f * value);
}

static float layered_value_noise(std::uint64_t seed, std::uint64_t salt, int x, int z, int cell_size)
{
    auto x0 = layered_floor_div(x, cell_size);
    auto z0 = layered_floor_div(z, cell_size);
    auto x1 = x0 + 1;
    auto z1 = z0 + 1;
    auto fx = static_cast<float>(x - x0 * cell_size) / static_cast<float>(cell_size);
    auto fz = static_cast<float>(z - z0 * cell_size) / static_cast<float>(cell_size);
    auto sx = layered_smoothstep(fx);
    auto sz = layered_smoothstep(fz);
    auto v00 = layered_unit_value(layered_hash(seed, salt, x0, z0));
    auto v10 = layered_unit_value(layered_hash(seed, salt, x1, z0));
    auto v01 = layered_unit_value(layered_hash(seed, salt, x0, z1));
    auto v11 = layered_unit_value(layered_hash(seed, salt, x1, z1));
    auto top = v00 + (v10 - v00) * sx;
    auto bottom = v01 + (v11 - v01) * sx;

    return top + (bottom - top) * sz;
}

static std::int32_t layered_majority(std::int32_t a, std::int32_t b, std::int32_t c, std::int32_t d, std::uint64_t tie)
{
    std::array<std::int32_t, 4> values { a, b, c, d };
    auto best = values[0];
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

    if(best_count > 1) {
        return best;
    }

    return values[static_cast<std::size_t>(tie % values.size())];
}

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

    return layered_majority(corner, east, south, south_east, random);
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

static std::int32_t layered_nearest_biome(const LayeredRect& rect, const std::vector<std::int32_t>& values, int x, int z)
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

                    auto value = values[layered_index(rect, neighbour_x, neighbour_z)];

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
            auto index = layered_index(rect, x, z);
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

    out.resize(static_cast<std::size_t>(rect.w) * static_cast<std::size_t>(rect.h));

    if(layer.op == layered_op::CONTINENT) {
        for(auto z = rect.z; z < rect.z + rect.h; ++z) {
            for(auto x = rect.x; x < rect.x + rect.w; ++x) {
                auto value = layered_value_noise(seed, layer.salt, x, z, LAYERED_CONTINENT_CELL_SIZE);
                auto& cell = out[layered_index(rect, x, z)];

                if(value < LAYERED_OCEAN_THRESHOLD) {
                    cell = LAYERED_OCEAN;
                }
                else {
                    cell = LAYERED_LAND;
                }
            }
        }

        return;
    }

    if(layer.op == layered_op::VORONOI) {
        LayeredRect parent_rect;
        parent_rect.x = layered_floor_div(rect.x, 4) - 1;
        parent_rect.z = layered_floor_div(rect.z, 4) - 1;
        parent_rect.w = layered_floor_div(rect.x + rect.w - 1, 4) - parent_rect.x + 2;
        parent_rect.h = layered_floor_div(rect.z + rect.h - 1, 4) - parent_rect.z + 2;

        std::vector<std::int32_t> parent;
        layered_evaluate(stack, seed, layer.parent, parent_rect, parent);

        for(auto z = rect.z; z < rect.z + rect.h; ++z) {
            for(auto x = rect.x; x < rect.x + rect.w; ++x) {
                auto cell_x = layered_floor_div(x, 4);
                auto cell_z = layered_floor_div(z, 4);
                auto best_distance = std::numeric_limits<int>::max();
                auto best_hash = UINT64_MAX;
                auto best_value = parent[layered_parent_index(parent_rect, cell_x, cell_z)];

                for(auto dz = -1; dz <= 1; dz += 1) {
                    for(auto dx = -1; dx <= 1; dx += 1) {
                        auto candidate_x = cell_x + dx;
                        auto candidate_z = cell_z + dz;
                        auto hash = layered_hash(seed, layer.salt, candidate_x, candidate_z);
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

                        best_distance = distance;
                        best_hash = hash;
                        best_value = parent[layered_parent_index(parent_rect, candidate_x, candidate_z)];
                    }
                }

                auto index = layered_index(rect, x, z);

                out[index] = best_value;
            }
        }

        return;
    }

    LayeredRect parent_rect;

    if(layer.op == layered_op::BIOME_EDGE) {
        parent_rect.x = rect.x - LAYERED_EDGE_RADIUS;
        parent_rect.z = rect.z - LAYERED_EDGE_RADIUS;
        parent_rect.w = rect.w + LAYERED_EDGE_RADIUS * 2;
        parent_rect.h = rect.h + LAYERED_EDGE_RADIUS * 2;

        std::vector<std::int32_t> parent;
        layered_evaluate(stack, seed, layer.parent, parent_rect, parent);

        for(auto z = rect.z; z < rect.z + rect.h; ++z) {
            for(auto x = rect.x; x < rect.x + rect.w; ++x) {
                auto noise_x = layered_value_noise(seed, layer.salt, x, z, LAYERED_EDGE_NOISE_CELL);
                auto noise_z = layered_value_noise(seed, layer.salt ^ UINT64_C(0xD1B54A32D192ED03), x, z, LAYERED_EDGE_NOISE_CELL);
                auto offset_x = static_cast<int>((noise_x - 0.5f) * 2.0f * static_cast<float>(LAYERED_EDGE_RADIUS));
                auto offset_z = static_cast<int>((noise_z - 0.5f) * 2.0f * static_cast<float>(LAYERED_EDGE_RADIUS));
                auto index = layered_parent_index(parent_rect, x + offset_x, z + offset_z);

                out[layered_index(rect, x, z)] = parent[index];
            }
        }

        return;
    }

    auto deep_margin = 0;

    if(layer.op == layered_op::DEEP_OCEAN) {
        deep_margin = std::max(1, LAYERED_DEEP_SHELF_BLOCKS / layer.scale);
    }

    if(layered_is_zoom(layer.op)) {
        if(layer.op == layered_op::ZOOM) {
            parent_rect = layered_zoom_parent(rect, 0);
        }
        else {
            parent_rect = layered_zoom_parent(rect, 1);
        }
    }
    else {
        auto border = 1;

        if(deep_margin) {
            border = deep_margin;
        }

        parent_rect.x = rect.x - border;
        parent_rect.z = rect.z - border;
        parent_rect.w = rect.w + border * 2;
        parent_rect.h = rect.h + border * 2;
    }

    std::vector<std::int32_t> parent;
    layered_evaluate(stack, seed, layer.parent, parent_rect, parent);

    std::vector<std::int32_t> parent2;

    if(layer.op == layered_op::RIVER_MIX) {
        layered_evaluate(stack, seed, layer.parent2, parent_rect, parent2);
    }

    for(auto z = rect.z; z < rect.z + rect.h; ++z) {
        for(auto x = rect.x; x < rect.x + rect.w; ++x) {
            auto& cell = out[layered_index(rect, x, z)];

            if(layered_is_zoom(layer.op)) {
                auto parent_x = layered_floor_div(x, 2);
                auto parent_z = layered_floor_div(z, 2);
                auto index = layered_parent_index(parent_rect, parent_x, parent_z);

                if(layer.op == layered_op::ZOOM) {
                    cell = parent[index];
                    continue;
                }

                auto row = static_cast<std::size_t>(parent_rect.w);
                auto corner = parent[index];
                auto east = parent[index + 1];
                auto south = parent[index + row];
                auto south_east = parent[index + row + 1];
                auto random = layered_hash(seed, layer.salt, x, z);

                if(layer.op == layered_op::JITTERED_ZOOM) {
                    cell = layered_jittered_pick(corner, east, south, south_east, random, x, z);
                }
                else {
                    cell = layered_majority(corner, east, south, south_east, random);
                }

                continue;
            }

            auto center = parent[layered_parent_index(parent_rect, x, z)];

            if(layer.op == layered_op::ADD_ISLAND) {
                auto hash = layered_hash(seed, layer.salt, x, z);

                if(center == LAYERED_OCEAN && hash % 100 < LAYERED_ISLAND_PERCENT) {
                    cell = LAYERED_LAND;
                }
                else {
                    cell = center;
                }
            }
            else if(layer.op == layered_op::REMOVE_OCEAN) {
                if(center != LAYERED_OCEAN) {
                    cell = center;
                    continue;
                }

                auto land_neighbours = 0;

                for(auto dz = -1; dz <= 1; dz += 1) {
                    for(auto dx = -1; dx <= 1; dx += 1) {
                        if(dx == 0 && dz == 0) {
                            continue;
                        }

                        auto index = layered_parent_index(parent_rect, x + dx, z + dz);
                        auto neighbour = parent[index];

                        if(neighbour == LAYERED_LAND) {
                            land_neighbours += 1;
                        }
                    }
                }

                if(land_neighbours >= 4) {
                    cell = LAYERED_LAND;
                }
                else {
                    cell = LAYERED_OCEAN;
                }
            }
            else if(layer.op == layered_op::DEEP_OCEAN) {
                if(center != LAYERED_OCEAN) {
                    cell = center;
                    continue;
                }

                auto deep = true;

                for(auto dz = -deep_margin; dz <= deep_margin; dz += 1) {
                    for(auto dx = -deep_margin; dx <= deep_margin; dx += 1) {
                        if(dx == 0 && dz == 0) {
                            continue;
                        }

                        auto index = layered_parent_index(parent_rect, x + dx, z + dz);

                        if(!layered_is_ocean(parent[index])) {
                            deep = false;
                        }
                    }
                }

                cell = deep ? LAYERED_DEEP_OCEAN : LAYERED_OCEAN;
            }
            else if(layer.op == layered_op::BIOME) {
                if(center < LAYERED_LAND) {
                    cell = center;
                    continue;
                }

                auto& table = stack.tables[static_cast<std::size_t>(layer.table)];
                auto index = layered_hash(seed, layer.salt, x, z) % table.values.size();

                cell = static_cast<std::int32_t>(table.values[index]);
            }
            else if(layer.op == layered_op::SMOOTH) {
                std::array<std::int32_t, 9> values {};

                for(auto dz = -1; dz <= 1; dz += 1) {
                    for(auto dx = -1; dx <= 1; dx += 1) {
                        auto parent_index = layered_parent_index(parent_rect, x + dx, z + dz);
                        auto values_index = static_cast<std::size_t>((dz + 1) * 3 + dx + 1);
                        values[values_index] = parent[parent_index];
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
            else if(layer.op == layered_op::EXPAND) {
                auto expanded = 0;

                if(center) {
                    expanded = 1;
                }

                for(auto& offset : LAYERED_CROSS) {
                    auto index = layered_parent_index(parent_rect, x + offset.first, z + offset.second);

                    if(parent[index]) {
                        expanded = 1;
                    }
                }

                cell = expanded;
            }
            else if(layer.op == layered_op::SHORE) {
                if(center < LAYERED_LAND) {
                    cell = center;
                    continue;
                }

                auto coast = false;

                for(auto& offset : LAYERED_CROSS) {
                    auto index = layered_parent_index(parent_rect, x + offset.first, z + offset.second);
                    auto neighbour = parent[index];

                    if(neighbour < LAYERED_LAND) {
                        coast = true;
                    }
                }

                cell = coast ? LAYERED_BEACH : center;
            }
            else if(layer.op == layered_op::RIVER_INIT) {
                auto chunk_seed = layered_chunk_seed(seed ^ layer.salt, x, z);

                if(center >= LAYERED_LAND) {
                    cell = 2 + static_cast<std::int32_t>(chunk_seed % RIVER_INIT_RANGE);
                }
                else {
                    cell = 0;
                }
            }
            else if(layer.op == layered_op::RIVER) {
                if(center == 0) {
                    cell = 0;
                    continue;
                }

                auto curve = layered_river_curve(center);
                auto edge = false;

                for(auto& offset : LAYERED_CROSS) {
                    auto index = layered_parent_index(parent_rect, x + offset.first, z + offset.second);
                    auto neighbour = parent[index];

                    // The ocean is not a river source;
                    // otherwise every coast becomes a channel
                    if(neighbour == 0) {
                        continue;
                    }

                    if(layered_river_curve(neighbour) != curve) {
                        edge = true;
                    }
                }

                cell = edge ? 1 : 0;
            }
            else if(layer.op == layered_op::RIVER_MIX) {
                auto index = layered_parent_index(parent_rect, x, z);
                auto river = parent2[index];

                if(layered_is_ocean(center)) {
                    cell = center;
                }
                else if(river) {
                    cell = LAYERED_RIVER;
                }
                else {
                    cell = center;
                }
            }
            else {
                cell = center;
            }
        }
    }
}

template<>
std::shared_ptr<void> BiomeSource<LayeredBiomeSource>::create_state(ryml::ConstNodeRef settings, const WorldDefinition& definition,
    std::string_view where)
{
    auto state = std::make_shared<LayeredSourceState>();

    if(!layered_parse_stack(settings, state->stack, state->seed_salt, where)) {
        return nullptr;
    }

    return state;
}

template<>
void BiomeSource<LayeredBiomeSource>::fill(ServerWorld* world, const ChunkPosXZ& cpos, BiomeChunk& out)
{
    auto state = static_cast<LayeredSourceState*>(world->biome_source_state());

    assert(state);

    auto seed = world->seed;

    std::call_once(state->seed_once, [state, seed] {
        state->seed = seed ^ state->seed_salt;
    });

    auto origin_x = static_cast<int>(cpos.x()) * BIOME_CELL_SIZE - BIOME_CELL_BORDER;
    auto origin_z = static_cast<int>(cpos.y()) * BIOME_CELL_SIZE - BIOME_CELL_BORDER;
    LayeredRect cell_rect;
    cell_rect.x = origin_x;
    cell_rect.z = origin_z;
    cell_rect.w = BIOME_CELL_GRID;
    cell_rect.h = BIOME_CELL_GRID;

    std::vector<std::int32_t> cells;
    layered_evaluate(state->stack, state->seed, state->stack.scale4, cell_rect, cells);
    layered_repair_values(cell_rect, cells);

    for(std::size_t i = 0; i < cells.size(); ++i) {
        out.cells[i] = layered_biome_id(state->stack, cells[i]);
    }

    if(state->stack.scale1 >= 0) {
        LayeredRect block_rect;
        block_rect.x = static_cast<int>(cpos.x()) * static_cast<int>(constant::CHUNK_SIZE);
        block_rect.z = static_cast<int>(cpos.y()) * static_cast<int>(constant::CHUNK_SIZE);
        block_rect.w = static_cast<int>(constant::CHUNK_SIZE);
        block_rect.h = static_cast<int>(constant::CHUNK_SIZE);

        std::vector<std::int32_t> blocks;
        layered_evaluate(state->stack, state->seed, state->stack.scale1, block_rect, blocks);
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

void LayeredBiomeSource::register_source(void)
{
    biome_source_map::add<LayeredBiomeSource>("layered");
}
