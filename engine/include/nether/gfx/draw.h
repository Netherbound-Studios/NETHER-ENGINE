#pragma once

// nether::draw: immediate-mode 2D drawing with automatic batching.
//
//   void render(void*, gfx::Frame& frame) {
//       draw::begin(frame, {.clear = true, .clear_color = gfx::kBlack});
//       draw::set_camera({.position = player_pos, .zoom = 2.0f});
//       draw::sprite({.texture = tex, .position = player_pos, .origin = {0.5f, 0.5f}});
//       draw::set_screen_space();
//       draw::rect({10, 10, 200, 20}, gfx::kRed);   // HUD
//       draw::end();
//   }
//
// Coordinates: pixels, +x right, +y DOWN. Screen space has (0,0) at the top-left.
// Everything between begin() and end() is batched and submitted at end().

#include "nether/core/math.h"
#include "nether/gfx/effect.h"
#include "nether/gfx/font.h"
#include "nether/gfx/gfx.h"
#include "nether/gfx/texture.h"

namespace nether::draw {

struct Rect {
    f32 x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
};

struct Pass {
    gfx::Texture target      = {};     // invalid = the frame's window
    bool         clear       = false;
    gfx::Color   clear_color = gfx::kBlack;
};

// A world-space view. position is the world point shown at the center of the target.
struct Camera2D {
    Vec2 position = {};
    f32  zoom     = 1.0f;
    f32  rotation = 0.0f;  // radians
};

void begin(gfx::Frame& frame, const Pass& pass = {});
void end();

void set_camera(const Camera2D& camera);
void set_screen_space();  // pixels, (0,0) top-left; the default after begin()

// How drawing combines with what's already in the target. Reset to Alpha by begin().
enum class Blend : u8 {
    Alpha,     // normal transparency
    Additive,  // adds light: glows, sparks, lasers
    Multiply,  // darkens: shadows, tinting
    Opaque,    // overwrites, alpha included: copying a render target to the screen
};
void  set_blend(Blend blend);
Blend blend();

// A custom pixel shader (gfx/effect.h) for what's drawn next; {} = the default.
// params: up to 16 numbers, the effect's params[4] (missing ones are 0). Reset by begin().
void        set_effect(gfx::Effect effect, const f32* params = nullptr, u32 param_count = 0);
gfx::Effect effect();

// Size in pixels of the current pass's target (the last one, outside a pass).
Vec2 target_size();

// The part of the world the current pass shows: the target in screen space, or the
// bounds of what the camera sees (zoom and rotation included). For culling.
Rect visible_rect();

// Convert between screen pixels and world coordinates for a camera, e.g. to
// find what the mouse is pointing at. Uses the current target's size.
Vec2 screen_to_world(const Camera2D& camera, Vec2 screen);
Vec2 world_to_screen(const Camera2D& camera, Vec2 world);

struct Sprite {
    gfx::Texture texture  = {};
    Vec2         position = {};
    Vec2         size     = {};               // zero = source size
    Rect         source   = {};               // pixels in the texture; zero = whole texture
    Vec2         origin   = {};               // pivot, 0..1 of size: {0.5, 0.5} = center
    f32          rotation = 0.0f;             // radians around origin; positive = clockwise on screen
    gfx::Color   color    = gfx::kWhite;      // tint (multiplied)
    bool         flip_x   = false;
    bool         flip_y   = false;
};

void sprite(const Sprite& sprite);
void texture(gfx::Texture texture, Vec2 position, gfx::Color tint = gfx::kWhite);

void rect(Rect rect, gfx::Color color);
void rect_outline(Rect rect, f32 thickness, gfx::Color color);
void line(Vec2 a, Vec2 b, f32 thickness, gfx::Color color);
void circle(Vec2 center, f32 radius, gfx::Color color, i32 segments = 32);
void circle_outline(Vec2 center, f32 radius, f32 thickness, gfx::Color color, i32 segments = 32);  // ring centered on radius
void triangle(Vec2 a, Vec2 b, Vec2 c, gfx::Color color);

// Text (UTF-8). position is the top-left of the text box; '\n' starts a new
// line. Use gfx::measure_text to center or right-align.
void text(gfx::Font font, const char* utf8, Vec2 position, gfx::Color color = gfx::kWhite, f32 scale = 1.0f);
void text(const char* utf8, Vec2 position, gfx::Color color = gfx::kWhite, f32 scale = 1.0f);  // default font
void textf(Vec2 position, gfx::Color color, SDL_PRINTF_FORMAT_STRING const char* format, ...)
    SDL_PRINTF_VARARG_FUNC(3);  // printf-style, default font (debug overlays)

// Stats for the last completed pass (for debug overlays).
struct Stats {
    u32 draw_calls = 0;
    u32 vertices   = 0;
    u32 indices    = 0;
};
Stats last_stats();

}  // namespace nether::draw
