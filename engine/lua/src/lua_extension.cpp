// Extensions: native code compiled into a game, exposed to scripts as nether.ext.<name>.

#include "lua_internal.h"

#include "nether/core/log.h"
#include "nether/lua/extension.h"

#include <SDL3/SDL_stdinc.h>

namespace nether::lua {
namespace {

enum class State : u8 { Registered, Active, Failed };

struct Entry {
    Extension ext;
    State     state;
};

// Fixed storage: registration can happen before the engine's allocator is set
// up, and nothing here should outlive shutdown.
constexpr u32 kMaxExtensions = 32;
Entry         g_entries[kMaxExtensions];
u32           g_count = 0;

bool valid_name(const char* name) {
    if (!name || !*name) return false;
    for (const char* c = name; *c; ++c) {
        const bool ok = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') || *c == '_';
        if (!ok) return false;
    }
    return true;
}

}  // namespace

void register_extension(const Extension& ext) {
    if (!valid_name(ext.name)) {
        NETHER_ERROR("extension: invalid name '%s'", ext.name ? ext.name : "(null)");
        return;
    }
    for (u32 i = 0; i < g_count; ++i) {
        if (SDL_strcmp(g_entries[i].ext.name, ext.name) == 0) {
            NETHER_ERROR("extension '%s' registered twice", ext.name);
            return;
        }
    }
    if (g_count == kMaxExtensions) {
        NETHER_ERROR("extension '%s': too many extensions (max %u)", ext.name, kMaxExtensions);
        return;
    }
    g_entries[g_count++] = {ext, State::Registered};
}

void extensions_init() {
    for (u32 i = 0; i < g_count; ++i) {
        Entry& e = g_entries[i];
        if (e.state != State::Registered) continue;
        if (e.ext.init && !e.ext.init()) {
            e.state = State::Failed;
            NETHER_WARN("extension '%s' failed to start: nether.ext.%s is unavailable", e.ext.name, e.ext.name);
            continue;
        }
        e.state = State::Active;
        NETHER_INFO("extension '%s' active", e.ext.name);
    }
}

void extensions_update(f32 dt) {
    for (u32 i = 0; i < g_count; ++i) {
        const Entry& e = g_entries[i];
        if (e.state == State::Active && e.ext.update) e.ext.update(dt);
    }
}

void extensions_shutdown() {
    for (u32 i = g_count; i-- > 0;) {
        const Entry& e = g_entries[i];
        if (e.state == State::Active && e.ext.shutdown) e.ext.shutdown();
    }
    g_count = 0;  // registrations end with the session
}

bool extension_active(const char* name) {
    for (u32 i = 0; i < g_count; ++i) {
        if (SDL_strcmp(g_entries[i].ext.name, name) == 0) return g_entries[i].state == State::Active;
    }
    return false;
}

namespace detail {

// nether.ext: one table per active extension. Always present (possibly empty), so
// scripts can test `nether.ext.name` without checking nether.ext first.
void open_extensions(lua_State* L) {
    lua_getglobal(L, "nether");
    lua_newtable(L);
    for (u32 i = 0; i < g_count; ++i) {
        const Entry& e = g_entries[i];
        if (e.state != State::Active) continue;
        lua_newtable(L);
        if (e.ext.functions) {
            for (const ExtFunction* f = e.ext.functions; f->name; ++f) {
                lua_pushcfunction(L, f->fn, f->name);
                lua_setfield(L, -2, f->name);
            }
        }
        if (e.ext.open) {
            const int top = lua_gettop(L);
            e.ext.open(L);
            lua_settop(L, top);  // whatever open() pushed, the table stays on top
        }
        lua_setfield(L, -2, e.ext.name);
    }
    lua_setfield(L, -2, "ext");
    lua_pop(L, 1);
}

}  // namespace detail
}  // namespace nether::lua
