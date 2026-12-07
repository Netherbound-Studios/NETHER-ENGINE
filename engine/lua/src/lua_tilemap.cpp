// nether.tilemap: Tiled and LDtk maps (nether::tilemap) for scripts.
//
// Like nether.physics: the C functions below take numeric handles and are handed to
// tilemap.luau (embedded), which builds map objects with methods and becomes
// nether.tilemap. A map's fixed data (properties, layers, objects) is converted to
// plain Lua tables once, at load.

#include "lua_internal.h"

#include "nether/core/log.h"
#include "nether/tilemap/tilemap.h"
#include "nether_tilemap_luau.h"  // tilemap.luau, embedded

namespace nether::lua {
namespace {

Array<u32> g_maps;  // loaded by scripts, destroyed at lua::shutdown

tilemap::Map arg_map(lua_State* L, int i) { return {detail::arg_handle(L, i)}; }

void push_properties(lua_State* L, const tilemap::Property* list, u32 count) {
    lua_createtable(L, 0, static_cast<int>(count));
    for (u32 i = 0; i < count; ++i) {
        const tilemap::Property& p = list[i];
        switch (p.type) {
            case tilemap::PropertyType::Bool: lua_pushboolean(L, p.boolean); break;
            case tilemap::PropertyType::Number:
            case tilemap::PropertyType::Color: lua_pushnumber(L, p.number); break;
            case tilemap::PropertyType::String: lua_pushstring(L, p.string); break;
        }
        lua_setfield(L, -2, p.name);
    }
}

const char* shape_name(tilemap::ObjectShape s) {
    switch (s) {
        case tilemap::ObjectShape::Rect: return "rect";
        case tilemap::ObjectShape::Ellipse: return "ellipse";
        case tilemap::ObjectShape::Point: return "point";
        case tilemap::ObjectShape::Polygon: return "polygon";
        case tilemap::ObjectShape::Polyline: return "polyline";
        case tilemap::ObjectShape::Tile: return "tile";
    }
    return "rect";
}

void set_number(lua_State* L, const char* key, f64 v) {
    lua_pushnumber(L, v);
    lua_setfield(L, -2, key);
}

void set_string(lua_State* L, const char* key, const char* v) {
    lua_pushstring(L, v);
    lua_setfield(L, -2, key);
}

// load(path, level?) -> handle, or 0 and the reason
int c_load(lua_State* L) {
    const char*        path  = luaL_checkstring(L, 1);
    const char*        level = lua_isnoneornil(L, 2) ? nullptr : luaL_checkstring(L, 2);
    const tilemap::Map map   = tilemap::load(path, level);
    if (!map.id) {
        lua_pushnumber(L, 0);
        lua_pushstring(L, tilemap::error());
        return 2;
    }
    g_maps.push(map.id);
    lua_pushnumber(L, map.id);
    return 1;
}

int c_destroy(lua_State* L) {
    const u32 id = detail::arg_handle(L, 1);
    for (u32 i = 0; i < g_maps.size(); ++i) {
        if (g_maps[i] == id) {
            tilemap::destroy({id});
            g_maps.remove_swap(i);
            break;
        }
    }
    return 0;
}

// info(h) -> { width, height, tile_w, tile_h, properties, layers = {...}, objects = {...} }
int c_info(lua_State* L) {
    const tilemap::Map map = arg_map(L, 1);
    lua_createtable(L, 0, 7);
    const Vec2 size = tilemap::size(map), tile = tilemap::tile_size(map);
    set_number(L, "width", size.x);
    set_number(L, "height", size.y);
    set_number(L, "tile_w", tile.x);
    set_number(L, "tile_h", tile.y);
    u32 n = 0;
    const tilemap::Property* props = tilemap::properties(map, &n);
    push_properties(L, props, n);
    lua_setfield(L, -2, "properties");

    static const char* const kKinds[] = {"tiles", "objects", "intgrid"};
    const u32                layers   = tilemap::layer_count(map);
    lua_createtable(L, static_cast<int>(layers), 0);
    for (u32 i = 0; i < layers; ++i) {
        lua_createtable(L, 0, 3);
        set_string(L, "name", tilemap::layer_name(map, i));
        set_string(L, "kind", kKinds[static_cast<int>(tilemap::layer_kind(map, i))]);
        const tilemap::Property* lp = tilemap::layer_properties(map, i, &n);
        push_properties(L, lp, n);
        lua_setfield(L, -2, "properties");
        lua_rawseti(L, -2, static_cast<int>(i + 1));
    }
    lua_setfield(L, -2, "layers");

    const u32 objects = tilemap::object_count(map);
    lua_createtable(L, static_cast<int>(objects), 0);
    for (u32 i = 0; i < objects; ++i) {
        const tilemap::Object& o = tilemap::object(map, i);
        lua_createtable(L, 0, 13);
        set_string(L, "name", o.name);
        set_string(L, "type", o.type);
        set_string(L, "layer", o.layer);
        set_number(L, "id", o.id);
        set_number(L, "x", o.x);
        set_number(L, "y", o.y);
        set_number(L, "w", o.w);
        set_number(L, "h", o.h);
        set_number(L, "rotation", o.rotation);
        set_string(L, "shape", shape_name(o.shape));
        set_number(L, "tile", o.tile);
        if (o.point_count) {
            lua_createtable(L, static_cast<int>(o.point_count * 2), 0);
            for (u32 k = 0; k < o.point_count; ++k) {
                lua_pushnumber(L, o.points[k].x);
                lua_rawseti(L, -2, static_cast<int>(k * 2 + 1));
                lua_pushnumber(L, o.points[k].y);
                lua_rawseti(L, -2, static_cast<int>(k * 2 + 2));
            }
            lua_setfield(L, -2, "points");
        }
        push_properties(L, o.properties, o.property_count);
        lua_setfield(L, -2, "properties");
        lua_rawseti(L, -2, static_cast<int>(i + 1));
    }
    lua_setfield(L, -2, "objects");
    return 1;
}

int c_draw(lua_State* L) {
    tilemap::draw(arg_map(L, 1), {detail::opt_f32(L, 2, 0.0), detail::opt_f32(L, 3, 0.0)});
    return 0;
}

int c_draw_layer(lua_State* L) {
    const tilemap::Map map = arg_map(L, 1);
    const u32          layer = static_cast<u32>(luaL_checkinteger(L, 2));
    tilemap::draw_layer(map, layer, {detail::opt_f32(L, 3, 0.0), detail::opt_f32(L, 4, 0.0)});
    return 0;
}

int c_set_visible(lua_State* L) {
    tilemap::set_layer_visible(arg_map(L, 1), static_cast<u32>(luaL_checkinteger(L, 2)), lua_toboolean(L, 3) != 0);
    return 0;
}

int c_visible(lua_State* L) {
    lua_pushboolean(L, tilemap::layer_visible(arg_map(L, 1), static_cast<u32>(luaL_checkinteger(L, 2))));
    return 1;
}

// collide(h, layer?, tag?, x?, y?) -> count
int c_collide(lua_State* L) {
    const tilemap::Map        map = arg_map(L, 1);
    tilemap::CollisionOptions options;
    options.layer  = lua_isnoneornil(L, 2) ? nullptr : luaL_checkstring(L, 2);
    options.tag    = lua_isnoneornil(L, 3) ? "ground" : luaL_checkstring(L, 3);
    options.offset = {detail::opt_f32(L, 4, 0.0), detail::opt_f32(L, 5, 0.0)};
    lua_pushnumber(L, tilemap::build_collision(map, options));
    return 1;
}

int c_clear_collision(lua_State* L) {
    tilemap::clear_collision(arg_map(L, 1));
    return 0;
}

int c_tile(lua_State* L) {
    const tilemap::Map map   = arg_map(L, 1);
    const u32          layer = static_cast<u32>(luaL_checkinteger(L, 2));
    const i32          col = static_cast<i32>(luaL_checkinteger(L, 3)), row = static_cast<i32>(luaL_checkinteger(L, 4));
    lua_pushnumber(L, tilemap::tile_at(map, layer, col, row));
    return 1;
}

int c_tile_properties(lua_State* L) {
    const tilemap::Map map  = arg_map(L, 1);
    const u32          tile = detail::arg_handle(L, 2);
    u32                n    = 0;
    const tilemap::Property* list = tilemap::tile_properties(map, tile, &n);
    push_properties(L, list, n);
    return 1;
}

}  // namespace

namespace detail {

void open_tilemap(lua_State* L) {
    static const Function kFunctions[] = {
        {"load", c_load},
        {"destroy", c_destroy},
        {"info", c_info},
        {"draw", c_draw},
        {"draw_layer", c_draw_layer},
        {"set_visible", c_set_visible},
        {"visible", c_visible},
        {"collide", c_collide},
        {"clear_collision", c_clear_collision},
        {"tile", c_tile},
        {"tile_properties", c_tile_properties},
        {nullptr, nullptr},
    };
    if (load_chunk(L, nether_tilemap_luau, nether_tilemap_luau_size, "nether/tilemap.luau") != 0) {
        NETHER_ERROR("lua: tilemap.luau: %s", lua_tostring(L, -1));
        lua_pop(L, 1);
        return;
    }
    push_library(L, kFunctions);
    if (lua_pcall(L, 1, 1, 0) != LUA_OK) {  // tilemap.luau(c) -> module
        NETHER_ERROR("lua: tilemap.luau: %s", lua_tostring(L, -1));
        lua_pop(L, 1);
        return;
    }
    lua_getglobal(L, "nether");
    lua_insert(L, -2);
    lua_setfield(L, -2, "tilemap");
    lua_pop(L, 1);
}

void release_tilemap() {
    for (u32 id : g_maps) tilemap::destroy({id});
    g_maps.reset();
}

}  // namespace detail
}  // namespace nether::lua
