#include "server/pch.hh"

#include "server/world/worldgen.hh"

#include "core/cvar/host.hh"
#include "core/identifier.hh"
#include "core/threading.hh"
#include "core/utils/crc64.hh"
#include "core/utils/physfs.hh"

#include "shared/constant.hh"
#include "shared/globals.hh"
#include "shared/world/biome_map.hh"
#include "shared/world/biome_registry.hh"
#include "shared/world/biome_slice.hh"
#include "shared/world/block_storage.hh"
#include "shared/world/chunk.hh"
#include "shared/world/world.hh"

#include "server/net/sessions.hh"
#include "server/universe.hh"
#include "server/utils/column.hh"
#include "server/world/generator_map.hh"
#include "server/world/world.hh"

class WorldgenTask final : public Task {
public:
    WorldgenTask(std::shared_ptr<World> world, const ChunkPos& pos);
    virtual ~WorldgenTask(void) override;
    virtual void process(void) override;
    virtual void finalize(void) override;

private:
    std::shared_ptr<World> m_world;
    BlockStorage m_blocks;
    std::unique_ptr<BiomeSlice> m_biomes;
    ChunkPos m_pos;
};

static vx::hash_map<const World*, vx::hash_set<ChunkPos>> s_pending;

template<typename T>
static bool parse_probe_arg(std::string_view text, T& value)
{
    auto begin = text.data();
    auto end = begin + text.size();
    auto [ptr, error] = std::from_chars(begin, end, value);
    return error == std::errc() && ptr == end;
}

static cvar::status cmd_worldgen_probe(const cvar::Context&, std::span<const std::string_view> args)
{
    if(args.size() < 4) {
        msg::log_warning("usage: worldgen_probe <world> <cx> <cz> <count>");
        return cvar::status::ARGUMENT;
    }

    auto world = universe::find(args[0]);

    if(world == nullptr) {
        msg::log_warning("worldgen_probe: unknown world {}", args[0]);
        return cvar::status::ARGUMENT;
    }

    auto cell_x = 0;
    auto cell_z = 0;
    auto count = 0;
    auto parsed = parse_probe_arg(args[1], cell_x);

    parsed = parse_probe_arg(args[2], cell_z) && parsed;
    parsed = parse_probe_arg(args[3], count) && parsed;

    if(!parsed || count <= 0 || count > 64) {
        msg::log_warning("worldgen_probe: invalid coordinates or count");
        return cvar::status::ARGUMENT;
    }

    auto generator = world->generator();

    if(generator == nullptr) {
        msg::log_warning("worldgen_probe: the world has no generator");
        return cvar::status::ARGUMENT;
    }

    auto& definition = world->definition();
    auto min_section = definition.min_y >> constant::CHUNK_SIZE_LOG2;
    auto max_section = definition.max_y >> constant::CHUNK_SIZE_LOG2;

    auto biome_hash = std::uint64_t { 0 };
    auto cell_hash = std::uint64_t { 0 };
    auto column_hash = std::uint64_t { 0 };
    auto block_hash = std::uint64_t { 0 };

    std::vector<block_id_type> flat(constant::CHUNK_VOLUME);

    for(auto index = 0; index < count; index += 1) {
        auto chunk_x = static_cast<ChunkPos::value_type>(cell_x + index);
        auto chunk_z = static_cast<ChunkPos::value_type>(cell_z);
        auto cpos_xz = ChunkPosXZ(chunk_x, chunk_z);

        auto chunk = world->sample_biomes(cpos_xz);
        auto& biomes = chunk->blocks;

        auto data = utils::column_probe(world.get(), cpos_xz);
        auto& columns = data->columns;

        biome_hash = utils::crc64(std::span<const biome_id_type>(biomes), biome_hash);
        cell_hash = utils::crc64(std::span<const biome_id_type>(chunk->cells), cell_hash);
        column_hash = utils::crc64(std::span<const Column>(columns), column_hash);

        for(auto section = min_section; section <= max_section; section += 1) {
            auto section_pos = static_cast<ChunkPos::value_type>(section);
            auto cpos = ChunkPos(chunk_x, section_pos, chunk_z);

            BlockStorage blocks;
            blocks.fill(BLOCK_ID_NULL);

            if(!generator->generate_blocks(world.get(), cpos, blocks)) {
                continue;
            }

            world->commit_placements(blocks, cpos);
            blocks.flatten(std::span<block_id_type>(flat));
            block_hash = utils::crc64(std::span<const block_id_type>(flat), block_hash);
        }
    }

    msg::log_info("worldgen_probe world={} chunks={} biomes={:016X} cells={:016X} columns={:016X} blocks={:016X}", args[0], count,
        biome_hash, cell_hash, column_hash, block_hash);

    return cvar::status::OK;
}

constexpr static int WORLDGEN_FIND_STEP = 8;
constexpr static int WORLDGEN_FIND_RADIUS = 256;
constexpr static int WORLDGEN_FIND_LIMIT = 1024;

struct WorldgenBiomePosition final {
    BlockPosXZ position;
    int distance { 0 };
};

static std::optional<WorldgenBiomePosition> worldgen_find_biome(ServerWorld* world, biome_id_type target, int radius)
{
    auto spawn = world->definition().spawn;
    auto center_x = static_cast<int>(spawn.x() >> constant::CHUNK_SIZE_LOG2);
    auto center_z = static_cast<int>(spawn.z() >> constant::CHUNK_SIZE_LOG2);
    auto best = std::optional<WorldgenBiomePosition>();
    auto best_distance = radius + WORLDGEN_FIND_STEP;

    for(auto dz = -radius; dz <= radius; dz += WORLDGEN_FIND_STEP) {
        for(auto dx = -radius; dx <= radius; dx += WORLDGEN_FIND_STEP) {
            auto distance = std::max(std::abs(dx), std::abs(dz));

            if(distance >= best_distance) {
                continue;
            }

            auto chunk_x = center_x + dx;
            auto chunk_z = center_z + dz;
            auto position = BlockPosXZ(chunk_x * constant::CHUNK_SIZE + constant::CHUNK_SIZE / 2,
                chunk_z * constant::CHUNK_SIZE + constant::CHUNK_SIZE / 2);

            if(world->biome_at(position) != target) {
                continue;
            }

            best = WorldgenBiomePosition { position, distance };
            best_distance = distance;
        }
    }

    return best;
}

static std::optional<biome_id_type> worldgen_parse_biome(std::string_view name)
{
    auto identifier = Identifier::from_string(name);
    auto biome = biome_registry::find(identifier);

    if(biome == BIOME_ID_NULL) {
        return std::nullopt;
    }

    return biome;
}

static std::optional<int> worldgen_parse_radius(std::span<const std::string_view> args, std::size_t index)
{
    if(args.size() <= index) {
        return WORLDGEN_FIND_RADIUS;
    }

    auto radius = 0;

    if(!parse_probe_arg(args[index], radius) || radius <= 0 || radius > WORLDGEN_FIND_LIMIT) {
        return std::nullopt;
    }

    return radius;
}

static cvar::status cmd_worldgen_find(const cvar::Context&, std::span<const std::string_view> args)
{
    if(args.size() < 2) {
        msg::log_warning("usage: worldgen_find <world> <biome> [radius]");
        return cvar::status::ARGUMENT;
    }

    auto world = universe::find(args[0]);

    if(world == nullptr) {
        msg::log_warning("worldgen_find: unknown world {}", args[0]);
        return cvar::status::ARGUMENT;
    }

    auto biome = worldgen_parse_biome(args[1]);

    if(!biome.has_value()) {
        msg::log_warning("worldgen_find: unknown biome {}", args[1]);
        return cvar::status::ARGUMENT;
    }

    auto radius = worldgen_parse_radius(args, 2);

    if(!radius.has_value()) {
        msg::log_warning("worldgen_find: invalid radius");
        return cvar::status::ARGUMENT;
    }

    auto found = worldgen_find_biome(world.get(), biome.value(), radius.value());

    if(!found.has_value()) {
        msg::log_info("worldgen_find: no {} within {} chunks", args[1], radius.value());
        return cvar::status::OK;
    }

    auto column = utils::column_probe_slow(world.get(), found->position);
    msg::log_info("worldgen_find: {} at block x={} z={} surface={} liquid={} distance={}", args[1], found->position.x(),
        found->position.y(), column.surface_y, column.liquid_y, found->distance);

    return cvar::status::OK;
}

static cvar::status cmd_worldgen_tp(const cvar::Context& ctx, std::span<const std::string_view> args)
{
    if(args.size() < 2) {
        msg::log_warning("usage: worldgen_tp <world> <biome> [radius]");
        return cvar::status::ARGUMENT;
    }

    if(!ctx.client_id) {
        msg::log_warning("worldgen_tp: this command needs a player");
        return cvar::status::ARGUMENT;
    }

    auto session = sessions::find(*ctx.client_id);

    if(session == nullptr) {
        msg::log_warning("worldgen_tp: the session is not available");
        return cvar::status::ARGUMENT;
    }

    auto world = universe::find(args[0]);

    if(world == nullptr) {
        msg::log_warning("worldgen_tp: unknown world {}", args[0]);
        return cvar::status::ARGUMENT;
    }

    auto biome = worldgen_parse_biome(args[1]);

    if(!biome.has_value()) {
        msg::log_warning("worldgen_tp: unknown biome {}", args[1]);
        return cvar::status::ARGUMENT;
    }

    auto radius = worldgen_parse_radius(args, 2);

    if(!radius.has_value()) {
        msg::log_warning("worldgen_tp: invalid radius");
        return cvar::status::ARGUMENT;
    }

    auto found = worldgen_find_biome(world.get(), biome.value(), radius.value());

    if(!found.has_value()) {
        msg::log_warning("worldgen_tp: no {} within {} chunks", args[1], radius.value());
        return cvar::status::UNKNOWN;
    }

    auto xz = found->position;
    auto column = utils::column_probe_slow(world.get(), xz);
    auto y = column.surface_y;

    if(column.liquid_y != Column::UNSET) {
        y = column.liquid_y;
    }

    y = std::clamp(y + 2, world->definition().min_y, world->definition().max_y);
    auto destination = BlockPos(xz.x(), y, xz.y());

    if(!sessions::transfer(session, world, destination)) {
        msg::log_warning("worldgen_tp: failed to transfer the session");
        return cvar::status::UNKNOWN;
    }

    msg::log_info("worldgen_tp: {} at {},{},{}", args[1], destination.x(), destination.y(), destination.z());

    return cvar::status::OK;
}

static cvar::status cmd_worldgen_holes(const cvar::Context&, std::span<const std::string_view> args)
{
    if(args.size() < 4) {
        msg::log_warning("usage: worldgen_holes <world> <cx> <cz> <radius>");
        return cvar::status::ARGUMENT;
    }

    auto world = universe::find(args[0]);

    if(world == nullptr) {
        msg::log_warning("worldgen_holes: unknown world {}", args[0]);
        return cvar::status::ARGUMENT;
    }

    auto center_x = 0;
    auto center_z = 0;
    auto radius = 0;
    auto parsed = parse_probe_arg(args[1], center_x);

    parsed = parse_probe_arg(args[2], center_z) && parsed;
    parsed = parse_probe_arg(args[3], radius) && parsed;

    if(!parsed || radius <= 0 || radius > 128) {
        msg::log_warning("worldgen_holes: invalid coordinates or radius");
        return cvar::status::ARGUMENT;
    }

    auto generator = world->generator();

    if(generator == nullptr) {
        msg::log_warning("worldgen_holes: the world has no generator");
        return cvar::status::ARGUMENT;
    }

    auto& definition = world->definition();
    auto min_section = definition.min_y >> constant::CHUNK_SIZE_LOG2;
    auto max_section = definition.max_y >> constant::CHUNK_SIZE_LOG2;
    auto section_count = static_cast<std::size_t>(max_section - min_section + 1);
    auto holes = 0;
    auto reported = 0;

    for(auto dz = -radius; dz <= radius; dz += 1) {
        for(auto dx = -radius; dx <= radius; dx += 1) {
            auto cpos_xz = ChunkPosXZ(static_cast<ChunkPosXZ::value_type>(center_x + dx),
                static_cast<ChunkPosXZ::value_type>(center_z + dz));
            auto data = utils::column_probe(world.get(), cpos_xz);
            auto& columns = data->columns;
            std::vector<bool> needed(section_count, false);

            for(std::size_t i = 0; i < constant::CHUNK_AREA; ++i) {
                auto surface = columns[i].surface_y;

                if(surface == Column::UNSET) {
                    continue;
                }

                auto section_index = static_cast<std::size_t>((surface >> constant::CHUNK_SIZE_LOG2) - min_section);
                needed[section_index] = true;
            }

            for(std::size_t section_index = 0; section_index < section_count; ++section_index) {
                if(!needed[section_index]) {
                    continue;
                }

                auto section = static_cast<ChunkPos::value_type>(min_section + static_cast<ChunkPos::value_type>(section_index));
                auto cpos = ChunkPos(static_cast<ChunkPos::value_type>(center_x + dx), section,
                    static_cast<ChunkPos::value_type>(center_z + dz));
                BlockStorage blocks;
                blocks.fill(BLOCK_ID_NULL);

                if(!generator->generate_blocks(world.get(), cpos, blocks)) {
                    continue;
                }

                world->commit_placements(blocks, cpos);

                for(auto lz = 0; lz < static_cast<int>(constant::CHUNK_SIZE); lz += 1) {
                    for(auto lx = 0; lx < static_cast<int>(constant::CHUNK_SIZE); lx += 1) {
                        auto column_index = static_cast<std::size_t>(lz) * constant::CHUNK_SIZE + static_cast<std::size_t>(lx);
                        auto surface = columns[column_index].surface_y;

                        if(surface == Column::UNSET) {
                            continue;
                        }

                        auto surface_section = (surface >> constant::CHUNK_SIZE_LOG2) - min_section;

                        if(surface_section != static_cast<ChunkPos::value_type>(section_index)) {
                            continue;
                        }

                        auto local_surface = static_cast<int>(surface) - section * static_cast<int>(constant::CHUNK_SIZE);

                        for(auto ly = 0; ly <= local_surface; ly += 1) {
                            auto pos = LocalPos(static_cast<LocalPos::value_type>(lx), static_cast<LocalPos::value_type>(ly),
                                static_cast<LocalPos::value_type>(lz));

                            if(blocks.get(pos) == BLOCK_ID_NULL) {
                                holes += 1;

                                if(reported < 16) {
                                    msg::log_info("worldgen_holes: hole at {},{} y={}",
                                        static_cast<int>(center_x + dx) * static_cast<int>(constant::CHUNK_SIZE) + lx,
                                        static_cast<int>(center_z + dz) * static_cast<int>(constant::CHUNK_SIZE) + lz,
                                        static_cast<int>(section) * static_cast<int>(constant::CHUNK_SIZE) + ly);
                                    reported += 1;
                                }

                                break;
                            }
                        }
                    }
                }
            }
        }
    }

    msg::log_info("worldgen_holes: radius={} holes={}", radius, holes);

    return cvar::status::OK;
}

static void worldgen_map_color(biome_id_type biome, std::span<unsigned char, 3> color)
{
    auto hash = utils::crc64(std::span<const biome_id_type>(&biome, 1));

    color[0] = static_cast<unsigned char>(64 + hash % 160);
    color[1] = static_cast<unsigned char>(64 + (hash >> 8) % 160);
    color[2] = static_cast<unsigned char>(64 + (hash >> 16) % 160);
}

static cvar::status cmd_worldgen_map(const cvar::Context&, std::span<const std::string_view> args)
{
    if(args.size() < 5) {
        msg::log_warning("usage: worldgen_map <world> <cx> <cz> <chunks> <out.ppm> [sea_level] [scale]");
        return cvar::status::ARGUMENT;
    }

    auto world = universe::find(args[0]);

    if(world == nullptr) {
        msg::log_warning("worldgen_map: unknown world {}", args[0]);
        return cvar::status::ARGUMENT;
    }

    auto chunk_x = 0;
    auto chunk_z = 0;
    auto chunks = 0;
    auto parsed = parse_probe_arg(args[1], chunk_x);

    parsed = parse_probe_arg(args[2], chunk_z) && parsed;
    parsed = parse_probe_arg(args[3], chunks) && parsed;

    if(!parsed || chunks <= 0 || chunks > 256) {
        msg::log_warning("worldgen_map: invalid coordinates or chunk count");
        return cvar::status::ARGUMENT;
    }

    auto sea_level = 0;
    auto water_overlay = args.size() >= 6;

    if(water_overlay && !parse_probe_arg(args[5], sea_level)) {
        msg::log_warning("worldgen_map: invalid sea level");
        return cvar::status::ARGUMENT;
    }

    auto map_scale = 4;

    if(args.size() >= 7 && !parse_probe_arg(args[6], map_scale)) {
        msg::log_warning("worldgen_map: invalid map scale");
        return cvar::status::ARGUMENT;
    }

    if(map_scale != 1 && map_scale != 4) {
        msg::log_warning("worldgen_map: map scale must be 1 or 4");
        return cvar::status::ARGUMENT;
    }

    if(map_scale == 1 && chunks > 64) {
        msg::log_warning("worldgen_map: 1:1 maps are limited to 64 chunks");
        return cvar::status::ARGUMENT;
    }

    auto generator = world->generator();

    if(water_overlay && generator == nullptr) {
        msg::log_warning("worldgen_map: the water overlay needs a generator");
        return cvar::status::ARGUMENT;
    }

    auto pixels_per_chunk = static_cast<int>(constant::CHUNK_SIZE) / BIOME_CELL_SIZE;

    if(map_scale == 1) {
        pixels_per_chunk = static_cast<int>(constant::CHUNK_SIZE);
    }

    auto size = chunks * pixels_per_chunk;
    auto pixels = std::string(static_cast<std::size_t>(size) * static_cast<std::size_t>(size) * 3, '\0');
    auto unique = vx::hash_set<biome_id_type>();
    std::array<unsigned char, 3> water_color { 32, 88, 176 };

    for(auto z = 0; z < chunks; ++z) {
        for(auto x = 0; x < chunks; ++x) {
            auto cpos_xz = ChunkPosXZ(static_cast<ChunkPosXZ::value_type>(chunk_x + x), static_cast<ChunkPosXZ::value_type>(chunk_z + z));
            auto chunk = world->sample_biomes(cpos_xz);
            std::shared_ptr<const ColumnData> data;
            const ColumnSlice* columns = nullptr;

            if(water_overlay) {
                data = utils::column_probe(world.get(), cpos_xz);
                columns = &data->columns;
            }

            for(auto lz = 0; lz < pixels_per_chunk; lz += 1) {
                for(auto lx = 0; lx < pixels_per_chunk; lx += 1) {
                    auto biome = BIOME_ID_NULL;
                    auto block_x = lx;

                    if(map_scale == 4) {
                        auto cell_x = BIOME_CELL_BORDER + lx;
                        auto cell_z = BIOME_CELL_BORDER + lz;
                        auto cell_index = static_cast<std::size_t>(cell_z) * BIOME_CELL_GRID + static_cast<std::size_t>(cell_x);
                        biome = chunk->cells[cell_index];
                        block_x = lx * BIOME_CELL_SIZE + BIOME_CELL_SIZE / 2;
                    }
                    else {
                        auto block_index = static_cast<std::size_t>(lz) * constant::CHUNK_SIZE + static_cast<std::size_t>(lx);
                        biome = chunk->blocks[block_index];
                    }

                    auto block_z = lz;

                    if(map_scale == 4) {
                        block_z = lz * BIOME_CELL_SIZE + BIOME_CELL_SIZE / 2;
                    }

                    std::array<unsigned char, 3> color {};
                    worldgen_map_color(biome, color);
                    unique.emplace(biome);

                    if(water_overlay) {
                        auto column_index = static_cast<std::size_t>(block_z) * constant::CHUNK_SIZE + static_cast<std::size_t>(block_x);
                        auto surface_y = (*columns)[column_index].surface_y;

                        if(surface_y != Column::UNSET && surface_y < sea_level) {
                            color = water_color;
                        }
                    }

                    auto pixel_x = x * pixels_per_chunk + lx;
                    auto pixel_z = z * pixels_per_chunk + lz;
                    auto pixel = static_cast<std::size_t>(pixel_z) * static_cast<std::size_t>(size) + static_cast<std::size_t>(pixel_x);
                    auto byte_index = pixel * 3;
                    pixels[byte_index + 0] = static_cast<char>(color[0]);
                    pixels[byte_index + 1] = static_cast<char>(color[1]);
                    pixels[byte_index + 2] = static_cast<char>(color[2]);
                }
            }
        }
    }

    auto header = std::format("P6\n{} {}\n255\n", size, size);
    header.append(pixels);
    auto written = utils::write_file(args[4], header);

    if(!written) {
        msg::log_warning("worldgen_map: unable to write {}", args[4]);
        return cvar::status::UNKNOWN;
    }

    auto hash = utils::crc64(std::span<const unsigned char>(reinterpret_cast<const unsigned char*>(header.data()), header.size()));
    auto names = std::vector<std::string>();

    for(auto biome : unique) {
        if(auto name = biome_registry::name_of(biome)) {
            names.push_back(std::string(name->full_string()));
        }
    }

    std::sort(names.begin(), names.end());

    auto name_list = std::string();

    for(const auto& name : names) {
        if(!name_list.empty()) {
            name_list += ",";
        }

        name_list += name;
    }

    msg::log_info("worldgen_map world={} chunks={} scale={} size={} biomes={} crc={:016X} names={} path={}", args[0], chunks, map_scale,
        size, unique.size(), hash, name_list, args[4]);

    return cvar::status::OK;
}

static cvar::status cmd_worldgen_cache(const cvar::Context&, std::span<const std::string_view> args)
{
    if(args.empty()) {
        msg::log_warning("usage: worldgen_cache <world>");
        return cvar::status::ARGUMENT;
    }

    auto world = universe::find(args[0]);

    if(world == nullptr) {
        msg::log_warning("worldgen_cache: unknown world {}", args[0]);
        return cvar::status::ARGUMENT;
    }

    auto sizes = world->cache_sizes();
    msg::log_info("worldgen_cache world={} columns={} biomes={} entropy={} scatter={} world_columns={}", args[0], sizes.columns,
        sizes.biomes, sizes.entropy, sizes.scatter, sizes.world_columns);

    return cvar::status::OK;
}

WorldgenTask::WorldgenTask(std::shared_ptr<World> world, const ChunkPos& pos) : m_world(std::move(world)), m_pos(pos)
{
    m_blocks.fill(BLOCK_ID_NULL);
}

WorldgenTask::~WorldgenTask(void)
{
    s_pending[m_world.get()].erase(m_pos);
}

void WorldgenTask::process(void)
{
    ZoneScopedN("worldgen::process");

    auto world = std::static_pointer_cast<ServerWorld>(m_world);
    auto generator = world->generator();

    if(generator == nullptr) {
        status.store(task_status::CANCELLED, std::memory_order_release);
        return;
    }

    auto cpos_xz = ChunkPosXZ(m_pos.x(), m_pos.z());
    auto chunk = world->sample_biomes(cpos_xz);
    auto biomes = std::make_unique<BiomeSlice>(chunk->blocks);

    if(!generator->generate_blocks(world.get(), m_pos, m_blocks)) {
        status.store(task_status::CANCELLED, std::memory_order_release);
        return;
    }

    world->commit_placements(m_blocks, m_pos);

    m_biomes = std::move(biomes);
}

void WorldgenTask::finalize(void)
{
    ZoneScopedN("worldgen::finalize");

    auto chunk = m_world->create_chunk(m_pos);
    chunk->set_blocks(std::move(m_blocks));

    if(m_biomes) {
        if(m_biomes->has_any()) {
            auto cpos_xz = ChunkPosXZ(m_pos.x(), m_pos.z());
            m_world->insert_biomes(cpos_xz, std::move(*m_biomes));
        }

        m_biomes.reset();
    }

    globals::dispatcher.trigger(ChunkUpdateEvent(m_world.get(), m_pos, chunk));
    globals::dispatcher.trigger(ChunkReadyEvent(m_world.get(), m_pos, chunk));
}

void worldgen::init(void)
{
    auto& worldgen_probe_binding = cvar::bind_cmd("worldgen_probe");
    worldgen_probe_binding.set_help("Dump a stable worldgen hash for a few chunks");
    worldgen_probe_binding.connect<&cmd_worldgen_probe>();

    auto& worldgen_holes_binding = cvar::bind_cmd("worldgen_holes");
    worldgen_holes_binding.set_help("Report terrain columns with air below the surface");
    worldgen_holes_binding.set_flags(FCVAR_RECALL | FCVAR_ADMIN);
    worldgen_holes_binding.connect<&cmd_worldgen_holes>();

    auto& worldgen_find_binding = cvar::bind_cmd("worldgen_find");
    worldgen_find_binding.set_help("Find a biome and print its block position");
    worldgen_find_binding.set_flags(FCVAR_RECALL | FCVAR_ADMIN);
    worldgen_find_binding.connect<&cmd_worldgen_find>();

    auto& worldgen_tp_binding = cvar::bind_cmd("worldgen_tp");
    worldgen_tp_binding.set_help("Teleport the player to a biome");
    worldgen_tp_binding.set_flags(FCVAR_RECALL | FCVAR_ADMIN);
    worldgen_tp_binding.connect<&cmd_worldgen_tp>();

    auto& worldgen_map_binding = cvar::bind_cmd("worldgen_map");
    worldgen_map_binding.set_help("Write a PPM map of biome cells");
    worldgen_map_binding.connect<&cmd_worldgen_map>();

    auto& worldgen_cache_binding = cvar::bind_cmd("worldgen_cache");
    worldgen_cache_binding.set_help("Report the sizes of the world generation caches");
    worldgen_cache_binding.set_flags(FCVAR_RECALL | FCVAR_ADMIN);
    worldgen_cache_binding.connect<&cmd_worldgen_cache>();
}

void worldgen::shutdown(void)
{
    // Pending generators still touch feature rules, noise caches and the column cache.
    // Drain them before any of that is destroyed, otherwise a worker can outlive the
    // teardown and keep feature handles alive (or use the destroyed state outright)
    threading::wait();
}

void worldgen::request(const std::shared_ptr<World>& world, const ChunkPos& pos)
{
    auto& pending = s_pending[world.get()];

    if(pending.contains(pos)) {
        return;
    }

    pending.emplace(pos);

    threading::submit<WorldgenTask>(world, pos);
}

bool worldgen::pending(World* world, const ChunkPos& pos)
{
    assert(world);
    return s_pending[world].contains(pos);
}
