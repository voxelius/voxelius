#include "server/pch.hh"

#include "server/entity/entity_loader.hh"

#include "core/buffer.hh"
#include "core/identifier.hh"

#include "shared/entity/class_registry.hh"
#include "shared/entity/component_map.hh"
#include "shared/utils/entity.hh"
#include "shared/world/world.hh"

static void encode_entity(entt::registry& registry, entt::entity entity, WriteBuffer& buffer)
{
    thread_local std::vector<component_id_type> components;

    auto& entity_class = registry.get<EntityClass>(entity);
    auto name = class_registry::name_of(entity_class.id);

    if(name.has_value()) {
        buffer.write<std::string_view>(name->full_string());
    }
    else {
        buffer.write<std::string_view>({});
    }

    components.clear();

    class_registry::for_each(entity_class.id, [&](component_id_type id) {
        components.push_back(id);
    });

    buffer.write<std::uint16_t>(static_cast<std::uint16_t>(components.size()));

    for(auto id : components) {
        buffer.write<std::string_view>(component_map::name_of(id));

        WriteBuffer component_buffer;
        component_map::encode_dat(registry, id, entity, component_buffer);

        buffer.write<std::uint32_t>(static_cast<std::uint32_t>(component_buffer.size()));
        buffer.write_bytes(component_buffer.take());
    }
}

static void decode_entity(entt::registry& registry, ReadBuffer& buffer)
{
    thread_local std::vector<std::pair<std::string, std::vector<std::byte>>> components;

    components.clear();

    auto class_name = buffer.read<std::string>();
    auto num_components = buffer.read<std::uint16_t>();

    for(std::size_t i = 0; i < num_components; ++i) {
        auto component_name = buffer.read<std::string>();
        auto data_size = buffer.read<std::uint32_t>();

        std::vector<std::byte> data;
        data.resize(data_size);
        buffer.read_bytes(data);

        components.emplace_back(std::move(component_name), std::move(data));
    }

    if(class_name.empty()) {
        return;
    }

    auto identifier = Identifier::from_string(class_name);
    auto class_id = class_registry::find(identifier);

    if(class_id == CLASS_ID_NULL) {
        return;
    }

    if(auto spawned = utils::spawn(registry, class_id)) {
        for(const auto& it : components) {
            auto component_id = component_map::from_name(it.first);

            if(component_id == COMPONENT_ID_NULL) {
                continue;
            }

            ReadBuffer component_buffer;
            component_buffer.reset(it.second);

            component_map::decode_dat(registry, component_id, spawned.value(), component_buffer);
        }
    }
}

void entity_loader::encode(World* world, std::span<const entt::entity> entities, WriteBuffer& buffer)
{
    assert(world);

    auto& registry = world->registry();

    buffer.write<std::uint32_t>(static_cast<std::uint32_t>(entities.size()));

    for(auto entity : entities) {
        encode_entity(registry, entity, buffer);
    }
}

void entity_loader::decode(World* world, ReadBuffer& buffer)
{
    assert(world);

    if(buffer.empty()) {
        return;
    }

    auto& registry = world->registry();
    auto num_entities = buffer.read<std::uint32_t>();

    for(std::size_t i = 0; i < num_entities; ++i) {
        decode_entity(registry, buffer);
    }
}
