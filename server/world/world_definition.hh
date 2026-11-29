#ifndef C4A8E2F1_7D3B_4A96_B5C8_1E9F3D7A2B64
#define C4A8E2F1_7D3B_4A96_B5C8_1E9F3D7A2B64

#include "core/identifier.hh"

#include "shared/world/world_definition.hh"

#include "server/world/biome_source.hh"

struct GeneratorDefinition;

struct ServerWorldDefinition final : WorldDefinition {
    std::string generator_name;

    const GeneratorDefinition* generator { nullptr };
    std::shared_ptr<void> generator_state;

    std::optional<BiomeSourceState> biome_source_state;

    std::vector<Identifier> weather_names;

    bool decorations { true };
    bool is_default { false };
};

#endif /* C4A8E2F1_7D3B_4A96_B5C8_1E9F3D7A2B64 */
