#pragma once

// Collision and physics, on Box2D v3. One world, in pixels with y pointing down
// (the engine converts to Box2D's meters). Three kinds of bodies share it:
//
//   Static     walls, floors, platforms. Never move on their own.
//   Character  moved only by move(): slides along walls, walks slopes, lands on
//              one-way platforms, pushes physics bodies, and reports on_ground /
//              on_wall / on_ceiling. For players, enemies, moving platforms.
//   Physics    simulated: falls with gravity, bounces, tumbles, gets pushed.
//
//   physics::Body floor  = physics::create({.x = 0, .y = 400, .w = 800, .h = 32});
//   physics::Body player = physics::create({.kind = physics::Kind::Character, .x = 100, .y = 100,
//                                           .w = 16, .h = 24, .tag = "player"});
//   // each fixed tick:
//   physics::MoveResult r = physics::move(player, {dx, vy});
//   if (r.on_ground) vy = 0;
//   physics::step(1.0f / 60.0f);
//   for (const physics::Contact& c : physics::contacts()) { ... }
//
// Positions are the top-left corner of the body's unrotated bounds, like
// draw::rect. Handles are checked like textures: a destroyed body's handle is
// harmless (no-op / zero results). Lua scripts use this through nether.physics.

#include "nether/core/array.h"
#include "nether/core/math.h"
#include "nether/core/types.h"
#include "nether/gfx/gfx.h"

namespace nether::physics {

struct Body {
    u32 id = 0;  // 0 = invalid
};
inline bool operator==(Body a, Body b) { return a.id == b.id; }
inline bool operator!=(Body a, Body b) { return a.id != b.id; }

enum class Kind : u8 { Static, Character, Physics };
enum class Shape : u8 { Box, Circle, Polygon };

constexpr u32 kMaxPolygonPoints = 8;

struct BodyDef {
    Kind  kind  = Kind::Static;
    Shape shape = Shape::Box;
    f32   x = 0, y = 0;    // top-left of the bounds, pixels
    f32   w = 16, h = 16;  // box size; a circle's diameter is w
    // Polygon (setting points is enough; static and physics bodies): up to 8 points,
    // pixels from x, y, made convex
    // (slopes, ramps from tilemaps). w/h are ignored; position() then reads back the
    // top-left of the points' bounds.
    const Vec2* points      = nullptr;
    u32         point_count = 0;
    f32   angle = 0;       // radians, clockwise
    // A sensor detects overlaps (contacts) but blocks nothing: coins, triggers, water.
    bool sensor = false;
    // Blocks only things coming from above (characters and physics bodies landing on it).
    bool one_way = false;
    // Physics bodies: keep upright (no tumbling).
    bool fixed_rotation = false;
    f32  friction      = 0.6f;  // 0 = ice
    f32  bounce        = 0.0f;  // 0..1, restitution
    f32  density       = 1.0f;  // mass per area
    f32  gravity_scale = 1.0f;
    // Characters: ledges up to this many pixels high are climbed automatically while
    // walking (stairs, small lips). Negative = 30% of the height; 0 = never.
    f32 step = -1.0f;
    // A name for collision filtering and contacts ("player", "coin"...). Up to 63 distinct tags.
    const char* tag = nullptr;
};

// World settings. Gravity in pixels/second^2 (default 0, 980: down). The scale is how
// many pixels make a meter for Box2D's tuning (default 32: a 32 px crate weighs as a
// 1 m crate); set it before creating bodies.
void set_gravity(Vec2 gravity);
Vec2 gravity();
void set_pixels_per_meter(f32 pixels);

Body create(const BodyDef& def);
void destroy(Body body);
bool valid(Body body);
void clear();  // destroys every body (and the world)

Kind        kind(Body body);
const char* tag(Body body);  // "" if none
Vec2        position(Body body);  // top-left of the unrotated bounds
Vec2        center(Body body);
Vec2        size(Body body);      // w, h as created
f32         angle(Body body);
void        set_position(Body body, Vec2 top_left);  // teleports (no sweep)
void        set_angle(Body body, f32 radians);

// Physics bodies.
Vec2 velocity(Body body);  // pixels/second
void set_velocity(Body body, Vec2 velocity);
f32  angular_velocity(Body body);  // radians/second
void set_angular_velocity(Body body, f32 velocity);
void apply_impulse(Body body, Vec2 impulse);  // pixels/second x mass, at the center
void apply_force(Body body, Vec2 force);      // for the next step
f32  mass(Body body);

// Collision filtering: `body` stops colliding with (and touching) every body with
// `tag`. Either side ignoring the other is enough.
void ignore(Body body, const char* tag);

// Characters: moves by `delta` pixels, sliding along what it hits. Stops at
// solid bodies (not sensors), lands on one-way platforms from above, snaps down
// slopes it walks on, steps up small ledges (BodyDef::step) and pushes physics
// bodies in the way.
struct MoveResult {
    Vec2 moved;  // what was actually moved
    bool on_ground  = false;
    bool on_wall    = false;
    bool on_ceiling = false;
};
MoveResult move(Body character, Vec2 delta);
MoveResult last_move(Body character);  // the result of its latest move()

// Advances the simulation by dt seconds, then works out which bodies started or
// stopped touching. Call once per fixed tick (the Lua runtime does it for you).
void step(f32 dt);

// Touching changes from the latest step, one entry per body that saw it: a coin
// touched by the player gives {coin, player, true} and {player, coin, true}.
struct Contact {
    Body self;
    Body other;
    bool began;  // false: stopped touching
};
const Array<Contact>& contacts();

bool touching(Body a, Body b);
bool touching_tag(Body body, const char* tag);  // touching any body with that tag
u32  touching_list(Body body, Body* out, u32 max);  // returns how many

// Queries (pixels). tag: only bodies with that tag (null = any). Sensors count.
struct RayHit {
    Body body;  // invalid: nothing hit
    Vec2 point;
    Vec2 normal;
    f32  fraction = 0;  // 0..1 along the ray
};
RayHit raycast(Vec2 from, Vec2 to, const char* tag = nullptr);
u32    query_rect(f32 x, f32 y, f32 w, f32 h, Body* out, u32 max, const char* tag = nullptr);
u32    query_point(Vec2 point, Body* out, u32 max, const char* tag = nullptr);

// Drawing (inside a draw::begin/end pass, in world coordinates).
void draw_body(Body body, gfx::Color color);  // filled, rotated
void draw_debug();                            // outlines of every body, colored by kind

u32 body_count();

namespace detail {
void shutdown();
}

}  // namespace nether::physics
