#ifndef A8D5C2E1_4F37_4B96_8A02_6C1E9D7B3F54
#define A8D5C2E1_4F37_4B96_8A02_6C1E9D7B3F54

#include "shared/world/actor.hh"

#include "client/res/texture_2d.hh"

struct SkinLayer final {
    std::string slot;
    std::shared_ptr<const Texture2D> texture;
};

struct Skin final {
    std::vector<SkinLayer> layers;
};

namespace skin_cache
{
void shutdown(void);
} // namespace skin_cache

namespace skin_cache
{
std::shared_ptr<const Skin> find(actor_skin_id_type id);
} // namespace skin_cache

namespace skin_cache
{
const Texture2D* texture_of(const Skin* skin, std::string_view slot);
} // namespace skin_cache

#endif /* A8D5C2E1_4F37_4B96_8A02_6C1E9D7B3F54 */
