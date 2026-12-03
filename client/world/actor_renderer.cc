#include "client/pch.hh"

#include "client/world/actor_renderer.hh"

#include "core/camera.hh"
#include "core/cvar/boolean.hh"
#include "core/cvar/host.hh"
#include "core/exception.hh"
#include "core/identifier.hh"

#include "shared/component/animation.hh"
#include "shared/component/appearance.hh"
#include "shared/component/transform.hh"
#include "shared/res/actor_model.hh"
#include "shared/utils/coord.hh"
#include "shared/world/actor_registry.hh"
#include "shared/world/world.hh"

#include "client/camera.hh"
#include "client/constant.hh"
#include "client/fog.hh"
#include "client/globals.hh"
#include "client/lighting.hh"
#include "client/shader_program.hh"
#include "client/world/actor_pose.hh"
#include "client/world/skin_cache.hh"

constexpr static unsigned FOG_MODEL = 0;

struct ActorBatch final {
    GLuint texture;
    std::uint32_t first_index;
    std::uint32_t index_count;
};

static ShaderProgram s_program;
static std::size_t su_ViewProjection;
static std::size_t su_CameraLocal;
static std::size_t su_SkinTexture;
static std::size_t su_FogColor;
static std::size_t su_SkyColor;
static std::size_t su_BlockColor;
static std::size_t su_Ambient;
static std::size_t su_ViewDistance;

static GLuint s_vao;
static GLuint s_vbo;
static GLuint s_ibo;

static std::vector<ActorVertex> s_vertices;
static std::vector<std::uint32_t> s_indices;
static std::vector<ActorBatch> s_batches;
static vx::hash_map<actor_model_id_type, std::vector<Eigen::Matrix4f>> s_rest_palettes;

static cvar::Boolean r_actor_mannequin { true };

static void sample_light(World* world, const Transform_Intr& transform, float& sky_light, float& block_light)
{
    sky_light = 1.0f;
    block_light = 0.0f;

    LocalPos lpos;
    lpos.x() = static_cast<LocalPos::value_type>(std::floor(transform.local.x()));
    lpos.y() = static_cast<LocalPos::value_type>(std::floor(transform.local.y() + 1.0f));
    lpos.z() = static_cast<LocalPos::value_type>(std::floor(transform.local.z()));

    auto bpos = utils::to_block(transform.chunk, lpos);
    auto chunk = world->find_chunk(utils::to_chunk(bpos));

    if(chunk == nullptr) {
        return;
    }

    auto local = utils::to_local(bpos);

    sky_light = static_cast<float>(chunk->get_light(local, LIGHT_SKY)) / 15.0f;
    block_light = static_cast<float>(chunk->get_light(local, LIGHT_BLOCK)) / 15.0f;
}

static std::span<const Eigen::Matrix4f> rest_palette(actor_model_id_type id, const ActorModel* model)
{
    auto it = s_rest_palettes.find(id);

    if(it != s_rest_palettes.end()) {
        return it->second;
    }

    std::vector<BonePose> pose(model->bones.size());
    actor_pose::reference(model, pose);

    std::vector<Eigen::Matrix4f> palette(model->bones.size());
    actor_pose::compose(model, Eigen::Matrix4f::Identity(), pose, palette);

    auto [inserted, ok] = s_rest_palettes.emplace(id, std::move(palette));

    return inserted->second;
}

static std::span<const Eigen::Matrix4f> palette_of(entt::registry& registry, entt::entity entity, actor_model_id_type id,
    const ActorModel* model)
{
    auto animation = registry.try_get<Animation>(entity);

    if(animation && animation->palette.size() == model->bones.size()) {
        return animation->palette;
    }

    return rest_palette(id, model);
}

static void emit_instance(const ActorModel* model, std::span<const Eigen::Matrix4f> palette, const Eigen::Matrix4f& root, const Skin* skin,
    float sky_light, float block_light)
{
    for(std::size_t layer = 0; layer < model->layer_names.size(); layer += 1) {
        const auto& range = model->layers[layer];

        if(range.quad_count == 0) {
            continue;
        }

        auto texture = skin_cache::texture_of(skin, model->layer_names[layer]);

        if(texture == nullptr) {
            continue;
        }

        auto first = s_indices.size();

        for(std::uint32_t i = 0; i < range.quad_count; ++i) {
            const auto& quad = model->quads[range.first_quad + i];

            auto matrix = root * palette[quad.bone];
            auto normal_matrix = matrix.block<3, 3>(0, 0);
            auto base = static_cast<std::uint32_t>(s_vertices.size());

            for(std::uint32_t corner = 0; corner < 4; corner += 1) {
                Eigen::Vector4f position = matrix * quad.positions[corner].homogeneous();

                ActorVertex vertex {};
                vertex.position = position.head<3>();
                vertex.normal = (normal_matrix * quad.normal).normalized();
                vertex.uv = quad.uvs[corner];
                vertex.shade = quad.shade;
                vertex.sky_light = sky_light;
                vertex.block_light = block_light;

                s_vertices.emplace_back(std::move(vertex));
            }

            s_indices.reserve(6 + s_indices.size());
            s_indices.emplace_back(base);
            s_indices.emplace_back(base + 1);
            s_indices.emplace_back(base + 2);
            s_indices.emplace_back(base);
            s_indices.emplace_back(base + 2);
            s_indices.emplace_back(base + 3);
        }

        ActorBatch batch {};
        batch.texture = texture->handle;
        batch.first_index = static_cast<std::uint32_t>(first);
        batch.index_count = static_cast<std::uint32_t>(s_indices.size() - first);

        s_batches.emplace_back(std::move(batch));
    }
}

static void emit_entities(World* world, entt::registry& registry)
{
    auto view = registry.view<Appearance, Transform_Intr>();

    for(auto [entity, appearance, transform] : view.each()) {
        if(entity == globals::player) {
            continue;
        }

        Appearance::resolve_ids(&appearance);

        auto model = actor_registry::model(appearance.model);

        if(model == nullptr) {
            continue;
        }

        auto skin = skin_cache::find(appearance.skin);

        if(skin == nullptr) {
            continue;
        }

        auto palette = palette_of(registry, entity, appearance.model, model);
        auto position = utils::to_relative(client_camera::chunk, transform.chunk, transform.local);
        auto root = actor_pose::root_matrix(position, transform.angles.y(), model->scale / 16.0f);

        float sky_light = 1.0f;
        float block_light = 0.0f;
        sample_light(world, transform, sky_light, block_light);

        emit_instance(model, palette, root, skin.get(), sky_light, block_light);
    }
}

static void emit_mannequin(entt::registry& registry)
{
    if(!r_actor_mannequin.value() || !registry.valid(globals::player)) {
        return;
    }

    auto appearance = registry.try_get<Appearance>(globals::player);
    auto transform = registry.try_get<Transform_Intr>(globals::player);

    if(appearance == nullptr || transform == nullptr) {
        return;
    }

    Appearance::resolve_ids(appearance);

    auto model = actor_registry::model(appearance->model);

    if(model == nullptr) {
        return;
    }

    auto skin = skin_cache::find(appearance->skin);

    if(skin == nullptr) {
        return;
    }

    auto palette = palette_of(registry, globals::player, appearance->model, model);
    auto position = client_camera::local + client_camera::forward * 3.0f;
    auto yaw = client_camera::angles.y() + std::numbers::pi_v<float>;
    auto root = actor_pose::root_matrix(position, yaw, model->scale / 16.0f);

    emit_instance(model, palette, root, skin.get(), 1.0f, 0.0f);
}

void actor_renderer::init(void)
{
    auto program_id = Identifier::from_parts(constant::BUILTIN_NAME_SPACE, "actor");
    auto program_ok = s_program.setup(program_id);

    // The shader is built in: without it the pass cannot work, so this refuses to run
    vx::throw_if_not_fmt(program_ok, "{}: setup failed", program_id.full_string());

    su_ViewProjection = s_program.add_uniform("u_ViewProjection");
    su_CameraLocal = s_program.add_uniform("u_CameraLocal");
    su_SkinTexture = s_program.add_uniform("u_SkinTexture");
    su_FogColor = s_program.add_uniform("u_FogColor");
    su_SkyColor = s_program.add_uniform("u_SkyColor");
    su_BlockColor = s_program.add_uniform("u_BlockColor");
    su_Ambient = s_program.add_uniform("u_Ambient");
    su_ViewDistance = s_program.add_uniform("u_ViewDistance");

    glGenVertexArrays(1, &s_vao);
    glGenBuffers(1, &s_vbo);
    glGenBuffers(1, &s_ibo);

    glBindVertexArray(s_vao);
    glBindBuffer(GL_ARRAY_BUFFER, s_vbo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, s_ibo);

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(ActorVertex), reinterpret_cast<const void*>(offsetof(ActorVertex, position)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(ActorVertex), reinterpret_cast<const void*>(offsetof(ActorVertex, normal)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(ActorVertex), reinterpret_cast<const void*>(offsetof(ActorVertex, uv)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, sizeof(ActorVertex), reinterpret_cast<const void*>(offsetof(ActorVertex, shade)));
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, sizeof(ActorVertex), reinterpret_cast<const void*>(offsetof(ActorVertex, sky_light)));
    glEnableVertexAttribArray(5);
    glVertexAttribPointer(5, 1, GL_FLOAT, GL_FALSE, sizeof(ActorVertex), reinterpret_cast<const void*>(offsetof(ActorVertex, block_light)));

    glBindVertexArray(0);

    auto& r_actor_mannequin_binding = cvar::bind_var(r_actor_mannequin, "r_actor_mannequin");
    r_actor_mannequin_binding.set_help("Draw the local player in front of the camera");
}

void actor_renderer::shutdown(void)
{
    if(s_ibo) {
        glDeleteBuffers(1, &s_ibo);
        s_ibo = 0;
    }

    if(s_vbo) {
        glDeleteBuffers(1, &s_vbo);
        s_vbo = 0;
    }

    if(s_vao) {
        glDeleteVertexArrays(1, &s_vao);
        s_vao = 0;
    }

    s_program.destroy();

    s_vertices.clear();
    s_indices.clear();
    s_batches.clear();
    s_rest_palettes.clear();
}

void actor_renderer::render(void)
{
    ZoneScoped;

    s_vertices.clear();
    s_indices.clear();
    s_batches.clear();

    auto world = globals::world;

    if(world) {
        auto& registry = world->registry();

        emit_entities(world, registry);
        emit_mannequin(registry);
    }

    if(s_vertices.empty()) {
        return;
    }

    // The shader is rebuilt when the fog model changes; a failure here is fatal
    vx::throw_if_not(s_program.update());

    s_program.set_variant_frag(FOG_MODEL, fog::model.value());

    auto view_projection = client_camera::instance.view_projection();
    auto sky_color = client_lighting::sky_color();

    glUseProgram(s_program.handle);

    glUniformMatrix4fv(s_program.uniforms[su_ViewProjection].location, 1, false, view_projection.data());
    glUniform3fv(s_program.uniforms[su_CameraLocal].location, 1, client_camera::local.data());
    glUniform3fv(s_program.uniforms[su_FogColor].location, 1, fog::color.data());
    glUniform3fv(s_program.uniforms[su_SkyColor].location, 1, sky_color.data());
    glUniform3fv(s_program.uniforms[su_BlockColor].location, 1, client_lighting::BLOCK_COLOR.data());
    glUniform1f(s_program.uniforms[su_Ambient].location, client_lighting::AMBIENT);
    glUniform1f(s_program.uniforms[su_ViewDistance].location, fog::distance);
    glUniform1i(s_program.uniforms[su_SkinTexture].location, 0);

    auto vertex_bytes = static_cast<GLsizeiptr>(s_vertices.size() * sizeof(ActorVertex));
    auto index_bytes = static_cast<GLsizeiptr>(s_indices.size() * sizeof(std::uint32_t));

    glBindVertexArray(s_vao);
    glBindBuffer(GL_ARRAY_BUFFER, s_vbo);
    glBufferData(GL_ARRAY_BUFFER, vertex_bytes, s_vertices.data(), GL_STREAM_DRAW);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, index_bytes, s_indices.data(), GL_STREAM_DRAW);

    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glDisable(GL_BLEND);
    glActiveTexture(GL_TEXTURE0);

    for(const auto& batch : s_batches) {
        auto offset = static_cast<std::uintptr_t>(batch.first_index * sizeof(std::uint32_t));

        glBindTexture(GL_TEXTURE_2D, batch.texture);
        glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(batch.index_count), GL_UNSIGNED_INT, reinterpret_cast<const void*>(offset));
    }

    globals::num_draw_calls += s_batches.size();
    globals::num_draw_vertices += s_vertices.size();
}
