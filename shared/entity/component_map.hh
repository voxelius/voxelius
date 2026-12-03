#ifndef AFD5DBFC_92AA_4C82_85A9_F6FC3D3C4ADE
#define AFD5DBFC_92AA_4C82_85A9_F6FC3D3C4ADE

#include "shared/entity/component.hh"

struct DirtyMarker final {
    std::vector<bool> markers;
};

namespace component_map::detail
{
struct FunctionTable final {
    entt::delegate<std::expected<std::any, std::string>(lua_State*, int)> prepare;
    entt::delegate<void(entt::registry&, entt::entity, const std::any&)> attach;
    entt::delegate<bool(entt::registry&, entt::entity, lua_State*, int)> patch;
    entt::delegate<void(entt::registry&, entt::entity, WriteBuffer&)> encode_net;
    entt::delegate<void(entt::registry&, entt::entity, ReadBuffer&)> decode_net;
    entt::delegate<void(entt::registry&, entt::entity, WriteBuffer&)> encode_dat;
    entt::delegate<void(entt::registry&, entt::entity, ReadBuffer&)> decode_dat;
    entt::delegate<void(entt::registry&, entt::entity, float)> interpolate;
    entt::delegate<void(entt::registry&)> connect;
    entt::delegate<void(std::uint64_t&, const std::any&)> hash_config;
};
} // namespace component_map::detail

namespace component_map::detail
{
component_id_type add(entt::id_type type, std::string_view name, std::string_view type_name, FunctionTable functions);
component_id_type from_type(entt::id_type type);
} // namespace component_map::detail

namespace component_map::detail
{
void mark_dirty(entt::registry& registry, component_id_type id, entt::entity entity);
} // namespace component_map::detail

namespace component_map
{
template<typename T>
void on_update(entt::registry& registry, entt::entity entity);
} // namespace component_map

namespace component_map
{
template<typename T>
component_id_type add(std::string_view name);
template<typename T>
component_id_type from_type(void);
component_id_type from_name(std::string_view name);
} // namespace component_map

namespace component_map
{
std::string_view name_of(component_id_type id);
} // namespace component_map

namespace component_map
{
std::expected<std::any, std::string> prepare(component_id_type id, lua_State* L, int config_idx);
bool attach(entt::registry& registry, component_id_type id, entt::entity entity, const std::any& config);
bool patch(entt::registry& registry, component_id_type id, entt::entity entity, lua_State* L, int kv_idx);
void encode_net(entt::registry& registry, component_id_type id, entt::entity entity, WriteBuffer& buffer);
void decode_net(entt::registry& registry, component_id_type id, entt::entity entity, ReadBuffer& buffer);
void encode_dat(entt::registry& registry, component_id_type id, entt::entity entity, WriteBuffer& buffer);
void decode_dat(entt::registry& registry, component_id_type id, entt::entity entity, ReadBuffer& buffer);
void hash_config(std::uint64_t& hash, component_id_type id, const std::any& config);
} // namespace component_map

namespace component_map
{
void connect_all(entt::registry& registry);
} // namespace component_map

namespace component_map
{
void mark_dirty(entt::registry& registry, component_id_type id, entt::entity entity);
} // namespace component_map

namespace component_map
{
void interpolate(entt::registry& registry, entt::entity entity, float alpha);
} // namespace component_map

template<typename T>
void component_map::on_update(entt::registry& registry, entt::entity entity)
{
    static auto id = from_type<T>();

    detail::mark_dirty(registry, id, entity);
}

template<typename T>
component_id_type component_map::add(std::string_view name)
{
    detail::FunctionTable functions {};
    functions.prepare.connect<&Component<T>::prepare>();
    functions.attach.connect<&Component<T>::attach>();
    functions.patch.connect<&Component<T>::patch>();
    functions.encode_net.connect<&Component<T>::encode_net>();
    functions.decode_net.connect<&Component<T>::decode_net>();
    functions.encode_dat.connect<&Component<T>::encode_dat>();
    functions.decode_dat.connect<&Component<T>::decode_dat>();
    functions.connect.connect<&Component<T>::connect>();

    if constexpr(requires { &Component<T>::interpolate; }) {
        functions.interpolate.connect<&Component<T>::interpolate>();
    }

    if constexpr(requires { &Component<T>::hash_config; }) {
        functions.hash_config.connect<&Component<T>::hash_config>();
    }

    return detail::add(entt::type_hash<T>::value(), name, entt::type_name<T>::value(), std::move(functions));
}

template<typename T>
component_id_type component_map::from_type(void)
{
    return detail::from_type(entt::type_hash<T>::value());
}

#endif /* AFD5DBFC_92AA_4C82_85A9_F6FC3D3C4ADE */
