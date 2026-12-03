#ifndef D3E81B57_6C24_4A90_85F7_1B9C2E4D7A06
#define D3E81B57_6C24_4A90_85F7_1B9C2E4D7A06

#include "shared/res/actor_model.hh"
#include "shared/world/actor.hh"

class ModContext;

namespace actor_registry
{
void commit(ModContext& ctx);
void purge(void);
void init_late(void);
} // namespace actor_registry

namespace actor_registry
{
actor_model_id_type find_model(const Identifier& name);
actor_skin_id_type find_skin(const Identifier& name);
} // namespace actor_registry

namespace actor_registry
{
const ActorModelDefinition* model_definition(actor_model_id_type id);
const ActorSkinDefinition* skin(actor_skin_id_type id);
const ActorModel* model(actor_model_id_type id);
std::optional<Identifier> name_of(actor_model_id_type id);
} // namespace actor_registry

#endif /* D3E81B57_6C24_4A90_85F7_1B9C2E4D7A06 */
