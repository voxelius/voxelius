#include "shared/pch.hh"

#include "shared/res/block_collision.hh"

#include "core/res/resource.hh"
#include "core/utils/json.hh"
#include "core/utils/physfs.hh"

static std::optional<Eigen::AlignedBox3f> parse_aabb(const JSON_Object* object)
{
    if(object == nullptr) {
        return std::nullopt;
    }

    auto min = utils::parse_vector<float, 3>(object, "min");
    auto max = utils::parse_vector<float, 3>(object, "max");

    if(min.has_value() && max.has_value()) {
        Eigen::AlignedBox3f aabb {};
        aabb.min() = 0.0625f * min.value();
        aabb.max() = 0.0625f * max.value();

        return aabb;
    }

    return std::nullopt;
}

template<>
std::expected<const void*, std::error_code> Resource<BlockCollision>::load(const std::string& path, std::uint32_t flags)
{
    std::string source;
    std::error_code error;
    utils::read_file_vfs(path.c_str(), source, error);

    if(error) {
        return std::unexpected(error);
    }

    auto jsonv = json_parse_string(source.c_str());
    auto json = json_value_get_object(jsonv);

    if(jsonv == nullptr) {
        msg::log_warning("{}: parse error", path);
        return std::unexpected(std::make_error_code(std::errc::invalid_argument));
    }

    if(json == nullptr) {
        msg::log_warning("{}: malformed JSON", path);
        json_value_free(jsonv);
        return std::unexpected(std::make_error_code(std::errc::invalid_argument));
    }

    auto elements = json_object_get_array(json, "elements");
    auto num_elements = json_array_get_count(elements);

    BlockCollision collision {};
    collision.elements.reserve(num_elements);

    for(std::size_t i = 0; i < num_elements; ++i) {
        auto element = json_array_get_object(elements, i);
        auto aabb = parse_aabb(element);

        if(!aabb.has_value()) {
            msg::log_warning("{}: invalid element at index {}", path, i);
            json_value_free(jsonv);
            return std::unexpected(std::make_error_code(std::errc::invalid_argument));
        }

        collision.bounds.extend(aabb.value());
        collision.elements.push_back(std::move(aabb.value()));
    }

    json_value_free(jsonv);

    return new BlockCollision(std::move(collision));
}

template<>
void Resource<BlockCollision>::unload(const void* resource)
{
    delete static_cast<const BlockCollision*>(resource);
}

void BlockCollision::register_resource(void)
{
    res::register_loader<BlockCollision>("BlockCollision");
}
