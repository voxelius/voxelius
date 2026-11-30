#ifndef D8C2F4A6_1B7E_4C39_9A5D_3E7F1B9C4A62
#define D8C2F4A6_1B7E_4C39_9A5D_3E7F1B9C4A62

#include "shared/coord.hh"

#include "server/world/column_data.hh"

class ColumnCache final {
public:
    struct Entry final {
        std::once_flag init_flag;
        ColumnData data {};
    };

    std::shared_ptr<Entry> find(const ChunkPosXZ& pos) const;
    std::shared_ptr<Entry> get_or_create(const ChunkPosXZ& pos);
    void erase(const ChunkPosXZ& pos);
    void purge(void);
    std::size_t size(void) const;

private:
    mutable std::shared_mutex m_mutex;
    vx::hash_map<ChunkPosXZ, std::shared_ptr<Entry>> m_entries;
};

#endif /* D8C2F4A6_1B7E_4C39_9A5D_3E7F1B9C4A62 */
