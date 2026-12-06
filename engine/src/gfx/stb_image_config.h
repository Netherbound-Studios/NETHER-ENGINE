#pragma once

// stb_image configured for the engine: memory decoding only (files go through
// nether::fs) and allocations routed through SDL.

#include <SDL3/SDL_assert.h>
#include <SDL3/SDL_stdinc.h>

#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_TGA
#define STBI_ONLY_BMP
#define STBI_MALLOC(sz)        SDL_malloc(sz)
#define STBI_REALLOC(p, newsz) SDL_realloc(p, newsz)
#define STBI_FREE(p)           SDL_free(p)
#define STBI_ASSERT(x)         SDL_assert(x)

#include <stb_image.h>
