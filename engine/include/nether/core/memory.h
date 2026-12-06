#pragma once

// Every engine allocation goes through nether::mem so a game (or a console port)
// can swap in its own allocator, and so leaks show up at shutdown.

#include "nether/core/types.h"

namespace nether::mem {

struct Allocator {
    void* (*alloc)(usize size, usize align, void* user) = nullptr;
    void  (*free)(void* ptr, void* user)                = nullptr;
    void* user                                          = nullptr;
};

// Install before anything is allocated (e.g. first thing in nether_main).
// Passing an Allocator with null functions restores the default.
void set_allocator(const Allocator& allocator);

void* alloc(usize size, usize align = 16);
void  free(void* ptr);

// Typed helpers. These do not run constructors: use them for plain data.
template <typename T>
T* alloc_array(usize count) {
    return static_cast<T*>(alloc(sizeof(T) * count, alignof(T) > 16 ? alignof(T) : 16));
}

// Number of allocations not yet freed. Logged as a leak warning at shutdown.
i64 live_allocations();

}  // namespace nether::mem
