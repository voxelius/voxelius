#include "shared/pch.hh"

#include "shared/component/animation.hh"

#include "core/buffer.hh"

#include "shared/entity/component_map.hh"
#include "shared/world/actor.hh"

struct AnimationConfig final {
    std::array<std::string, ANIMATION_LAYER_COUNT> clips;
    bool auto_locomotion { false };
};

static std::optional<std::string> peek_string(lua_State* L, int idx, const char* key)
{
    lua_getfield(L, idx, key);

    if(lua_isnoneornil(L, -1)) {
        lua_pop(L, 1);
        return std::nullopt;
    }

    if(lua_type(L, -1) != LUA_TSTRING) {
        lua_pop(L, 1);
        return std::nullopt;
    }

    std::string result(lua_tostring(L, -1));
    lua_pop(L, 1);

    return result;
}

static void set_clip(Animation& animation, std::size_t index, std::string_view name, bool once)
{
    auto& layer = animation.layers[index];

    layer.clip = actor::hash_name(name);
    layer.once = once;

    if(once) {
        layer.sequence += 1;
    }
}

static void apply_locomotion(Animation& animation, std::string_view name)
{
    auto& layer = animation.layers[ANIMATION_LAYER_LOCOMOTION];

    if(name == "auto") {
        animation.auto_locomotion = true;
        layer.clip = 0;
    }
    else {
        animation.auto_locomotion = false;
        set_clip(animation, ANIMATION_LAYER_LOCOMOTION, name, false);
    }
}

static void reset_layers(Animation& animation)
{
    for(auto& layer : animation.layers) {
        layer = AnimationLayer {};
    }

    animation.auto_locomotion = false;
}

template<>
std::expected<std::any, std::string> Component<Animation>::prepare(lua_State* L, int config_idx)
{
    AnimationConfig config {};

    auto locomotion = peek_string(L, config_idx, "locomotion");

    if(locomotion.has_value()) {
        if(locomotion.value() == "auto") {
            config.auto_locomotion = true;
        }
        else {
            config.clips[ANIMATION_LAYER_LOCOMOTION] = locomotion.value();
        }
    }

    auto posture = peek_string(L, config_idx, "posture");

    if(posture.has_value()) {
        config.clips[ANIMATION_LAYER_POSTURE] = posture.value();
    }

    auto action = peek_string(L, config_idx, "action");

    if(action.has_value()) {
        config.clips[ANIMATION_LAYER_ACTION] = action.value();
    }

    auto reaction = peek_string(L, config_idx, "reaction");

    if(reaction.has_value()) {
        config.clips[ANIMATION_LAYER_REACTION] = reaction.value();
    }

    return config;
}

template<>
void Component<Animation>::attach(entt::registry& registry, entt::entity entity, const std::any& config)
{
    auto source = std::any_cast<const AnimationConfig>(&config);

    Animation animation {};
    reset_layers(animation);

    if(source) {
        animation.auto_locomotion = source->auto_locomotion;

        for(std::size_t i = 0; i < ANIMATION_LAYER_COUNT; ++i) {
            if(source->clips[i].empty()) {
                continue;
            }

            if(i == ANIMATION_LAYER_LOCOMOTION) {
                apply_locomotion(animation, source->clips[i]);
                continue;
            }

            auto once = i == ANIMATION_LAYER_ACTION || i == ANIMATION_LAYER_REACTION;
            set_clip(animation, i, source->clips[i], once);
        }
    }

    registry.emplace_or_replace<Animation>(entity, std::move(animation));
}

template<>
bool Component<Animation>::patch(entt::registry& registry, entt::entity entity, lua_State* L, int kv_idx)
{
    auto locomotion = peek_string(L, kv_idx, "locomotion");
    auto posture = peek_string(L, kv_idx, "posture");
    auto action = peek_string(L, kv_idx, "action");
    auto reaction = peek_string(L, kv_idx, "reaction");

    registry.patch<Animation>(entity, [&](Animation& animation) {
        if(locomotion.has_value()) {
            apply_locomotion(animation, locomotion.value());
        }

        if(posture.has_value()) {
            set_clip(animation, ANIMATION_LAYER_POSTURE, posture.value(), false);
        }

        if(action.has_value()) {
            set_clip(animation, ANIMATION_LAYER_ACTION, action.value(), true);
        }

        if(reaction.has_value()) {
            set_clip(animation, ANIMATION_LAYER_REACTION, reaction.value(), true);
        }
    });

    return true;
}

template<>
void Component<Animation>::encode_net(entt::registry& registry, entt::entity entity, WriteBuffer& buffer)
{
    auto& animation = registry.get<Animation>(entity);
    auto occupied = std::uint8_t { 0 };

    for(std::size_t i = 0; i < ANIMATION_LAYER_COUNT; ++i) {
        if(animation.layers[i].clip) {
            occupied |= static_cast<std::uint8_t>(1U << i);
        }
    }

    buffer.write<std::uint8_t>(occupied);
    buffer.write<std::uint8_t>(animation.auto_locomotion);

    for(std::size_t i = 0; i < ANIMATION_LAYER_COUNT; ++i) {
        auto& layer = animation.layers[i];

        if(0 == (occupied & (1U << i))) {
            continue;
        }

        buffer.write<std::uint64_t>(layer.clip);
        buffer.write<std::uint64_t>(layer.mask);
        buffer.write<std::uint8_t>(layer.sequence);
        buffer.write<std::uint8_t>(static_cast<std::uint8_t>(layer.mode));
        buffer.write<std::uint8_t>(layer.once);
        buffer.write<float>(layer.weight);
        buffer.write<float>(layer.speed);
        buffer.write<float>(layer.crossfade);
    }
}

template<>
void Component<Animation>::decode_net(entt::registry& registry, entt::entity entity, ReadBuffer& buffer)
{
    auto occupied = buffer.read<std::uint8_t>();
    auto auto_locomotion = static_cast<bool>(buffer.read<std::uint8_t>());

    registry.patch<Animation>(entity, [&](Animation& animation) {
        animation.auto_locomotion = auto_locomotion;

        for(std::size_t i = 0; i < ANIMATION_LAYER_COUNT; ++i) {
            auto& layer = animation.layers[i];

            if(0 == (occupied & (1U << i))) {
                layer = AnimationLayer {};
                continue;
            }

            layer.clip = buffer.read<std::uint64_t>();
            layer.mask = buffer.read<std::uint64_t>();
            layer.sequence = buffer.read<std::uint8_t>();
            layer.mode = static_cast<animation_blend_mode>(buffer.read<std::uint8_t>());
            layer.once = static_cast<bool>(buffer.read<std::uint8_t>());
            layer.weight = buffer.read<float>();
            layer.speed = buffer.read<float>();
            layer.crossfade = buffer.read<float>();
        }
    });
}

template<>
void Component<Animation>::encode_dat(entt::registry& registry, entt::entity entity, WriteBuffer& buffer)
{
    encode_net(registry, entity, buffer);
}

template<>
void Component<Animation>::decode_dat(entt::registry& registry, entt::entity entity, ReadBuffer& buffer)
{
    decode_net(registry, entity, buffer);
}

template<>
void Component<Animation>::connect(entt::registry& registry)
{
    registry.on_update<Animation>().connect<&component_map::on_update<Animation>>();
}

void Animation::set_layer(entt::registry& registry, entt::entity entity, std::size_t index, std::uint64_t clip, std::uint64_t mask,
    animation_blend_mode mode, float weight, float speed)
{
    assert(index < ANIMATION_LAYER_COUNT);

    if(index >= ANIMATION_LAYER_COUNT) {
        return;
    }

    auto component = registry.try_get<Animation>(entity);

    if(component == nullptr) {
        return;
    }

    auto& current = component->layers[index];

    if(current.clip == clip && current.mask == mask && current.mode == mode) {
        if(current.weight == weight && current.speed == speed && !current.once) {
            return;
        }
    }

    registry.patch<Animation>(entity, [&](Animation& animation) {
        auto& layer = animation.layers[index];

        layer.clip = clip;
        layer.mask = mask;
        layer.mode = mode;
        layer.weight = weight;
        layer.speed = speed;
        layer.once = false;
    });
}

void Animation::play_once(entt::registry& registry, entt::entity entity, std::size_t index, std::uint64_t clip, std::uint64_t mask)
{
    assert(index < ANIMATION_LAYER_COUNT);

    if(index >= ANIMATION_LAYER_COUNT || !registry.all_of<Animation>(entity)) {
        return;
    }

    registry.patch<Animation>(entity, [&](Animation& animation) {
        auto& layer = animation.layers[index];

        layer.clip = clip;
        layer.mask = mask;
        layer.once = true;
        layer.sequence += 1;
    });
}

void Animation::clear_layer(entt::registry& registry, entt::entity entity, std::size_t index)
{
    set_layer(registry, entity, index, 0, 0, animation_blend_mode::OVERRIDE, 1.0f, 1.0f);
}

void Animation::register_component(void)
{
    component_map::add<Animation>("animation");
}
