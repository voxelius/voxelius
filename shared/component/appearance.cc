#include "shared/pch.hh"

#include "shared/component/appearance.hh"

#include "core/buffer.hh"

#include "shared/entity/component_map.hh"
#include "shared/mod_context.hh"
#include "shared/utils/lua.hh"
#include "shared/world/actor_registry.hh"

struct AppearanceConfig final {
    Identifier skin;
};

void Appearance::resolve_ids(Appearance* appearance)
{
    assert(appearance);

    if(appearance->resolved) {
        return;
    }

    appearance->resolved = true;
    appearance->model = ACTOR_MODEL_ID_NULL;
    appearance->skin = ACTOR_SKIN_ID_NULL;

    if(!appearance->skin_name.is_valid()) {
        return;
    }

    appearance->skin = actor_registry::find_skin(appearance->skin_name);

    auto definition = actor_registry::skin(appearance->skin);

    if(definition == nullptr) {
        msg::log_warning("{}: actor skin is not registered", appearance->skin_name.full_string());
        return;
    }

    appearance->model = actor_registry::find_model(definition->model);

    if(appearance->model == ACTOR_MODEL_ID_NULL) {
        msg::log_warning("{}: actor model {} is not registered", appearance->skin_name.full_string(), definition->model.full_string());
    }
}

template<>
std::expected<std::any, std::string> Component<Appearance>::prepare(lua_State* L, int config_idx)
{
    auto skin_name = utils::opt_string(L, config_idx, "skin", std::string_view());

    if(skin_name == std::nullopt) {
        return std::unexpected("appearance: skin is required");
    }

    auto context = utils::mod_context(L);
    auto name_space = context ? context->name_space() : std::string_view();
    auto skin = Identifier::from_string(skin_name.value(), name_space);

    if(!skin.is_valid()) {
        return std::unexpected("appearance: malformed skin id");
    }

    AppearanceConfig config {};
    config.skin = skin;

    return config;
}

template<>
void Component<Appearance>::attach(entt::registry& registry, entt::entity entity, const std::any& config)
{
    auto source = std::any_cast<const AppearanceConfig>(&config);

    if(source == nullptr) {
        return;
    }

    Appearance appearance {};
    appearance.skin_name = source->skin;
    appearance.model = ACTOR_MODEL_ID_NULL;
    appearance.skin = ACTOR_SKIN_ID_NULL;
    appearance.resolved = false;

    registry.emplace_or_replace<Appearance>(entity, std::move(appearance));
}

template<>
bool Component<Appearance>::patch(entt::registry& registry, entt::entity entity, lua_State* L, int kv_idx)
{
    auto skin_name = utils::opt_string(L, kv_idx, "skin", std::string_view());

    if(skin_name == std::nullopt) {
        return false;
    }

    auto context = utils::mod_context(L);
    auto name_space = context ? context->name_space() : std::string_view();

    auto skin = Identifier::from_string(skin_name.value(), name_space);

    registry.patch<Appearance>(entity, [&](Appearance& appearance) {
        appearance.skin_name = skin;
        appearance.resolved = false;
    });

    auto current = registry.try_get<Appearance>(entity);

    if(current) {
        Appearance::resolve_ids(current);
    }

    return true;
}

template<>
void Component<Appearance>::encode_net(entt::registry& registry, entt::entity entity, WriteBuffer& buffer)
{
    auto& appearance = registry.get<Appearance>(entity);

    Appearance::resolve_ids(&appearance);

    buffer.write<std::uint32_t>(appearance.model);
    buffer.write<std::uint32_t>(appearance.skin);
}

template<>
void Component<Appearance>::decode_net(entt::registry& registry, entt::entity entity, ReadBuffer& buffer)
{
    auto model = buffer.read<std::uint32_t>();
    auto skin = buffer.read<std::uint32_t>();

    registry.patch<Appearance>(entity, [&](Appearance& appearance) {
        appearance.model = model;
        appearance.skin = skin;
        appearance.resolved = true;
    });
}

template<>
void Component<Appearance>::encode_dat(entt::registry& registry, entt::entity entity, WriteBuffer& buffer)
{
    encode_net(registry, entity, buffer);
}

template<>
void Component<Appearance>::decode_dat(entt::registry& registry, entt::entity entity, ReadBuffer& buffer)
{
    decode_net(registry, entity, buffer);
}

template<>
void Component<Appearance>::connect(entt::registry& registry)
{
    registry.on_update<Appearance>().connect<&component_map::on_update<Appearance>>();
}

void Appearance::register_component(void)
{
    component_map::add<Appearance>("appearance");
}
