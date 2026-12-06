#pragma once

// Textures, referenced by handle. A handle that outlives its texture is
// detected (generation check) and treated as invalid rather than crashing,
// which keeps scripts safe.
//
//   gfx::Texture player = gfx::load_texture("sprites/player.png", gfx::Filter::Nearest);
//   ...
//   gfx::destroy_texture(player);

#include "nether/core/array.h"
#include "nether/core/types.h"

namespace nether::gfx {

struct Texture {
    u32 id = 0;  // 0 = invalid
};

inline bool operator==(Texture a, Texture b) { return a.id == b.id; }
inline bool operator!=(Texture a, Texture b) { return a.id != b.id; }

enum class Filter : u8 {
    Linear,   // smooth scaling
    Nearest,  // crisp pixels (pixel art)
};

// What sampling outside 0..1 does (sprite source rects past the texture edge).
enum class Wrap : u8 {
    Clamp,   // stretch the edge pixels
    Repeat,  // tile: scrolling backgrounds, noise overlays
};

struct TextureDesc {
    u32         width         = 0;
    u32         height        = 0;
    Filter      filter        = Filter::Linear;
    Wrap        wrap          = Wrap::Clamp;
    bool        render_target = false;    // can be drawn into with draw::begin
    const void* pixels        = nullptr;  // optional RGBA8, width * height * 4 bytes
};

Texture create_texture(const TextureDesc& desc);

// PNG / JPEG / TGA / BMP, from the asset folder or from memory.
Texture load_texture(const char* asset_path, Filter filter = Filter::Linear);
Texture load_texture_from_memory(const void* data, usize size, Filter filter = Filter::Linear);

// Changes how an existing texture is sampled.
void set_texture_sampling(Texture texture, Filter filter, Wrap wrap = Wrap::Clamp);

// Decodes PNG / JPEG / TGA / BMP to RGBA8 on the CPU (row 0 = top), e.g. to edit
// pixels before create_texture. Logs and returns false on failure.
bool decode_image(const void* data, usize size, Array<u8>& out_rgba, u32& width, u32& height);

// Replaces all pixels (RGBA8, width * height * 4 bytes).
bool update_texture(Texture texture, const void* pixels);

void destroy_texture(Texture texture);

bool texture_valid(Texture texture);
u32  texture_width(Texture texture);
u32  texture_height(Texture texture);

// A 1x1 white texture owned by the engine (used for solid shapes).
Texture white_texture();

// Reads the texture back to the CPU as RGBA8 (row 0 = top). Stalls until the
// GPU is idle: for screenshots, tools and tests, not per-frame use.
bool download_texture(Texture texture, Array<u8>& out_pixels);

}  // namespace nether::gfx
