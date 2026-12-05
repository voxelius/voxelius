#ifndef A6A1F84C_22D7_34E5_990B_48C5A1E7F3D2
#define A6A1F84C_22D7_34E5_990B_48C5A1E7F3D2

#include "server/world/region_store.hh"

namespace regions
{
extern RegionStore& chunk;
extern RegionStore& entity;
extern RegionStore& column;
} // namespace regions

namespace regions
{
void fixed_update(void);
void flush(void);
void clear(void);
} // namespace regions

#endif /* A6A1F84C_22D7_34E5_990B_48C5A1E7F3D2 */
