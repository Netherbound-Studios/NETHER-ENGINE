#pragma once

// Fonts: TrueType/OpenType fonts baked into a texture atlas at a fixed pixel
// size. Draw text with draw::text (nether/gfx/draw.h).
//
//   gfx::Font title = gfx::load_font("fonts/Inter.ttf", 48.0f);
//   draw::text(title, "NETHER", {100, 80}, gfx::kWhite);
//   draw::text("debug text with the built-in font", {8, 8});
//
// Covers ASCII and Latin-1 (Western European accents). Characters outside that
// draw as '?'. For crisp pixel fonts, load with Filter::Nearest at the font's
// native size (or whole-number multiples via draw::text's scale).

#include "nether/core/math.h"
#include "nether/core/types.h"
#include "nether/gfx/texture.h"

namespace nether::gfx {

struct Font {
    u32 id = 0;  // 0 = invalid
};

inline bool operator==(Font a, Font b) { return a.id == b.id; }
inline bool operator!=(Font a, Font b) { return a.id != b.id; }

constexpr i32 kMaxFonts = 64;

Font load_font(const char* asset_path, f32 pixel_size, Filter filter = Filter::Linear);
Font load_font_from_memory(const void* data, usize size, f32 pixel_size, Filter filter = Filter::Linear);
void destroy_font(Font font);
bool font_valid(Font font);

// The engine's built-in font (ProggyClean, 13 px, MIT license). Always available.
Font default_font();

f32  font_size(Font font);         // the pixel size it was loaded at
f32  font_line_height(Font font);  // distance between baselines, in pixels
Vec2 measure_text(Font font, const char* utf8, f32 scale = 1.0f);  // size of the text's box

}  // namespace nether::gfx
