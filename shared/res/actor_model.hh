#ifndef C7A2D5C9_14E6_B4C3_7B0F_81E9A3D6C5B2
#define C7A2D5C9_14E6_B4C3_7B0F_81E9A3D6C5B2

#include "shared/world/actor.hh"

enum actor_channel : unsigned {
    ACTOR_CHANNEL_ROTATION = 0,
    ACTOR_CHANNEL_POSITION,
    ACTOR_CHANNEL_SCALE,
};

enum actor_easing : unsigned {
    ACTOR_EASING_LINEAR = 0,
    ACTOR_EASING_STEP,
    ACTOR_EASING_CATMULLROM,
};

struct ActorBone final {
    std::uint64_t name_hash;
    std::int16_t parent; // -1 for a root bone
    Eigen::Vector3f pivot;
    Eigen::Vector3f rest_rotation;
    Eigen::Vector3f rest_position;
    Eigen::Vector3f rest_scale;
};

struct ActorQuad final {
    std::array<Eigen::Vector3f, 4> positions;
    std::array<Eigen::Vector2f, 4> uvs;
    Eigen::Vector3f normal;
    float shade;
    float alpha;
    std::uint16_t bone;
    std::uint8_t layer;
};

struct ActorKey final {
    float time;
    Eigen::Vector3f value;
};

struct ActorTrack final {
    std::uint16_t bone;
    unsigned channel;
    unsigned easing;
    Eigen::Vector3f base; // Value at time zero, the reference of an additive track
    std::vector<ActorKey> keys;
};

struct ActorClip final {
    std::uint64_t name_hash;
    float length;
    bool loop;
    bool hold;
    std::vector<ActorTrack> tracks;
};

struct ActorMask final {
    std::uint64_t name_hash;
    std::vector<float> weights; // One per bone
};

struct ActorLocator final {
    std::uint64_t name_hash;
    std::uint16_t bone;
    Eigen::Vector3f offset;
};

struct ActorLayerRange final {
    std::uint32_t first_quad;
    std::uint32_t quad_count;
};

struct ActorModel final {
    static void register_resource(void);

    const ActorClip* find_clip(std::uint64_t name_hash) const;
    const ActorMask* find_mask(std::uint64_t name_hash) const;
    const ActorLocator* find_locator(std::uint64_t name_hash) const;
    std::int16_t find_bone(std::uint64_t name_hash) const;

    std::vector<ActorBone> bones; // Topological order: the parent comes first
    std::vector<ActorQuad> quads; // Sorted by layer, see layers
    std::array<ActorLayerRange, ACTOR_LAYER_MAX> layers;
    std::vector<std::string> layer_names;
    std::vector<ActorClip> clips;
    std::vector<ActorMask> masks;
    std::vector<ActorLocator> locators;
    Eigen::Vector3f bounds_min { Eigen::Vector3f::Zero() };
    Eigen::Vector3f bounds_max { Eigen::Vector3f::Zero() };
    std::uint32_t texture_width { 0 };
    std::uint32_t texture_height { 0 };
    float scale { 1.0f };
};

#endif /* C7A2D5C9_14E6_B4C3_7B0F_81E9A3D6C5B2 */
