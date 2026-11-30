#include "server/pch.hh"

#include "server/world/column_cache.hh"

std::shared_ptr<ColumnCache::Entry> ColumnCache::find(const ChunkPosXZ& pos) const
{
    std::shared_lock lock(m_mutex);

    auto it = m_entries.find(pos);

    if(it == m_entries.end()) {
        return nullptr;
    }

    return it->second;
}

std::shared_ptr<ColumnCache::Entry> ColumnCache::get_or_create(const ChunkPosXZ& pos)
{
    if(auto entry = find(pos)) {
        return entry;
    }

    std::unique_lock lock(m_mutex);

    // Another thread may have inserted this column while this one waited for
    // the exclusive lock. Replacing its entry would free data that an in-flight
    // probe still holds a reference to
    auto it = m_entries.find(pos);

    if(it != m_entries.end()) {
        return it->second;
    }

    auto entry = std::make_shared<Entry>();
    m_entries.emplace(pos, entry);
    return entry;
}

void ColumnCache::erase(const ChunkPosXZ& pos)
{
    std::unique_lock lock(m_mutex);

    m_entries.erase(pos);
}

void ColumnCache::purge(void)
{
    std::unique_lock lock(m_mutex);

    m_entries.clear();
}

std::size_t ColumnCache::size(void) const
{
    std::shared_lock lock(m_mutex);

    return m_entries.size();
}
