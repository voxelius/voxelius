#ifndef B5C7E1A4_2B3D_4F08_A61E_2D8C4B7F0A93
#define B5C7E1A4_2B3D_4F08_A61E_2D8C4B7F0A93

#include "core/identifier.hh"

using actor_model_id_type = std::uint32_t;
constexpr static actor_model_id_type ACTOR_MODEL_ID_NULL = 0;
constexpr static actor_model_id_type ACTOR_MODEL_ID_MAX = std::numeric_limits<actor_model_id_type>::max();

using actor_skin_id_type = std::uint32_t;
constexpr static actor_skin_id_type ACTOR_SKIN_ID_NULL = 0;
constexpr static actor_skin_id_type ACTOR_SKIN_ID_MAX = std::numeric_limits<actor_skin_id_type>::max();

constexpr static std::size_t ACTOR_BONE_MAX = 64;
constexpr static std::size_t ACTOR_LAYER_MAX = 8;

struct ActorModelDefinition final {
    Identifier model;
};

struct ActorSkinLayer final {
    std::string slot;
    Identifier texture;
};

struct ActorSkinDefinition final {
    Identifier model;
    std::vector<ActorSkinLayer> layers;
};

namespace actor
{
std::uint64_t hash_name(std::string_view name);
} // namespace actor

#endif /* B5C7E1A4_2B3D_4F08_A61E_2D8C4B7F0A93 */
