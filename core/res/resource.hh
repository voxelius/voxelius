#ifndef BE3E6E7A_D7CE_4392_BEBB_1A7AB35C0124
#define BE3E6E7A_D7CE_4392_BEBB_1A7AB35C0124

#include "core/identifier.hh"

constexpr static std::uint32_t RESFLAG_CACHE = 1 << 0;
constexpr static std::uint32_t RESFLAG_CUSTOM = 0xFFFFFF00;

template<typename T>
struct Resource final {
    static std::expected<const void*, std::error_code> load(const std::string& path, std::uint32_t flags);
    static void unload(const void* resource);
};

namespace res::detail
{
struct LoaderInfo final {
    entt::delegate<std::expected<const void*, std::error_code>(const std::string&, std::uint32_t)> load;
    entt::delegate<void(const void*)> unload;
    std::string debug_name;
};
} // namespace res::detail

namespace res::detail
{
void register_loader(entt::id_type type, LoaderInfo&& info);
std::expected<std::shared_ptr<const void>, std::error_code> load(entt::id_type type, std::string_view path, std::uint32_t flags);
std::shared_ptr<const void> find(entt::id_type type, std::string_view path);
} // namespace res::detail

namespace res
{
template<typename T>
void register_loader(std::string_view debug_name);
} // namespace res

namespace res
{
template<typename T>
std::expected<std::shared_ptr<const T>, std::error_code> load_by_path(std::string_view path, std::uint32_t flags = 0);
template<typename T>
std::shared_ptr<const T> find_by_path(std::string_view path);
} // namespace res

namespace res
{
template<typename T>
std::expected<std::shared_ptr<const T>, std::error_code> load(const Identifier& id, std::uint32_t flags = 0);
template<typename T>
std::expected<std::shared_ptr<const T>, std::error_code> load(const Identifier& id, std::string_view subdirectory, std::uint32_t flags = 0);
template<typename T>
std::expected<std::shared_ptr<const T>, std::error_code> load(const Identifier& id, std::string_view subdirectory,
    std::string_view extension, std::uint32_t flags = 0);
} // namespace res

namespace res
{
template<typename T>
std::shared_ptr<const T> find(const Identifier& id);
template<typename T>
std::shared_ptr<const T> find(const Identifier& id, std::string_view subdirectory);
template<typename T>
std::shared_ptr<const T> find(const Identifier& id, std::string_view subdirectory, std::string_view extension);
} // namespace res

namespace res
{
void soft_purge(bool include_cached = false);
void hard_purge(void);
} // namespace res

template<typename T>
void res::register_loader(std::string_view debug_name)
{
    detail::LoaderInfo info {};
    info.load.connect<&Resource<T>::load>();
    info.unload.connect<&Resource<T>::unload>();
    info.debug_name = std::string(debug_name);

    detail::register_loader(entt::type_hash<T>::value(), std::move(info));
}

template<typename T>
std::expected<std::shared_ptr<const T>, std::error_code> res::load_by_path(std::string_view path, std::uint32_t flags)
{
    if(auto result = detail::load(entt::type_hash<T>::value(), path, flags)) {
        return std::static_pointer_cast<const T>(result.value());
    }
    else {
        return std::unexpected(result.error());
    }
}

template<typename T>
std::shared_ptr<const T> res::find_by_path(std::string_view path)
{
    auto result = detail::find(entt::type_hash<T>::value(), path);
    return std::static_pointer_cast<const T>(result);
}

template<typename T>
std::expected<std::shared_ptr<const T>, std::error_code> res::load(const Identifier& id, std::uint32_t flags)
{
    return load_by_path<T>(id.as_file_path({}), flags);
}

template<typename T>
std::expected<std::shared_ptr<const T>, std::error_code> res::load(const Identifier& id, std::string_view subdirectory, std::uint32_t flags)
{
    return load_by_path<T>(id.as_file_path(subdirectory, {}), flags);
}

template<typename T>
std::expected<std::shared_ptr<const T>, std::error_code> res::load(const Identifier& id, std::string_view subdirectory,
    std::string_view extension, std::uint32_t flags)
{
    return load_by_path<T>(id.as_file_path(subdirectory, extension), flags);
}

template<typename T>
std::shared_ptr<const T> res::find(const Identifier& id)
{
    return find_by_path<T>(id.as_file_path({}));
}

template<typename T>
std::shared_ptr<const T> res::find(const Identifier& id, std::string_view subdirectory)
{
    return find_by_path<T>(id.as_file_path(subdirectory, {}));
}

template<typename T>
std::shared_ptr<const T> res::find(const Identifier& id, std::string_view subdirectory, std::string_view extension)
{
    return find_by_path<T>(id.as_file_path(subdirectory, extension));
}

#endif /* BE3E6E7A_D7CE_4392_BEBB_1A7AB35C0124 */
