// nova.graphics: textures, fonts, 2D drawing, camera.
//
// Draw functions only do something inside nova.draw(); elsewhere they're no-ops.

#include "lua_internal.h"

#include "nova/gfx/draw.h"
#include "nova/gfx/font.h"
#include "nova/gfx/texture.h"

namespace nova::lua {
namespace {

// Everything scripts loaded, freed at lua::shutdown.
Array<u32>     g_textures;
Array<u32>     g_fonts;
gfx::Color     g_background = gfx::rgba(0x101420ff);
draw::Camera2D g_camera;
bool           g_world = false;  // camera active (vs screen space)

gfx::Filter arg_filter(lua_State* L, int i) {
    static const char* const kFilters[] = {"linear", "nearest", nullptr};
    return luaL_checkoption(L, i, "linear", kFilters) == 1 ? gfx::Filter::Nearest : gfx::Filter::Linear;
}

gfx::Font arg_font(lua_State* L, int i) {
    return lua_isnoneornil(L, i) ? gfx::default_font() : gfx::Font{detail::arg_handle(L, i)};
}

// ---- resources ----

int l_load_texture(lua_State* L) {
    const char*        path   = luaL_checkstring(L, 1);
    const gfx::Filter  filter = arg_filter(L, 2);
    const gfx::Texture t      = gfx::load_texture(path, filter);
    if (t.id != 0) g_textures.push(t.id);
    lua_pushnumber(L, t.id);
    return 1;
}

int l_destroy_texture(lua_State* L) {
    const u32 id = detail::arg_handle(L, 1);
    for (u32 i = 0; i < g_textures.size(); ++i) {
        if (g_textures[i] == id) {
            gfx::destroy_texture({id});
            g_textures.remove_swap(i);
            break;
        }
    }
    return 0;
}

int l_texture_size(lua_State* L) {
    const gfx::Texture t = {detail::arg_handle(L, 1)};
    lua_pushnumber(L, gfx::texture_width(t));
    lua_pushnumber(L, gfx::texture_height(t));
    return 2;
}

int l_load_font(lua_State* L) {
    const char*       path   = luaL_checkstring(L, 1);
    const f32         size   = detail::arg_f32(L, 2);
    const gfx::Filter filter = arg_filter(L, 3);
    const gfx::Font   f      = gfx::load_font(path, size, filter);
    if (f.id != 0) g_fonts.push(f.id);
    lua_pushnumber(L, f.id);
    return 1;
}

int l_destroy_font(lua_State* L) {
    const u32 id = detail::arg_handle(L, 1);
    for (u32 i = 0; i < g_fonts.size(); ++i) {
        if (g_fonts[i] == id) {
            gfx::destroy_font({id});
            g_fonts.remove_swap(i);
            break;
        }
    }
    return 0;
}

int l_default_font(lua_State* L) {
    lua_pushnumber(L, gfx::default_font().id);
    return 1;
}

int l_line_height(lua_State* L) {
    lua_pushnumber(L, gfx::font_line_height(arg_font(L, 1)));
    return 1;
}

// measure_text(text, font?, scale?) -> w, h
int l_measure_text(lua_State* L) {
    const char* s     = luaL_checkstring(L, 1);
    const Vec2  size  = gfx::measure_text(arg_font(L, 2), s, detail::opt_f32(L, 3, 1.0));
    lua_pushnumber(L, size.x);
    lua_pushnumber(L, size.y);
    return 2;
}

// ---- frame state ----

int l_width(lua_State* L) {
    lua_pushnumber(L, draw::target_size().x);
    return 1;
}

int l_height(lua_State* L) {
    lua_pushnumber(L, draw::target_size().y);
    return 1;
}

int l_set_background(lua_State* L) {
    g_background = detail::arg_color(L, 1, gfx::kBlack);
    return 0;
}

// set_camera(x, y, zoom?, rotation?)
int l_set_camera(lua_State* L) {
    g_camera.position = {detail::arg_f32(L, 1), detail::arg_f32(L, 2)};
    g_camera.zoom     = detail::opt_f32(L, 3, 1.0);
    g_camera.rotation = detail::opt_f32(L, 4, 0.0);
    g_world           = true;
    draw::set_camera(g_camera);
    return 0;
}

int l_set_screen_space(lua_State*) {
    g_world = false;
    draw::set_screen_space();
    return 0;
}

int l_screen_to_world(lua_State* L) {
    const Vec2 w = draw::screen_to_world(g_camera, {detail::arg_f32(L, 1), detail::arg_f32(L, 2)});
    lua_pushnumber(L, w.x);
    lua_pushnumber(L, w.y);
    return 2;
}

int l_world_to_screen(lua_State* L) {
    const Vec2 s = draw::world_to_screen(g_camera, {detail::arg_f32(L, 1), detail::arg_f32(L, 2)});
    lua_pushnumber(L, s.x);
    lua_pushnumber(L, s.y);
    return 2;
}

// ---- drawing ----

// rect(x, y, w, h, color?)
int l_rect(lua_State* L) {
    draw::rect({detail::arg_f32(L, 1), detail::arg_f32(L, 2), detail::arg_f32(L, 3), detail::arg_f32(L, 4)},
               detail::arg_color(L, 5, gfx::kWhite));
    return 0;
}

// rect_outline(x, y, w, h, thickness, color?)
int l_rect_outline(lua_State* L) {
    draw::rect_outline({detail::arg_f32(L, 1), detail::arg_f32(L, 2), detail::arg_f32(L, 3), detail::arg_f32(L, 4)},
                       detail::arg_f32(L, 5), detail::arg_color(L, 6, gfx::kWhite));
    return 0;
}

// line(x1, y1, x2, y2, thickness?, color?)
int l_line(lua_State* L) {
    draw::line({detail::arg_f32(L, 1), detail::arg_f32(L, 2)}, {detail::arg_f32(L, 3), detail::arg_f32(L, 4)},
               detail::opt_f32(L, 5, 1.0), detail::arg_color(L, 6, gfx::kWhite));
    return 0;
}

// circle(x, y, radius, color?, segments?)
int l_circle(lua_State* L) {
    draw::circle({detail::arg_f32(L, 1), detail::arg_f32(L, 2)}, detail::arg_f32(L, 3),
                 detail::arg_color(L, 4, gfx::kWhite), luaL_optinteger(L, 5, 32));
    return 0;
}

// triangle(x1, y1, x2, y2, x3, y3, color?)
int l_triangle(lua_State* L) {
    draw::triangle({detail::arg_f32(L, 1), detail::arg_f32(L, 2)}, {detail::arg_f32(L, 3), detail::arg_f32(L, 4)},
                   {detail::arg_f32(L, 5), detail::arg_f32(L, 6)}, detail::arg_color(L, 7, gfx::kWhite));
    return 0;
}

// sprite(texture, x, y, options?)
// options: w, h, sx, sy, sw, sh (source rect), ox, oy (origin 0..1), rotation,
//          color, flip_x, flip_y
int l_sprite(lua_State* L) {
    draw::Sprite s;
    s.texture  = {detail::arg_handle(L, 1)};
    s.position = {detail::arg_f32(L, 2), detail::arg_f32(L, 3)};
    if (lua_istable(L, 4)) {
        s.size     = {detail::field_f32(L, 4, "w", 0.0f), detail::field_f32(L, 4, "h", 0.0f)};
        s.source   = {detail::field_f32(L, 4, "sx", 0.0f), detail::field_f32(L, 4, "sy", 0.0f),
                      detail::field_f32(L, 4, "sw", 0.0f), detail::field_f32(L, 4, "sh", 0.0f)};
        s.origin   = {detail::field_f32(L, 4, "ox", 0.0f), detail::field_f32(L, 4, "oy", 0.0f)};
        s.rotation = detail::field_f32(L, 4, "rotation", 0.0f);
        s.flip_x   = detail::field_bool(L, 4, "flip_x", false);
        s.flip_y   = detail::field_bool(L, 4, "flip_y", false);
        lua_getfield(L, 4, "color");
        s.color = detail::arg_color(L, lua_gettop(L), gfx::kWhite);
        lua_pop(L, 1);
    } else if (!lua_isnoneornil(L, 4)) {
        luaL_typeerror(L, 4, "table");
    }
    draw::sprite(s);
    return 0;
}

// text(text, x, y, color?, scale?, font?)
int l_text(lua_State* L) {
    const char*      s     = luaL_checkstring(L, 1);
    const Vec2       pos   = {detail::arg_f32(L, 2), detail::arg_f32(L, 3)};
    const gfx::Color color = detail::arg_color(L, 4, gfx::kWhite);
    const f32        scale = detail::opt_f32(L, 5, 1.0);
    draw::text(arg_font(L, 6), s, pos, color, scale);
    return 0;
}

// rgba(r, g, b, a?) with 0..255 components -> color number
int l_rgba(lua_State* L) {
    auto byte = [](f64 v) { return static_cast<u32>(v < 0.0 ? 0.0 : v > 255.0 ? 255.0 : v); };
    const u32 c = byte(luaL_checknumber(L, 1)) << 24 | byte(luaL_checknumber(L, 2)) << 16 |
                  byte(luaL_checknumber(L, 3)) << 8 | byte(luaL_optnumber(L, 4, 255.0));
    lua_pushnumber(L, c);
    return 1;
}

}  // namespace

gfx::Color background_color() { return g_background; }

namespace detail {

gfx::Color arg_color(lua_State* L, int i, gfx::Color fallback) {
    if (lua_isnoneornil(L, i)) return fallback;
    if (lua_isnumber(L, i)) {
        const f64 v = lua_tonumber(L, i);
        return gfx::rgba(v >= 0.0 && v <= 4294967295.0 ? static_cast<u32>(v) : 0xff00ffffu);
    }
    if (lua_istable(L, i)) {
        gfx::Color c;
        lua_rawgeti(L, i, 1);
        lua_rawgeti(L, i, 2);
        lua_rawgeti(L, i, 3);
        lua_rawgeti(L, i, 4);
        c.r = static_cast<f32>(luaL_optnumber(L, -4, 1.0));
        c.g = static_cast<f32>(luaL_optnumber(L, -3, 1.0));
        c.b = static_cast<f32>(luaL_optnumber(L, -2, 1.0));
        c.a = static_cast<f32>(luaL_optnumber(L, -1, 1.0));
        lua_pop(L, 4);
        return c;
    }
    luaL_typeerror(L, i, "color (number 0xRRGGBBAA or {r, g, b, a})");
}

void open_graphics(lua_State* L) {
    static const Function kFunctions[] = {
        {"load_texture", l_load_texture},
        {"destroy_texture", l_destroy_texture},
        {"texture_size", l_texture_size},
        {"load_font", l_load_font},
        {"destroy_font", l_destroy_font},
        {"default_font", l_default_font},
        {"line_height", l_line_height},
        {"measure_text", l_measure_text},
        {"width", l_width},
        {"height", l_height},
        {"set_background", l_set_background},
        {"set_camera", l_set_camera},
        {"set_screen_space", l_set_screen_space},
        {"screen_to_world", l_screen_to_world},
        {"world_to_screen", l_world_to_screen},
        {"rect", l_rect},
        {"rect_outline", l_rect_outline},
        {"line", l_line},
        {"circle", l_circle},
        {"triangle", l_triangle},
        {"sprite", l_sprite},
        {"text", l_text},
        {"rgba", l_rgba},
        {nullptr, nullptr},
    };
    lua_getglobal(L, "nova");
    push_library(L, kFunctions);
    lua_setfield(L, -2, "graphics");
    lua_pop(L, 1);
}

void release_graphics() {
    for (u32 id : g_textures) gfx::destroy_texture({id});
    for (u32 id : g_fonts) gfx::destroy_font({id});
    g_textures.reset();
    g_fonts.reset();
    g_background = gfx::rgba(0x101420ff);
    g_camera     = {};
    g_world      = false;
}

}  // namespace detail
}  // namespace nova::lua
