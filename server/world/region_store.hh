#ifndef C9D3B6F0_27A4_84C1_583E_9B60F2D4A1C7
#define C9D3B6F0_27A4_84C1_583E_9B60F2D4A1C7

#include "core/paged_file.hh"

#include "server/utils/region.hh"

enum class region_kind {
    CHUNK,
    ENTITY,
    COLUMN,
};

struct RegionStoreInfo final {
    region_kind kind;
    std::uint32_t magic;
    std::uint16_t format_version;
    std::size_t max_open;
};

class RegionEntry final {
public:
    explicit RegionEntry(PagedFile file);

    std::mutex io_mutex; // Region files are written from the task pool and flushed from the main thread
    PagedFile file;
    std::atomic<std::chrono::steady_clock::time_point> last_used;
};

class RegionStore final {
public:
    explicit RegionStore(RegionStoreInfo info);

    RegionStore(const RegionStore& other) = delete;
    RegionStore& operator=(const RegionStore& other) = delete;

    void read(const World* world, const ChunkPos& pos, std::uint32_t& version, ReadBuffer& buffer, std::error_code& error);
    void read(const World* world, const ChunkPosXZ& pos, std::uint32_t& version, ReadBuffer& buffer, std::error_code& error);

    void write(const World* world, const ChunkPos& pos, std::uint32_t version, std::span<const std::byte> data, std::error_code& error);
    void write(const World* world, const ChunkPosXZ& pos, std::uint32_t version, std::span<const std::byte> data, std::error_code& error);

    void flush(void);
    void evict_stale(void);
    void clear(void);

private:
    template<typename T>
    void read_entry(const World* world, const T& pos, std::uint32_t& version, ReadBuffer& buffer, std::error_code& error);

    template<typename T>
    void write_entry(const World* world, const T& pos, std::uint32_t version, std::span<const std::byte> data, std::error_code& error);

    std::shared_ptr<RegionEntry> find(const World* world, const RegionPos& region);
    std::shared_ptr<RegionEntry> get(const World* world, const RegionPos& region);

    std::filesystem::path region_path(const World* world, const RegionPos& region) const;
    void warn_once(const std::filesystem::path& path, std::string_view reason);

    RegionStoreInfo m_info;
    std::shared_mutex m_mutex;
    std::mutex m_warn_mutex;
    vx::hash_map<RegionKey, std::shared_ptr<RegionEntry>> m_cache;
    vx::hash_set<std::filesystem::path> m_warned;
};

#endif /* C9D3B6F0_27A4_84C1_583E_9B60F2D4A1C7 */
