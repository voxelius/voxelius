#include "server/pch.hh"

#include "server/world/biome_source_nearest.hh"

#include "core/utils/yaml.hh"

#include "shared/world/biome_registry.hh"

#include "server/utils/climate.hh"
#include "server/world/biome_source_map.hh"
#include "server/world/noise_cache_2d.hh"
#include "server/world/world.hh"

constexpr static int CLIMATE_SIZE = 100;
constexpr static float TARGET_SCALE = 1.0f / static_cast<float>(CLIMATE_SIZE - 1);
constexpr static std::size_t MAX_NUDGE_STEPS = 1000000;
constexpr static std::uint32_t NUDGE_SEED = UINT32_C(0xB10BEE5E);
constexpr static std::uint64_t SALT_BIOMES = UINT64_C(0xA54FF53A5F1D36F1);
constexpr static int TARGET_MIN = 0;
constexpr static int TARGET_MAX = 99;
constexpr static std::size_t AXIS_COUNT = 2;

struct Entry final {
    Identifier biome_name;
    std::vector<std::uint8_t> target;
    unsigned priority { 0 };
    float offset { 0.0f };
    biome_id_type biome { BIOME_ID_NULL };
};

struct NearestBiomeSourceState final {
    std::vector<Entry> entries;
    std::vector<float> weights;
    std::vector<std::string> axes;
    std::once_flag seed_once;

    std::unique_ptr<NoiseCache2D_4x4> temperature;
    std::unique_ptr<NoiseCache2D_4x4> humidity;
};

static fnl_state make_climate_state(std::mt19937_64& seeder, fnl_noise_type type, fnl_fractal_type fractal, float frequency, int octaves)
{
    auto state = fnlCreateState();
    state.seed = static_cast<int>(seeder() & 0x7FFFFFFF);
    state.noise_type = type;
    state.fractal_type = fractal;
    state.frequency = frequency;
    state.octaves = octaves;

    return state;
}

static std::string pack_pos(const std::vector<std::uint8_t>& pos)
{
    std::string key;
    key.reserve(pos.size());

    for(auto coordinate : pos) {
        key.push_back(static_cast<char>(coordinate));
    }

    return key;
}

static std::vector<std::vector<std::int8_t>> make_neighbour_dirs(std::size_t dims)
{
    auto total = std::size_t { 1 };

    for(std::size_t i = 0; i < dims; i += 1) {
        total *= 3;
    }

    std::vector<std::vector<std::int8_t>> dirs;
    dirs.reserve(total - 1);

    for(std::size_t n = 0; n < total; n += 1) {
        auto value = n;
        auto dir = std::vector<std::int8_t>(dims);
        auto nonzero = false;

        for(std::size_t d = 0; d < dims; d += 1) {
            auto digit = static_cast<int>(value % 3);
            value /= 3;

            auto coordinate = digit - 1;
            dir[dims - 1 - d] = static_cast<std::int8_t>(coordinate);
            nonzero = nonzero || coordinate;
        }

        if(nonzero) {
            dirs.push_back(std::move(dir));
        }
    }

    return dirs;
}

static bool nudge(vx::hash_map<std::string, biome_id_type>& occupied, std::vector<std::uint8_t>& pos, biome_id_type id,
    std::mt19937& random, const std::vector<std::vector<std::int8_t>>& dirs)
{
    auto key = pack_pos(pos);

    if(occupied.count(key) == 0) {
        occupied.emplace(std::move(key), id);
        return true;
    }

    std::uniform_int_distribution<std::size_t> dir_dist(0, dirs.size() - 1);
    auto direction = dirs.at(dir_dist(random));
    auto current = pos;

    for(std::size_t step = 0; step < MAX_NUDGE_STEPS; step += 1) {
        auto next = std::vector<std::uint8_t>(current.size());

        while(true) {
            auto in_bounds = true;

            for(std::size_t i = 0; i < current.size(); i += 1) {
                auto value = static_cast<int>(current[i]) + direction[i];

                if(value < 0 || value >= CLIMATE_SIZE) {
                    in_bounds = false;
                    break;
                }

                next[i] = static_cast<std::uint8_t>(value);
            }

            if(in_bounds) {
                break;
            }

            direction = dirs.at(dir_dist(random));
        }

        current = next;
        key = pack_pos(current);

        if(occupied.count(key) == 0) {
            occupied.emplace(std::move(key), id);
            pos = current;
            return true;
        }
    }

    return false;
}

static void finalize(NearestBiomeSourceState& state)
{
    std::stable_sort(state.entries.begin(), state.entries.end(), [](const Entry& a, const Entry& b) {
        return a.priority > b.priority;
    });

    auto dirs = make_neighbour_dirs(state.weights.size());

    std::mt19937 random;
    random.seed(NUDGE_SEED);

    vx::hash_map<std::string, biome_id_type> occupied;

    for(auto& entry : state.entries) {
        if(!nudge(occupied, entry.target, entry.biome, random, dirs)) {
            msg::log_warning("failed to place biome {} uniquely", entry.biome);
        }
    }
}

static bool is_known_axis(std::string_view name)
{
    return name == "temperature" || name == "humidity";
}

static bool is_namespaced_identifier(const Identifier& identifier)
{
    return identifier.is_valid() && !identifier.name_space().empty() && !identifier.value().empty();
}

static std::optional<std::vector<std::string>> parse_string_list(ryml::ConstNodeRef object, std::string_view where, const char* key)
{
    auto node = utils::find_child(object, key);

    if(node.invalid()) {
        return std::nullopt;
    }

    if(!node.is_seq()) {
        msg::log_warning("{}: {} must be an array", where, key);
        return std::nullopt;
    }

    std::vector<std::string> result;
    std::size_t index = 0;

    for(auto child : node.children()) {
        auto text = utils::parse_string(child);

        if(!text.has_value()) {
            msg::log_warning("{}: {}[{}] must be a string", where, key, index);
            return std::nullopt;
        }

        result.emplace_back(text.value());
        index += 1;
    }

    return result;
}

static std::optional<std::vector<float>> parse_number_list(ryml::ConstNodeRef object, std::string_view where, const char* key)
{
    auto node = utils::find_child(object, key);

    if(node.invalid()) {
        return std::nullopt;
    }

    if(!node.is_seq()) {
        msg::log_warning("{}: {} must be an array", where, key);
        return std::nullopt;
    }

    std::vector<float> result;
    std::size_t index = 0;

    for(auto child : node.children()) {
        auto number = utils::parse_arithmetic<double>(child);

        if(!number.has_value() || !std::isfinite(number.value())) {
            msg::log_warning("{}: {}[{}] must be a finite number", where, key, index);
            return std::nullopt;
        }

        result.push_back(static_cast<float>(number.value()));
        index += 1;
    }

    return result;
}

static std::optional<std::vector<std::uint8_t>> parse_target_list(ryml::ConstNodeRef object, std::string_view where)
{
    auto node = utils::find_child(object, "target");

    if(node.invalid() || !node.is_seq()) {
        return std::nullopt;
    }

    std::vector<std::uint8_t> result;
    std::size_t index = 0;

    for(auto child : node.children()) {
        auto integer = utils::parse_integer<long long>(child);

        if(!integer.has_value()) {
            msg::log_warning("{}: target[{}] must be an integer", where, index);
            return std::nullopt;
        }

        auto target = integer.value();

        if(target < TARGET_MIN || target > TARGET_MAX) {
            msg::log_warning("{}: target[{}] must be in range 0..99", where, index);
            return std::nullopt;
        }

        result.push_back(static_cast<std::uint8_t>(target));
        index += 1;
    }

    return result;
}

static biome_id_type select(const NearestBiomeSourceState& state, std::span<const float> sample)
{
    auto best_id = BIOME_ID_NULL;
    auto best_score = std::numeric_limits<float>::max();
    auto best_priority = 0U;

    for(const auto& entry : state.entries) {
        auto dist_squared = 0.0f;

        for(std::size_t i = 0; i < state.weights.size(); i += 1) {
            auto target = static_cast<float>(entry.target[i]) * TARGET_SCALE;
            auto delta = sample[i] - target;
            delta *= state.weights[i];

            dist_squared += delta * delta;
        }

        auto score = dist_squared + entry.offset;

        if(score < best_score || (score == best_score && entry.priority > best_priority)) {
            best_score = score;
            best_priority = entry.priority;
            best_id = entry.biome;
        }
    }

    return best_id;
}

static std::array<float, AXIS_COUNT> sample_climate(const NearestBiomeSourceState& state, const BlockPosXZ& pos)
{
    std::array<float, AXIS_COUNT> values {};

    auto temperature = utils::normalize_01(state.temperature->get_slow(pos));
    auto humidity = utils::normalize_01(state.humidity->get_slow(pos));

    for(std::size_t i = 0; i < state.axes.size(); i += 1) {
        if(state.axes[i] == "temperature") {
            values[i] = temperature;
        }
        else {
            values[i] = humidity;
        }
    }

    return values;
}

template<>
std::shared_ptr<void> BiomeSource<NearestBiomeSource>::create_state(ryml::ConstNodeRef settings,
    [[maybe_unused]] const WorldDefinition& definition, std::string_view where)
{
    auto axes = parse_string_list(settings, where, "axes");
    auto weights = parse_number_list(settings, where, "weights");

    if(!axes.has_value() || !weights.has_value()) {
        msg::log_error("{}: a nearest biome source needs axes and weights; the world is skipped", where);
        return nullptr;
    }

    if(axes->empty() || axes->size() > AXIS_COUNT) {
        msg::log_error("{}: a nearest biome source needs one or two axes; the world is skipped", where);
        return nullptr;
    }

    if(axes->size() != weights->size()) {
        msg::log_error("{}: axes and weights must have the same length; the world is skipped", where);
        return nullptr;
    }

    for(std::size_t i = 0; i < axes->size(); i += 1) {
        if(!is_known_axis(axes->at(i))) {
            msg::log_error("{}: unknown biome axis {}; the world is skipped", where, axes->at(i));
            return nullptr;
        }

        for(std::size_t j = 0; j < i; j += 1) {
            if(axes->at(i) == axes->at(j)) {
                msg::log_error("{}: the {} biome axis is repeated; the world is skipped", where, axes->at(i));
                return nullptr;
            }
        }
    }

    auto entries = utils::find_child(settings, "entries");

    if(entries.invalid() || !entries.is_seq()) {
        msg::log_error("{}: a nearest biome source needs entries; the world is skipped", where);
        return nullptr;
    }

    auto state = std::make_shared<NearestBiomeSourceState>();
    state->axes = std::move(axes.value());
    state->weights = std::move(weights.value());

    std::size_t index = 0;

    for(auto entry_object : entries.children()) {
        auto entry_where = std::format("{}.entries[{}]", where, index);

        if(!entry_object.is_map()) {
            msg::log_warning("{}: the entry must be an object", entry_where);
            index += 1;
            continue;
        }

        auto biome_text = utils::parse_string(utils::find_child(entry_object, "biome"));

        if(!biome_text.has_value()) {
            msg::log_warning("{}: biome must be a string", entry_where);
            index += 1;
            continue;
        }

        auto biome_name = Identifier::from_string(biome_text.value());

        if(!is_namespaced_identifier(biome_name)) {
            msg::log_warning("{}: biome must be a namespaced identifier", entry_where);
            index += 1;
            continue;
        }

        auto target = parse_target_list(entry_object, entry_where);

        if(!target.has_value() || target->size() != state->weights.size()) {
            msg::log_warning("{}: target must hold one value per axis", entry_where);
            index += 1;
            continue;
        }

        auto biome = biome_registry::find(biome_name);

        if(biome == BIOME_ID_NULL) {
            msg::log_warning("{}: unknown biome {}", entry_where, biome_name.full_string());
            index += 1;
            continue;
        }

        Entry entry {};
        entry.biome_name = biome_name;
        entry.target = std::move(target.value());
        entry.biome = biome;

        if(auto priority = utils::parse_integer<long long>(utils::find_child(entry_object, "priority"))) {
            if(priority.value() >= 0) {
                entry.priority = static_cast<unsigned>(priority.value());
            }
        }

        if(auto offset = utils::parse_arithmetic<double>(utils::find_child(entry_object, "offset"))) {
            entry.offset = static_cast<float>(offset.value());
        }

        state->entries.push_back(std::move(entry));
        index += 1;
    }

    if(state->entries.empty()) {
        msg::log_error("{}: a nearest biome source has no usable entries; the world is skipped", where);
        return nullptr;
    }

    finalize(*state);

    return state;
}

template<>
void BiomeSource<NearestBiomeSource>::fill(ServerWorld* world, const ChunkPosXZ& cpos, BiomeChunk& out)
{
    auto state = static_cast<NearestBiomeSourceState*>(world->biome_source_state());

    assert(state);

    auto seed = world->seed;

    std::call_once(state->seed_once, [state, seed] {
        std::mt19937_64 seeder(seed ^ SALT_BIOMES);

        [[maybe_unused]] auto continent = make_climate_state(seeder, FNL_NOISE_OPENSIMPLEX2S, FNL_FRACTAL_FBM, 0.0034f, 4);
        [[maybe_unused]] auto erosion = make_climate_state(seeder, FNL_NOISE_OPENSIMPLEX2S, FNL_FRACTAL_FBM, 0.0027f, 3);
        [[maybe_unused]] auto region = make_climate_state(seeder, FNL_NOISE_OPENSIMPLEX2S, FNL_FRACTAL_FBM, 0.0012f, 2);
        [[maybe_unused]] auto ridge = make_climate_state(seeder, FNL_NOISE_OPENSIMPLEX2, FNL_FRACTAL_RIDGED, 0.0046f, 4);
        [[maybe_unused]] auto river = make_climate_state(seeder, FNL_NOISE_OPENSIMPLEX2S, FNL_FRACTAL_FBM, 0.0013f, 3);

        state->temperature = std::make_unique<NoiseCache2D_4x4>(make_climate_state(seeder, FNL_NOISE_OPENSIMPLEX2S, FNL_FRACTAL_FBM,
            0.00042f, 3));
        state->humidity = std::make_unique<NoiseCache2D_4x4>(make_climate_state(seeder, FNL_NOISE_OPENSIMPLEX2S, FNL_FRACTAL_FBM, 0.00058f,
            3));
    });

    constexpr auto chunk_size = static_cast<int>(constant::CHUNK_SIZE);
    constexpr auto max_cell = BIOME_CELL_GRID - BIOME_CELL_BORDER - 1;

    auto origin_x = cpos.x() * static_cast<ChunkPosXZ::value_type>(constant::CHUNK_SIZE);
    auto origin_z = cpos.y() * static_cast<ChunkPosXZ::value_type>(constant::CHUNK_SIZE);
    auto axis_count = state->axes.size();

    for(auto lz = 0; lz < chunk_size; lz += 1) {
        for(auto lx = 0; lx < chunk_size; lx += 1) {
            auto block_x = origin_x + static_cast<BlockPos::value_type>(lx);
            auto block_z = origin_z + static_cast<BlockPos::value_type>(lz);
            auto values = sample_climate(*state, BlockPosXZ(block_x, block_z));
            auto sample = std::span<const float>(values.data(), axis_count);
            auto index = static_cast<std::size_t>(lz * chunk_size + lx);

            out.blocks[index] = select(*state, sample);
        }
    }

    for(auto cell_z = -BIOME_CELL_BORDER; cell_z <= max_cell; cell_z += 1) {
        for(auto cell_x = -BIOME_CELL_BORDER; cell_x <= max_cell; cell_x += 1) {
            auto block_x = origin_x + static_cast<BlockPos::value_type>(cell_x * BIOME_CELL_SIZE);
            auto block_z = origin_z + static_cast<BlockPos::value_type>(cell_z * BIOME_CELL_SIZE);
            auto values = sample_climate(*state, BlockPosXZ(block_x, block_z));
            auto sample = std::span<const float>(values.data(), axis_count);
            auto index_x = static_cast<std::size_t>(cell_x + BIOME_CELL_BORDER);
            auto index_z = static_cast<std::size_t>(cell_z + BIOME_CELL_BORDER);
            auto cell_index = index_z * BIOME_CELL_GRID + index_x;

            out.cells[cell_index] = select(*state, sample);
        }
    }
}

void NearestBiomeSource::register_source(void)
{
    biome_source_map::add<NearestBiomeSource>("nearest");
}
