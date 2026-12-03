#include "client/pch.hh"

#include "client/system/actor_anim.hh"

#include "core/utils/angles.hh"

#include "shared/component/animation.hh"
#include "shared/component/appearance.hh"
#include "shared/component/head.hh"
#include "shared/component/transform.hh"
#include "shared/component/velocity.hh"
#include "shared/res/actor_model.hh"
#include "shared/world/actor_registry.hh"
#include "shared/world/world.hh"

#include "client/globals.hh"
#include "client/world/actor_pose.hh"

constexpr static float IDLE_SPEED = 0.2f;
constexpr static float LOOK_YAW_LIMIT = 50.0f;
constexpr static float LOOK_PITCH_LIMIT = 30.0f;

constexpr static float WALK_WEIGHT_SCALE = 0.2f;
constexpr static float WALK_CYCLE_SCALE = 0.424f;

static std::uint32_t find_clip_index(const ActorModel* model, std::uint64_t name_hash)
{
    for(std::size_t i = 0; i < model->clips.size(); ++i) {
        if(model->clips[i].name_hash == name_hash) {
            return static_cast<std::uint32_t>(i);
        }
    }

    return ANIMATION_CLIP_INDEX_NULL;
}

static std::uint32_t find_mask_index(const ActorModel* model, std::uint64_t name_hash)
{
    auto mask = model->find_mask(name_hash);

    if(mask == nullptr) {
        return ANIMATION_CLIP_INDEX_NULL;
    }

    return static_cast<std::uint32_t>(mask - model->masks.data());
}

static std::uint64_t pick_locomotion(float speed)
{
    static const auto IDLE = actor::hash_name("idle");
    static const auto WALK = actor::hash_name("walk");

    if(speed < IDLE_SPEED) {
        return IDLE;
    }

    return WALK;
}

static void resolve_layers(Animation& animation, const ActorModel* model)
{
    assert(model);

    for(auto& layer : animation.layers) {
        layer.mask_index = find_mask_index(model, layer.mask);

        if(layer.clip == 0) {
            layer.clip_index = ANIMATION_CLIP_INDEX_NULL;
            layer.played_clip = 0;
            continue;
        }

        auto restart = layer.sequence != layer.played_sequence;

        if(layer.clip == layer.played_clip && !restart) {
            continue;
        }

        auto index = find_clip_index(model, layer.clip);

        if(index == ANIMATION_CLIP_INDEX_NULL) {
            msg::log_warning("animation: clip {:#018x} is not in the model", layer.clip);
            layer.clip_index = ANIMATION_CLIP_INDEX_NULL;
            layer.played_clip = layer.clip;
            layer.played_sequence = layer.sequence;
            continue;
        }

        auto can_blend = index != layer.clip_index && layer.clip_index < model->clips.size();

        layer.previous_index = ANIMATION_CLIP_INDEX_NULL;
        layer.previous_time = layer.time;
        layer.blend = 1.0f;

        if(can_blend) {
            layer.previous_index = layer.clip_index;
            layer.blend = 0.0f;
        }

        layer.time = 0.0f;
        layer.clip_index = index;
        layer.played_clip = layer.clip;
        layer.played_sequence = layer.sequence;
    }
}

static void advance_layers(Animation& animation, const ActorModel* model, float frametime)
{
    assert(model);

    for(auto& layer : animation.layers) {
        if(layer.clip_index >= model->clips.size()) {
            continue;
        }

        auto& clip = model->clips[layer.clip_index];

        layer.time += frametime * layer.speed;

        if(layer.blend < 1.0f && layer.previous_index < model->clips.size()) {
            layer.previous_time += frametime * layer.speed;

            auto step = 1.0f;

            if(layer.crossfade > 0.0f) {
                step = frametime / layer.crossfade;
            }

            layer.blend = std::min(layer.blend + step, 1.0f);
        }
        else {
            layer.blend = 1.0f;
            layer.previous_index = ANIMATION_CLIP_INDEX_NULL;
        }

        if(!clip.loop) {
            layer.time = std::min(layer.time, clip.length);
        }
    }
}

static void apply_look(std::span<BonePose> pose, std::size_t bone, const Head_Intr* head, const Transform_Intr& transform)
{
    assert(head);

    auto full_turn = 2.0f * std::numbers::pi_v<float>;
    auto yaw = utils::degrees(std::remainder(head->angles.y() - transform.angles.y(), full_turn));
    auto pitch = utils::degrees(head->angles.x());

    pose[bone].rotation.y() += std::clamp(yaw, -LOOK_YAW_LIMIT, LOOK_YAW_LIMIT);
    pose[bone].rotation.x() += std::clamp(pitch, -LOOK_PITCH_LIMIT, LOOK_PITCH_LIMIT);
}

static void animate(entt::registry& registry, entt::entity entity, Animation& animation, const ActorModel* model,
    const Transform_Intr& transform)
{
    assert(model);

    static const auto HEAD = actor::hash_name("head");

    thread_local std::vector<BonePose> pose;

    pose.resize(model->bones.size());
    actor_pose::reference(model, pose);

    for(std::size_t i = 0; i < ANIMATION_LAYER_COUNT; ++i) {
        auto layer = animation.layers[i];

        if(layer.clip_index >= model->clips.size() || layer.weight <= 0.0f) {
            continue;
        }

        const ActorClip* clip = &model->clips[layer.clip_index];
        const ActorClip* previous = nullptr;

        if(layer.previous_index < model->clips.size()) {
            previous = &model->clips[layer.previous_index];
        }

        if(layer.once && !clip->loop && layer.crossfade > 0.0f) {
            auto remaining = clip->length - layer.time;
            layer.weight *= std::clamp(remaining / layer.crossfade, 0.0f, 1.0f);
        }

        actor_pose::evaluate(model, layer, clip, previous, pose);
    }

    auto head = registry.try_get<Head_Intr>(entity);
    auto head_bone = model->find_bone(HEAD);

    if(head && head_bone >= 0) {
        apply_look(pose, static_cast<std::size_t>(head_bone), head, transform);
    }

    animation.palette.resize(model->bones.size());
    actor_pose::compose(model, Eigen::Matrix4f::Identity(), pose, animation.palette);
}

void actor_anim::update(void)
{
    ZoneScoped;

    auto world = globals::world;

    if(world == nullptr) {
        return;
    }

    auto& registry = world->registry();
    auto view = registry.view<Animation, Transform_Intr, Appearance>();
    auto frametime = globals::window_frametime;

    for(auto [entity, animation, transform, appearance] : view.each()) {
        Appearance::resolve_ids(&appearance);

        auto model = actor_registry::model(appearance.model);

        if(model == nullptr) {
            continue;
        }

        auto velocity = registry.try_get<Velocity_Intr>(entity);
        auto speed = velocity ? std::hypot(velocity->value.x(), velocity->value.z()) : 0.0f;

        if(animation.auto_locomotion) {
            auto locomotion = pick_locomotion(speed);
            auto weight = 1.0f;
            auto rate = 1.0f;

            if(speed >= IDLE_SPEED) {
                weight = std::min(WALK_WEIGHT_SCALE * speed, 1.0f);
                rate = WALK_CYCLE_SCALE * speed;
            }

            Animation::set_layer(registry, entity, ANIMATION_LAYER_LOCOMOTION, locomotion, 0, animation_blend_mode::OVERRIDE, weight, rate);
        }

        resolve_layers(animation, model);
        advance_layers(animation, model, frametime);
        animate(registry, entity, animation, model, transform);
    }
}
