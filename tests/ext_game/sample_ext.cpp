// A sample extension for the ext_game test: counts frames natively and adds numbers.

#include "nether/lua/extension.h"

namespace {

int g_updates = 0;

int l_updates(lua_State* L) {
    lua_pushinteger(L, g_updates);
    return 1;
}

int l_add(lua_State* L) {
    lua_pushnumber(L, luaL_checknumber(L, 1) + luaL_checknumber(L, 2));
    return 1;
}

const nether::lua::ExtFunction kFunctions[] = {
    {"updates", l_updates},
    {"add", l_add},
    {nullptr, nullptr},
};

}  // namespace

NETHER_EXTENSION(sample) {
    nether::lua::Extension ext;
    ext.functions = kFunctions;
    ext.update    = [](nether::f32) { ++g_updates; };
    ext.open      = [](lua_State* L) {
        lua_pushstring(L, "sample");
        lua_setfield(L, -2, "NAME");
    };
    return ext;
}
