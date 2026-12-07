// nether.animation: sprite-sheet animations (nether::animation) for scripts.
//
// The C functions below take a sheet handle and the player state as plain numbers;
// animation.luau (embedded) keeps that state in player objects, advances every live
// player each frame (lua::update) and becomes nether.animation.

#include "lua_internal.h"

#include "nether/core/log.h"
#include "nether/gfx/animation.h"
#include "nether_animation_luau.h"  // animation.luau, embedded

namespace nether::lua {
namespace {

Array<u32> g_sheets;  // loaded by scripts, destroyed at lua::shutdown

animation::Player arg_player(lua_State* L, int sheet, int anim, int time) {
    animation::Player p;
    p.sheet     = {detail::arg_handle(L, sheet)};
    p.animation = static_cast<i32>(luaL_checkinteger(L, anim));
    p.time      = detail::arg_f32(L, time);
    return p;
}

int c_load(lua_State* L) {
    const animation::Sheet s = animation::load(luaL_checkstring(L, 1));
    if (!s.id) {
        lua_pushnumber(L, 0);
        lua_pushstring(L, animation::error());
        return 2;
    }
    g_sheets.push(s.id);
    lua_pushnumber(L, s.id);
    return 1;
}

int c_destroy(lua_State* L) {
    const u32 id = detail::arg_handle(L, 1);
    for (u32 i = 0; i < g_sheets.size(); ++i) {
        if (g_sheets[i] == id) {
            animation::destroy({id});
            g_sheets.remove_swap(i);
            break;
        }
    }
    return 0;
}

// info(h) -> { width, height, animations = {name...}, durations = {...}, lengths = {...}, loops = {...} }
int c_info(lua_State* L) {
    const animation::Sheet s = {detail::arg_handle(L, 1)};
    lua_createtable(L, 0, 6);
    const Vec2 size = animation::frame_size(s);
    lua_pushnumber(L, size.x);
    lua_setfield(L, -2, "width");
    lua_pushnumber(L, size.y);
    lua_setfield(L, -2, "height");
    static const char* const kLoops[] = {"loop", "once", "pingpong"};
    const u32                n        = animation::animation_count(s);
    const char*              keys[]   = {"animations", "durations", "lengths", "loops"};
    for (int k = 0; k < 4; ++k) {
        lua_createtable(L, static_cast<int>(n), 0);
        for (u32 i = 0; i < n; ++i) {
            switch (k) {
                case 0: lua_pushstring(L, animation::animation_name(s, i)); break;
                case 1: lua_pushnumber(L, animation::animation_duration(s, i)); break;
                case 2: lua_pushnumber(L, animation::animation_length(s, i)); break;
                default: lua_pushstring(L, kLoops[static_cast<int>(animation::animation_loop(s, i))]); break;
            }
            lua_rawseti(L, -2, static_cast<int>(i + 1));
        }
        lua_setfield(L, -2, keys[k]);
    }
    return 1;
}

int c_find(lua_State* L) {
    lua_pushnumber(L, animation::find_animation({detail::arg_handle(L, 1)}, luaL_checkstring(L, 2)));
    return 1;
}

// advance(sheet, anim, time, dt, speed) -> time, finished, ended_now
int c_advance(lua_State* L) {
    animation::Player p   = arg_player(L, 1, 2, 3);
    const f32         dt  = detail::arg_f32(L, 4);
    p.speed               = detail::opt_f32(L, 5, 1.0);
    const bool event = animation::update(p, dt);
    lua_pushnumber(L, p.time);
    lua_pushboolean(L, p.finished);
    lua_pushboolean(L, event);
    return 3;
}

// frame(sheet, anim, time) -> position in the animation (0-based), sheet frame
int c_frame(lua_State* L) {
    const animation::Player p = arg_player(L, 1, 2, 3);
    lua_pushnumber(L, animation::frame(p));
    lua_pushnumber(L, animation::sheet_frame(p));
    return 2;
}

// draw(sheet, frame, x, y, options?)
int c_draw(lua_State* L) {
    const animation::Sheet s     = {detail::arg_handle(L, 1)};
    const u32              frame = static_cast<u32>(luaL_checkinteger(L, 2));
    const Vec2             pos   = {detail::arg_f32(L, 3), detail::arg_f32(L, 4)};
    animation::DrawOptions o;
    if (lua_istable(L, 5)) {
        const f32 scale = detail::field_f32(L, 5, "scale", 1.0f);
        o.scale         = {detail::field_f32(L, 5, "scale_x", scale), detail::field_f32(L, 5, "scale_y", scale)};
        o.rotation      = detail::field_f32(L, 5, "rotation", 0.0f);
        o.flip_x        = detail::field_bool(L, 5, "flip_x", false);
        o.flip_y        = detail::field_bool(L, 5, "flip_y", false);
        lua_getfield(L, 5, "color");
        o.color = detail::arg_color(L, lua_gettop(L), gfx::kWhite);
        lua_pop(L, 1);
    }
    animation::draw_frame(s, frame, pos, o);
    return 0;
}

}  // namespace

namespace detail {

void open_animation(lua_State* L) {
    static const Function kFunctions[] = {
        {"load", c_load},       {"destroy", c_destroy}, {"info", c_info}, {"find", c_find},
        {"advance", c_advance}, {"frame", c_frame},     {"draw", c_draw}, {nullptr, nullptr},
    };
    if (load_chunk(L, nether_animation_luau, nether_animation_luau_size, "nether/animation.luau") != 0) {
        NETHER_ERROR("lua: animation.luau: %s", lua_tostring(L, -1));
        lua_pop(L, 1);
        return;
    }
    push_library(L, kFunctions);
    if (lua_pcall(L, 1, 2, 0) != LUA_OK) {  // animation.luau(c) -> module, advance
        NETHER_ERROR("lua: animation.luau: %s", lua_tostring(L, -1));
        lua_pop(L, 1);
        return;
    }
    lua_setfield(L, LUA_REGISTRYINDEX, "nether_animation_advance");
    lua_getglobal(L, "nether");
    lua_insert(L, -2);
    lua_setfield(L, -2, "animation");
    lua_pop(L, 1);
}

bool push_animation_advance(lua_State* L) {
    lua_getfield(L, LUA_REGISTRYINDEX, "nether_animation_advance");
    if (lua_isfunction(L, -1)) return true;
    lua_pop(L, 1);
    return false;
}

void release_animation() {
    for (u32 id : g_sheets) animation::destroy({id});
    g_sheets.reset();
}

}  // namespace detail
}  // namespace nether::lua
