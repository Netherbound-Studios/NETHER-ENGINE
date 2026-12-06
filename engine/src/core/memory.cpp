#include "nether/core/memory.h"

#include "nether/core/assert.h"

#include <SDL3/SDL_atomic.h>
#include <SDL3/SDL_stdinc.h>

namespace nether::mem {
namespace {

void* default_alloc(usize size, usize align, void*) { return SDL_aligned_alloc(align, size); }
void  default_free(void* ptr, void*) { SDL_aligned_free(ptr); }

Allocator     g_allocator = {default_alloc, default_free, nullptr};
SDL_AtomicInt g_live      = {};

}  // namespace

void set_allocator(const Allocator& allocator) {
    NETHER_ASSERT_MSG(SDL_GetAtomicInt(&g_live) == 0, "set_allocator called with live allocations");
    if (allocator.alloc && allocator.free) {
        g_allocator = allocator;
    } else {
        g_allocator = {default_alloc, default_free, nullptr};
    }
}

void* alloc(usize size, usize align) {
    void* ptr = g_allocator.alloc(size, align, g_allocator.user);
    if (!ptr) {
        NETHER_PANIC("out of memory");
    }
    SDL_AddAtomicInt(&g_live, 1);
    return ptr;
}

void free(void* ptr) {
    if (!ptr) {
        return;
    }
    SDL_AddAtomicInt(&g_live, -1);
    g_allocator.free(ptr, g_allocator.user);
}

i64 live_allocations() { return SDL_GetAtomicInt(&g_live); }

}  // namespace nether::mem
