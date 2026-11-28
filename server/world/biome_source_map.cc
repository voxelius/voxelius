#include "server/pch.hh"

#include "server/world/biome_source_map.hh"

static vx::hash_map<std::string, BiomeSourceDefinition> s_definitions;

void biome_source_map::detail::add(std::string_view name, BiomeSourceDefinition definition)
{
    s_definitions[std::string(name)] = definition;
}

const BiomeSourceDefinition* biome_source_map::find(std::string_view name)
{
    auto it = s_definitions.find(std::string(name));

    if(it == s_definitions.end()) {
        return nullptr;
    }

    return &it->second;
}
