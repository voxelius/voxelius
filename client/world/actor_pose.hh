#ifndef C9B3E6A2_7D41_4F58_8A06_2E5C1D9B4F73
#define C9B3E6A2_7D41_4F58_8A06_2E5C1D9B4F73

#include "shared/component/animation.hh"
#include "shared/res/actor_model.hh"

struct BonePose final {
    Eigen::Vector3f rotation;
    Eigen::Vector3f position;
    Eigen::Vector3f scale;
};

namespace actor_pose
{
void reference(const ActorModel* model, std::span<BonePose> out);
void evaluate(const ActorModel* model, const AnimationLayer& layer, const ActorClip* clip, const ActorClip* previous,
    std::span<BonePose> out);
void compose(const ActorModel* model, const Eigen::Matrix4f& root, std::span<const BonePose> pose, std::span<Eigen::Matrix4f> out);
} // namespace actor_pose

namespace actor_pose
{
Eigen::Matrix4f root_matrix(const Eigen::Vector3f& position, float yaw, float scale);
} // namespace actor_pose

#endif /* C9B3E6A2_7D41_4F58_8A06_2E5C1D9B4F73 */
