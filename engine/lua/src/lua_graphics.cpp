// nether.graphics: textures, fonts, 2D drawing, camera.
//
// Draw functions only do something inside nether.draw(); elsewhere they're no-ops.

#include "lua_internal.h"

#include "nether/gfx/draw.h"
#include "nether/gfx/font.h"
#include "nether/gfx/texture.h"
#include "nether/core/fs.h"

namespace nether::lua {
namespace {

// Everything scripts loaded, freed at lua::shutdown.
Array<u32>     g_textures;
Array<u32>     g_fonts;
Array<u32>     g_shaders;
gfx::Color     g_background = gfx::rgba(0x101420ff);
draw::Camera2D g_camera;
bool           g_world = false;  // camera active (vs screen space)

// Frame being drawn (inside lua::draw_frame) and its pass state.
gfx::Frame* g_frame = nullptr;

// Scratch memory for pixel data, kept at module level: bindings may longjmp, so
// nothing with a destructor may live on their stack (see lua_internal.h).
Array<u8> g_scratch_file;
Array<u8> g_scratch_pixels;

gfx::Wrap arg_wrap(lua_State* L, int i) {
    static const char* const kWraps[] = {"clamp", "repeat", nullptr};
    return luaL_checkoption(L, i, "clamp", kWraps) == 1 ? gfx::Wrap::Repeat : gfx::Wrap::Clamp;
}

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

// new_texture(w, h, {pixels = buffer, filter = "nearest", wrap = "repeat", target = true}?)
// pixels: a buffer of w * h * 4 bytes, RGBA, row 0 at the top.
int l_new_texture(lua_State* L) {
    const int w = luaL_checkinteger(L, 1);
    const int h = luaL_checkinteger(L, 2);
    luaL_argcheck(L, w > 0 && h > 0 && w <= 8192 && h <= 8192, 1, "size must be 1..8192");
    gfx::TextureDesc desc;
    desc.width  = static_cast<u32>(w);
    desc.height = static_cast<u32>(h);
    desc.filter = gfx::Filter::Nearest;
    if (lua_istable(L, 3)) {
        lua_getfield(L, 3, "filter");
        desc.filter = arg_filter(L, lua_gettop(L));
        lua_getfield(L, 3, "wrap");
        desc.wrap = arg_wrap(L, lua_gettop(L));
        lua_pop(L, 2);
        desc.render_target = detail::field_bool(L, 3, "target", false);
        lua_getfield(L, 3, "pixels");
        if (!lua_isnil(L, -1)) {
            size_t len = 0;
            void*  buf = lua_tobuffer(L, -1, &len);
            if (!buf) luaL_argerror(L, 3, "pixels must be a buffer");
            if (len != static_cast<size_t>(w) * static_cast<size_t>(h) * 4) luaL_argerror(L, 3, "pixels must be w * h * 4 bytes");
            desc.pixels = buf;
        }
        lua_pop(L, 1);  // the buffer stays alive: it's still referenced by the options table
    } else if (!lua_isnoneornil(L, 3)) {
        luaL_typeerror(L, 3, "table");
    }
    const gfx::Texture t = gfx::create_texture(desc);
    if (t.id != 0) g_textures.push(t.id);
    lua_pushnumber(L, t.id);
    return 1;
}

// update_texture(texture, buffer): replaces all pixels.
int l_update_texture(lua_State* L) {
    const gfx::Texture t   = {detail::arg_handle(L, 1)};
    size_t             len = 0;
    void*              buf = lua_tobuffer(L, 2, &len);
    if (!buf) luaL_typeerror(L, 2, "buffer");
    const size_t need = static_cast<size_t>(gfx::texture_width(t)) * gfx::texture_height(t) * 4;
    if (need != 0 && len == need) gfx::update_texture(t, buf);
    lua_pushboolean(L, need != 0 && len == need);
    return 1;
}

// set_sampling(texture, filter, wrap)
int l_set_sampling(lua_State* L) {
    const gfx::Texture t = {detail::arg_handle(L, 1)};
    gfx::set_texture_sampling(t, arg_filter(L, 2), arg_wrap(L, 3));
    return 0;
}

// load_image(path) -> buffer, w, h  (RGBA, row 0 at the top), or nil
int l_load_image(lua_State* L) {
    const char* path = luaL_checkstring(L, 1);
    u32         w = 0, h = 0;
    const bool  ok = fs::read_asset(path, g_scratch_file) &&
                    gfx::decode_image(g_scratch_file.data(), g_scratch_file.size(), g_scratch_pixels, w, h);
    g_scratch_file.reset();
    if (!ok) {
        g_scratch_pixels.reset();
        lua_pushnil(L);
        return 1;
    }
    void* buf = lua_newbuffer(L, g_scratch_pixels.size());
    SDL_memcpy(buf, g_scratch_pixels.data(), g_scratch_pixels.size());
    g_scratch_pixels.reset();
    lua_pushinteger(L, static_cast<int>(w));
    lua_pushinteger(L, static_cast<int>(h));
    return 3;
}

// read_texture(texture) -> buffer, w, h. Stalls the GPU: for load time, not per frame.
int l_read_texture(lua_State* L) {
    const gfx::Texture t = {detail::arg_handle(L, 1)};
    const u32          w = gfx::texture_width(t), h = gfx::texture_height(t);
    if (w == 0 || !gfx::download_texture(t, g_scratch_pixels)) {
        g_scratch_pixels.reset();
        lua_pushnil(L);
        return 1;
    }
    void* buf = lua_newbuffer(L, g_scratch_pixels.size());
    SDL_memcpy(buf, g_scratch_pixels.data(), g_scratch_pixels.size());
    g_scratch_pixels.reset();
    lua_pushinteger(L, static_cast<int>(w));
    lua_pushinteger(L, static_cast<int>(h));
    return 3;
}

// set_target(texture | nil, clear_color?): draw into a render-target texture
// (made with new_texture(w, h, {target = true})), or back to the window with nil.
// Only inside nether.draw. With a clear color the target is cleared first.
int l_set_target(lua_State* L) {
    const gfx::Texture target = lua_isnoneornil(L, 1) ? gfx::Texture{} : gfx::Texture{detail::arg_handle(L, 1)};
    draw::Pass         pass;
    pass.target = target;
    pass.clear  = !lua_isnoneornil(L, 2);
    if (pass.clear) pass.clear_color = detail::arg_color(L, 2, gfx::kBlack);
    if (!g_frame) return 0;
    draw::end();
    draw::begin(*g_frame, pass);
    g_world = false;
    return 0;
}

// set_blend("alpha" | "additive" | "multiply" | "opaque")
int l_set_blend(lua_State* L) {
    static const char* const kModes[] = {"alpha", "additive", "multiply", "opaque", nullptr};
    draw::set_blend(static_cast<draw::Blend>(luaL_checkoption(L, 1, "alpha", kModes)));
    return 0;
}

// ---- shaders (gfx/effect.h) ----

// Compiles and tracks a shader, or raises the compiler's message as a Lua error.
int push_new_shader(lua_State* L, const char* source, usize size, const char* name) {
    char              error[1024];
    const gfx::Effect e = gfx::create_effect(source, size, name, error, sizeof(error));
    if (e.id == 0) luaL_error(L, "shader %s:\n%s", name, error);
    g_shaders.push(e.id);
    lua_pushnumber(L, e.id);
    return 1;
}

int l_load_shader(lua_State* L) {
    const char* path = luaL_checkstring(L, 1);
    if (!fs::read_asset(path, g_scratch_file)) luaL_error(L, "cannot read shader '%s'", path);
    return push_new_shader(L, reinterpret_cast<const char*>(g_scratch_file.data()), g_scratch_file.size(), path);
}

int l_new_shader(lua_State* L) {
    size_t      size   = 0;
    const char* source = luaL_checklstring(L, 1, &size);
    const char* name   = luaL_optstring(L, 2, "shader");
    return push_new_shader(L, source, size, name);
}

int l_set_shader(lua_State* L) {
    const gfx::Effect e = {lua_isnoneornil(L, 1) ? 0u : detail::arg_handle(L, 1)};
    f32               params[16] = {};
    u32               count      = 0;
    if (!lua_isnoneornil(L, 2)) {
        luaL_checktype(L, 2, LUA_TTABLE);
        for (; count < 16; ++count) {
            lua_rawgeti(L, 2, static_cast<int>(count) + 1);
            const bool is_number = lua_isnumber(L, -1) != 0;
            if (is_number) params[count] = static_cast<f32>(lua_tonumber(L, -1));
            lua_pop(L, 1);
            if (!is_number) break;
        }
    }
    draw::set_effect(e, params, count);
    return 0;
}

int l_destroy_shader(lua_State* L) {
    const u32 id = detail::arg_handle(L, 1);
    for (u32 i = 0; i < g_shaders.size(); ++i) {
        if (g_shaders[i] == id) {
            gfx::destroy_effect({id});
            g_shaders.remove_swap(i);
            break;
        }
    }
    return 0;
}

int l_shaders_supported(lua_State* L) {
    lua_pushboolean(L, gfx::effects_supported());
    return 1;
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
// circle_outline(x, y, radius, color?, thickness = 1, segments = 32)
int l_circle_outline(lua_State* L) {
    draw::circle_outline({detail::arg_f32(L, 1), detail::arg_f32(L, 2)}, detail::arg_f32(L, 3), detail::opt_f32(L, 5, 1.0),
                         detail::arg_color(L, 4, gfx::kWhite), luaL_optinteger(L, 6, 32));
    return 0;
}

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
// blit(texture, x, y, w, h, sx?, sy?, sw?, sh?, color?): a stretched sprite with no
// options table, for hot paths (fonts, tiles, particles). Source rect in texture
// pixels; omitted = the whole texture.
int l_blit(lua_State* L) {
    draw::Sprite s;
    s.texture  = {detail::arg_handle(L, 1)};
    s.position = {detail::arg_f32(L, 2), detail::arg_f32(L, 3)};
    s.size     = {detail::arg_f32(L, 4), detail::arg_f32(L, 5)};
    if (!lua_isnoneornil(L, 6)) {
        s.source = {detail::arg_f32(L, 6), detail::arg_f32(L, 7), detail::arg_f32(L, 8), detail::arg_f32(L, 9)};
    }
    s.color = detail::arg_color(L, 10, gfx::kWhite);
    draw::sprite(s);
    return 0;
}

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

bool draw_frame(gfx::Frame& frame) {
    draw::begin(frame, {.clear = true, .clear_color = g_background});
    g_frame       = &frame;
    g_world       = false;
    const bool ok = call("draw");
    g_frame       = nullptr;
    draw::end();
    return ok;
}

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
        {"blit", l_blit},
        {"circle_outline", l_circle_outline},
        {"new_texture", l_new_texture},
        {"update_texture", l_update_texture},
        {"set_sampling", l_set_sampling},
        {"load_image", l_load_image},
        {"read_texture", l_read_texture},
        {"set_target", l_set_target},
        {"set_blend", l_set_blend},
        {"load_shader", l_load_shader},
        {"new_shader", l_new_shader},
        {"set_shader", l_set_shader},
        {"destroy_shader", l_destroy_shader},
        {"shaders_supported", l_shaders_supported},
        {nullptr, nullptr},
    };
    lua_getglobal(L, "nether");
    push_library(L, kFunctions);
    lua_setfield(L, -2, "graphics");
    lua_pop(L, 1);
}

void release_graphics() {
    for (u32 id : g_textures) gfx::destroy_texture({id});
    for (u32 id : g_fonts) gfx::destroy_font({id});
    for (u32 id : g_shaders) gfx::destroy_effect({id});
    g_textures.reset();
    g_fonts.reset();
    g_shaders.reset();
    g_scratch_file.reset();
    g_scratch_pixels.reset();
    g_background = gfx::rgba(0x101420ff);
    g_camera     = {};
    g_world      = false;
}

}  // namespace detail
}  // namespace nether::lua
