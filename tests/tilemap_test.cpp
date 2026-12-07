// nether::tilemap tests on the maps in tests/tilemaps/ (made by a script: Tiled with
// an external tileset, zlib/gzip/base64 data, flips, an animation, collision shapes,
// group/object layers; an infinite map; an LDtk project). No GPU: tilesets don't
// load, everything else does.

#include "test.h"

#include "nether/nether.h"

using namespace nether;
using tilemap::Map;

namespace {

bool near(f64 a, f64 b, f64 tolerance = 0.01) { return SDL_fabs(a - b) <= tolerance; }

const tilemap::Object* find_object(Map map, const char* name) {
    for (u32 i = 0; i < tilemap::object_count(map); ++i) {
        if (SDL_strcmp(tilemap::object(map, i).name, name) == 0) return &tilemap::object(map, i);
    }
    return nullptr;
}

u32 layer(Map map, const char* name) { return static_cast<u32>(tilemap::find_layer(map, name)); }

}  // namespace

NETHER_TEST(tiled_map_layers_and_properties) {
    const Map map = tilemap::load("tilemaps/tiled_basic.tmj");
    CHECK(tilemap::valid(map));
    CHECK(near(tilemap::size(map).x, 128) && near(tilemap::size(map).y, 96));
    CHECK(near(tilemap::tile_size(map).x, 16));
    CHECK(tilemap::layer_count(map) == 5);  // Ground, Deco (in a group), Solid, Entities, Colliders
    CHECK(SDL_strcmp(tilemap::layer_name(map, 1), "Deco") == 0);
    CHECK(tilemap::layer_kind(map, layer(map, "Entities")) == tilemap::LayerKind::Objects);
    CHECK(tilemap::find_layer(map, "Nope") == -1);

    u32                       n     = 0;
    const tilemap::Property*  props = tilemap::properties(map, &n);
    CHECK(n == 3);
    const tilemap::Property* music = tilemap::find_property(props, n, "music");
    CHECK(music && music->type == tilemap::PropertyType::String && SDL_strcmp(music->string, "theme.ogg") == 0);
    const tilemap::Property* gravity = tilemap::find_property(props, n, "gravity");
    CHECK(gravity && near(gravity->number, 0.5));
    const tilemap::Property* sky = tilemap::find_property(props, n, "sky");  // #AARRGGBB -> 0xRRGGBBAA
    CHECK(sky && sky->type == tilemap::PropertyType::Color && static_cast<u32>(sky->number) == 0x336699ffu);
    CHECK(tilemap::layer_properties(map, layer(map, "Ground"), &n) && n == 1);

    // tiles: plain, zlib (in a group), gzip; flip bits stripped
    CHECK(tilemap::tile_at(map, layer(map, "Ground"), 0, 5) == 1);
    CHECK(tilemap::tile_at(map, layer(map, "Deco"), 2, 1) == 8);
    CHECK(tilemap::tile_at(map, layer(map, "Deco"), 3, 1) == 7);
    CHECK(tilemap::tile_at(map, layer(map, "Solid"), 7, 4) == 3);
    CHECK(tilemap::tile_at(map, layer(map, "Solid"), 99, 0) == 0);
    CHECK(tilemap::tile_properties(map, 2, &n) && n == 1);  // solid
    // (the list first: argument evaluation order is unspecified, MSVC reads n before it's set)
    const tilemap::Property* spikes = tilemap::tile_properties(map, 5, &n);
    const tilemap::Property* tag    = tilemap::find_property(spikes, n, "tag");
    CHECK(tag && SDL_strcmp(tag->string, "spikes") == 0);
    CHECK(!tilemap::tile_properties(map, 1, &n) && n == 0);

    CHECK(!tilemap::layer_visible(map, 99));
    tilemap::set_layer_visible(map, 0, false);
    CHECK(!tilemap::layer_visible(map, 0));
    tilemap::destroy(map);
    CHECK(!tilemap::valid(map));
}

NETHER_TEST(tiled_objects) {
    const Map map = tilemap::load("tilemaps/tiled_basic.tmj");
    CHECK(tilemap::object_count(map) == 6);
    const tilemap::Object* spawn = find_object(map, "spawn");
    CHECK(spawn && spawn->shape == tilemap::ObjectShape::Point && SDL_strcmp(spawn->type, "Player") == 0);
    CHECK(spawn && near(spawn->x, 24) && near(spawn->y, 40));
    const tilemap::Object* coin = find_object(map, "coin1");
    CHECK(coin && SDL_strcmp(coin->type, "Coin") == 0 && SDL_strcmp(coin->layer, "Entities") == 0);  // Tiled 1.9+ "class"
    const tilemap::Property* value = coin ? tilemap::find_property(coin->properties, coin->property_count, "value") : nullptr;
    CHECK(value && near(value->number, 5));
    const tilemap::Object* zone = find_object(map, "zone");
    CHECK(zone && zone->shape == tilemap::ObjectShape::Polygon && zone->point_count == 3 && near(zone->points[2].y, 15));
    const tilemap::Object* decor = find_object(map, "decor");  // tile objects are anchored at their bottom: moved to top-left
    CHECK(decor && decor->shape == tilemap::ObjectShape::Tile && decor->tile == 6 && near(decor->y, 32));
    tilemap::destroy(map);
}

NETHER_TEST(tiled_collision) {
    const Map map = tilemap::load("tilemaps/tiled_basic.tmj");
    // Ground (collision = true): the bottom row + the block above its left end (2 merged boxes);
    // Solid: two green cells (1), the slope polygon (1), the yellow platform (1);
    // Deco: the spikes tile (a sensor); Colliders: a rectangle and a circle.
    CHECK(tilemap::build_collision(map) == 8);
    CHECK(physics::body_count() == 8);
    // a character dropped over the one-way platform (cells 2-3, row 2) lands on it
    const physics::Body p = physics::create({.kind = physics::Kind::Character, .x = 40, .y = 0, .w = 8, .h = 12});
    f32 vy = 0;
    for (int i = 0; i < 60; ++i) {
        vy += 0.3f;
        if (physics::move(p, {0, vy}).on_ground) vy = 0;
        physics::step(1.0f / 60.0f);
    }
    CHECK(physics::last_move(p).on_ground);
    CHECK(near(physics::position(p).y + 12, 32, 1.0));
    CHECK(physics::touching_tag(p, "ground"));
    physics::destroy(p);
    // only one layer
    tilemap::clear_collision(map);
    CHECK(physics::body_count() == 0);
    tilemap::CollisionOptions only;
    only.layer = "Ground";
    only.tag   = "floor";
    CHECK(tilemap::build_collision(map, only) == 2);
    tilemap::destroy(map);  // takes its bodies along
    CHECK(physics::body_count() == 0);
    physics::clear();
}

NETHER_TEST(tiled_infinite_map) {
    const Map map = tilemap::load("tilemaps/tiled_infinite.tmj");
    CHECK(tilemap::valid(map));
    CHECK(tilemap::tile_at(map, 0, -4, -4) == 1);  // a chunk at negative coordinates
    CHECK(tilemap::tile_at(map, 0, -1, -1) == 1);
    CHECK(tilemap::tile_at(map, 0, 3, 3) == 2);
    CHECK(tilemap::tile_at(map, 0, 0, 0) == 0);
    CHECK(tilemap::tile_at(map, 0, -5, 0) == 0);  // outside
    tilemap::destroy(map);
}

NETHER_TEST(load_errors_say_why) {
    CHECK(!tilemap::valid(tilemap::load("tilemaps/tiled_zstd.tmj")));
    CHECK(SDL_strstr(tilemap::error(), "zstd") != nullptr);
    CHECK(!tilemap::valid(tilemap::load("tilemaps/missing.tmj")));
    CHECK(SDL_strstr(tilemap::error(), "cannot read") != nullptr);
    CHECK(!tilemap::valid(tilemap::load("tilemaps/map.tmx")));
    CHECK(SDL_strstr(tilemap::error(), ".tmj") != nullptr);
    CHECK(!tilemap::valid(tilemap::load("tilemaps/level.ldtk", "NoSuchLevel")));
    CHECK(SDL_strstr(tilemap::error(), "NoSuchLevel") != nullptr);
}

NETHER_TEST(ldtk_level) {
    const Map map = tilemap::load("tilemaps/level.ldtk");
    CHECK(tilemap::valid(map));
    CHECK(near(tilemap::size(map).x, 160) && near(tilemap::size(map).y, 96));
    CHECK(tilemap::layer_count(map) == 3);  // bottom first: Collision, Tiles, Entities
    CHECK(SDL_strcmp(tilemap::layer_name(map, 0), "Collision") == 0);
    CHECK(tilemap::layer_kind(map, 0) == tilemap::LayerKind::IntGrid);
    CHECK(tilemap::layer_kind(map, 2) == tilemap::LayerKind::Objects);
    u32 n = 0;
    const tilemap::Property* level_props = tilemap::properties(map, &n);
    const tilemap::Property* title       = tilemap::find_property(level_props, n, "title");
    CHECK(title && SDL_strcmp(title->string, "First steps") == 0);
    CHECK(tilemap::tile_at(map, 0, 0, 5) == 1);
    CHECK(tilemap::tile_at(map, 0, 4, 3) == 2);
    CHECK(tilemap::tile_at(map, 1, 0, 0) == 2);  // tile 1 in its tileset, + 1
    CHECK(tilemap::tile_at(map, 1, 1, 0) == 8);

    CHECK(tilemap::object_count(map) == 1);
    const tilemap::Object& player = tilemap::object(map, 0);
    CHECK(SDL_strcmp(player.type, "Player") == 0 && SDL_strcmp(player.name, "p-1") == 0);
    CHECK(near(player.x, 32) && near(player.y, 40));  // pivot (0.5, 1) at (40, 64)
    CHECK(player.property_count == 2);                // the entity reference is skipped
    const tilemap::Property* lives = tilemap::find_property(player.properties, player.property_count, "lives");
    CHECK(lives && near(lives->number, 3));
    const tilemap::Property* color = tilemap::find_property(player.properties, player.property_count, "color");
    CHECK(color && static_cast<u32>(color->number) == 0x00ff80ffu);

    // IntGrid collision: the wall row and the one-way platform; value names are the tags
    CHECK(tilemap::build_collision(map) == 2);
    const physics::Body p = physics::create({.kind = physics::Kind::Character, .x = 70, .y = 0, .w = 8, .h = 12});
    f32 vy = 0;
    for (int i = 0; i < 60; ++i) {
        vy += 0.3f;
        if (physics::move(p, {0, vy}).on_ground) vy = 0;
        physics::step(1.0f / 60.0f);
    }
    CHECK(near(physics::position(p).y + 12, 48, 1.0));  // on the platform (row 3)
    CHECK(physics::touching_tag(p, "one_way"));
    physics::destroy(p);
    tilemap::destroy(map);

    const Map second = tilemap::load("tilemaps/level.ldtk", "Level_1");
    CHECK(near(tilemap::size(second).x, 32));
    tilemap::destroy(second);
    physics::clear();
}

NETHER_TEST(handles_and_memory) {
    tilemap::detail::shutdown();  // a clean start: earlier tests' registries freed
    physics::clear();
    const i64 before = mem::live_allocations();
    const Map a      = tilemap::load("tilemaps/tiled_basic.tmj");
    const Map b      = tilemap::load("tilemaps/level.ldtk");
    tilemap::build_collision(a);
    tilemap::destroy(a);
    tilemap::destroy(a);  // twice: no-op
    CHECK(tilemap::layer_count(a) == 0 && tilemap::object(a, 0).name[0] == '\0');
    CHECK(tilemap::valid(b));
    tilemap::detail::shutdown();  // frees what's left
    CHECK(!tilemap::valid(b));
    physics::clear();
    CHECK(mem::live_allocations() == before);
}

int main(int, char**) {
    fs::set_asset_root(NETHER_TEST_DIR);
    return nether_test::run_all();
}
