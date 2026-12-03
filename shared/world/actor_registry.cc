#include "shared/pch.hh"

#include "shared/world/actor_registry.hh"

#include "core/res/resource.hh"

#include "shared/mod_context.hh"

static std::vector<ActorModelDefinition> s_models;
static std::vector<ActorSkinDefinition> s_skins;
static std::vector<std::shared_ptr<const ActorModel>> s_loaded;
static vx::hash_map<Identifier, actor_model_id_type> s_model_names;
static vx::hash_map<actor_model_id_type, Identifier> s_model_reverse;
static vx::hash_map<Identifier, actor_skin_id_type> s_skin_names;

void actor_registry::commit(ModContext& ctx)
{
    if(s_models.empty()) {
        s_models.emplace_back();
        s_loaded.emplace_back();
    }

    if(s_skins.empty()) {
        s_skins.emplace_back();
    }

    auto models = ctx.take_actor_models();
    auto model_names = ctx.take_actor_model_names();

    actor_model_id_type model_offset;

    if(models.empty()) {
        model_offset = static_cast<actor_model_id_type>(s_models.size());
    }
    else {
        model_offset = static_cast<actor_model_id_type>(s_models.size()) - 1;
    }

    for(const auto& entry : model_names) {
        auto& name = entry.first;
        auto global_id = entry.second + model_offset;
        auto result = s_model_names.try_emplace(name, global_id);

        if(!result.second) {
            msg::log_warning("duplicate actor model name: {}", name.full_string());
            continue;
        }

        s_model_reverse.try_emplace(global_id, name);
    }

    if(models.size()) {
        s_models.insert(s_models.end(), std::make_move_iterator(models.begin() + 1), std::make_move_iterator(models.end()));
        s_loaded.resize(s_models.size());
    }

    auto skins = ctx.take_actor_skins();
    auto skin_names = ctx.take_actor_skin_names();

    actor_skin_id_type skin_offset;

    if(skins.empty()) {
        skin_offset = static_cast<actor_skin_id_type>(s_skins.size());
    }
    else {
        skin_offset = static_cast<actor_skin_id_type>(s_skins.size()) - 1;
    }

    for(const auto& entry : skin_names) {
        auto& name = entry.first;
        auto global_id = entry.second + skin_offset;
        auto result = s_skin_names.try_emplace(name, global_id);

        if(!result.second) {
            msg::log_warning("duplicate actor skin name: {}", name.full_string());
            continue;
        }
    }

    if(skins.size()) {
        s_skins.insert(s_skins.end(), std::make_move_iterator(skins.begin() + 1), std::make_move_iterator(skins.end()));
    }
}

void actor_registry::purge(void)
{
    s_models.clear();
    s_skins.clear();
    s_loaded.clear();
    s_model_names.clear();
    s_model_reverse.clear();
    s_skin_names.clear();
}

void actor_registry::init_late(void)
{
    for(std::size_t i = 1; i < s_models.size(); ++i) {
        if(s_loaded[i]) {
            continue;
        }

        auto result = res::load<ActorModel>(s_models[i].model, "models/actor", ".json");

        if(!result.has_value()) {
            msg::log_warning("{}: actor model load failed", s_models[i].model.full_string());
            continue;
        }

        s_loaded[i] = result.value();
        msg::log_info("{}: actor model loaded", s_models[i].model.full_string());
    }
}

actor_model_id_type actor_registry::find_model(const Identifier& name)
{
    auto it = s_model_names.find(name);

    if(it == s_model_names.cend()) {
        return ACTOR_MODEL_ID_NULL;
    }

    return it->second;
}

actor_skin_id_type actor_registry::find_skin(const Identifier& name)
{
    auto it = s_skin_names.find(name);

    if(it == s_skin_names.cend()) {
        return ACTOR_SKIN_ID_NULL;
    }

    return it->second;
}

const ActorModelDefinition* actor_registry::model_definition(actor_model_id_type id)
{
    if(id == ACTOR_MODEL_ID_NULL || id >= s_models.size()) {
        return nullptr;
    }

    return &s_models[id];
}

const ActorSkinDefinition* actor_registry::skin(actor_skin_id_type id)
{
    if(id == ACTOR_SKIN_ID_NULL || id >= s_skins.size()) {
        return nullptr;
    }

    return &s_skins[id];
}

const ActorModel* actor_registry::model(actor_model_id_type id)
{
    if(id == ACTOR_MODEL_ID_NULL || id >= s_loaded.size()) {
        return nullptr;
    }

    return s_loaded[id].get();
}

std::optional<Identifier> actor_registry::name_of(actor_model_id_type id)
{
    auto it = s_model_reverse.find(id);

    if(it == s_model_reverse.cend()) {
        return std::nullopt;
    }

    return it->second;
}
