// nether::tilemap (tilemap.h): Tiled JSON and LDtk maps, drawing, collision.
//
// A loaded map is plain data: strings in one arena, everything else in arrays
// that index each other. While loading, records keep string offsets (the arena
// grows); finish() then builds the public Property/Object arrays with pointers.

#include "nether/tilemap/tilemap.h"

#include "nether/app.h"
#include "nether/core/array.h"
#include "nether/core/fs.h"
#include "nether/core/log.h"
#include "nether/core/memory.h"
#include "nether/gfx/draw.h"
#include "nether/gfx/texture.h"
#include "nether/physics/physics.h"

#include "gfx/stb_image_config.h"  // stbi_zlib_* (stb_image is built into the engine)

#include <yyjson.h>

#include <new>

namespace nether::tilemap {
namespace {

using J = yyjson_val*;

constexpr u32 kNone       = 0xFFFFFFFFu;
constexpr u32 kFlipH      = 0x80000000u;
constexpr u32 kFlipV      = 0x40000000u;
constexpr u32 kFlipD      = 0x20000000u;
constexpr u32 kGidMask    = 0x0FFFFFFFu;  // the top four bits are flags

// ---- loaded data

struct PropRec {
    u32          name;
    PropertyType type;
    bool         boolean;
    f64          number;
    u32          string;
};

struct ObjRec {
    u32         name, type, layer, id;
    f32         x, y, w, h, rotation;
    ObjectShape shape;
    u32         points, point_count;
    u32         tile;
    u32         props, prop_count;
};

struct Frame {
    u32 gid;
    u32 ms;
};

struct TileShape {
    ObjectShape shape;
    f32         x, y, w, h;
    u32         points, point_count;
};

struct TileData {  // a Tiled tile with properties, an animation or collision shapes
    u32 gid;
    u32 props, prop_count;
    u32 frames, frame_count, total_ms;
    u32 shapes, shape_count;
};

struct Tileset {
    gfx::Texture texture;
    u32          first_gid;  // Tiled; LDtk: a running number per tileset
    i32          tw, th, columns, count, margin, spacing;
    i32          ldtk_uid;
};

struct Placed {  // a tile at a pixel position (LDtk layers)
    f32 x, y, sx, sy;
    u32 tileset;
    u32 tile;  // id in its tileset + 1
    u8  flip;  // bit 0: x, bit 1: y
};

struct IntName {
    i32 value;
    u32 name;
};

struct Layer {
    u32       name;
    LayerKind kind;
    bool      visible;
    f32       opacity;
    f32       ox, oy;          // pixel offset
    i32       cols, rows;      // grid size in cells
    i32       cw, ch;          // cell size
    i32       gx, gy;          // the grid's first cell (infinite Tiled maps start anywhere)
    u32       cells;           // Tiled tile ids with flip bits, cols*rows, or kNone
    u32       ints;            // LDtk IntGrid values, cols*rows, or kNone
    u32       placed, placed_count;
    u32       props, prop_count;
    u32       names, name_count;    // LDtk IntGrid value names
    u32       objects, object_count;
};

struct MapData {
    Array<char>          strings;
    Array<PropRec>       prop_recs;
    Array<ObjRec>        obj_recs;
    Array<Vec2>          points;
    Array<TileData>      tiles;  // sorted by gid
    Array<Frame>         frames;
    Array<TileShape>     shapes;
    Array<Tileset>       tilesets;
    Array<Placed>        placed;
    Array<Layer>         layers;
    Array<u32>           cells;
    Array<i32>           ints;
    Array<IntName>       names;
    Array<physics::Body> bodies;
    Array<Property>      props;    // finished: pointers into strings
    Array<Object>        objects;  // finished
    f32                  width = 0, height = 0;
    i32                  tw = 16, th = 16;
    u32                  map_props = 0, map_prop_count = 0;
    i32                  max_tile_h = 0;  // tallest tile: rows above the view may reach into it
};

struct Slot {
    MapData* data;
    u16      generation;
};

Array<Slot> g_slots;
Array<u32>  g_free;
char        g_error[512] = "";

void set_error(const char* fmt, const char* a = "", const char* b = "") {
    SDL_snprintf(g_error, sizeof(g_error), fmt, a, b);
}

MapData* data_of(Map map) {
    const u32 index = map.id & 0xFFFF;
    if (index == 0 || index > g_slots.size()) return nullptr;
    const Slot& s = g_slots[index - 1];
    return s.data && s.generation == (map.id >> 16) ? s.data : nullptr;
}

const char* str(const MapData& m, u32 offset) { return m.strings.data() + offset; }

u32 add_str(MapData& m, const char* text, usize len = static_cast<usize>(-1)) {
    if (!text) text = "";
    if (len == static_cast<usize>(-1)) len = SDL_strlen(text);
    if (len == 0) return 0;  // offset 0 holds ""
    const u32 offset = m.strings.size();
    char*     dst    = m.strings.push_n(static_cast<u32>(len + 1));
    SDL_memcpy(dst, text, len);
    dst[len] = '\0';
    return offset;
}

// ---- JSON (yyjson, allocating through nether::mem)

void* json_malloc(void*, size_t size) { return mem::alloc(size); }
void* json_realloc(void*, void* ptr, size_t old_size, size_t size) {
    void* block = mem::alloc(size);
    if (block && ptr) SDL_memcpy(block, ptr, old_size < size ? old_size : size);
    mem::free(ptr);
    return block;
}
void json_free(void*, void* ptr) { mem::free(ptr); }
const yyjson_alc kJsonAlloc = {json_malloc, json_realloc, json_free, nullptr};

// The document must be freed with yyjson_doc_free.
yyjson_doc* read_json(const char* path) {
    Array<u8> bytes;
    if (!fs::read_asset(path, bytes)) {
        set_error("cannot read '%s'", path);
        return nullptr;
    }
    yyjson_read_err err;
    yyjson_doc*     doc = yyjson_read_opts(reinterpret_cast<char*>(bytes.data()), bytes.size(), YYJSON_READ_NOFLAG, &kJsonAlloc, &err);
    if (!doc) {
        char msg[160];
        SDL_snprintf(msg, sizeof(msg), "%s (at byte %u)", err.msg ? err.msg : "invalid JSON", static_cast<unsigned>(err.pos));
        set_error("'%s' is not valid JSON: %s", path, msg);
    }
    return doc;
}

J           get(J o, const char* key) { return o && yyjson_is_obj(o) ? yyjson_obj_get(o, key) : nullptr; }
f64         num(J o, const char* key, f64 fallback = 0) {
    const J v = get(o, key);
    return v && yyjson_is_num(v) ? yyjson_get_num(v) : fallback;
}
bool flag(J o, const char* key, bool fallback = false) {
    const J v = get(o, key);
    return v && yyjson_is_bool(v) ? yyjson_get_bool(v) : fallback;
}
const char* text(J o, const char* key) {
    const J v = get(o, key);
    return v && yyjson_is_str(v) ? yyjson_get_str(v) : "";
}
bool is(J o, const char* key) { return get(o, key) != nullptr && !yyjson_is_null(get(o, key)); }

// ---- paths

// The folder part of a path, with its slash ("maps/a.tmj" -> "maps/").
void dir_of(const char* path, char* out, usize size) {
    SDL_strlcpy(out, path, size);
    char* slash = SDL_strrchr(out, '/');
    if (slash) slash[1] = '\0';
    else out[0] = '\0';
}

// dir + relative, with "." and ".." resolved ("maps/" + "../gfx/t.png" -> "gfx/t.png").
// False if it leaves the game folder.
bool join(const char* dir, const char* rel, char* out, usize size) {
    char joined[600];
    SDL_snprintf(joined, sizeof(joined), "%s%s", dir, rel);
    for (char* c = joined; *c; ++c) {
        if (*c == '\\') *c = '/';
    }
    const char* parts[64];
    usize       lens[64];
    int         count = 0;
    for (char* p = joined; *p;) {
        char*       end = SDL_strchr(p, '/');
        const usize len = end ? static_cast<usize>(end - p) : SDL_strlen(p);
        if (len == 0 || (len == 1 && p[0] == '.')) {
        } else if (len == 2 && p[0] == '.' && p[1] == '.') {
            if (count == 0) return false;
            --count;
        } else if (count < 64) {
            parts[count]  = p;
            lens[count++] = len;
        }
        p += len + (end ? 1 : 0);
    }
    usize n = 0;
    for (int i = 0; i < count && n + lens[i] + 1 < size; ++i) {
        if (i) out[n++] = '/';
        SDL_memcpy(out + n, parts[i], lens[i]);
        n += lens[i];
    }
    out[n] = '\0';
    return true;
}

bool ends_with(const char* s, const char* suffix) {
    const usize a = SDL_strlen(s), b = SDL_strlen(suffix);
    return a >= b && SDL_strcasecmp(s + a - b, suffix) == 0;
}

// ---- properties

u32 parse_color(const char* s) {  // "#RRGGBB" or "#AARRGGBB" (Tiled) -> 0xRRGGBBAA
    if (*s == '#') ++s;
    const u32 v = static_cast<u32>(SDL_strtoul(s, nullptr, 16));
    if (SDL_strlen(s) == 8) return (v << 8) | (v >> 24);
    return (v << 8) | 0xFF;
}

// Tiled: [{name, type, value}]
void tiled_properties(MapData& m, J list, u32& first, u32& count) {
    first = m.prop_recs.size();
    count = 0;
    if (!list || !yyjson_is_arr(list)) return;
    size_t i, max;
    J      p;
    yyjson_arr_foreach(list, i, max, p) {
        PropRec r = {add_str(m, text(p, "name")), PropertyType::String, false, 0, 0};
        const char* type  = text(p, "type");
        const J     value = get(p, "value");
        if (!value) continue;
        if (SDL_strcmp(type, "bool") == 0) {
            r.type    = PropertyType::Bool;
            r.boolean = yyjson_get_bool(value);
        } else if (SDL_strcmp(type, "int") == 0 || SDL_strcmp(type, "float") == 0 || SDL_strcmp(type, "object") == 0) {
            r.type   = PropertyType::Number;
            r.number = yyjson_get_num(value);
        } else if (SDL_strcmp(type, "color") == 0) {
            r.type   = PropertyType::Color;
            r.number = yyjson_is_str(value) && yyjson_get_len(value) > 0 ? parse_color(yyjson_get_str(value)) : 0;
        } else if (yyjson_is_str(value)) {  // string, file, enums
            r.string = add_str(m, yyjson_get_str(value));
        } else {
            continue;  // class-typed properties: not supported
        }
        m.prop_recs.push(r);
        ++count;
    }
}

// LDtk: fieldInstances [{__identifier, __type, __value}]
void ldtk_fields(MapData& m, J list, u32& first, u32& count) {
    first = m.prop_recs.size();
    count = 0;
    if (!list || !yyjson_is_arr(list)) return;
    size_t i, max;
    J      f;
    yyjson_arr_foreach(list, i, max, f) {
        const J v = get(f, "__value");
        if (!v || yyjson_is_null(v)) continue;
        const char* type = text(f, "__type");
        PropRec     r    = {add_str(m, text(f, "__identifier")), PropertyType::String, false, 0, 0};
        if (yyjson_is_bool(v)) {
            r.type    = PropertyType::Bool;
            r.boolean = yyjson_get_bool(v);
        } else if (yyjson_is_num(v)) {
            r.type   = PropertyType::Number;
            r.number = yyjson_get_num(v);
        } else if (yyjson_is_str(v) && SDL_strcmp(type, "Color") == 0) {
            r.type   = PropertyType::Color;
            r.number = parse_color(yyjson_get_str(v));
        } else if (yyjson_is_str(v)) {
            r.string = add_str(m, yyjson_get_str(v));
        } else {
            continue;  // points, arrays, entity references
        }
        m.prop_recs.push(r);
        ++count;
    }
}

const PropRec* find_rec(const MapData& m, u32 first, u32 count, const char* name) {
    for (u32 i = 0; i < count; ++i) {
        if (SDL_strcmp(str(m, m.prop_recs[first + i].name), name) == 0) return &m.prop_recs[first + i];
    }
    return nullptr;
}

bool rec_true(const MapData& m, u32 first, u32 count, const char* name) {
    const PropRec* r = find_rec(m, first, count, name);
    return r && r->type == PropertyType::Bool && r->boolean;
}

const char* rec_string(const MapData& m, u32 first, u32 count, const char* name) {
    const PropRec* r = find_rec(m, first, count, name);
    return r && r->type == PropertyType::String ? str(m, r->string) : nullptr;
}

// ---- tiles

const TileData* tile_data(const MapData& m, u32 gid) {
    u32 lo = 0, hi = m.tiles.size();
    while (lo < hi) {
        const u32 mid = (lo + hi) / 2;
        if (m.tiles[mid].gid < gid) lo = mid + 1;
        else hi = mid;
    }
    return lo < m.tiles.size() && m.tiles[lo].gid == gid ? &m.tiles[lo] : nullptr;
}

const Tileset* tileset_of(const MapData& m, u32 gid) {
    const Tileset* found = nullptr;
    for (const Tileset& t : m.tilesets) {
        if (t.first_gid <= gid && (!found || t.first_gid > found->first_gid)) found = &t;
    }
    return found;
}

// Base64 -> bytes. False on bad input.
bool base64(const char* in, Array<u8>& out) {
    auto value = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    u32 buffer = 0;
    int bits   = 0;
    for (const char* c = in; *c && *c != '='; ++c) {
        if (*c == '\n' || *c == '\r' || *c == ' ') continue;
        const int v = value(*c);
        if (v < 0) return false;
        buffer = (buffer << 6) | static_cast<u32>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push(static_cast<u8>(buffer >> bits));
        }
    }
    return true;
}

// Tiled tile data (an array, or base64 with optional zlib/gzip) -> count u32s.
bool tile_data_array(J data, const char* encoding, const char* compression, u32 count, u32* out, const char* where) {
    if (yyjson_is_arr(data)) {
        size_t i, max;
        J      v;
        yyjson_arr_foreach(data, i, max, v) {
            if (i < count) out[i] = static_cast<u32>(yyjson_get_uint(v));
        }
        return true;
    }
    if (!yyjson_is_str(data) || SDL_strcmp(encoding, "base64") != 0) {
        set_error("%s: unsupported tile data encoding '%s'", where, encoding);
        return false;
    }
    Array<u8> raw;
    if (!base64(yyjson_get_str(data), raw)) {
        set_error("%s: broken base64 tile data", where);
        return false;
    }
    const u8* bytes = raw.data();
    int       size  = static_cast<int>(raw.size());
    char*     inflated = nullptr;
    if (SDL_strcmp(compression, "zlib") == 0 || SDL_strcmp(compression, "gzip") == 0) {
        int offset = 0, header = 1;
        if (compression[0] == 'g') {  // gzip: skip its header, then raw deflate
            header = 0;
            offset = 10;
            const u8 flags = size > 3 ? bytes[3] : 0;
            if (flags & 4) offset += 2 + (bytes[10] | (bytes[11] << 8));
            if (flags & 8) while (offset < size && bytes[offset++]) {}
            if (flags & 16) while (offset < size && bytes[offset++]) {}
            if (flags & 2) offset += 2;
        }
        int out_len = 0;
        inflated    = stbi_zlib_decode_malloc_guesssize_headerflag(reinterpret_cast<const char*>(bytes) + offset, size - offset,
                                                                    static_cast<int>(count * 4), &out_len, header);
        if (!inflated) {
            set_error("%s: corrupt %s tile data", where, compression);
            return false;
        }
        bytes = reinterpret_cast<const u8*>(inflated);
        size  = out_len;
    } else if (compression[0] != '\0') {
        set_error("%s: '%s' compression isn't supported; use zlib, gzip or none (Map > Map Properties)", where, compression);
        return false;
    }
    for (u32 i = 0; i < count; ++i) {
        out[i] = static_cast<i64>(i) * 4 + 3 < size
                   ? static_cast<u32>(bytes[i * 4]) | (static_cast<u32>(bytes[i * 4 + 1]) << 8) |
                         (static_cast<u32>(bytes[i * 4 + 2]) << 16) | (static_cast<u32>(bytes[i * 4 + 3]) << 24)
                   : 0;
    }
    if (inflated) SDL_free(inflated);  // stb allocates with SDL
    return true;
}

// ---- Tiled

Layer new_layer(MapData& m, const char* name, LayerKind kind) {
    Layer l   = {};
    l.name    = add_str(m, name);
    l.kind    = kind;
    l.visible = true;
    l.opacity = 1.0f;
    l.cw = m.tw;
    l.ch = m.th;
    l.cells = l.ints = kNone;
    l.placed = l.props = l.names = l.objects = 0;
    return l;
}

// A Tiled object (in a layer or a tile's collision group) -> ObjRec/TileShape fields.
void tiled_shape(MapData& m, J o, ObjectShape& shape, u32& points, u32& point_count) {
    points      = m.points.size();
    point_count = 0;
    J poly      = get(o, "polygon");
    shape       = ObjectShape::Rect;
    if (!poly) {
        poly = get(o, "polyline");
        if (poly) shape = ObjectShape::Polyline;
    } else {
        shape = ObjectShape::Polygon;
    }
    if (poly && yyjson_is_arr(poly)) {
        size_t i, max;
        J      pt;
        yyjson_arr_foreach(poly, i, max, pt) {
            m.points.push({static_cast<f32>(num(pt, "x")), static_cast<f32>(num(pt, "y"))});
            ++point_count;
        }
    } else if (flag(o, "ellipse")) {
        shape = ObjectShape::Ellipse;
    } else if (flag(o, "point")) {
        shape = ObjectShape::Point;
    }
}

bool tiled_tileset(MapData& m, J ts, const char* dir, u32 first_gid, const char* where) {
    Tileset t   = {};
    t.first_gid = first_gid;
    t.tw        = static_cast<i32>(num(ts, "tilewidth", m.tw));
    t.th        = static_cast<i32>(num(ts, "tileheight", m.th));
    t.columns   = static_cast<i32>(num(ts, "columns", 1));
    t.count     = static_cast<i32>(num(ts, "tilecount", 0));
    t.margin    = static_cast<i32>(num(ts, "margin", 0));
    t.spacing   = static_cast<i32>(num(ts, "spacing", 0));
    t.ldtk_uid  = -1;
    const char* image = text(ts, "image");
    if (image[0]) {
        char path[600];
        if (!join(dir, image, path, sizeof(path))) {
            set_error("%s: the tileset image '%s' is outside the game folder", where, image);
            return false;
        }
        t.texture = gfx::load_texture(path, gfx::Filter::Nearest);  // missing: logged, tiles not drawn
        if (t.texture.id == 0) NETHER_WARN("tilemap: %s: cannot load the tileset image '%s'", where, path);
    } else if (is(ts, "tiles")) {
        NETHER_WARN("tilemap: %s: image-collection tilesets aren't supported (tiles won't be drawn)", where);
    }
    if (t.columns <= 0) t.columns = 1;
    m.tilesets.push(t);
    if (t.th > m.max_tile_h) m.max_tile_h = t.th;

    J tiles = get(ts, "tiles");
    if (tiles && yyjson_is_arr(tiles)) {
        size_t i, max;
        J      tile;
        yyjson_arr_foreach(tiles, i, max, tile) {
            TileData d = {};
            d.gid      = first_gid + static_cast<u32>(num(tile, "id"));
            tiled_properties(m, get(tile, "properties"), d.props, d.prop_count);
            // a tile "class"/"type" is a string property named type
            const char* klass = text(tile, "class")[0] ? text(tile, "class") : text(tile, "type");
            if (klass[0]) {
                m.prop_recs.push({add_str(m, "type"), PropertyType::String, false, 0, add_str(m, klass)});
                ++d.prop_count;
            }
            d.frames = m.frames.size();
            J anim   = get(tile, "animation");
            if (anim && yyjson_is_arr(anim)) {
                size_t k, kmax;
                J      f;
                yyjson_arr_foreach(anim, k, kmax, f) {
                    const u32 ms = static_cast<u32>(num(f, "duration", 100));
                    m.frames.push({first_gid + static_cast<u32>(num(f, "tileid")), ms ? ms : 1});
                    d.total_ms += ms ? ms : 1;
                    ++d.frame_count;
                }
            }
            d.shapes = m.shapes.size();
            J group  = get(get(tile, "objectgroup"), "objects");
            if (group && yyjson_is_arr(group)) {
                size_t k, kmax;
                J      o;
                yyjson_arr_foreach(group, k, kmax, o) {
                    TileShape s = {};
                    s.x = static_cast<f32>(num(o, "x"));
                    s.y = static_cast<f32>(num(o, "y"));
                    s.w = static_cast<f32>(num(o, "width"));
                    s.h = static_cast<f32>(num(o, "height"));
                    tiled_shape(m, o, s.shape, s.points, s.point_count);
                    m.shapes.push(s);
                    ++d.shape_count;
                }
            }
            m.tiles.push(d);
        }
    }
    return true;
}

bool tiled_layer(MapData& m, J layer, f32 ox, f32 oy, f32 opacity, bool visible, const char* where);

bool tiled_layers(MapData& m, J list, f32 ox, f32 oy, f32 opacity, bool visible, const char* where) {
    size_t i, max;
    J      layer;
    yyjson_arr_foreach(list, i, max, layer) {
        if (!tiled_layer(m, layer, ox, oy, opacity, visible, where)) return false;
    }
    return true;
}

bool tiled_layer(MapData& m, J layer, f32 ox, f32 oy, f32 opacity, bool visible, const char* where) {
    const char* type = text(layer, "type");
    ox += static_cast<f32>(num(layer, "offsetx"));
    oy += static_cast<f32>(num(layer, "offsety"));
    opacity *= static_cast<f32>(num(layer, "opacity", 1));
    visible = visible && flag(layer, "visible", true);

    if (SDL_strcmp(type, "group") == 0) {
        J children = get(layer, "layers");
        return !children || tiled_layers(m, children, ox, oy, opacity, visible, where);
    }
    if (SDL_strcmp(type, "imagelayer") == 0) {
        NETHER_WARN("tilemap: %s: image layers aren't supported ('%s' skipped)", where, text(layer, "name"));
        return true;
    }
    const bool tiles = SDL_strcmp(type, "tilelayer") == 0;
    if (!tiles && SDL_strcmp(type, "objectgroup") != 0) return true;

    Layer l   = new_layer(m, text(layer, "name"), tiles ? LayerKind::Tiles : LayerKind::Objects);
    l.visible = visible;
    l.opacity = opacity;
    l.ox      = ox;
    l.oy      = oy;
    tiled_properties(m, get(layer, "properties"), l.props, l.prop_count);

    if (tiles) {
        const char* encoding    = text(layer, "encoding");
        const char* compression = text(layer, "compression");
        J           chunks      = get(layer, "chunks");
        if (chunks && yyjson_is_arr(chunks)) {  // infinite map: the bounds of every chunk
            i32    x0 = 0, y0 = 0, x1 = 0, y1 = 0;
            bool   any = false;
            size_t i, max;
            J      c;
            yyjson_arr_foreach(chunks, i, max, c) {
                const i32 cx = static_cast<i32>(num(c, "x")), cy = static_cast<i32>(num(c, "y"));
                const i32 cw = static_cast<i32>(num(c, "width")), chh = static_cast<i32>(num(c, "height"));
                x0  = any ? SDL_min(x0, cx) : cx;
                y0  = any ? SDL_min(y0, cy) : cy;
                x1  = any ? SDL_max(x1, cx + cw) : cx + cw;
                y1  = any ? SDL_max(y1, cy + chh) : cy + chh;
                any = true;
            }
            l.gx = x0;
            l.gy = y0;
            l.cols = x1 - x0;
            l.rows = y1 - y0;
            l.cells = m.cells.size();
            m.cells.resize(m.cells.size() + static_cast<u32>(l.cols * l.rows));
            for (u32 k = l.cells; k < m.cells.size(); ++k) m.cells[k] = 0;
            Array<u32> chunk_cells;
            yyjson_arr_foreach(chunks, i, max, c) {
                const i32 cx = static_cast<i32>(num(c, "x")), cy = static_cast<i32>(num(c, "y"));
                const i32 cw = static_cast<i32>(num(c, "width")), chh = static_cast<i32>(num(c, "height"));
                chunk_cells.resize(static_cast<u32>(cw * chh));
                if (!tile_data_array(get(c, "data"), encoding, compression, chunk_cells.size(), chunk_cells.data(), where)) return false;
                for (i32 r = 0; r < chh; ++r) {
                    for (i32 col = 0; col < cw; ++col) {
                        m.cells[l.cells + static_cast<u32>((cy - y0 + r) * l.cols + (cx - x0 + col))] = chunk_cells[static_cast<u32>(r * cw + col)];
                    }
                }
            }
        } else {
            l.cols  = static_cast<i32>(num(layer, "width"));
            l.rows  = static_cast<i32>(num(layer, "height"));
            l.cells = m.cells.size();
            m.cells.resize(m.cells.size() + static_cast<u32>(l.cols * l.rows));
            if (!tile_data_array(get(layer, "data"), encoding, compression, static_cast<u32>(l.cols * l.rows), m.cells.data() + l.cells, where)) return false;
        }
        const f32 right = ox + static_cast<f32>((l.gx + l.cols) * l.cw), bottom = oy + static_cast<f32>((l.gy + l.rows) * l.ch);
        m.width  = SDL_max(m.width, right);
        m.height = SDL_max(m.height, bottom);
    } else {
        l.objects = m.obj_recs.size();
        J objects = get(layer, "objects");
        if (objects && yyjson_is_arr(objects)) {
            size_t i, max;
            J      o;
            yyjson_arr_foreach(objects, i, max, o) {
                if (is(o, "text")) continue;
                ObjRec r   = {};
                r.name     = add_str(m, text(o, "name"));
                r.type     = add_str(m, text(o, "class")[0] ? text(o, "class") : text(o, "type"));
                r.layer    = l.name;
                r.id       = static_cast<u32>(num(o, "id"));
                r.x        = ox + static_cast<f32>(num(o, "x"));
                r.y        = oy + static_cast<f32>(num(o, "y"));
                r.w        = static_cast<f32>(num(o, "width"));
                r.h        = static_cast<f32>(num(o, "height"));
                r.rotation = static_cast<f32>(num(o, "rotation")) * 0.0174532925f;
                tiled_shape(m, o, r.shape, r.points, r.point_count);
                if (is(o, "gid")) {  // a tile object: Tiled anchors it at its bottom-left
                    r.tile  = static_cast<u32>(yyjson_get_uint(get(o, "gid")));
                    r.shape = ObjectShape::Tile;
                    r.y -= r.h;
                }
                tiled_properties(m, get(o, "properties"), r.props, r.prop_count);
                m.obj_recs.push(r);
                ++l.object_count;
            }
        }
    }
    m.layers.push(l);
    return true;
}

bool load_tiled(MapData& m, J root, const char* path) {
    char dir[512];
    dir_of(path, dir, sizeof(dir));
    const char* orientation = text(root, "orientation");
    if (orientation[0] && SDL_strcmp(orientation, "orthogonal") != 0) {
        set_error("%s: only orthogonal maps are supported, not %s", path, orientation);
        return false;
    }
    m.tw     = static_cast<i32>(num(root, "tilewidth", 16));
    m.th     = static_cast<i32>(num(root, "tileheight", 16));
    m.width  = static_cast<f32>(num(root, "width") * m.tw);
    m.height = static_cast<f32>(num(root, "height") * m.th);
    tiled_properties(m, get(root, "properties"), m.map_props, m.map_prop_count);

    J tilesets = get(root, "tilesets");
    if (tilesets && yyjson_is_arr(tilesets)) {
        size_t i, max;
        J      ts;
        yyjson_arr_foreach(tilesets, i, max, ts) {
            const u32   first  = static_cast<u32>(num(ts, "firstgid", 1));
            const char* source = text(ts, "source");
            if (source[0]) {  // an external tileset file
                if (!ends_with(source, ".tsj") && !ends_with(source, ".json")) {
                    set_error("%s: tileset '%s' is in XML (.tsx); export it as JSON (.tsj) in Tiled", path, source);
                    return false;
                }
                char ts_path[600], ts_dir[512];
                if (!join(dir, source, ts_path, sizeof(ts_path))) {
                    set_error("%s: tileset '%s' is outside the game folder", path, source);
                    return false;
                }
                yyjson_doc* doc = read_json(ts_path);
                if (!doc) return false;
                dir_of(ts_path, ts_dir, sizeof(ts_dir));
                const bool ok = tiled_tileset(m, yyjson_doc_get_root(doc), ts_dir, first, ts_path);
                yyjson_doc_free(doc);
                if (!ok) return false;
            } else if (!tiled_tileset(m, ts, dir, first, path)) {
                return false;
            }
        }
    }
    // tile data lookups are binary searches: sort by gid
    for (u32 i = 1; i < m.tiles.size(); ++i) {
        for (u32 k = i; k > 0 && m.tiles[k - 1].gid > m.tiles[k].gid; --k) {
            const TileData t = m.tiles[k];
            m.tiles[k]       = m.tiles[k - 1];
            m.tiles[k - 1]   = t;
        }
    }
    J layers = get(root, "layers");
    return !layers || tiled_layers(m, layers, 0, 0, 1, true, path);
}

// ---- LDtk

J ldtk_level(J root, const char* level) {
    J      levels = get(root, "levels");
    size_t i, max;
    J      l;
    yyjson_arr_foreach(levels, i, max, l) {
        if (!level || SDL_strcmp(text(l, "identifier"), level) == 0) return l;
    }
    return nullptr;
}

void ldtk_tiles(MapData& m, J list, u32 tileset, f32 ox, f32 oy, Layer& layer) {
    if (!list || !yyjson_is_arr(list)) return;
    size_t i, max;
    J      t;
    yyjson_arr_foreach(list, i, max, t) {
        J      px = get(t, "px"), src = get(t, "src");
        Placed p  = {};
        p.x       = ox + static_cast<f32>(yyjson_get_num(yyjson_arr_get(px, 0)));
        p.y       = oy + static_cast<f32>(yyjson_get_num(yyjson_arr_get(px, 1)));
        p.sx      = static_cast<f32>(yyjson_get_num(yyjson_arr_get(src, 0)));
        p.sy      = static_cast<f32>(yyjson_get_num(yyjson_arr_get(src, 1)));
        p.tileset = tileset;
        p.flip    = static_cast<u8>(num(t, "f"));
        p.tile    = static_cast<u32>(num(t, "t")) + 1;
        m.placed.push(p);
        ++layer.placed_count;
    }
}

bool load_ldtk(MapData& m, J root, const char* path, const char* level_name) {
    char dir[512];
    dir_of(path, dir, sizeof(dir));
    J level = ldtk_level(root, level_name);
    if (!level) {
        set_error(level_name ? "%s: no level named '%s'" : "%s: the project has no levels", path, level_name ? level_name : "");
        return false;
    }
    // levels saved in separate files
    yyjson_doc* external = nullptr;
    if (!is(level, "layerInstances") && text(level, "externalRelPath")[0]) {
        char level_path[600];
        if (!join(dir, text(level, "externalRelPath"), level_path, sizeof(level_path))) {
            set_error("%s: level file '%s' is outside the game folder", path, text(level, "externalRelPath"));
            return false;
        }
        external = read_json(level_path);
        if (!external) return false;
        level = yyjson_doc_get_root(external);
    }
    m.width  = static_cast<f32>(num(level, "pxWid"));
    m.height = static_cast<f32>(num(level, "pxHei"));
    m.tw = m.th = static_cast<i32>(num(root, "defaultGridSize", 16));
    ldtk_fields(m, get(level, "fieldInstances"), m.map_props, m.map_prop_count);

    // tilesets: loaded as layers need them, by uid
    J defs = get(root, "defs");
    auto tileset_index = [&](i32 uid) -> i32 {
        for (u32 i = 0; i < m.tilesets.size(); ++i) {
            if (m.tilesets[i].ldtk_uid == uid) return static_cast<i32>(i);
        }
        size_t i, max;
        J      ts;
        yyjson_arr_foreach(get(defs, "tilesets"), i, max, ts) {
            if (static_cast<i32>(num(ts, "uid")) != uid) continue;
            Tileset t   = {};
            t.ldtk_uid  = uid;
            t.first_gid = m.tilesets.size() + 1;
            t.tw = t.th = static_cast<i32>(num(ts, "tileGridSize", 16));
            t.spacing   = static_cast<i32>(num(ts, "spacing"));
            t.margin    = static_cast<i32>(num(ts, "padding"));
            t.columns   = static_cast<i32>(num(ts, "__cWid", 1));
            char image[600];
            if (text(ts, "relPath")[0] && join(dir, text(ts, "relPath"), image, sizeof(image))) {
                t.texture = gfx::load_texture(image, gfx::Filter::Nearest);
                if (t.texture.id == 0) NETHER_WARN("tilemap: %s: cannot load tileset image '%s'", path, image);
            }
            m.tilesets.push(t);
            if (t.th > m.max_tile_h) m.max_tile_h = t.th;
            return static_cast<i32>(m.tilesets.size() - 1);
        }
        return -1;
    };
    auto layer_def = [&](i32 uid) -> J {
        size_t i, max;
        J      d;
        yyjson_arr_foreach(get(defs, "layers"), i, max, d) {
            if (static_cast<i32>(num(d, "uid")) == uid) return d;
        }
        return nullptr;
    };

    // LDtk lists layers top first: walk backwards for the drawing order
    J            instances = get(level, "layerInstances");
    const size_t n         = instances && yyjson_is_arr(instances) ? yyjson_arr_size(instances) : 0;
    for (size_t k = n; k-- > 0;) {
        J           li   = yyjson_arr_get(instances, k);
        const char* type = text(li, "__type");
        const bool  ents = SDL_strcmp(type, "Entities") == 0;
        const bool  grid = SDL_strcmp(type, "IntGrid") == 0;
        Layer l   = new_layer(m, text(li, "__identifier"), ents ? LayerKind::Objects : grid ? LayerKind::IntGrid : LayerKind::Tiles);
        l.visible = flag(li, "visible", true);
        l.opacity = static_cast<f32>(num(li, "__opacity", 1));
        l.ox      = static_cast<f32>(num(li, "__pxTotalOffsetX"));
        l.oy      = static_cast<f32>(num(li, "__pxTotalOffsetY"));
        l.cols    = static_cast<i32>(num(li, "__cWid"));
        l.rows    = static_cast<i32>(num(li, "__cHei"));
        l.cw = l.ch = static_cast<i32>(num(li, "__gridSize", m.tw));
        if (ents) {
            l.objects = m.obj_recs.size();
            size_t i, max;
            J      e;
            yyjson_arr_foreach(get(li, "entityInstances"), i, max, e) {
                ObjRec r  = {};
                r.name    = add_str(m, text(e, "iid"));
                r.type    = add_str(m, text(e, "__identifier"));
                r.layer   = l.name;
                r.id      = static_cast<u32>(i);
                r.w       = static_cast<f32>(num(e, "width"));
                r.h       = static_cast<f32>(num(e, "height"));
                J px = get(e, "px"), pivot = get(e, "__pivot");
                const f32 pvx = pivot ? static_cast<f32>(yyjson_get_num(yyjson_arr_get(pivot, 0))) : 0.0f;
                const f32 pvy = pivot ? static_cast<f32>(yyjson_get_num(yyjson_arr_get(pivot, 1))) : 0.0f;
                r.x       = l.ox + static_cast<f32>(yyjson_get_num(yyjson_arr_get(px, 0))) - pvx * r.w;
                r.y       = l.oy + static_cast<f32>(yyjson_get_num(yyjson_arr_get(px, 1))) - pvy * r.h;
                r.shape   = ObjectShape::Rect;
                r.points  = m.points.size();
                ldtk_fields(m, get(e, "fieldInstances"), r.props, r.prop_count);
                m.obj_recs.push(r);
                ++l.object_count;
            }
        } else {
            if (grid) {
                l.ints = m.ints.size();
                m.ints.resize(m.ints.size() + static_cast<u32>(l.cols * l.rows));
                for (u32 c = l.ints; c < m.ints.size(); ++c) m.ints[c] = 0;
                size_t i, max;
                J      v;
                yyjson_arr_foreach(get(li, "intGridCsv"), i, max, v) {
                    if (i < static_cast<size_t>(l.cols * l.rows)) m.ints[l.ints + static_cast<u32>(i)] = static_cast<i32>(yyjson_get_int(v));
                }
                l.names = m.names.size();
                J def   = layer_def(static_cast<i32>(num(li, "layerDefUid")));
                yyjson_arr_foreach(get(def, "intGridValues"), i, max, v) {
                    m.names.push({static_cast<i32>(num(v, "value")), add_str(m, text(v, "identifier"))});
                    ++l.name_count;
                }
            }
            const i32 ts = is(li, "__tilesetDefUid") ? tileset_index(static_cast<i32>(num(li, "__tilesetDefUid"))) : -1;
            l.placed     = m.placed.size();
            if (ts >= 0) {
                ldtk_tiles(m, get(li, "gridTiles"), static_cast<u32>(ts), l.ox, l.oy, l);
                ldtk_tiles(m, get(li, "autoLayerTiles"), static_cast<u32>(ts), l.ox, l.oy, l);
            }
        }
        m.layers.push(l);
    }
    if (external) yyjson_doc_free(external);
    return true;
}

// ---- finishing: public arrays with pointers (the arena no longer grows)

void finish(MapData& m) {
    if (m.strings.empty()) m.strings.push('\0');
    m.props.resize(m.prop_recs.size());
    for (u32 i = 0; i < m.prop_recs.size(); ++i) {
        const PropRec& r = m.prop_recs[i];
        m.props[i]       = {str(m, r.name), r.type, r.boolean, r.number, str(m, r.string)};
    }
    m.objects.resize(m.obj_recs.size());
    for (u32 i = 0; i < m.obj_recs.size(); ++i) {
        const ObjRec& r = m.obj_recs[i];
        m.objects[i]    = {str(m, r.name), str(m, r.type), str(m, r.layer), r.id, r.x, r.y, r.w, r.h, r.rotation, r.shape,
                           r.point_count ? m.points.data() + r.points : nullptr, r.point_count, r.tile,
                           r.prop_count ? m.props.data() + r.props : nullptr, r.prop_count};
    }
}

// ---- drawing

struct FlipCase {
    u8 quarter_turns;
    bool flip_x, flip_y;
};
// Tiled's (h, v, d) flags -> rotation + flips of a sprite (flips first, then rotation).
constexpr FlipCase kFlips[8] = {
    {0, false, false},  // h=0 v=0 d=0
    {1, false, true},   // d
    {0, false, true},   // v
    {3, false, false},  // v d
    {0, true, false},   // h
    {1, false, false},  // h d
    {2, false, false},  // h v
    {1, true, false},   // h v d
};

void draw_tile(const MapData& m, u32 raw, Vec2 top_left, f32 cell_h, f32 opacity) {
    u32 gid = raw & kGidMask;
    if (gid == 0) return;
    const TileData* data = tile_data(m, gid);
    if (data && data->frame_count) {  // animated: the frame for the current time
        u32 t = static_cast<u32>(nether::time_seconds() * 1000.0) % data->total_ms;
        for (u32 i = 0; i < data->frame_count; ++i) {
            const Frame& f = m.frames[data->frames + i];
            if (t < f.ms) {
                gid = f.gid;
                break;
            }
            t -= f.ms;
        }
    }
    const Tileset* ts = tileset_of(m, gid);
    if (!ts || ts->texture.id == 0) return;
    const u32 local = gid - ts->first_gid;
    const i32 col = static_cast<i32>(local) % ts->columns, row = static_cast<i32>(local) / ts->columns;
    const f32 tw = static_cast<f32>(ts->tw), th = static_cast<f32>(ts->th);
    const FlipCase fc = kFlips[((raw & kFlipH) ? 4 : 0) | ((raw & kFlipV) ? 2 : 0) | ((raw & kFlipD) ? 1 : 0)];
    draw::Sprite s;
    s.texture  = ts->texture;
    s.source   = {static_cast<f32>(ts->margin + col * (ts->tw + ts->spacing)), static_cast<f32>(ts->margin + row * (ts->th + ts->spacing)), tw, th};
    s.size     = {tw, th};
    s.origin   = {0.5f, 0.5f};
    // a tile taller than the cell sits on the cell's bottom edge, like in Tiled
    s.position = {top_left.x + tw * 0.5f, top_left.y + cell_h - th * 0.5f};
    s.rotation = static_cast<f32>(fc.quarter_turns) * 1.5707963f;
    s.flip_x   = fc.flip_x;
    s.flip_y   = fc.flip_y;
    s.color    = {1, 1, 1, opacity};
    draw::sprite(s);
}

void draw_layer_data(const MapData& m, const Layer& l, Vec2 offset) {
    const draw::Rect view = draw::visible_rect();
    const f32 bx = offset.x + l.ox, by = offset.y + l.oy;
    if (l.cells != kNone && l.cols > 0) {
        const i32 extra = m.max_tile_h > l.ch ? (m.max_tile_h + l.ch - 1) / l.ch : 0;  // tall tiles reach up
        const i32 c0    = SDL_max(0, static_cast<i32>(SDL_floorf((view.x - bx) / static_cast<f32>(l.cw))) - l.gx - 1);
        const i32 c1    = SDL_min(l.cols - 1, static_cast<i32>(SDL_ceilf((view.x + view.w - bx) / static_cast<f32>(l.cw))) - l.gx + 1);
        const i32 r0    = SDL_max(0, static_cast<i32>(SDL_floorf((view.y - by) / static_cast<f32>(l.ch))) - l.gy - 1);
        const i32 r1    = SDL_min(l.rows - 1, static_cast<i32>(SDL_ceilf((view.y + view.h - by) / static_cast<f32>(l.ch))) - l.gy + 1 + extra);
        for (i32 r = r0; r <= r1; ++r) {
            for (i32 c = c0; c <= c1; ++c) {
                const u32 raw = m.cells[l.cells + static_cast<u32>(r * l.cols + c)];
                if (raw) draw_tile(m, raw, {bx + static_cast<f32>((l.gx + c) * l.cw), by + static_cast<f32>((l.gy + r) * l.ch)}, static_cast<f32>(l.ch), l.opacity);
            }
        }
    }
    for (u32 i = 0; i < l.placed_count; ++i) {  // LDtk tiles (stored with the layer offset)
        const Placed&  p  = m.placed[l.placed + i];
        const Tileset& ts = m.tilesets[p.tileset];
        const f32      tw = static_cast<f32>(ts.tw), th = static_cast<f32>(ts.th);
        const f32      x = offset.x + p.x, y = offset.y + p.y;
        if (x + tw < view.x || y + th < view.y || x > view.x + view.w || y > view.y + view.h || ts.texture.id == 0) continue;
        draw::Sprite s;
        s.texture  = ts.texture;
        s.source   = {p.sx, p.sy, tw, th};
        s.size     = {tw, th};
        s.position = {x, y};
        s.flip_x   = (p.flip & 1) != 0;
        s.flip_y   = (p.flip & 2) != 0;
        s.color    = {1, 1, 1, l.opacity};
        draw::sprite(s);
    }
    // tile objects in object layers (decorations placed as objects)
    for (u32 i = 0; i < l.object_count; ++i) {
        const ObjRec& o = m.obj_recs[l.objects + i];
        if (o.shape != ObjectShape::Tile || !o.tile) continue;
        const Tileset* ts = tileset_of(m, o.tile & kGidMask);
        if (!ts || ts->texture.id == 0) continue;
        const u32 local = (o.tile & kGidMask) - ts->first_gid;
        draw::Sprite s;
        s.texture  = ts->texture;
        s.source   = {static_cast<f32>(ts->margin + static_cast<i32>(local) % ts->columns * (ts->tw + ts->spacing)),
                      static_cast<f32>(ts->margin + static_cast<i32>(local) / ts->columns * (ts->th + ts->spacing)),
                      static_cast<f32>(ts->tw), static_cast<f32>(ts->th)};
        s.size     = {o.w, o.h};
        s.position = {offset.x + o.x, offset.y + o.y};
        s.rotation = o.rotation;
        s.flip_x   = (o.tile & kFlipH) != 0;
        s.flip_y   = (o.tile & kFlipV) != 0;
        s.color    = {1, 1, 1, l.opacity};
        draw::sprite(s);
    }
}

// ---- collision

struct Kind {
    const char* tag;
    bool        one_way;
    bool        sensor;
};

void add_body(MapData& m, const physics::BodyDef& def) {
    const physics::Body b = physics::create(def);
    if (b.id) m.bodies.push(b);
}

// Greedy merge of a grid of kinds (index + 1, 0 = empty) into boxes.
void merge_cells(MapData& m, Array<u16>& grid, i32 cols, i32 rows, Vec2 origin, f32 cw, f32 ch, const Array<Kind>& kinds) {
    for (i32 r = 0; r < rows; ++r) {
        for (i32 c = 0; c < cols; ++c) {
            const u16 k = grid[static_cast<u32>(r * cols + c)];
            if (!k) continue;
            const Kind& kind = kinds[k - 1u];
            i32         w    = 1;
            while (c + w < cols && grid[static_cast<u32>(r * cols + c + w)] == k) ++w;
            i32 h = 1;
            if (!kind.one_way) {  // one-way platforms stay one row (only the top blocks)
                for (bool full = true; full && r + h < rows;) {
                    for (i32 x = c; x < c + w && full; ++x) full = grid[static_cast<u32>((r + h) * cols + x)] == k;
                    if (full) ++h;
                }
            }
            for (i32 y = r; y < r + h; ++y) {
                for (i32 x = c; x < c + w; ++x) grid[static_cast<u32>(y * cols + x)] = 0;
            }
            physics::BodyDef def;
            def.x       = origin.x + static_cast<f32>(c) * cw;
            def.y       = origin.y + static_cast<f32>(r) * ch;
            def.w       = static_cast<f32>(w) * cw;
            def.h       = kind.one_way ? SDL_max(2.0f, ch * 0.25f) : static_cast<f32>(h) * ch;  // a thin top for platforms
            def.tag     = kind.tag;
            def.one_way = kind.one_way;
            def.sensor  = kind.sensor;
            add_body(m, def);
        }
    }
}

u16 kind_index(Array<Kind>& kinds, const char* tag, bool one_way, bool sensor) {
    for (u32 i = 0; i < kinds.size(); ++i) {
        if (SDL_strcmp(kinds[i].tag, tag) == 0 && kinds[i].one_way == one_way && kinds[i].sensor == sensor) return static_cast<u16>(i + 1);
    }
    kinds.push({tag, one_way, sensor});
    return static_cast<u16>(kinds.size());
}

// One shape (a tile's collision shape, or an object) as a body at `at`.
void shape_body(MapData& m, ObjectShape shape, f32 x, f32 y, f32 w, f32 h, const Vec2* points, u32 point_count, Vec2 at,
                const char* tag, bool one_way, bool sensor) {
    physics::BodyDef def;
    def.x       = at.x + x;
    def.y       = at.y + y;
    def.tag     = tag;
    def.one_way = one_way;
    def.sensor  = sensor;
    if (shape == ObjectShape::Polygon && point_count >= 3) {
        def.points      = points;
        def.point_count = point_count < physics::kMaxPolygonPoints ? point_count : physics::kMaxPolygonPoints;
    } else if (shape == ObjectShape::Ellipse && SDL_fabsf(w - h) < 0.5f) {
        def.shape = physics::Shape::Circle;
        def.w     = w;
    } else if (shape == ObjectShape::Rect || shape == ObjectShape::Ellipse || shape == ObjectShape::Tile) {
        if (w <= 0 || h <= 0) return;
        def.w = w;
        def.h = h;
    } else {
        return;  // points and polylines have no area
    }
    add_body(m, def);
}

bool one_way_name(const char* name) {
    return SDL_strcasecmp(name, "one_way") == 0 || SDL_strcasecmp(name, "oneway") == 0 || SDL_strcasecmp(name, "platform") == 0;
}

}  // namespace

// ---- API

const char* error() { return g_error; }

Map load(const char* path, const char* level) {
    g_error[0] = '\0';
    if (!path) {
        set_error("no path");
        return {};
    }
    const bool ldtk = ends_with(path, ".ldtk");
    if (!ldtk && !ends_with(path, ".tmj") && !ends_with(path, ".json")) {
        set_error(ends_with(path, ".tmx") ? "'%s': Tiled XML maps (.tmx) aren't supported: save the map as JSON (.tmj)"
                                          : "'%s': not a map (expected .tmj or .json from Tiled, or .ldtk from LDtk)",
                  path);
        NETHER_ERROR("tilemap: %s", g_error);
        return {};
    }
    yyjson_doc* doc = read_json(path);
    if (!doc) {
        NETHER_ERROR("tilemap: %s", g_error);
        return {};
    }
    MapData* m = new (mem::alloc(sizeof(MapData), alignof(MapData))) MapData();
    m->strings.push('\0');
    const bool ok = ldtk ? load_ldtk(*m, yyjson_doc_get_root(doc), path, level) : load_tiled(*m, yyjson_doc_get_root(doc), path);
    yyjson_doc_free(doc);
    if (!ok) {
        NETHER_ERROR("tilemap: %s", g_error);
        for (const Tileset& t : m->tilesets) gfx::destroy_texture(t.texture);
        m->~MapData();
        mem::free(m);
        return {};
    }
    finish(*m);

    u32 index;
    if (!g_free.empty()) {
        index = g_free.back();
        g_free.pop();
    } else {
        index = g_slots.size();
        g_slots.push({nullptr, 1});
    }
    g_slots[index].data = m;
    return {(static_cast<u32>(g_slots[index].generation) << 16) | (index + 1)};
}

void destroy(Map map) {
    MapData* m = data_of(map);
    if (!m) return;
    clear_collision(map);
    for (const Tileset& t : m->tilesets) gfx::destroy_texture(t.texture);
    m->~MapData();
    mem::free(m);
    Slot& s      = g_slots[(map.id & 0xFFFF) - 1];
    s.data       = nullptr;
    s.generation = static_cast<u16>(s.generation == 0xFFFF ? 1 : s.generation + 1);
    g_free.push((map.id & 0xFFFF) - 1);
}

bool valid(Map map) { return data_of(map) != nullptr; }

Vec2 size(Map map) {
    const MapData* m = data_of(map);
    return m ? Vec2{m->width, m->height} : Vec2{};
}

Vec2 tile_size(Map map) {
    const MapData* m = data_of(map);
    return m ? Vec2{static_cast<f32>(m->tw), static_cast<f32>(m->th)} : Vec2{};
}

const Property* properties(Map map, u32* count) {
    const MapData* m = data_of(map);
    if (count) *count = m ? m->map_prop_count : 0;
    return m && m->map_prop_count ? m->props.data() + m->map_props : nullptr;
}

const Property* find_property(const Property* list, u32 count, const char* name) {
    for (u32 i = 0; list && name && i < count; ++i) {
        if (SDL_strcmp(list[i].name, name) == 0) return &list[i];
    }
    return nullptr;
}

u32 layer_count(Map map) {
    const MapData* m = data_of(map);
    return m ? m->layers.size() : 0;
}

i32 find_layer(Map map, const char* name) {
    const MapData* m = data_of(map);
    for (u32 i = 0; m && name && i < m->layers.size(); ++i) {
        if (SDL_strcmp(str(*m, m->layers[i].name), name) == 0) return static_cast<i32>(i);
    }
    return -1;
}

const char* layer_name(Map map, u32 layer) {
    const MapData* m = data_of(map);
    return m && layer < m->layers.size() ? str(*m, m->layers[layer].name) : "";
}

LayerKind layer_kind(Map map, u32 layer) {
    const MapData* m = data_of(map);
    return m && layer < m->layers.size() ? m->layers[layer].kind : LayerKind::Tiles;
}

bool layer_visible(Map map, u32 layer) {
    const MapData* m = data_of(map);
    return m && layer < m->layers.size() && m->layers[layer].visible;
}

void set_layer_visible(Map map, u32 layer, bool visible) {
    MapData* m = data_of(map);
    if (m && layer < m->layers.size()) m->layers[layer].visible = visible;
}

const Property* layer_properties(Map map, u32 layer, u32* count) {
    const MapData* m = data_of(map);
    const bool     ok = m && layer < m->layers.size() && m->layers[layer].prop_count;
    if (count) *count = ok ? m->layers[layer].prop_count : 0;
    return ok ? m->props.data() + m->layers[layer].props : nullptr;
}

u32 tile_at(Map map, u32 layer, i32 column, i32 row) {
    const MapData* m = data_of(map);
    if (!m || layer >= m->layers.size()) return 0;
    const Layer& l = m->layers[layer];
    const i32    c = column - l.gx, r = row - l.gy;
    const bool   inside = c >= 0 && r >= 0 && c < l.cols && r < l.rows;
    if (l.ints != kNone) return inside ? static_cast<u32>(m->ints[l.ints + static_cast<u32>(r * l.cols + c)]) : 0;
    if (l.cells != kNone) return inside ? m->cells[l.cells + static_cast<u32>(r * l.cols + c)] & kGidMask : 0;
    const f32 x = static_cast<f32>(column * l.cw) + l.ox, y = static_cast<f32>(row * l.ch) + l.oy;
    for (u32 i = l.placed_count; i-- > 0;) {  // topmost (latest) tile first
        const Placed& p = m->placed[l.placed + i];
        if (SDL_fabsf(p.x - x) < 0.5f && SDL_fabsf(p.y - y) < 0.5f) return p.tile;
    }
    return 0;
}

const Property* tile_properties(Map map, u32 tile, u32* count) {
    const MapData*  m = data_of(map);
    const TileData* d = m ? tile_data(*m, tile & kGidMask) : nullptr;
    if (count) *count = d ? d->prop_count : 0;
    return d && d->prop_count ? m->props.data() + d->props : nullptr;
}

u32 object_count(Map map) {
    const MapData* m = data_of(map);
    return m ? m->objects.size() : 0;
}

const Object& object(Map map, u32 index) {
    static const Object kEmpty = {"", "", "", 0, 0, 0, 0, 0, 0, ObjectShape::Rect, nullptr, 0, 0, nullptr, 0};
    const MapData*      m      = data_of(map);
    return m && index < m->objects.size() ? m->objects[index] : kEmpty;
}

void draw(Map map, Vec2 offset) {
    const MapData* m = data_of(map);
    if (!m) return;
    for (const Layer& l : m->layers) {
        if (l.visible) draw_layer_data(*m, l, offset);
    }
}

void draw_layer(Map map, u32 layer, Vec2 offset) {
    const MapData* m = data_of(map);
    if (m && layer < m->layers.size()) draw_layer_data(*m, m->layers[layer], offset);
}

u32 build_collision(Map map, const CollisionOptions& options) {
    MapData* m = data_of(map);
    if (!m) return 0;
    const u32   before      = m->bodies.size();
    const char* default_tag = options.tag ? options.tag : "ground";
    Array<Kind> kinds;
    Array<u16>  grid;
    for (const Layer& l : m->layers) {
        const char* name = str(*m, l.name);
        if (options.layer && SDL_strcmp(options.layer, name) != 0) continue;
        const Vec2 origin = {options.offset.x + l.ox + static_cast<f32>(l.gx * l.cw), options.offset.y + l.oy + static_cast<f32>(l.gy * l.ch)};
        kinds.clear();

        if (l.kind == LayerKind::Objects) {  // collision objects drawn in an object layer
            if (!rec_true(*m, l.props, l.prop_count, "collision") && !options.layer) continue;
            for (u32 i = 0; i < l.object_count; ++i) {
                const ObjRec& o   = m->obj_recs[l.objects + i];
                const char*   tag = rec_string(*m, o.props, o.prop_count, "tag");
                shape_body(*m, o.shape, o.x, o.y, o.w, o.h, o.point_count ? m->points.data() + o.points : nullptr, o.point_count,
                           options.offset, tag ? tag : default_tag, rec_true(*m, o.props, o.prop_count, "one_way"),
                           rec_true(*m, o.props, o.prop_count, "sensor"));
            }
            continue;
        }
        if (l.ints != kNone) {  // LDtk IntGrid: every non-zero value; its name is the tag
            grid.resize(static_cast<u32>(l.cols * l.rows));
            for (u32 i = 0; i < grid.size(); ++i) {
                const i32 v = m->ints[l.ints + i];
                grid[i]     = 0;
                if (v == 0) continue;
                const char* tag = default_tag;
                for (u32 k = 0; k < l.name_count; ++k) {
                    if (m->names[l.names + k].value == v && m->names[l.names + k].name) tag = str(*m, m->names[l.names + k].name);
                }
                grid[i] = kind_index(kinds, tag, one_way_name(tag), false);
            }
            merge_cells(*m, grid, l.cols, l.rows, origin, static_cast<f32>(l.cw), static_cast<f32>(l.ch), kinds);
            continue;
        }
        if (l.cells == kNone) continue;  // LDtk tile layers: collision comes from IntGrids
        const bool whole_layer = rec_true(*m, l.props, l.prop_count, "collision");
        grid.resize(static_cast<u32>(l.cols * l.rows));
        for (i32 r = 0; r < l.rows; ++r) {
            for (i32 c = 0; c < l.cols; ++c) {
                const u32 i   = static_cast<u32>(r * l.cols + c);
                const u32 gid = m->cells[l.cells + i] & kGidMask;
                grid[i]       = 0;
                if (!gid) continue;
                const TileData* d       = tile_data(*m, gid);
                const u32       pf      = d ? d->props : 0, pc = d ? d->prop_count : 0;
                const char*     tile_tag = rec_string(*m, pf, pc, "tag");
                const char*     tag      = tile_tag ? tile_tag : default_tag;
                const bool      one_way  = rec_true(*m, pf, pc, "one_way");
                const bool      sensor   = rec_true(*m, pf, pc, "sensor");
                if (d && d->shape_count) {  // shapes drawn in Tiled's collision editor
                    const Vec2 at = {origin.x + static_cast<f32>(c * l.cw), origin.y + static_cast<f32>(r * l.ch)};
                    for (u32 s = 0; s < d->shape_count; ++s) {
                        const TileShape& sh = m->shapes[d->shapes + s];
                        shape_body(*m, sh.shape, sh.x, sh.y, sh.w, sh.h, sh.point_count ? m->points.data() + sh.points : nullptr,
                                   sh.point_count, at, tag, one_way, sensor);
                    }
                    continue;
                }
                if (whole_layer || rec_true(*m, pf, pc, "solid") || one_way || sensor || tile_tag) grid[i] = kind_index(kinds, tag, one_way, sensor);
            }
        }
        merge_cells(*m, grid, l.cols, l.rows, origin, static_cast<f32>(l.cw), static_cast<f32>(l.ch), kinds);
    }
    return m->bodies.size() - before;
}

void clear_collision(Map map) {
    MapData* m = data_of(map);
    if (!m) return;
    for (const physics::Body& b : m->bodies) physics::destroy(b);
    m->bodies.clear();
}

namespace detail {

void shutdown() {
    for (u32 i = 0; i < g_slots.size(); ++i) {
        if (g_slots[i].data) destroy({(static_cast<u32>(g_slots[i].generation) << 16) | (i + 1)});
    }
    g_slots.reset();
    g_free.reset();
}

}  // namespace detail
}  // namespace nether::tilemap
