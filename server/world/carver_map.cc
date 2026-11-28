#include "server/pch.hh"

#include "server/world/carver_map.hh"

static vx::hash_map<std::string, CarverDefinition> s_definitions;

void carver_map::detail::add(std::string_view name, CarverDefinition definition)
{
    s_definitions[std::string(name)] = definition;
}

const CarverDefinition* carver_map::find(std::string_view name)
{
    auto it = s_definitions.find(std::string(name));

    if(it == s_definitions.end()) {
        return nullptr;
    }

    return &it->second;
}
