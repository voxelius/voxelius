#include "shared/pch.hh"

#include "shared/api/actors_library.hh"

#include "core/identifier.hh"

#include "shared/mod_context.hh"
#include "shared/utils/lua.hh"
#include "shared/world/actor_registry.hh"

static bool parse_layers(lua_State* L, int layers_idx, ActorSkinDefinition& def, ModContext* ctx)
{
    luaL_checktype(L, layers_idx, LUA_TTABLE);

    lua_pushnil(L);

    while(lua_next(L, layers_idx)) {
        auto slot = utils::require_string(L, -2);
        auto texture = utils::require_string(L, -1);

        if(slot == std::nullopt || texture == std::nullopt) {
            lua_pushstring(L, "actors.add_skin: layers must map slot names to texture ids");
            return false;
        }

        auto id = Identifier::from_string(texture.value(), ctx->name_space());

        if(!id.is_valid()) {
            lua_pushstring(L, "actors.add_skin: malformed texture id");
            return false;
        }

        ActorSkinLayer layer {};
        layer.slot = std::string(slot.value());
        layer.texture = std::move(id);

        def.layers.push_back(std::move(layer));

        lua_pop(L, 1);
    }

    if(def.layers.empty()) {
        lua_pushstring(L, "actors.add_skin: at least one layer is required");
        return false;
    }

    return true;
}

static int api_add_model(lua_State* L)
{
    auto ctx = static_cast<ModContext*>(lua_touserdata(L, lua_upvalueindex(1)));

    auto raw_name = luaL_checkstring(L, 1);

    luaL_checktype(L, 2, LUA_TTABLE);

    auto name = Identifier::from_string(raw_name, ctx->name_space());

    if(!name.is_valid()) {
        lua_pushfstring(L, "actors.add_model: malformed name: %s", raw_name);
        return lua_error(L);
    }

    auto raw_model = utils::require_string(L, 2, "model");

    if(raw_model == std::nullopt) {
        lua_pushstring(L, "actors.add_model: model is required");
        return lua_error(L);
    }

    auto model = Identifier::from_string(raw_model.value(), ctx->name_space());

    if(!model.is_valid()) {
        lua_pushstring(L, "actors.add_model: malformed model id");
        return lua_error(L);
    }

    ActorModelDefinition def {};
    def.model = std::move(model);

    auto id = ctx->register_actor_model(name, std::move(def));

    lua_pushinteger(L, static_cast<lua_Integer>(id));
    return 1;
}

static int api_add_skin(lua_State* L)
{
    auto ctx = static_cast<ModContext*>(lua_touserdata(L, lua_upvalueindex(1)));

    auto raw_name = luaL_checkstring(L, 1);

    luaL_checktype(L, 2, LUA_TTABLE);

    auto name = Identifier::from_string(raw_name, ctx->name_space());

    if(!name.is_valid()) {
        lua_pushfstring(L, "actors.add_skin: malformed name: %s", raw_name);
        return lua_error(L);
    }

    auto raw_model = utils::require_string(L, 2, "model");

    if(raw_model == std::nullopt) {
        lua_pushstring(L, "actors.add_skin: model is required");
        return lua_error(L);
    }

    auto model = Identifier::from_string(raw_model.value(), ctx->name_space());

    if(!model.is_valid()) {
        lua_pushstring(L, "actors.add_skin: malformed model id");
        return lua_error(L);
    }

    ActorSkinDefinition def {};
    def.model = std::move(model);

    lua_getfield(L, 2, "layers");

    auto layers_idx = lua_gettop(L);

    if(!parse_layers(L, layers_idx, def, ctx)) {
        return lua_error(L);
    }

    lua_pop(L, 1);

    auto id = ctx->register_actor_skin(name, std::move(def));

    lua_pushinteger(L, static_cast<lua_Integer>(id));
    return 1;
}

void api_shared::open_actors(std::shared_ptr<lua_State>& lua, ModContext* ctx)
{
    assert(lua);
    assert(ctx);

    auto L = lua.get();

    lua_newtable(L);

    lua_pushinteger(L, ACTOR_MODEL_ID_NULL);
    lua_setfield(L, -2, "NULL_MODEL");

    lua_pushinteger(L, ACTOR_SKIN_ID_NULL);
    lua_setfield(L, -2, "NULL_SKIN");

    lua_pushlightuserdata(L, ctx);
    lua_pushcclosure(L, api_add_model, 1);
    lua_setfield(L, -2, "add_model");

    lua_pushlightuserdata(L, ctx);
    lua_pushcclosure(L, api_add_skin, 1);
    lua_setfield(L, -2, "add_skin");

    lua_setglobal(L, "actors");
}
