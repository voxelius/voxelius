#include "core/pch.hh"

#include "core/paged_file.hh"

#include "core/buffer.hh"
#include "core/utils/compression.hh"
#include "core/utils/crc64.hh"
#include "core/utils/filesystem.hh"

constexpr static std::size_t SLOT_ALIGNMENT = 4;
constexpr static std::uint32_t COMPRESSION_NONE = 0;
constexpr static std::uint32_t COMPRESSION_MINIZ = 1;

constexpr static std::size_t padding_for(std::size_t size)
{
    return (SLOT_ALIGNMENT - size % SLOT_ALIGNMENT) % SLOT_ALIGNMENT;
}

static void encode_header(WriteBuffer& header, const PagedFileInfo& info, std::uint32_t used)
{
    header.write<std::uint32_t>(info.magic);
    header.write<std::uint16_t>(info.format_version);
    header.write<std::uint16_t>(info.slot_count);
    header.write<std::uint32_t>(PagedFile::HEADER_SIZE);
    header.write<std::uint32_t>(used);
    header.write<std::uint32_t>(0); // Flags
    header.write<std::uint32_t>(0); // Reserved
    header.write<std::uint64_t>(utils::crc64(header.data(), header.size()));
}

static void encode_entry(WriteBuffer& table, std::uint32_t slot, const PagedFileSlot& entry)
{
    table.write<std::uint32_t>(slot);
    table.write<std::uint32_t>(entry.version);
    table.write<std::uint32_t>(entry.offset);
    table.write<std::uint32_t>(entry.size);
    table.write<std::uint32_t>(entry.uncompressed_size);
    table.write<std::uint32_t>(entry.compressed ? COMPRESSION_MINIZ : COMPRESSION_NONE);
    table.write<std::uint64_t>(entry.checksum);
}

static std::vector<std::byte> encode_image(const PagedFileInfo& info, std::uint32_t used, const WriteBuffer& table, const WriteBuffer& data)
{
    WriteBuffer header;
    encode_header(header, info, used);

    std::vector<std::byte> image;
    image.reserve(header.size() + table.size() + data.size());

    image.insert(image.end(), header.data(), header.data() + header.size());
    image.insert(image.end(), table.data(), table.data() + table.size());
    image.insert(image.end(), data.data(), data.data() + data.size());

    return image;
}

static void unpack_slot(std::span<const std::byte> bytes, bool compressed, std::uint32_t uncompressed_size, ReadBuffer& buffer,
    std::error_code& error)
{
    if(!compressed) {
        buffer.reset(bytes);
        return;
    }

    auto unpacked = utils::decompress(bytes, uncompressed_size);

    if(!unpacked.has_value()) {
        error = std::make_error_code(std::errc::bad_message);
        return;
    }

    buffer.reset(unpacked.value());
}

std::expected<PagedFile, std::error_code> PagedFile::open(const std::filesystem::path& path, PagedFileInfo info)
{
    PagedFile result(path, std::move(info));

    std::error_code error;
    result.load(error);

    if(error) {
        return std::unexpected(error);
    }

    return result;
}

PagedFile::PagedFile(std::filesystem::path path, PagedFileInfo info) : m_path(std::move(path)), m_info(std::move(info))
{
    // empty
}

bool PagedFile::dirty(void) const
{
    return !m_pending.empty() || !m_erased.empty();
}

void PagedFile::read(std::size_t slot, std::uint32_t& version, ReadBuffer& buffer, std::error_code& error) const
{
    error.clear();

    if(slot >= slot_count()) {
        error = std::make_error_code(std::errc::invalid_argument);
        return;
    }

    auto index = static_cast<std::uint32_t>(slot);

    if(m_erased.contains(index)) {
        buffer.reset(std::span<const std::byte> {});
        return;
    }

    auto pending = m_pending.find(index);

    if(pending != m_pending.cend()) {
        version = pending->second.version;

        auto data = std::span<const std::byte>(pending->second.data);
        auto uncompressed_size = pending->second.uncompressed_size;
        unpack_slot(data, pending->second.compressed, uncompressed_size, buffer, error);
        return;
    }

    auto stored = m_slots.find(index);

    if(stored == m_slots.cend()) {
        buffer.reset(std::span<const std::byte> {});
        return;
    }

    auto image_bytes = std::span<const std::byte>(m_image);
    auto bytes = image_bytes.subspan(stored->second.offset, stored->second.size);

    if(utils::crc64(bytes) != stored->second.checksum) {
        error = std::make_error_code(std::errc::bad_message);
        return;
    }

    version = stored->second.version;
    unpack_slot(bytes, stored->second.compressed, stored->second.uncompressed_size, buffer, error);
}

void PagedFile::write(std::size_t slot, std::uint32_t version, std::span<const std::byte> data, std::error_code& error)
{
    error.clear();

    if(slot >= slot_count()) {
        error = std::make_error_code(std::errc::invalid_argument);
        return;
    }

    if(data.empty()) {
        erase(slot, error);
        return;
    }

    Pending pending {};
    pending.version = version;
    pending.uncompressed_size = static_cast<std::uint32_t>(data.size());

    auto compressed = utils::compress(data);

    if(compressed.has_value() && compressed->size() < data.size()) {
        pending.compressed = true;
        pending.data = std::move(compressed.value());
    }
    else {
        pending.compressed = false;
        pending.data.assign(data.begin(), data.end());
    }

    auto index = static_cast<std::uint32_t>(slot);
    m_erased.erase(index);
    m_pending.insert_or_assign(index, std::move(pending));
}

void PagedFile::erase(std::size_t slot, std::error_code& error)
{
    error.clear();

    if(slot >= slot_count()) {
        error = std::make_error_code(std::errc::invalid_argument);
        return;
    }

    auto index = static_cast<std::uint32_t>(slot);
    m_pending.erase(index);

    if(!m_slots.contains(index)) {
        m_erased.erase(index);
        return;
    }

    m_erased.insert(index);
}

void PagedFile::flush(std::error_code& error)
{
    error.clear();

    if(dirty()) {
        store(error);
    }
}

void PagedFile::load(std::error_code& error)
{
    error.clear();

    if(!std::filesystem::exists(m_path, error)) {
        return;
    }

    std::vector<std::byte> image;
    utils::read_file(m_path, image, error);

    if(error) {
        return;
    }

    m_image = std::move(image);
    parse_image();
}

void PagedFile::store(std::error_code& error)
{
    error.clear();

    std::vector<std::uint32_t> slots;
    slots.reserve(m_slots.size() + m_pending.size());

    for(const auto& it : m_slots) {
        if(!m_erased.contains(it.first)) {
            slots.push_back(it.first);
        }
    }

    for(const auto& it : m_pending) {
        slots.push_back(it.first);
    }

    std::sort(slots.begin(), slots.end());
    slots.erase(std::unique(slots.begin(), slots.end()), slots.end());

    if(slots.empty()) {
        std::filesystem::remove(m_path, error);
        m_image.clear();
        m_slots.clear();
        m_pending.clear();
        m_erased.clear();
        return;
    }

    auto table_bytes = slots.size() * TABLE_ENTRY_SIZE;
    auto data_start = HEADER_SIZE + table_bytes;
    auto lead = padding_for(data_start);
    auto cursor = data_start + lead;

    WriteBuffer table;
    WriteBuffer data;

    for(std::size_t i = 0; i < lead; ++i) {
        data.write<std::byte>(static_cast<std::byte>(0x00));
    }

    for(auto slot : slots) {
        PagedFileSlot entry {};
        auto pending = m_pending.find(slot);

        std::span<const std::byte> bytes;

        if(pending == m_pending.cend()) {
            auto stored = m_slots.find(slot);
            assert(stored != m_slots.cend());

            entry.version = stored->second.version;
            entry.uncompressed_size = stored->second.uncompressed_size;
            entry.compressed = stored->second.compressed;

            auto image_bytes = std::span<const std::byte>(m_image);
            bytes = image_bytes.subspan(stored->second.offset, stored->second.size);
        }
        else {
            entry.version = pending->second.version;
            entry.uncompressed_size = pending->second.uncompressed_size;
            entry.compressed = pending->second.compressed;
            bytes = pending->second.data;
        }

        entry.offset = static_cast<std::uint32_t>(cursor);
        entry.size = static_cast<std::uint32_t>(bytes.size());
        entry.checksum = utils::crc64(bytes);

        data.write_bytes(bytes);

        auto padding = padding_for(cursor + entry.size);

        for(std::size_t i = 0; i < padding; ++i) {
            data.write<std::byte>(static_cast<std::byte>(0x00));
        }

        cursor += entry.size + padding;
        encode_entry(table, slot, entry);
    }

    auto used = static_cast<std::uint32_t>(slots.size());
    auto image = encode_image(m_info, used, table, data);
    utils::write_file(m_path, image, error);

    if(error) {
        return;
    }

    m_image = std::move(image);
    m_slots.clear();
    m_pending.clear();
    m_erased.clear();
    parse_image();
}

void PagedFile::parse_image(void)
{
    if(m_image.size() < HEADER_SIZE) {
        recover();
        return;
    }

    auto image = std::span<const std::byte>(m_image);
    ReadBuffer header(image.first(HEADER_SIZE));

    auto magic = header.read<std::uint32_t>();
    auto format_version = header.read<std::uint16_t>();
    auto slot_count_read = header.read<std::uint16_t>();
    auto table_offset = header.read<std::uint32_t>();
    auto used = header.read<std::uint32_t>();

    header.read<std::uint32_t>(); // Flags
    header.read<std::uint32_t>(); // Reserved

    auto checksum = header.read<std::uint64_t>();
    auto header_checksum = utils::crc64(m_image.data(), HEADER_SIZE - sizeof(std::uint64_t));

    auto valid = magic == m_info.magic;
    valid = valid && format_version == m_info.format_version;
    valid = valid && slot_count_read == m_info.slot_count;
    valid = valid && table_offset == HEADER_SIZE;
    valid = valid && header_checksum == checksum;

    auto table_bytes = static_cast<std::uint64_t>(used) * TABLE_ENTRY_SIZE;
    auto table_end = static_cast<std::uint64_t>(table_offset) + table_bytes;

    valid = valid && table_end <= m_image.size();

    if(!valid) {
        recover();
        return;
    }

    m_slots.clear();

    ReadBuffer table(image.subspan(table_offset, static_cast<std::size_t>(table_bytes)));

    for(std::size_t i = 0; i < used; ++i) {
        PagedFileSlot entry {};
        auto slot = table.read<std::uint32_t>();
        entry.version = table.read<std::uint32_t>();
        entry.offset = table.read<std::uint32_t>();
        entry.size = table.read<std::uint32_t>();
        entry.uncompressed_size = table.read<std::uint32_t>();

        auto compression = table.read<std::uint32_t>();
        entry.checksum = table.read<std::uint64_t>();
        entry.compressed = compression == COMPRESSION_MINIZ;

        auto slot_end = static_cast<std::uint64_t>(entry.offset) + entry.size;
        auto aligned = entry.offset % SLOT_ALIGNMENT == 0;
        auto inside = slot_end <= m_image.size();

        if(slot >= m_info.slot_count || !inside || !aligned) {
            recover();
            return;
        }

        if(compression > COMPRESSION_MINIZ || m_slots.contains(slot)) {
            recover();
            return;
        }

        m_slots.insert_or_assign(slot, std::move(entry));
    }
}

void PagedFile::recover(void)
{
    m_image.clear();
    m_slots.clear();
    m_pending.clear();
    m_erased.clear();
    m_recovered = true;
}
