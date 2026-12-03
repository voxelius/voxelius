#include "shared/pch.hh"

#include "shared/res/actor_model.hh"

#include "core/res/resource.hh"
#include "core/utils/angles.hh"
#include "core/utils/crc64.hh"
#include "core/utils/json.hh"
#include "core/utils/physfs.hh"

enum actor_face : unsigned {
    ACTOR_FACE_NORTH = 0,
    ACTOR_FACE_SOUTH,
    ACTOR_FACE_EAST,
    ACTOR_FACE_WEST,
    ACTOR_FACE_UP,
    ACTOR_FACE_DOWN,
};

constexpr static std::array ACTOR_FACE_NAMES = {
    std::string_view("north"),
    std::string_view("south"),
    std::string_view("east"),
    std::string_view("west"),
    std::string_view("up"),
    std::string_view("down"),
};

constexpr static std::size_t ACTOR_FACE_COUNT = ACTOR_FACE_NAMES.size();

struct ActorCubeUv final {
    std::array<std::optional<Eigen::Vector4f>, ACTOR_FACE_COUNT> rects; // U0, V0, U1, V1 in texels
};

// The same shade table Minecraft uses for entity models
static const std::array ACTOR_FACE_GEOMETRY = {
    std::make_pair(Eigen::Vector3f(0.0f, 0.0f, -1.0f), 0.8f),
    std::make_pair(Eigen::Vector3f(0.0f, 0.0f, 1.0f), 0.8f),
    std::make_pair(Eigen::Vector3f(1.0f, 0.0f, 0.0f), 0.6f),
    std::make_pair(Eigen::Vector3f(-1.0f, 0.0f, 0.0f), 0.6f),
    std::make_pair(Eigen::Vector3f(0.0f, 1.0f, 0.0f), 1.0f),
    std::make_pair(Eigen::Vector3f(0.0f, -1.0f, 0.0f), 0.5f),
};

static std::array<Eigen::Vector3f, 4> face_corners(actor_face face, const Eigen::Vector3f& min, const Eigen::Vector3f& max)
{
    std::array<Eigen::Vector3f, 4> result {};

    switch(face) {
        case ACTOR_FACE_NORTH:
            result[0] = Eigen::Vector3f(max.x(), max.y(), min.z());
            result[1] = Eigen::Vector3f(min.x(), max.y(), min.z());
            result[2] = Eigen::Vector3f(min.x(), min.y(), min.z());
            result[3] = Eigen::Vector3f(max.x(), min.y(), min.z());
            break;

        case ACTOR_FACE_SOUTH:
            result[0] = Eigen::Vector3f(min.x(), max.y(), max.z());
            result[1] = Eigen::Vector3f(max.x(), max.y(), max.z());
            result[2] = Eigen::Vector3f(max.x(), min.y(), max.z());
            result[3] = Eigen::Vector3f(min.x(), min.y(), max.z());
            break;

        case ACTOR_FACE_EAST:
            result[0] = Eigen::Vector3f(max.x(), max.y(), max.z());
            result[1] = Eigen::Vector3f(max.x(), max.y(), min.z());
            result[2] = Eigen::Vector3f(max.x(), min.y(), min.z());
            result[3] = Eigen::Vector3f(max.x(), min.y(), max.z());
            break;

        case ACTOR_FACE_WEST:
            result[0] = Eigen::Vector3f(min.x(), max.y(), min.z());
            result[1] = Eigen::Vector3f(min.x(), max.y(), max.z());
            result[2] = Eigen::Vector3f(min.x(), min.y(), max.z());
            result[3] = Eigen::Vector3f(min.x(), min.y(), min.z());
            break;

        case ACTOR_FACE_UP:
            result[0] = Eigen::Vector3f(min.x(), max.y(), min.z());
            result[1] = Eigen::Vector3f(max.x(), max.y(), min.z());
            result[2] = Eigen::Vector3f(max.x(), max.y(), max.z());
            result[3] = Eigen::Vector3f(min.x(), max.y(), max.z());
            break;

        case ACTOR_FACE_DOWN:
            result[0] = Eigen::Vector3f(min.x(), min.y(), max.z());
            result[1] = Eigen::Vector3f(max.x(), min.y(), max.z());
            result[2] = Eigen::Vector3f(max.x(), min.y(), min.z());
            result[3] = Eigen::Vector3f(min.x(), min.y(), min.z());
            break;
    }

    return result;
}

static void box_uv(actor_face face, const Eigen::Vector3f& size, const Eigen::Vector2f& offset, Eigen::Vector4f& out)
{
    auto width = size.x();
    auto height = size.y();
    auto depth = size.z();
    auto u = offset.x();
    auto v = offset.y();

    switch(face) {
        case ACTOR_FACE_NORTH:
            out = Eigen::Vector4f(u + depth, v + depth, u + depth + width, v + depth + height);
            break;

        case ACTOR_FACE_SOUTH:
            out = Eigen::Vector4f(u + depth + width + depth, v + depth, u + depth + width + depth + width, v + depth + height);
            break;

        case ACTOR_FACE_EAST:
            out = Eigen::Vector4f(u, v + depth, u + depth, v + depth + height);
            break;

        case ACTOR_FACE_WEST:
            out = Eigen::Vector4f(u + depth + width, v + depth, u + depth + width + depth, v + depth + height);
            break;

        // Blockbench stores the cap faces with reversed corners: the u and v
        // extents are signed, and the quad corner order applies the flip
        case ACTOR_FACE_UP:
            out = Eigen::Vector4f(u + depth + width, v + depth, u + depth, v);
            break;

        case ACTOR_FACE_DOWN:
            out = Eigen::Vector4f(u + depth + width + width, v, u + depth + width, v + depth);
            break;
    }
}

static const Eigen::Matrix3f& face_rotation(const Eigen::Vector3f& angles)
{
    static thread_local Eigen::Matrix3f result;

    auto radians = utils::radians(angles);

    auto rx = Eigen::AngleAxisf(radians.x(), Eigen::Vector3f::UnitX());
    auto ry = Eigen::AngleAxisf(radians.y(), Eigen::Vector3f::UnitY());
    auto rz = Eigen::AngleAxisf(radians.z(), Eigen::Vector3f::UnitZ());

    result = (rz * ry * rx).toRotationMatrix();

    return result;
}

static void rotate_cube(const Eigen::Vector3f& pivot, const Eigen::Vector3f& angles, std::array<Eigen::Vector3f, 4>& positions,
    Eigen::Vector3f& normal)
{
    if(angles.isZero()) {
        return;
    }

    auto& rotation = face_rotation(angles);

    for(auto& position : positions) {
        position = pivot + rotation * (position - pivot);
    }

    normal = rotation * normal;
}

static std::optional<std::string_view> parse_name(const JSON_Object* object)
{
    auto name = json_object_get_string(object, "name");

    if(name == nullptr) {
        return std::nullopt;
    }

    return std::string_view(name);
}

static bool parse_uv(const JSON_Value* value, const Eigen::Vector3f& size, ActorCubeUv& uv)
{
    if(value == nullptr) {
        return false;
    }

    if(json_value_get_type(value) == JSONArray) {
        auto array = json_value_get_array(value);

        if(json_array_get_count(array) != 2) {
            return false;
        }

        Eigen::Vector2f offset;
        offset.x() = static_cast<float>(json_array_get_number(array, 0));
        offset.y() = static_cast<float>(json_array_get_number(array, 1));

        for(std::size_t i = 0; i < ACTOR_FACE_COUNT; ++i) {
            box_uv(static_cast<actor_face>(i), size, offset, uv.rects[i].emplace());
        }

        return true;
    }

    auto object = json_value_get_object(value);

    if(object == nullptr) {
        return false;
    }

    for(std::size_t i = 0; i < ACTOR_FACE_COUNT; ++i) {
        auto face = json_object_get_array(object, ACTOR_FACE_NAMES[i].data());

        if(face == nullptr) {
            continue;
        }

        if(json_array_get_count(face) != 4) {
            return false;
        }

        Eigen::Vector4f rect;
        rect.x() = static_cast<float>(json_array_get_number(face, 0));
        rect.y() = static_cast<float>(json_array_get_number(face, 1));
        rect.z() = rect.x() + static_cast<float>(json_array_get_number(face, 2));
        rect.w() = rect.y() + static_cast<float>(json_array_get_number(face, 3));

        uv.rects[i] = rect;
    }

    return true;
}

static bool parse_cube(const JSON_Object* object, std::uint16_t bone, const Eigen::Vector2f& texture_size, ActorModel& model)
{
    auto min = utils::parse_vector<float, 3>(object, "min");
    auto max = utils::parse_vector<float, 3>(object, "max");

    if(min == std::nullopt || max == std::nullopt) {
        return false;
    }

    auto size = max.value() - min.value();
    auto inflate = utils::parse_vector<float, 3>(object, "inflate");

    Eigen::Vector3f low = min.value();
    Eigen::Vector3f high = max.value();

    if(inflate.has_value()) {
        low -= inflate.value();
        high += inflate.value();
    }

    ActorCubeUv uv {};
    auto uv_value = json_object_get_value(object, "uv");

    if(!parse_uv(uv_value, size, uv)) {
        return false;
    }

    auto mirror = json_object_has_value(object, "mirror") && json_object_get_boolean(object, "mirror");

    if(mirror) {
        std::swap(uv.rects[ACTOR_FACE_EAST], uv.rects[ACTOR_FACE_WEST]);
    }

    auto pivot = utils::parse_vector<float, 3>(object, "pivot").value_or(Eigen::Vector3f::Zero());
    auto rotation = utils::parse_vector<float, 3>(object, "rotation").value_or(Eigen::Vector3f::Zero());
    auto alpha = 1.0f;

    if(json_object_has_value(object, "alpha")) {
        alpha = static_cast<float>(json_object_get_number(object, "alpha"));
    }

    std::uint8_t layer = 0;
    auto layer_name = json_object_get_string(object, "layer");

    if(layer_name) {
        auto it = std::find(model.layer_names.cbegin(), model.layer_names.cend(), std::string_view(layer_name));

        if(it == model.layer_names.cend()) {
            msg::log_warning("actor model: unknown layer {}, using base", layer_name);
        }
        else {
            layer = static_cast<std::uint8_t>(std::distance(model.layer_names.cbegin(), it));
        }
    }

    for(std::size_t i = 0; i < ACTOR_FACE_COUNT; ++i) {
        if(uv.rects[i] == std::nullopt) {
            continue;
        }

        auto rect = uv.rects[i].value();

        if(mirror) {
            rect = Eigen::Vector4f(texture_size.x() - rect.z(), rect.y(), texture_size.x() - rect.x(), rect.w());
        }

        const auto& [normal, shade] = ACTOR_FACE_GEOMETRY[i];

        ActorQuad quad {};
        quad.positions = face_corners(static_cast<actor_face>(i), low, high);
        quad.normal = normal;
        quad.shade = shade;
        quad.alpha = alpha;
        quad.bone = bone;
        quad.layer = layer;

        quad.uvs[0] = Eigen::Vector2f(rect.x(), rect.y()).cwiseQuotient(texture_size);
        quad.uvs[1] = Eigen::Vector2f(rect.z(), rect.y()).cwiseQuotient(texture_size);
        quad.uvs[2] = Eigen::Vector2f(rect.z(), rect.w()).cwiseQuotient(texture_size);
        quad.uvs[3] = Eigen::Vector2f(rect.x(), rect.w()).cwiseQuotient(texture_size);

        rotate_cube(pivot, rotation, quad.positions, quad.normal);

        // Face corners follow the texture, not the winding: flip the order so
        // a counter-clockwise triangle front face culls the box interior
        auto edge_a = quad.positions[1] - quad.positions[0];
        auto edge_b = quad.positions[2] - quad.positions[0];

        if(edge_a.cross(edge_b).dot(quad.normal) < 0.0f) {
            std::swap(quad.positions[1], quad.positions[3]);
            std::swap(quad.uvs[1], quad.uvs[3]);
        }

        model.quads.push_back(std::move(quad));
    }

    return true;
}

static bool parse_locators(const JSON_Object* object, std::uint16_t bone, ActorModel& model)
{
    auto locators = json_object_get_object(object, "locators");

    if(locators == nullptr) {
        return true;
    }

    auto count = json_object_get_count(locators);

    for(std::size_t i = 0; i < count; ++i) {
        auto name = json_object_get_name(locators, i);
        auto offset = utils::parse_vector<float, 3>(json_object_get_value(locators, name));

        if(offset == std::nullopt) {
            return false;
        }

        ActorLocator locator {};
        locator.name_hash = actor::hash_name(name);
        locator.bone = bone;
        locator.offset = offset.value();

        model.locators.push_back(std::move(locator));
    }

    return true;
}

static bool parse_bones(const JSON_Object* object, const Eigen::Vector2f& texture_size, ActorModel& model)
{
    auto bones = json_object_get_array(object, "bones");

    if(bones == nullptr) {
        return false;
    }

    auto count = json_array_get_count(bones);

    if(count == 0 || count > ACTOR_BONE_MAX) {
        return false;
    }

    for(std::size_t i = 0; i < count; ++i) {
        auto source = json_array_get_object(bones, i);

        if(source == nullptr) {
            return false;
        }

        auto name = parse_name(source);

        if(name == std::nullopt) {
            return false;
        }

        ActorBone bone {};
        bone.name_hash = actor::hash_name(name.value());
        bone.parent = -1;
        bone.pivot = utils::parse_vector<float, 3>(source, "pivot").value_or(Eigen::Vector3f::Zero());
        bone.rest_rotation = utils::parse_vector<float, 3>(source, "rotation").value_or(Eigen::Vector3f::Zero());
        bone.rest_position = Eigen::Vector3f::Zero();
        bone.rest_scale = Eigen::Vector3f::Ones();

        auto parent = json_object_get_string(source, "parent");

        if(parent) {
            auto found = false;

            for(std::size_t j = 0; j < model.bones.size(); ++j) {
                if(model.bones[j].name_hash == actor::hash_name(parent)) {
                    bone.parent = static_cast<std::int16_t>(j);
                    found = true;
                    break;
                }
            }

            if(!found) {
                msg::log_warning("actor model: bone {} has an unknown parent {}", name.value(), parent);
                return false;
            }
        }

        auto index = static_cast<std::uint16_t>(model.bones.size());
        model.bones.push_back(std::move(bone));

        auto cubes = json_object_get_array(source, "cubes");

        if(cubes) {
            auto cube_count = json_array_get_count(cubes);

            for(std::size_t j = 0; j < cube_count; ++j) {
                auto cube = json_array_get_object(cubes, j);

                if(cube == nullptr || !parse_cube(cube, index, texture_size, model)) {
                    msg::log_warning("actor model: bone {} has an invalid cube {}", name.value(), j);
                    return false;
                }
            }
        }

        if(!parse_locators(source, index, model)) {
            return false;
        }
    }

    return true;
}

static bool parse_masks(const JSON_Object* object, ActorModel& model)
{
    auto masks = json_object_get_object(object, "masks");

    if(masks == nullptr) {
        return true;
    }

    auto count = json_object_get_count(masks);
    auto bone_count = model.bones.size();

    for(std::size_t i = 0; i < count; ++i) {
        auto name = json_object_get_name(masks, i);
        auto bones = json_object_get_array(masks, name);

        if(bones == nullptr) {
            return false;
        }

        ActorMask mask {};
        mask.name_hash = actor::hash_name(name);
        mask.weights.resize(bone_count, 0.0f);

        auto mask_count = json_array_get_count(bones);

        for(std::size_t j = 0; j < mask_count; ++j) {
            auto bone_name = json_array_get_string(bones, j);

            if(bone_name == nullptr) {
                return false;
            }

            auto index = model.find_bone(actor::hash_name(bone_name));

            if(index < 0) {
                msg::log_warning("actor model: mask {} names an unknown bone {}", name, bone_name);
                continue;
            }

            mask.weights[static_cast<std::size_t>(index)] = 1.0f;
        }

        model.masks.push_back(std::move(mask));
    }

    return true;
}

static unsigned parse_easing(const char* value)
{
    if(value == nullptr) {
        return ACTOR_EASING_LINEAR;
    }

    if(std::string_view(value) == "step") {
        return ACTOR_EASING_STEP;
    }

    if(std::string_view(value) == "catmullrom") {
        return ACTOR_EASING_CATMULLROM;
    }

    return ACTOR_EASING_LINEAR;
}

static bool parse_track(const JSON_Array* keys, std::uint16_t bone, unsigned channel, ActorTrack& track)
{
    auto count = json_array_get_count(keys);

    if(count == 0) {
        return false;
    }

    track.bone = bone;
    track.channel = channel;
    track.easing = ACTOR_EASING_LINEAR;
    track.keys.reserve(count);

    for(std::size_t i = 0; i < count; ++i) {
        auto entry = json_array_get_array(keys, i);

        if(entry == nullptr || json_array_get_count(entry) < 2) {
            return false;
        }

        auto time = static_cast<float>(json_array_get_number(entry, 0));
        auto value = json_array_get_value(entry, 1);

        if(json_array_get_count(entry) >= 3) {
            track.easing = parse_easing(json_array_get_string(entry, 2));
        }

        if(json_value_get_type(value) == JSONObject) {
            auto object = json_value_get_object(value);
            auto pre = utils::parse_vector<float, 3>(json_object_get_value(object, "pre"));
            auto post = utils::parse_vector<float, 3>(json_object_get_value(object, "post"));

            if(pre.has_value()) {
                ActorKey key_pre {};
                key_pre.time = time;
                key_pre.value = pre.value();

                track.keys.push_back(std::move(key_pre));
            }

            if(post.has_value()) {
                ActorKey key_post {};
                key_post.time = time;
                key_post.value = post.value();

                track.keys.push_back(std::move(key_post));
            }

            continue;
        }

        auto key = utils::parse_vector<float, 3>(value);

        if(key == std::nullopt) {
            return false;
        }

        ActorKey sample {};
        sample.time = time;
        sample.value = key.value();

        track.keys.push_back(std::move(sample));
    }

    if(track.keys.empty()) {
        return false;
    }

    std::sort(track.keys.begin(), track.keys.end(), [](const ActorKey& a, const ActorKey& b) {
        return a.time < b.time;
    });

    track.base = track.keys.front().value;

    return true;
}

static bool parse_clips(const JSON_Object* object, ActorModel& model)
{
    auto clips = json_object_get_object(object, "clips");

    if(clips == nullptr) {
        return true;
    }

    constexpr static std::array CHANNELS = {
        std::pair(std::string_view("rotation"), unsigned(ACTOR_CHANNEL_ROTATION)),
        std::pair(std::string_view("position"), unsigned(ACTOR_CHANNEL_POSITION)),
        std::pair(std::string_view("scale"), unsigned(ACTOR_CHANNEL_SCALE)),
    };

    auto count = json_object_get_count(clips);

    for(std::size_t i = 0; i < count; ++i) {
        auto name = json_object_get_name(clips, i);
        auto source = json_object_get_object(clips, name);

        if(source == nullptr) {
            return false;
        }

        auto length = utils::parse_arithmetic<float>(source, "length");

        if(length == std::nullopt || length.value() <= 0.0f) {
            msg::log_warning("actor model: clip {} has no length", name);
            return false;
        }

        ActorClip clip {};
        clip.name_hash = actor::hash_name(name);
        clip.length = length.value();
        clip.loop = json_object_has_value(source, "loop") && json_object_get_boolean(source, "loop");
        clip.hold = json_object_has_value(source, "hold") && json_object_get_boolean(source, "hold");

        auto bones = json_object_get_object(source, "bones");

        if(bones == nullptr) {
            msg::log_warning("actor model: clip {} has no bones", name);
            continue;
        }

        auto bone_count = json_object_get_count(bones);

        for(std::size_t j = 0; j < bone_count; ++j) {
            auto bone_name = json_object_get_name(bones, j);
            auto bone_index = model.find_bone(actor::hash_name(bone_name));

            if(bone_index < 0) {
                msg::log_warning("actor model: clip {} names an unknown bone {}", name, bone_name);
                continue;
            }

            auto channels = json_object_get_object(bones, bone_name);

            if(channels == nullptr) {
                return false;
            }

            for(const auto& [channel_name, channel] : CHANNELS) {
                auto keys = json_object_get_array(channels, channel_name.data());

                if(keys == nullptr) {
                    continue;
                }

                ActorTrack track {};

                if(!parse_track(keys, static_cast<std::uint16_t>(bone_index), channel, track)) {
                    msg::log_warning("actor model: clip {} has an invalid {} track for {}", name, channel_name, bone_name);
                    continue;
                }

                clip.tracks.push_back(std::move(track));
            }
        }

        model.clips.push_back(std::move(clip));
    }

    return true;
}

static bool parse_layer_names(const JSON_Object* object, ActorModel& model)
{
    auto layers = json_object_get_array(object, "layers");

    model.layer_names.clear();

    if(layers == nullptr) {
        model.layer_names.emplace_back("base");
        return true;
    }

    auto count = json_array_get_count(layers);

    if(count == 0 || count > ACTOR_LAYER_MAX) {
        return false;
    }

    for(std::size_t i = 0; i < count; ++i) {
        auto name = json_array_get_string(layers, i);

        if(name == nullptr) {
            return false;
        }

        model.layer_names.emplace_back(name);
    }

    return true;
}

static void sort_quads_by_layer(ActorModel& model)
{
    std::stable_sort(model.quads.begin(), model.quads.end(), [](const ActorQuad& a, const ActorQuad& b) {
        return a.layer < b.layer;
    });

    for(auto& range : model.layers) {
        range.first_quad = 0;
        range.quad_count = 0;
    }

    for(std::size_t i = 0; i < model.quads.size(); ++i) {
        auto& range = model.layers[model.quads[i].layer];

        if(range.quad_count == 0) {
            range.first_quad = static_cast<std::uint32_t>(i);
        }

        range.quad_count += 1;
    }
}

static bool parse_texture(const JSON_Object* object, ActorModel& model, Eigen::Vector2f& texture_size)
{
    auto texture = json_object_get_object(object, "texture");

    if(texture == nullptr) {
        return false;
    }

    auto width = utils::parse_arithmetic<unsigned>(texture, "width");
    auto height = utils::parse_arithmetic<unsigned>(texture, "height");

    if(width == std::nullopt || height == std::nullopt) {
        return false;
    }

    if(width.value() == 0 || height.value() == 0) {
        return false;
    }

    model.texture_width = width.value();
    model.texture_height = height.value();
    texture_size = Eigen::Vector2f(static_cast<float>(model.texture_width), static_cast<float>(model.texture_height));

    return true;
}

static void parse_bounds(const JSON_Object* object, ActorModel& model)
{
    auto bounds = json_object_get_object(object, "bounds");

    if(bounds == nullptr) {
        return;
    }

    auto width = utils::parse_arithmetic<float>(bounds, "width").value_or(1.0f);
    auto height = utils::parse_arithmetic<float>(bounds, "height").value_or(2.0f);
    auto depth = utils::parse_arithmetic<float>(bounds, "depth").value_or(1.0f);

    model.bounds_min = Eigen::Vector3f(-0.5f * width, 0.0f, -0.5f * depth);
    model.bounds_max = Eigen::Vector3f(0.5f * width, height, 0.5f * depth);
}

template<>
std::expected<const void*, std::error_code> Resource<ActorModel>::load(const std::string& path, std::uint32_t flags)
{
    std::string source;
    std::error_code error;
    utils::read_file_vfs(path.c_str(), source, error);

    if(error) {
        return std::unexpected(error);
    }

    auto jsonv = json_parse_string(source.c_str());

    if(jsonv == nullptr) {
        msg::log_warning("{}: parse error", path);
        return std::unexpected(std::make_error_code(std::errc::invalid_argument));
    }

    auto json = json_value_get_object(jsonv);

    if(json == nullptr) {
        msg::log_warning("{}: malformed JSON", path);
        json_value_free(jsonv);
        return std::unexpected(std::make_error_code(std::errc::invalid_argument));
    }

    ActorModel model {};
    Eigen::Vector2f texture_size = Eigen::Vector2f::Zero();

    bool parsed = parse_texture(json, model, texture_size);

    parsed = parsed && parse_layer_names(json, model);
    parsed = parsed && parse_bones(json, texture_size, model);
    parsed = parsed && parse_masks(json, model);
    parsed = parsed && parse_clips(json, model);

    if(!parsed) {
        msg::log_warning("{}: invalid actor model", path);
        json_value_free(jsonv);
        return std::unexpected(std::make_error_code(std::errc::invalid_argument));
    }

    model.scale = utils::parse_arithmetic<float>(json, "scale").value_or(1.0f);
    parse_bounds(json, model);
    sort_quads_by_layer(model);

    json_value_free(jsonv);

    return new ActorModel(std::move(model));
}

template<>
void Resource<ActorModel>::unload(const void* data)
{
    delete static_cast<const ActorModel*>(data);
}

std::uint64_t actor::hash_name(std::string_view name)
{
    if(name.empty()) {
        return 0;
    }

    return utils::crc64(std::span(name.data(), name.size()));
}

const ActorClip* ActorModel::find_clip(std::uint64_t name_hash) const
{
    for(const auto& clip : clips) {
        if(clip.name_hash == name_hash) {
            return &clip;
        }
    }

    return nullptr;
}

const ActorMask* ActorModel::find_mask(std::uint64_t name_hash) const
{
    if(name_hash == 0) {
        return nullptr;
    }

    for(const auto& mask : masks) {
        if(mask.name_hash == name_hash) {
            return &mask;
        }
    }

    return nullptr;
}

const ActorLocator* ActorModel::find_locator(std::uint64_t name_hash) const
{
    for(const auto& locator : locators) {
        if(locator.name_hash == name_hash) {
            return &locator;
        }
    }

    return nullptr;
}

std::int16_t ActorModel::find_bone(std::uint64_t name_hash) const
{
    for(std::size_t i = 0; i < bones.size(); ++i) {
        if(bones[i].name_hash == name_hash) {
            return static_cast<std::int16_t>(i);
        }
    }

    return -1;
}

void ActorModel::register_resource(void)
{
    res::register_loader<ActorModel>("ActorModel");
}
