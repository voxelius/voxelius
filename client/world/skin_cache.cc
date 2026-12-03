#include "client/pch.hh"

#include "client/world/skin_cache.hh"

#include "core/res/resource.hh"

#include "shared/world/actor_registry.hh"

static std::vector<std::shared_ptr<const Skin>> s_cache;

void skin_cache::shutdown(void)
{
    s_cache.clear();
}

std::shared_ptr<const Skin> skin_cache::find(actor_skin_id_type id)
{
    if(id == ACTOR_SKIN_ID_NULL) {
        return nullptr;
    }

    if(id < s_cache.size() && s_cache[id]) {
        return s_cache[id];
    }

    auto definition = actor_registry::skin(id);

    if(definition == nullptr) {
        return nullptr;
    }

    auto skin = std::make_shared<Skin>();

    for(const auto& layer : definition->layers) {
        auto texture = res::load<Texture2D>(layer.texture, "textures/actor", ".png", RESFLAG_TEX_NEAREST);

        if(!texture.has_value()) {
            msg::log_warning("{}: skin layer {} failed to load", layer.texture.full_string(), layer.slot);
            continue;
        }

        SkinLayer entry {};
        entry.slot = layer.slot;
        entry.texture = texture.value();

        skin->layers.push_back(std::move(entry));
    }

    if(id >= s_cache.size()) {
        s_cache.resize(id + 1);
    }

    s_cache[id] = skin;

    return skin;
}

const Texture2D* skin_cache::texture_of(const Skin* skin, std::string_view slot)
{
    const SkinLayer* fallback = nullptr;

    for(const auto& layer : skin->layers) {
        if(layer.slot == slot) {
            return layer.texture.get();
        }

        if(layer.slot == "base" && fallback == nullptr) {
            fallback = &layer;
        }
    }

    if(fallback) {
        return fallback->texture.get();
    }

    return nullptr;
}
