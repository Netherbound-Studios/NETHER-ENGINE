#pragma once

// Logging goes through SDL so it reaches the right sink on every platform
// (stdout / debugger on PC, the platform's console log elsewhere).
// printf-style formatting: NETHER_INFO("loaded %s (%d bytes)", name, size);

#include <SDL3/SDL_log.h>

#define NETHER_TRACE(fmt, ...) SDL_LogDebug(SDL_LOG_CATEGORY_APPLICATION, fmt __VA_OPT__(,) __VA_ARGS__)
#define NETHER_INFO(fmt, ...)  SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, fmt __VA_OPT__(,) __VA_ARGS__)
#define NETHER_WARN(fmt, ...)  SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, fmt __VA_OPT__(,) __VA_ARGS__)
#define NETHER_ERROR(fmt, ...) SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, fmt __VA_OPT__(,) __VA_ARGS__)
