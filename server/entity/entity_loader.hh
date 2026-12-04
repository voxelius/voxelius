#ifndef F3A6C8B2_9D4E_4F1A_8C7B_2E5D6A9F0B13
#define F3A6C8B2_9D4E_4F1A_8C7B_2E5D6A9F0B13

class World;
class ReadBuffer;
class WriteBuffer;

namespace entity_loader
{
void encode(World* world, std::span<const entt::entity> entities, WriteBuffer& buffer);
void decode(World* world, ReadBuffer& buffer);
} // namespace entity_loader

#endif /* F3A6C8B2_9D4E_4F1A_8C7B_2E5D6A9F0B13 */
