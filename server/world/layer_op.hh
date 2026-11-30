#ifndef A7E4B1C9_5D2F_4A83_9C61_0B7F1E4D8A25
#define A7E4B1C9_5D2F_4A83_9C61_0B7F1E4D8A25

#include "shared/world/biome.hh"

#include "server/utils/layered.hh"

constexpr static std::size_t LAYERED_SYMBOL_COUNT = 4;

constexpr static std::array LAYERED_CROSS = {
    std::make_pair<int, int>(1, 0),
    std::make_pair<int, int>(-1, 0),
    std::make_pair<int, int>(0, 1),
    std::make_pair<int, int>(0, -1),
};

enum class layered_symbol : std::size_t {
    OCEAN,
    DEEP_OCEAN,
    RIVER,
    BEACH,
};

enum layer_domain : std::uint8_t {
    LAYER_DOMAIN_NONE = 0,
    LAYER_DOMAIN_CLASS = 1U << 0,
    LAYER_DOMAIN_BIOME = 1U << 1,
    LAYER_DOMAIN_OCEAN = 1U << 2,
    LAYER_DOMAIN_DEEP_OCEAN = 1U << 3,
    LAYER_DOMAIN_RIVER = 1U << 4,
    LAYER_DOMAIN_BEACH = 1U << 5,
};

constexpr static std::uint8_t LAYER_DOMAIN_MARKERS = LAYER_DOMAIN_OCEAN | LAYER_DOMAIN_DEEP_OCEAN | LAYER_DOMAIN_RIVER | LAYER_DOMAIN_BEACH;

struct LayeredTable final {
    std::string id;
    std::vector<biome_id_type> values;
};

struct LayerOpDefinition;

struct LayeredDef final {
    std::string id;
    const LayerOpDefinition* op { nullptr };
    std::uint64_t salt { 0 };
    int parent { -1 };
    int parent2 { -1 };
    int table { -1 };
    int scale { 0 };
    int border { 1 };
    std::uint8_t domain { LAYER_DOMAIN_NONE };
    std::shared_ptr<void> params;
};

struct LayeredStack final {
    std::vector<LayeredDef> layers;
    std::vector<LayeredTable> tables;
    std::array<biome_id_type, LAYERED_SYMBOL_COUNT> symbols {};
    int scale4 { -1 };
    int scale1 { -1 };
};

struct LayerContext final {
    const LayeredStack& stack;
    const LayeredDef& layer;
    std::uint64_t seed;
    LayeredRect rect;
    LayeredRect parent_rect;
    std::span<const std::int32_t> parent;
    std::span<const std::int32_t> parent2;
};

template<typename T>
struct LayerOp final {
    static bool parse(LayeredDef& definition, const LayeredStack& stack, ryml::ConstNodeRef child, std::string_view where);
    static void evaluate(const LayerContext& context, std::int64_t x, std::int64_t z, std::int32_t& cell);
    static std::uint8_t output(std::uint8_t input) = delete;
};

struct LayerOpDefinition final {
    std::string_view name;
    int ratio { 1 };
    int border { 1 };
    bool root { false };
    bool scale_free { false };
    entt::delegate<bool(LayeredDef& definition, const LayeredStack& stack, ryml::ConstNodeRef child, std::string_view where)> parse;
    entt::delegate<void(const LayerContext& context, std::int64_t x, std::int64_t z, std::int32_t& cell)> evaluate;
    entt::delegate<std::uint8_t(std::uint8_t)> output;
};

#endif /* A7E4B1C9_5D2F_4A83_9C61_0B7F1E4D8A25 */
