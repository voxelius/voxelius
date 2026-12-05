#include "server/pch.hh"

#include "server/constant.hh"
#include "server/world/regions.hh"

static RegionStore s_chunk_store(region_kind::CHUNK, constant::REGION_CHUNK_MAGIC);
static RegionStore s_entity_store(region_kind::ENTITY, constant::REGION_ENTITY_MAGIC);
static RegionStore s_column_store(region_kind::COLUMN, constant::REGION_COLUMN_MAGIC);

RegionStore& regions::chunk = s_chunk_store;
RegionStore& regions::entity = s_entity_store;
RegionStore& regions::column = s_column_store;

void regions::fixed_update(void)
{
    flush();

    s_chunk_store.evict_stale();
    s_entity_store.evict_stale();
    s_column_store.evict_stale();
}

void regions::flush(void)
{
    s_chunk_store.flush();
    s_entity_store.flush();
    s_column_store.flush();
}

void regions::clear(void)
{
    s_chunk_store.clear();
    s_entity_store.clear();
    s_column_store.clear();
}
