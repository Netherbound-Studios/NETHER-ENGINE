#pragma once

// stb_truetype configured for the engine: allocations through SDL, and
// stb_rect_pack for tighter glyph atlases.

#include <SDL3/SDL_assert.h>
#include <SDL3/SDL_stdinc.h>

#define STBRP_ASSERT(x)      SDL_assert(x)
#define STBTT_malloc(x, u)   ((void)(u), SDL_malloc(x))
#define STBTT_free(x, u)     ((void)(u), SDL_free(x))
#define STBTT_assert(x)      SDL_assert(x)

#include <stb_rect_pack.h>
#include <stb_truetype.h>
