#include "shared/pch.hh"

#include "shared/component/head.hh"

#include "core/buffer.hh"
#include "core/utils/angles.hh"
#include "core/utils/crc64.hh"

#include "shared/entity/component_map.hh"
#include "shared/utils/lua.hh"

template<>
std::expected<std::any, std::string> Component<Head>::prepare(lua_State* L, int config_idx)
{
    auto offset = utils::opt_fvec<3>(L, config_idx, { 0.0, 0.0, 0.0 });

    if(!offset.has_value()) {
        return std::unexpected<std::string>("offset: a vector of three numbers is required");
    }

    auto offset_value = offset.value();
    return Eigen::Vector3f(offset_value.cast<float>());
}

template<>
void Component<Head>::hash_config(std::uint64_t& hash, const std::any& config)
{
    auto value = std::any_cast<Eigen::Vector3f>(&config);

    if(value) {
        hash = utils::crc64(value, sizeof(*value), hash);
    }
}

template<>
void Component<Head>::connect(entt::registry& registry)
{
    registry.on_update<Head>().connect<&component_map::on_update<Head>>();
}

template<>
void Component<Head>::attach(entt::registry& registry, entt::entity entity, const std::any& config)
{
    assert(std::any_cast<const Eigen::Vector3f>(&config));

    Head head {};
    head.offset = std::any_cast<const Eigen::Vector3f>(config);
    head.angles = Eigen::Vector3f::Zero();

    registry.emplace_or_replace<Head>(entity, std::move(head));
}

template<>
bool Component<Head>::patch(entt::registry& registry, entt::entity entity, lua_State* L, int kv_idx)
{
    auto& current = registry.get<Head>(entity);
    auto angles = utils::opt_fvec<3>(L, kv_idx, current.angles.cast<lua_Number>());

    if(!angles.has_value()) {
        return false;
    }

    registry.patch<Head>(entity, [&](Head& head) {
        auto angles_value = angles.value();
        head.angles = angles_value.cast<float>();
    });

    return true;
}

template<>
void Component<Head>::encode_net(entt::registry& registry, entt::entity entity, WriteBuffer& buffer)
{
    const auto& head = registry.get<Head>(entity);
    buffer.write_vector<float, 3>(head.angles);
}

template<>
void Component<Head>::decode_net(entt::registry& registry, entt::entity entity, ReadBuffer& buffer)
{
    registry.patch<Head>(entity, [&](Head& head) {
        head.angles = buffer.read_vector<float, 3>();
    });
}

template<>
void Component<Head>::encode_dat(entt::registry& registry, entt::entity entity, WriteBuffer& buffer)
{
    const auto& head = registry.get<Head>(entity);
    buffer.write_vector<float, 3>(head.angles);
    buffer.write_vector<float, 3>(head.offset);
}

template<>
void Component<Head>::decode_dat(entt::registry& registry, entt::entity entity, ReadBuffer& buffer)
{
    registry.patch<Head>(entity, [&](Head& head) {
        head.angles = buffer.read_vector<float, 3>();
        head.offset = buffer.read_vector<float, 3>();
    });
}

template<>
void Component<Head>::interpolate(entt::registry& registry, entt::entity entity, float alpha)
{
    auto current = registry.try_get<Head>(entity);
    auto previous = registry.try_get<Head_Prev>(entity);
    auto interp = registry.try_get<Head_Intr>(entity);

    if(current == nullptr || previous == nullptr || interp == nullptr) {
        return;
    }

    auto yaw_delta = utils::wrap_angle_180(current->angles[1] - previous->angles[1]);
    interp->angles[0] = std::lerp(previous->angles[0], current->angles[0], alpha);
    interp->angles[1] = previous->angles[1] + yaw_delta * alpha;
    interp->angles[2] = std::lerp(previous->angles[2], current->angles[2], alpha);

    interp->offset.x() = std::lerp(previous->offset.x(), current->offset.x(), alpha);
    interp->offset.y() = std::lerp(previous->offset.y(), current->offset.y(), alpha);
    interp->offset.z() = std::lerp(previous->offset.z(), current->offset.z(), alpha);
}

void Head::register_component(void)
{
    component_map::add<Head>("head");
}
