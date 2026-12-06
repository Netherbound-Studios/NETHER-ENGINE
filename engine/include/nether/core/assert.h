#pragma once

// NETHER_ASSERT(cond)          checked in debug builds only
// NETHER_ASSERT_MSG(cond, msg) same, with a message
// NETHER_VERIFY(cond)          always evaluated; only breaks in debug builds
// NETHER_PANIC(msg)            unrecoverable error in any build: logs and aborts

#include <SDL3/SDL_assert.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_stdinc.h>

#include <stdlib.h>

#if NETHER_DEBUG
    #define NETHER_ASSERT(cond)          SDL_assert(cond)
    #define NETHER_ASSERT_MSG(cond, msg) SDL_assert((cond) && (msg))
    #define NETHER_VERIFY(cond)          SDL_assert(cond)
#else
    #define NETHER_ASSERT(cond)          ((void)0)
    #define NETHER_ASSERT_MSG(cond, msg) ((void)0)
    #define NETHER_VERIFY(cond)          ((void)(cond))
#endif

#define NETHER_PANIC(msg)                                                          \
    do {                                                                         \
        SDL_LogCritical(SDL_LOG_CATEGORY_APPLICATION, "PANIC %s:%d: %s",         \
                        __FILE__, __LINE__, (msg));                              \
        SDL_TriggerBreakpoint();                                                 \
        abort();                                                                 \
    } while (0)
