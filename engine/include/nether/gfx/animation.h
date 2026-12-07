#pragma once

// Sprite-sheet animation. A Sheet is an image plus named animations (frames, timing,
// looping); a Player is one animated thing's state (which animation, how far in).
//
// Sheets load from two formats:
//   .anim.json  NETHER's own, written by `nether animate` (the editor) or by hand:
//     { "image": "hero.png", "frame_width": 16, "frame_height": 24,
//       "margin": 0, "spacing": 0, "origin": [0.5, 1],
//       "animations": [ { "name": "run", "frames": [4, 5, 6, 7], "fps": 12, "loop": "loop" },
//                       { "name": "jump", "frames": [8, 9], "durations": [80, 200], "loop": "once" } ] }
//     frames index the grid left to right, top to bottom; loop is "loop", "once" or
//     "pingpong"; durations (milliseconds per frame) override fps.
//   Aseprite's JSON export (File > Export Sprite Sheet, JSON Data, with Tags): array or
//     hash, trimmed frames, per-frame durations; each tag becomes an animation (forward,
//     reverse, ping-pong). Without tags, all frames make one animation named "default".
//
//   animation::Sheet hero = animation::load("gfx/hero.anim.json");
//   animation::Player p   = {hero};
//   animation::play(p, "run");
//   animation::update(p, dt);                 // each frame
//   animation::draw(p, {x, y}, {.flip_x = facing_left});

#include "nether/core/math.h"
#include "nether/core/types.h"
#include "nether/gfx/gfx.h"
#include "nether/gfx/texture.h"

namespace nether::animation {

struct Sheet {
    u32 id = 0;  // 0 = invalid
};

enum class Loop : u8 { Loop, Once, PingPong };

Sheet       load(const char* asset_path);  // invalid on failure; error() says why
const char* error();
void        destroy(Sheet sheet);  // also its texture
bool        valid(Sheet sheet);

gfx::Texture texture(Sheet sheet);
Vec2         frame_size(Sheet sheet);  // the logical frame (Aseprite: before trimming)
Vec2         origin(Sheet sheet);      // the pivot, 0..1 of the frame: where draw() places x, y
u32          frame_count(Sheet sheet);
u32          animation_count(Sheet sheet);
const char*  animation_name(Sheet sheet, u32 index);
i32          find_animation(Sheet sheet, const char* name);  // -1 if none
u32          animation_length(Sheet sheet, u32 index);       // frames
f32          animation_duration(Sheet sheet, u32 index);     // seconds, one pass
Loop         animation_loop(Sheet sheet, u32 index);

struct Player {
    Sheet sheet;
    i32   animation = -1;     // index, -1 = none (draws frame 0)
    f32   time      = 0.0f;   // seconds into the animation
    f32   speed     = 1.0f;   // 2 = twice as fast
    bool  paused    = false;
    bool  finished  = false;  // a "once" animation reached its last frame
};

// Switches to the named animation from its start; playing the current one again
// doesn't restart it unless `restart`. Unknown names log once and keep the current one.
void play(Player& player, const char* name, bool restart = false);
// Advances by dt seconds. Returns true when it finished (once) or wrapped (loop) during
// this update, for "the attack is over" logic.
bool update(Player& player, f32 dt);
u32  frame(const Player& player);       // position in the animation, 0-based
u32  sheet_frame(const Player& player);  // the sheet frame being shown

struct DrawOptions {
    Vec2       scale    = {1.0f, 1.0f};
    f32        rotation = 0.0f;  // radians, clockwise, around the origin
    bool       flip_x   = false;
    bool       flip_y   = false;
    gfx::Color color    = gfx::kWhite;
};
// Draws with the sheet's origin at `position` (inside a draw::begin/end pass).
void draw(const Player& player, Vec2 position, const DrawOptions& options = {});
void draw_frame(Sheet sheet, u32 frame, Vec2 position, const DrawOptions& options = {});

namespace detail {
void shutdown();
}

}  // namespace nether::animation
