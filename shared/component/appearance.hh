#ifndef B2D4F6A8_3C51_4E97_9A06_7F1B8D5C2E40
#define B2D4F6A8_3C51_4E97_9A06_7F1B8D5C2E40

#include "shared/entity/component.hh"
#include "shared/world/actor.hh"

struct Appearance final {
    static void register_component(void);
    static void resolve_ids(Appearance* appearance);

    Identifier skin_name;
    actor_model_id_type model;
    actor_skin_id_type skin;
    bool resolved;
};

#endif /* B2D4F6A8_3C51_4E97_9A06_7F1B8D5C2E40 */
