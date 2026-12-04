#include "server/pch.hh"

#include "server/world/regions.hh"

constexpr static std::uint16_t REGION_FORMAT_VERSION = 1;
constexpr static std::size_t MAX_OPEN_REGIONS = 32;

constexpr static std::uint32_t CHUNK_MAGIC = 0x584F565A;  // ZVOX
constexpr static std::uint32_t ENTITY_MAGIC = 0x544E455A; // ZENT
constexpr static std::uint32_t COLUMN_MAGIC = 0x4C4F435A; // ZCOL

static RegionStoreInfo make_store_info(region_kind kind, std::uint32_t magic)
{
    RegionStoreInfo info {};
    info.kind = kind;
    info.magic = magic;
    info.format_version = REGION_FORMAT_VERSION;
    info.max_open = MAX_OPEN_REGIONS;
    return info;
}

RegionStore& regions::chunk(void)
{
    static RegionStore store(make_store_info(region_kind::CHUNK, CHUNK_MAGIC));
    return store;
}

RegionStore& regions::entity(void)
{
    static RegionStore store(make_store_info(region_kind::ENTITY, ENTITY_MAGIC));
    return store;
}

RegionStore& regions::column(void)
{
    static RegionStore store(make_store_info(region_kind::COLUMN, COLUMN_MAGIC));
    return store;
}

void regions::fixed_update(void)
{
    chunk().evict_stale();
    entity().evict_stale();
    column().evict_stale();

    flush();
}

void regions::flush(void)
{
    chunk().flush();
    entity().flush();
    column().flush();
}

void regions::clear(void)
{
    chunk().clear();
    entity().clear();
    column().clear();
}
