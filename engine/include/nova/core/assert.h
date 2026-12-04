#pragma once

// NOVA_ASSERT(cond)          checked in debug builds only
// NOVA_ASSERT_MSG(cond, msg) same, with a message
// NOVA_VERIFY(cond)          always evaluated; only breaks in debug builds
// NOVA_PANIC(msg)            unrecoverable error in any build: logs and aborts

#include <SDL3/SDL_assert.h>
#include <SDL3/SDL_log.h>
#include <SDL3/SDL_stdinc.h>

#include <stdlib.h>

#if NOVA_DEBUG
    #define NOVA_ASSERT(cond)          SDL_assert(cond)
    #define NOVA_ASSERT_MSG(cond, msg) SDL_assert((cond) && (msg))
    #define NOVA_VERIFY(cond)          SDL_assert(cond)
#else
    #define NOVA_ASSERT(cond)          ((void)0)
    #define NOVA_ASSERT_MSG(cond, msg) ((void)0)
    #define NOVA_VERIFY(cond)          ((void)(cond))
#endif

#define NOVA_PANIC(msg)                                                          \
    do {                                                                         \
        SDL_LogCritical(SDL_LOG_CATEGORY_APPLICATION, "PANIC %s:%d: %s",         \
                        __FILE__, __LINE__, (msg));                              \
        SDL_TriggerBreakpoint();                                                 \
        abort();                                                                 \
    } while (0)
