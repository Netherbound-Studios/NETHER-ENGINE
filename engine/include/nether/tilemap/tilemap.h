#pragma once

// Tilemaps from the two common free editors:
//   Tiled (https://www.mapeditor.org): JSON maps (.tmj / .json) with embedded or
//     external JSON tilesets (.tsj). Orthogonal maps, finite or infinite; CSV or
//     base64 data (uncompressed, zlib, gzip); flipped/rotated and animated tiles;
//     tile, object and group layers; custom properties; tile collision shapes.
//   LDtk (https://ldtk.io): .ldtk projects, levels inside the file or in separate
//     .ldtkl files. IntGrid, Tiles and AutoLayer layers, entities with their fields.
//
//   tilemap::Map map = tilemap::load("maps/level1.tmj");
//   tilemap::build_collision(map);            // static physics bodies from solid tiles
//   for (u32 i = 0; i < tilemap::object_count(map); ++i) {
//       const tilemap::Object& o = tilemap::object(map, i);  // spawn points, enemies...
//   }
//   // when drawing (after draw::set_camera): only the visible tiles are drawn
//   tilemap::draw(map);
//
// What build_collision makes solid:
//   Tiled  - tiles with the property solid = true, every tile of a layer with the
//            property collision = true, and the collision shapes drawn on tiles in
//            Tiled's tile collision editor (rectangles, ellipses, polygons: slopes);
//            objects in an object layer with collision = true. Tile/object properties
//            one_way = true (platforms), sensor = true and tag = "..." apply.
//   LDtk   - every non-zero IntGrid cell. The value's name becomes the body's tag;
//            values named one_way, oneway or platform become one-way platforms.
// Neighbouring solid cells merge into larger boxes (fewer bodies, no seams).
//
// Map coordinates are pixels with (0, 0) at the map's (LDtk: the level's) top-left.

#include "nether/core/math.h"
#include "nether/core/types.h"

namespace nether::tilemap {

struct Map {
    u32 id = 0;  // 0 = invalid
};
inline bool operator==(Map a, Map b) { return a.id == b.id; }

enum class LayerKind : u8 {
    Tiles,    // Tiled tile layers, LDtk Tiles/AutoLayer layers
    Objects,  // Tiled object layers, LDtk Entities layers
    IntGrid,  // LDtk IntGrid layers (values per cell; may also have auto-tiles)
};

enum class PropertyType : u8 { Bool, Number, String, Color };

struct Property {
    const char*  name;
    PropertyType type;
    bool         boolean;
    f64          number;  // Number; Color as 0xRRGGBBAA
    const char*  string;  // String (also file paths, enums, object references)
};

enum class ObjectShape : u8 { Rect, Ellipse, Point, Polygon, Polyline, Tile };

struct Object {
    const char*     name;   // Tiled: name; LDtk: the entity's iid
    const char*     type;   // Tiled: class/type; LDtk: entity identifier ("Player")
    const char*     layer;
    u32             id;
    f32             x, y, w, h;  // top-left and size, pixels
    f32             rotation;    // radians, clockwise
    ObjectShape     shape;
    const Vec2*     points;      // Polygon/Polyline: relative to x, y
    u32             point_count;
    u32             tile;        // Tile objects: the tile (see tile_properties); else 0
    const Property* properties;  // Tiled custom properties; LDtk entity fields
    u32             property_count;
};

// Loads a map; `level` picks an LDtk level by identifier (null: the first). On
// failure returns an invalid Map and error() says why.
Map         load(const char* asset_path, const char* level = nullptr);
const char* error();
void        destroy(Map map);  // also destroys the bodies build_collision made
bool        valid(Map map);

Vec2 size(Map map);       // pixels
Vec2 tile_size(Map map);  // the grid's cell size
const Property* properties(Map map, u32* count);  // the map's (LDtk: the level's)
const Property* find_property(const Property* list, u32 count, const char* name);

u32             layer_count(Map map);  // bottom to top: the drawing order
i32             find_layer(Map map, const char* name);  // -1 if none
const char*     layer_name(Map map, u32 layer);
LayerKind       layer_kind(Map map, u32 layer);
bool            layer_visible(Map map, u32 layer);
void            set_layer_visible(Map map, u32 layer, bool visible);
const Property* layer_properties(Map map, u32 layer, u32* count);

// The tile in a cell of a tile layer (0 = empty): Tiled's global tile id without
// flip bits; LDtk tile layers: the tile id in its tileset + 1. IntGrid layers give
// the cell's value. Outside the layer: 0.
u32             tile_at(Map map, u32 layer, i32 column, i32 row);
const Property* tile_properties(Map map, u32 tile, u32* count);  // Tiled per-tile properties

u32           object_count(Map map);
const Object& object(Map map, u32 index);  // in layer order

// Draws every visible tile layer (or one), offset by `offset`, culled to what the
// current pass shows (draw::visible_rect). Inside draw::begin/end.
void draw(Map map, Vec2 offset = {});
void draw_layer(Map map, u32 layer, Vec2 offset = {});

struct CollisionOptions {
    const char* layer  = nullptr;   // only this layer (null: every layer that has collision)
    const char* tag    = "ground";  // the bodies' tag when nothing else names one
    Vec2        offset = {};        // where the map sits in the world
};
// Creates static physics bodies (nether::physics) for what's solid (see above).
// Returns how many; they're destroyed with the map or clear_collision.
u32  build_collision(Map map, const CollisionOptions& options = {});
void clear_collision(Map map);

namespace detail {
void shutdown();
}

}  // namespace nether::tilemap
