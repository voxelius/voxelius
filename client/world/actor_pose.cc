#include "client/pch.hh"

#include "client/world/actor_pose.hh"

#include "core/utils/angles.hh"

static Eigen::Matrix3f euler_matrix(const Eigen::Vector3f& angles)
{
    auto radians = utils::radians(angles);

    auto rx = Eigen::AngleAxisf(radians.x(), Eigen::Vector3f::UnitX());
    auto ry = Eigen::AngleAxisf(radians.y(), Eigen::Vector3f::UnitY());
    auto rz = Eigen::AngleAxisf(radians.z(), Eigen::Vector3f::UnitZ());

    return (rz * ry * rx).toRotationMatrix();
}

static Eigen::Vector3f sample_track(const ActorTrack& track, float time)
{
    if(track.keys.empty()) {
        return Eigen::Vector3f::Zero();
    }

    auto first = track.keys.cbegin();
    auto last = std::prev(track.keys.cend());

    if(time <= first->time) {
        return first->value;
    }

    if(time >= last->time) {
        return last->value;
    }

    auto upper = std::upper_bound(first, last, time, [](float value, const ActorKey& key) {
        return value < key.time;
    });

    auto lower = std::prev(upper);
    auto span = upper->time - lower->time;
    auto blend = 0.0f;

    if(span > 0.0f) {
        blend = (time - lower->time) / span;
    }

    if(track.easing == ACTOR_EASING_STEP) {
        return lower->value;
    }

    if(track.easing == ACTOR_EASING_CATMULLROM && track.keys.size() >= 3) {
        auto p0 = lower->value;
        auto p3 = upper->value;

        if(lower != first) {
            p0 = std::prev(lower)->value;
        }

        if(upper != last) {
            p3 = std::next(upper)->value;
        }

        auto t2 = blend * blend;
        auto t3 = t2 * blend;

        auto linear = 0.5f * (upper->value - p0);
        auto quadratic = 0.5f * (2.0f * p0 - 5.0f * lower->value + 4.0f * upper->value - p3);
        auto cubic = 0.5f * (-p0 + 3.0f * lower->value - 3.0f * upper->value + p3);

        return lower->value + linear * blend + quadratic * t2 + cubic * t3;
    }

    return lower->value + (upper->value - lower->value) * blend;
}

static void sample_clip(const ActorClip* clip, float time, std::span<BonePose> out)
{
    if(clip->loop && clip->length > 0.0f) {
        time = std::fmod(time, clip->length);

        if(time < 0.0f) {
            time += clip->length;
        }
    }
    else {
        time = std::clamp(time, 0.0f, clip->length);
    }

    for(const auto& track : clip->tracks) {
        auto value = sample_track(track, time);

        switch(track.channel) {
            case ACTOR_CHANNEL_ROTATION:
                out[track.bone].rotation = value;
                break;

            case ACTOR_CHANNEL_POSITION:
                out[track.bone].position = value;
                break;

            case ACTOR_CHANNEL_SCALE:
                out[track.bone].scale = value;
                break;
        }
    }
}

static void blend_poses(std::span<const BonePose> a, std::span<const BonePose> b, float value, std::span<BonePose> out)
{
    auto count = std::min({ a.size(), b.size(), out.size() });

    for(std::size_t i = 0; i < count; ++i) {
        out[i].rotation = a[i].rotation + (b[i].rotation - a[i].rotation) * value;
        out[i].position = a[i].position + (b[i].position - a[i].position) * value;
        out[i].scale = a[i].scale + (b[i].scale - a[i].scale) * value;
    }
}

static Eigen::Vector3f& channel_value(BonePose& pose, unsigned channel)
{
    if(channel == ACTOR_CHANNEL_ROTATION) {
        return pose.rotation;
    }

    if(channel == ACTOR_CHANNEL_POSITION) {
        return pose.position;
    }

    return pose.scale;
}

static void apply_override(BonePose& pose, unsigned channel, const Eigen::Vector3f& value, float weight)
{
    auto& target = channel_value(pose, channel);

    target += weight * (value - target);
}

static void apply_delta(BonePose& pose, unsigned channel, const Eigen::Vector3f& delta, float weight)
{
    auto& target = channel_value(pose, channel);

    if(channel == ACTOR_CHANNEL_SCALE) {
        target = target.cwiseProduct(Eigen::Vector3f::Ones() + delta * weight);
        return;
    }

    target += delta * weight;
}

void actor_pose::reference(const ActorModel* model, std::span<BonePose> out)
{
    assert(model);

    auto count = std::min(model->bones.size(), out.size());

    for(std::size_t i = 0; i < count; ++i) {
        out[i].rotation = model->bones[i].rest_rotation;
        out[i].position = model->bones[i].rest_position;
        out[i].scale = model->bones[i].rest_scale;
    }
}

void actor_pose::evaluate(const ActorModel* model, const AnimationLayer& layer, const ActorClip* clip, const ActorClip* previous,
    std::span<BonePose> out)
{
    assert(model);

    if(clip == nullptr || layer.weight <= 0.0f) {
        return;
    }

    thread_local std::vector<BonePose> current;
    thread_local std::vector<BonePose> blend_source;

    current.resize(model->bones.size());
    reference(model, current);
    sample_clip(clip, layer.time, current);

    if(previous && layer.blend < 1.0f) {
        blend_source.resize(model->bones.size());
        reference(model, blend_source);
        sample_clip(previous, layer.previous_time, blend_source);
        blend_poses(blend_source, current, layer.blend, current);
    }

    std::span<const float> mask;

    if(layer.mask_index < model->masks.size()) {
        mask = model->masks[layer.mask_index].weights;
    }

    for(const auto& track : clip->tracks) {
        auto weight = layer.weight;

        if(!mask.empty()) {
            weight *= mask[track.bone];
        }

        if(weight <= 0.0f) {
            continue;
        }

        const auto& sampled = channel_value(current[track.bone], track.channel);

        if(layer.mode == animation_blend_mode::ADDITIVE) {
            apply_delta(out[track.bone], track.channel, sampled - track.base, weight);
            continue;
        }

        apply_override(out[track.bone], track.channel, sampled, weight);
    }
}

void actor_pose::compose(const ActorModel* model, const Eigen::Matrix4f& root, std::span<const BonePose> pose,
    std::span<Eigen::Matrix4f> out)
{
    assert(model);

    for(std::size_t index = 0; index < model->bones.size(); index += 1) {
        const auto& bone = model->bones[index];
        auto linear = euler_matrix(pose[index].rotation) * pose[index].scale.asDiagonal();
        auto offset = bone.pivot + pose[index].position;

        Eigen::Matrix4f local = Eigen::Matrix4f::Identity();
        local.block<3, 3>(0, 0) = linear;
        local.block<3, 1>(0, 3) = offset - linear * bone.pivot;

        if(bone.parent < 0) {
            out[index] = root * local;
        }
        else {
            out[index] = out[static_cast<std::size_t>(bone.parent)] * local;
        }
    }
}

Eigen::Matrix4f actor_pose::root_matrix(const Eigen::Vector3f& position, float yaw, float scale)
{
    Eigen::Affine3f transform = Eigen::Affine3f::Identity();
    transform.translate(position);
    transform.rotate(Eigen::AngleAxisf(yaw, Eigen::Vector3f::UnitY()));
    transform.scale(scale);

    return transform.matrix();
}
