#ifndef E4C7A19B_2D58_4F03_9B71_6A8D5E2C4F10
#define E4C7A19B_2D58_4F03_9B71_6A8D5E2C4F10

#include "shared/entity/component.hh"

constexpr static std::size_t ANIMATION_LAYER_COUNT = 4;
constexpr static std::uint32_t ANIMATION_CLIP_INDEX_NULL = std::numeric_limits<std::uint32_t>::max();

enum class animation_blend_mode : std::uint8_t {
    OVERRIDE = 0, // The layer replaces the bones its mask owns
    ADDITIVE,     // The layer adds its motion on top of them
};

enum animation_layer_index : std::size_t {
    ANIMATION_LAYER_LOCOMOTION = 0,
    ANIMATION_LAYER_POSTURE,
    ANIMATION_LAYER_ACTION,
    ANIMATION_LAYER_REACTION,
};

struct AnimationLayer final {
    std::uint64_t clip { 0 }; // CRC64 of the clip name, zero leaves the layer empty
    std::uint64_t mask { 0 }; // CRC64 of the mask name, zero owns every bone
    float weight { 1.0f };
    float speed { 1.0f };
    float crossfade { 0.2f };
    animation_blend_mode mode { animation_blend_mode::OVERRIDE };
    std::uint8_t sequence { 0 }; // A change restarts the clip
    bool once { false };         // A non-looping clip fades the layer out as it ends

    // Runtime state starts here
    std::uint32_t clip_index { ANIMATION_CLIP_INDEX_NULL };
    std::uint32_t previous_index { ANIMATION_CLIP_INDEX_NULL };
    std::uint32_t mask_index { ANIMATION_CLIP_INDEX_NULL };
    float time { 0.0f };
    float previous_time { 0.0f };
    float blend { 1.0f };
    std::uint64_t played_clip { 0 };
    std::uint8_t played_sequence { 0 };
};

struct Animation final {
    static void register_component(void);

    static void set_layer(entt::registry& registry, entt::entity entity, std::size_t index, std::uint64_t clip, std::uint64_t mask,
        animation_blend_mode mode, float weight, float speed);
    static void play_once(entt::registry& registry, entt::entity entity, std::size_t index, std::uint64_t clip, std::uint64_t mask);
    static void clear_layer(entt::registry& registry, entt::entity entity, std::size_t index);

    std::array<AnimationLayer, ANIMATION_LAYER_COUNT> layers;
    std::vector<Eigen::Matrix4f> palette; // Client-side scratch, not serialized
    bool auto_locomotion { false };       // The client picks the locomotion clip from the velocity
};

#endif /* E4C7A19B_2D58_4F03_9B71_6A8D5E2C4F10 */
