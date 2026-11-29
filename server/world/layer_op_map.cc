#include "server/pch.hh"

#include "server/world/layer_op_map.hh"

static vx::hash_map<std::string, LayerOpDefinition> s_definitions;

void layer_op_map::detail::add(LayerOpDefinition definition)
{
    s_definitions[std::string(definition.name)] = definition;
}

const LayerOpDefinition* layer_op_map::find(std::string_view name)
{
    auto it = s_definitions.find(std::string(name));

    if(it == s_definitions.end()) {
        return nullptr;
    }

    return &it->second;
}
