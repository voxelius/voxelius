#include "server/pch.hh"

#include "server/world/region_store.hh"

#include "core/buffer.hh"

#include "shared/world/world.hh"

#include "server/constant.hh"

constexpr static std::size_t MAX_OPEN_REGIONS = 32;

static std::size_t slot_count_of(region_kind kind)
{
    if(region_kind::COLUMN == kind) {
        return constant::REGION_AREA;
    }

    return constant::REGION_VOLUME;
}

static void warn_flush_error(const PagedFile& file, const std::error_code& error)
{
    auto path = file.path().generic_string();
    msg::log_warning("{}: {}", path, error.message());
}

RegionEntry::RegionEntry(PagedFile file) : file(std::move(file))
{
    last_used.store(std::chrono::steady_clock::time_point {}, std::memory_order_relaxed);
}

RegionStore::RegionStore(region_kind kind, std::uint32_t magic) : m_kind(kind), m_magic(magic)
{
    // empty
}

template<typename T>
void RegionStore::read_entry(const World* world, const T& pos, std::uint32_t& version, ReadBuffer& buffer, std::error_code& error)
{
    error.clear();
    version = 0;

    auto region = utils::region_of(pos);
    auto entry = get(world, region);

    if(entry == nullptr) {
        error = std::make_error_code(std::errc::io_error);
        return;
    }

    auto slot = utils::region_slot(pos, region);

    std::scoped_lock io_lock(entry->io_mutex);
    entry->file.read(slot, version, buffer, error);
}

template<typename T>
void RegionStore::write_entry(const World* world, const T& pos, std::uint32_t version, std::span<const std::byte> data,
    std::error_code& error)
{
    error.clear();

    auto region = utils::region_of(pos);
    auto entry = get(world, region);

    if(entry == nullptr) {
        error = std::make_error_code(std::errc::io_error);
        return;
    }

    auto slot = utils::region_slot(pos, region);

    std::scoped_lock io_lock(entry->io_mutex);
    entry->file.write(slot, version, data, error);
}

void RegionStore::read(const World* world, const ChunkPos& pos, std::uint32_t& version, ReadBuffer& buffer, std::error_code& error)
{
    assert(m_kind != region_kind::COLUMN);
    read_entry(world, pos, version, buffer, error);
}

void RegionStore::read(const World* world, const ChunkPosXZ& pos, std::uint32_t& version, ReadBuffer& buffer, std::error_code& error)
{
    assert(m_kind == region_kind::COLUMN);
    read_entry(world, pos, version, buffer, error);
}

void RegionStore::write(const World* world, const ChunkPos& pos, std::uint32_t version, std::span<const std::byte> data,
    std::error_code& error)
{
    assert(m_kind != region_kind::COLUMN);
    write_entry(world, pos, version, data, error);
}

void RegionStore::write(const World* world, const ChunkPosXZ& pos, std::uint32_t version, std::span<const std::byte> data,
    std::error_code& error)
{
    assert(m_kind == region_kind::COLUMN);
    write_entry(world, pos, version, data, error);
}

std::shared_ptr<RegionEntry> RegionStore::find(const World* world, const RegionPos& region)
{
    RegionKey key {};
    key.world = world;
    key.pos = region;

    std::shared_lock lock(m_mutex);
    auto it = m_cache.find(key);

    if(it == m_cache.cend()) {
        return nullptr;
    }

    it->second->last_used.store(std::chrono::steady_clock::now(), std::memory_order_relaxed);
    return it->second;
}

std::shared_ptr<RegionEntry> RegionStore::get(const World* world, const RegionPos& region)
{
    if(auto entry = find(world, region)) {
        return entry;
    }

    RegionKey key {};
    key.world = world;
    key.pos = region;

    auto path = region_path(world, region);

    PagedFileInfo info {};
    info.magic = m_magic;
    info.format_version = constant::REGION_FORMAT_VERSION;
    info.slot_count = static_cast<std::uint16_t>(slot_count_of(m_kind));

    auto opened = PagedFile::open(path, std::move(info));

    if(!opened.has_value()) {
        warn_once(path, opened.error().message());
        return nullptr;
    }

    auto file = std::move(opened.value());

    std::unique_lock lock(m_mutex);

    // Another task may have opened the region while this one waited for the lock. Two files on one
    // region would give both instances their own copy, and the last flush would drop the other's data
    auto existing = m_cache.find(key);

    if(existing != m_cache.cend()) {
        return existing->second;
    }

    if(file.recovered()) {
        warn_once(path, "the header is unusable, the region is rebuilt");
    }

    auto entry = std::make_shared<RegionEntry>(std::move(file));
    entry->last_used.store(std::chrono::steady_clock::now(), std::memory_order_relaxed);
    m_cache.insert_or_assign(RegionKey(key), std::shared_ptr(entry));
    return entry;
}

void RegionStore::flush(void)
{
    std::vector<std::shared_ptr<RegionEntry>> entries;
    entries.reserve(m_cache.size());

    std::shared_lock lock(m_mutex);

    for(const auto& it : m_cache) {
        entries.push_back(it.second);
    }

    lock.unlock();

    for(const auto& entry : entries) {
        std::scoped_lock io_lock(entry->io_mutex);

        if(!entry->file.dirty()) {
            continue;
        }

        std::error_code error;
        entry->file.flush(error);

        if(error) {
            warn_flush_error(entry->file, error);
        }
    }
}

void RegionStore::evict_stale(void)
{
    std::unique_lock lock(m_mutex);

    if(m_cache.size() <= MAX_OPEN_REGIONS) {
        return;
    }

    std::vector<std::pair<RegionKey, std::shared_ptr<RegionEntry>>> entries;
    entries.reserve(m_cache.size());

    for(const auto& it : m_cache) {
        entries.emplace_back(it.first, it.second);
    }

    std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
        return a.second->last_used.load(std::memory_order_relaxed) < b.second->last_used.load(std::memory_order_relaxed);
    });

    for(const auto& [key, entry] : entries) {
        if(m_cache.size() <= MAX_OPEN_REGIONS) {
            break;
        }

        // Two references are the baseline of the snapshot below: this copy
        // and the cache itself. Anything above that means a task still uses it
        if(entry.use_count() > 2) {
            continue;
        }

        std::scoped_lock io_lock(entry->io_mutex);

        if(entry->file.dirty()) {
            std::error_code error;
            entry->file.flush(error);

            if(error) {
                warn_flush_error(entry->file, error);
                continue;
            }
        }

        m_cache.erase(key);
    }
}

void RegionStore::clear(void)
{
    std::unique_lock lock(m_mutex);
    m_cache.clear();
}

std::filesystem::path RegionStore::region_path(const World* world, const RegionPos& region) const
{
    auto ux = static_cast<std::uint32_t>(region.x());
    auto uy = static_cast<std::uint32_t>(region.y());
    auto uz = static_cast<std::uint32_t>(region.z());

    if(region_kind::COLUMN == m_kind) {
        auto name = std::format("R{:08X}{:08X}.zcol", ux, uz);
        return world->root() / constant::SLICES_SUBDIR / name;
    }

    if(region_kind::ENTITY == m_kind) {
        auto name = std::format("R{:08X}{:08X}{:08X}.zent", ux, uy, uz);
        return world->entity_dir() / name;
    }

    auto name = std::format("R{:08X}{:08X}{:08X}.zvox", ux, uy, uz);
    return world->chunk_dir() / name;
}

void RegionStore::warn_once(const std::filesystem::path& path, std::string_view reason)
{
    std::scoped_lock lock(m_warn_mutex);
    auto added = m_warned.insert(path).second;

    if(!added) {
        return;
    }

    msg::log_warning("{}: {}", path.generic_string(), reason);
}
