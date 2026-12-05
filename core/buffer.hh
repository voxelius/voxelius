#ifndef C7541CDE_1304_48E6_BC70_123F817E41E3
#define C7541CDE_1304_48E6_BC70_123F817E41E3

class ReadBuffer final {
public:
    ReadBuffer(void) = default;
    explicit ReadBuffer(const ReadBuffer& other);
    explicit ReadBuffer(std::span<const std::byte> data);
    explicit ReadBuffer(const ENetPacket* packet);
    explicit ReadBuffer(PHYSFS_File* file);
    ~ReadBuffer(void) = default;

    constexpr std::size_t size(void) const;
    constexpr const std::byte* data(void) const;

    void reset(std::span<const std::byte> data);
    void reset(const ENetPacket* packet);
    void reset(PHYSFS_File* file);
    void reset(std::istream& stream);

    void seek(std::size_t position);

    constexpr void rewind(void);
    constexpr bool empty(void) const;
    constexpr bool is_ended(void) const;
    constexpr bool failed(void) const;
    constexpr std::size_t tell(void) const;

    bool has_records(std::uint32_t count, std::size_t record_size) const;

    template<typename T>
    T read(void);

    std::uint32_t read_count(std::size_t record_size);

    template<typename T, std::size_t N>
    Eigen::Vector<T, N> read_vector(void);

    void read_bytes(std::span<std::byte> buffer);

    std::vector<std::byte> read_compressed(void);

private:
    constexpr bool can_read(std::size_t size) const;

    std::vector<std::byte> m_vector;
    std::size_t m_position { 0 };
    bool m_failed { false };
};

class WriteBuffer final {
public:
    WriteBuffer(void) = default;
    explicit WriteBuffer(const WriteBuffer& other);
    ~WriteBuffer(void) = default;

    constexpr std::size_t size(void) const;
    constexpr const std::byte* data(void) const;

    constexpr std::span<const std::byte> as_const_span(void) const;
    constexpr std::span<std::byte> as_writable_span(void);

    void reset(void);

    void write_buffer(const WriteBuffer& other);
    void write_bytes(std::span<const std::byte> data);

    template<typename T>
    void write(const T value);

    template<typename T, std::size_t N>
    void write_vector(const Eigen::Vector<T, N>& value);

    void write_compressed(std::span<const std::byte> data);

    ENetPacket* to_packet(enet_uint32 flags = ENET_PACKET_FLAG_RELIABLE) const;
    void to_stream(std::ostream& stream) const;

    std::vector<std::byte> take(void);

private:
    std::vector<std::byte> m_vector;
};

constexpr std::size_t ReadBuffer::size(void) const
{
    return m_vector.size();
}

constexpr const std::byte* ReadBuffer::data(void) const
{
    return m_vector.data();
}

constexpr void ReadBuffer::rewind(void)
{
    m_position = 0;
    m_failed = false;
}

constexpr bool ReadBuffer::empty(void) const
{
    return m_vector.empty();
}

constexpr bool ReadBuffer::is_ended(void) const
{
    return m_position >= m_vector.size();
}

constexpr bool ReadBuffer::failed(void) const
{
    return m_failed;
}

constexpr std::size_t ReadBuffer::tell(void) const
{
    return m_position;
}

constexpr bool ReadBuffer::can_read(std::size_t size) const
{
    return m_position <= m_vector.size() && size <= m_vector.size() - m_position;
}

constexpr std::size_t WriteBuffer::size(void) const
{
    return m_vector.size();
}

constexpr const std::byte* WriteBuffer::data(void) const
{
    return m_vector.data();
}

constexpr std::span<const std::byte> WriteBuffer::as_const_span(void) const
{
    return std::span<const std::byte>(m_vector);
}

constexpr std::span<std::byte> WriteBuffer::as_writable_span(void)
{
    return std::span<std::byte>(m_vector);
}

#endif /* C7541CDE_1304_48E6_BC70_123F817E41E3 */
