#ifndef B6D2F4A8_1C93_4E57_8A0B_2F5D7C9E1A34
#define B6D2F4A8_1C93_4E57_8A0B_2F5D7C9E1A34

#include "server/world/layer_op.hh"

namespace layer_op_map::detail
{
void add(LayerOpDefinition definition);
} // namespace layer_op_map::detail

namespace layer_op_map
{
template<typename T>
void add(std::string_view name, int ratio = 1, int border = 1, bool root = false, bool scale_free = false);
} // namespace layer_op_map

namespace layer_op_map
{
const LayerOpDefinition* find(std::string_view name);
} // namespace layer_op_map

template<typename T>
void layer_op_map::add(std::string_view name, int ratio, int border, bool root, bool scale_free)
{
    LayerOpDefinition definition {};
    definition.name = name;
    definition.ratio = ratio;
    definition.border = border;
    definition.root = root;
    definition.scale_free = scale_free;
    definition.parse.connect<&LayerOp<T>::parse>();
    definition.evaluate.connect<&LayerOp<T>::evaluate>();

    if constexpr(requires { &LayerOp<T>::output; }) {
        definition.output.connect<&LayerOp<T>::output>();
    }

    detail::add(definition);
}

#endif /* B6D2F4A8_1C93_4E57_8A0B_2F5D7C9E1A34 */
