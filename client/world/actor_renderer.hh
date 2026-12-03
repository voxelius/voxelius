#ifndef D6B1F8A3_27C4_4E95_9B60_3A8F5D1C7E02
#define D6B1F8A3_27C4_4E95_9B60_3A8F5D1C7E02

struct ActorVertex final {
    Eigen::Vector3f position;
    Eigen::Vector3f normal;
    Eigen::Vector2f uv;
    float shade;
    float sky_light;
    float block_light;
};

namespace actor_renderer
{
void init(void);
void shutdown(void);
void render(void);
} // namespace actor_renderer

#endif /* D6B1F8A3_27C4_4E95_9B60_3A8F5D1C7E02 */
