#ifndef A5E0C71B_39A2_4D41_B6F8_2C9E4A7D3B10
#define A5E0C71B_39A2_4D41_B6F8_2C9E4A7D3B10

class ReadBuffer;

struct PagedFileInfo final {
    std::uint32_t magic;
    std::uint16_t format_version;
    std::uint16_t slot_count;
};

struct PagedFileSlot final {
    std::uint32_t version;
    std::uint32_t offset;
    std::uint32_t size;
    std::uint32_t uncompressed_size;
    std::uint64_t checksum;
    bool compressed;
};

class PagedFile final {
public:
    constexpr static std::size_t HEADER_SIZE = 32;
    constexpr static std::size_t TABLE_ENTRY_SIZE = 32;

    static std::expected<PagedFile, std::error_code> open(const std::filesystem::path& path, PagedFileInfo info);

    PagedFile(const PagedFile& other) = delete;
    PagedFile& operator=(const PagedFile& other) = delete;

    PagedFile(PagedFile&& other) = default;
    PagedFile& operator=(PagedFile&& other) = default;

    ~PagedFile(void) = default;

    constexpr std::size_t slot_count(void) const;
    constexpr const std::filesystem::path& path(void) const;

    bool dirty(void) const;
    constexpr bool recovered(void) const;

    void read(std::size_t slot, std::uint32_t& version, ReadBuffer& buffer, std::error_code& error) const;
    void write(std::size_t slot, std::uint32_t version, std::span<const std::byte> data, std::error_code& error);
    void erase(std::size_t slot, std::error_code& error);
    void flush(std::error_code& error);

private:
    struct Pending final {
        std::uint32_t version;
        std::uint32_t uncompressed_size;
        std::vector<std::byte> data;
        bool compressed;
    };

    PagedFile(std::filesystem::path path, PagedFileInfo info);

    void load(std::error_code& error);
    void store(std::error_code& error);

    void parse_image(void);
    void recover(void);

    std::filesystem::path m_path;
    PagedFileInfo m_info;
    std::vector<std::byte> m_image;
    vx::hash_map<std::uint32_t, PagedFileSlot> m_slots;
    vx::hash_map<std::uint32_t, Pending> m_pending;
    vx::hash_set<std::uint32_t> m_erased;
    bool m_recovered { false };
};

constexpr std::size_t PagedFile::slot_count(void) const
{
    return m_info.slot_count;
}

constexpr const std::filesystem::path& PagedFile::path(void) const
{
    return m_path;
}

constexpr bool PagedFile::recovered(void) const
{
    return m_recovered;
}

#endif /* A5E0C71B_39A2_4D41_B6F8_2C9E4A7D3B10 */
