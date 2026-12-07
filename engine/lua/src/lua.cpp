#include "lua_internal.h"

#include "nether/core/fs.h"
#include "nether/core/log.h"
#include "nether/core/memory.h"

#include <luacode.h>

#include <stdlib.h>  // free() for luau_compile's buffer

namespace nether::lua {
namespace {

lua_State* g_main       = nullptr;  // the VM
lua_State* g_game       = nullptr;  // sandboxed thread all game code runs on
int        g_thread_ref = LUA_NOREF;
// The environment game chunks are *loaded* against (see load_chunk): the built-ins
// and nether, without the game's own globals.
int g_load_env_ref = LUA_NOREF;
char       g_error[8192] = {};

void set_error(const char* message) {
    SDL_strlcpy(g_error, message ? message : "(unknown error)", sizeof(g_error));
    NETHER_ERROR("lua: %s", g_error);
}

// pcall message handler: appends a stack traceback to the error.
int message_handler(lua_State* L) {
    const char* msg = lua_tostring(L, 1);
    if (!msg) msg = luaL_typename(L, 1);
    lua_pushstring(L, msg);
    lua_pushstring(L, "\nstack traceback:\n");
    const char* trace = lua_debugtrace(L);
    if (SDL_strncmp(trace, "[C] function message_handler", 28) == 0) {  // skip our own frame
        const char* next = SDL_strchr(trace, '\n');
        trace            = next ? next + 1 : "";
    }
    lua_pushstring(L, trace);
    lua_concat(L, 3);
    return 1;
}

// Calls the function below `nargs` arguments on L's stack.
bool protected_call(lua_State* L, int nargs, int nresults) {
    const int handler = lua_gettop(L) - nargs;
    lua_pushcfunction(L, message_handler, "message_handler");
    lua_insert(L, handler);
    const int status = lua_pcall(L, nargs, nresults, handler);
    lua_remove(L, handler);
    if (status != LUA_OK) {
        set_error(lua_tostring(L, -1));
        lua_pop(L, 1);
        return false;
    }
    return true;
}

// Script memory goes through nether::mem like the rest of the engine.
void* allocate(void*, void* ptr, size_t old_size, size_t new_size) {
    if (new_size == 0) {
        mem::free(ptr);
        return nullptr;
    }
    void* block = mem::alloc(new_size, 16);
    if (block && ptr) {
        SDL_memcpy(block, ptr, old_size < new_size ? old_size : new_size);
        mem::free(ptr);
    }
    return block;
}

// Precompiled scripts start with kBytecodeSignature (ESC "Luau", like stock
// Lua's ESC "Lua"); no source file can start with ESC.
constexpr char  kBytecodeSignature[] = "\x1b" "Luau";
constexpr usize kSignatureSize       = sizeof(kBytecodeSignature) - 1;

bool is_bytecode(const u8* data, usize size) {
    return size >= kSignatureSize && SDL_memcmp(data, kBytecodeSignature, kSignatureSize) == 0;
}

// Pushes nether.<name> if it's a function; returns false (pushing nothing) otherwise.
bool push_callback(const char* name) {
    if (!g_game) return false;
    lua_getglobal(g_game, "nether");
    if (!lua_istable(g_game, -1)) {
        lua_pop(g_game, 1);
        return false;
    }
    lua_getfield(g_game, -1, name);
    lua_remove(g_game, -2);
    if (!lua_isfunction(g_game, -1)) {
        lua_pop(g_game, 1);
        return false;
    }
    return true;
}

}  // namespace

namespace detail {

int load_chunk(lua_State* L, const u8* data, usize size, const char* chunk_name) {
    char name[512];
    SDL_snprintf(name, sizeof(name), "@%s", chunk_name);

    // Game chunks load with the thread's globals switched to g_load_env_ref, then run
    // with the game's globals. Luau resolves a chunk's global reads ("imports":
    // `score`, `counter.value`) once, at load time, against the thread's globals when
    // the environment is "safe" (needed for fast math/string calls), and keeps what
    // it found. Loading against an environment without the game's own globals means
    // only the built-ins and nether are resolved early: the game's globals are read
    // live, so a module sees what other modules assign later. (luau_load can't
    // longjmp, so the globals are always switched back.)
    const bool game_chunk = g_load_env_ref != LUA_NOREF && lua_mainthread(L) == g_main;
    if (game_chunk) {
        lua_pushvalue(L, LUA_GLOBALSINDEX);  // the game's globals, restored below
        lua_getref(L, g_load_env_ref);
        lua_replace(L, LUA_GLOBALSINDEX);
    }

    int status;
    if (is_bytecode(data, size)) {
        status = luau_load(L, name, reinterpret_cast<const char*>(data) + kSignatureSize, size - kSignatureSize, 0);
    } else {
        // Skip a UTF-8 byte order mark.
        if (size >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF) {
            data += 3;
            size -= 3;
        }
        size_t bytecode_size = 0;
        char*  bytecode = luau_compile(reinterpret_cast<const char*>(data), size, nullptr, &bytecode_size);
        if (bytecode) {
            status = luau_load(L, name, bytecode, bytecode_size, 0);  // compile errors surface here
            free(bytecode);
        } else {
            lua_pushstring(L, "out of memory compiling script");
            status = 1;
        }
    }
    if (game_chunk) {  // stack: game globals, function (or error)
        lua_pushvalue(L, -2);
        lua_replace(L, LUA_GLOBALSINDEX);
        if (status == 0) {
            lua_pushvalue(L, -2);
            lua_setfenv(L, -2);  // runs with the game's globals
        }
        lua_remove(L, -2);
    }
    return status;
}

void push_library(lua_State* L, const Function* functions) {
    lua_newtable(L);
    for (const Function* f = functions; f->name; ++f) {
        lua_pushcfunction(L, f->fn, f->name);
        lua_setfield(L, -2, f->name);
    }
}

}  // namespace detail

bool init() {
    if (g_main) return true;
    g_main = lua_newstate(allocate, nullptr);
    if (!g_main) {
        NETHER_ERROR("lua: cannot create VM");
        return false;
    }
    luaL_openlibs(g_main);
    lua_newtable(g_main);
    lua_setfield(g_main, LUA_REGISTRYINDEX, "nether_modules");  // require() cache
    luaL_sandbox(g_main);  // built-in libraries and the base globals become read-only

    g_game       = lua_newthread(g_main);
    g_thread_ref = lua_ref(g_main, -1);
    lua_pop(g_main, 1);
    luaL_sandboxthread(g_game);  // the game gets its own writable globals table

    detail::open_core(g_game);  // creates the nether table; the others add to it
    detail::open_graphics(g_game);
    detail::open_input(g_game);
    detail::open_audio(g_game);
    detail::open_system(g_game);
    detail::open_physics(g_game);
    detail::open_tilemap(g_game);
    detail::open_animation(g_game);
    detail::open_extensions(g_game);

    // the load environment: nether + (through __index) the built-ins, read-only
    lua_newtable(g_game);
    lua_getglobal(g_game, "nether");
    lua_setfield(g_game, -2, "nether");
    lua_newtable(g_game);
    lua_getmetatable(g_game, LUA_GLOBALSINDEX);  // the sandbox proxy's metatable
    lua_getfield(g_game, -1, "__index");          // -> the built-in globals
    lua_remove(g_game, -2);
    lua_setfield(g_game, -2, "__index");
    lua_setmetatable(g_game, -2);
    lua_setreadonly(g_game, -1, true);
    lua_setsafeenv(g_game, -1, true);
    g_load_env_ref = lua_ref(g_game, -1);
    lua_pop(g_game, 1);

    clear_error();
    return true;
}

void shutdown() {
    if (!g_main) return;
    lua_unref(g_main, g_thread_ref);
    g_load_env_ref = LUA_NOREF;  // freed with the VM
    lua_close(g_main);
    g_main       = nullptr;
    g_game       = nullptr;
    g_thread_ref = LUA_NOREF;
    detail::release_graphics();
    detail::release_audio();
    detail::release_system();
    detail::release_animation();
    detail::release_tilemap();  // before physics: maps own collision bodies
    detail::release_physics();
}

bool initialized() { return g_main != nullptr; }

lua_State* state() { return g_game; }

bool run_string(const char* source, const char* chunk_name) {
    if (!g_game || !source) return false;
    if (detail::load_chunk(g_game, reinterpret_cast<const u8*>(source), SDL_strlen(source), chunk_name) != 0) {
        set_error(lua_tostring(g_game, -1));
        lua_pop(g_game, 1);
        return false;
    }
    return protected_call(g_game, 0, 0);
}

bool run_buffer(const void* data, usize size, const char* chunk_name) {
    if (!g_game || !data) return false;
    if (detail::load_chunk(g_game, static_cast<const u8*>(data), size, chunk_name) != 0) {
        set_error(lua_tostring(g_game, -1));
        lua_pop(g_game, 1);
        return false;
    }
    return protected_call(g_game, 0, 0);
}

bool run_file(const char* asset_path) {
    if (!g_game) return false;
    int status = 0;
    {
        Array<u8> bytes;  // scoped: freed before anything below can longjmp
        if (!fs::read_asset(asset_path, bytes)) {
            char msg[600];
            SDL_snprintf(msg, sizeof(msg), "cannot read script '%s'", asset_path);
            set_error(msg);
            return false;
        }
        status = detail::load_chunk(g_game, bytes.data(), bytes.size(), asset_path);
    }
    if (status != 0) {
        set_error(lua_tostring(g_game, -1));
        lua_pop(g_game, 1);
        return false;
    }
    return protected_call(g_game, 0, 0);
}

bool has_callback(const char* name) {
    if (!push_callback(name)) return false;
    lua_pop(g_game, 1);
    return true;
}

bool call(const char* name) {
    if (!push_callback(name)) return true;
    return protected_call(g_game, 0, 0);
}

bool call(const char* name, f64 arg) {
    if (!push_callback(name)) return true;
    lua_pushnumber(g_game, arg);
    return protected_call(g_game, 1, 0);
}

bool update(f32 dt) {
    if (!g_game) return false;
    // animations advance first, so nether.update sees their new frame (and on_end ran)
    if (detail::push_animation_advance(g_game)) {
        lua_pushnumber(g_game, dt);
        if (!protected_call(g_game, 1, 0)) return false;
    }
    return call("update", static_cast<f64>(dt));
}

bool tick(f32 dt) {
    if (!g_game) return false;
    if (!call("tick")) return false;
    // then the physics step, whose on_hit/on_leave callbacks are script code too
    if (!detail::push_physics_step(g_game)) return true;
    lua_pushnumber(g_game, dt);
    return protected_call(g_game, 1, 0);
}

const char* last_error() { return g_error; }
void        clear_error() { g_error[0] = '\0'; }

bool compile(const char* source, usize size, const char* chunk_name, Array<u8>& out_bytecode, char* error,
             usize error_size) {
    size_t bytecode_size = 0;
    char*  bytecode      = luau_compile(source, size, nullptr, &bytecode_size);
    if (!bytecode) return false;

    // A failed compile yields a blob starting with 0 followed by the message.
    if (bytecode_size == 0 || bytecode[0] == 0) {
        if (error && error_size) {
            // Luau's message starts with ":<line>:"
            SDL_snprintf(error, error_size, "%s%.*s", chunk_name, static_cast<int>(bytecode_size > 1 ? bytecode_size - 1 : 0),
                         bytecode + 1);
        }
        free(bytecode);
        return false;
    }
    out_bytecode.resize(static_cast<u32>(kSignatureSize + bytecode_size));
    SDL_memcpy(out_bytecode.data(), kBytecodeSignature, kSignatureSize);
    SDL_memcpy(out_bytecode.data() + kSignatureSize, bytecode, bytecode_size);
    free(bytecode);
    return true;
}

}  // namespace nether::lua

namespace nether::lua {

namespace {
// conf.luau's table is on top of the stack.
void config_string(lua_State* L, const char* key, char* out, usize size) {
    lua_getfield(L, -1, key);
    if (lua_type(L, -1) == LUA_TSTRING) SDL_strlcpy(out, lua_tostring(L, -1), size);
    lua_pop(L, 1);
}
}  // namespace

bool load_config(const char* asset_path, GameConfig& out) {
    lua_State* L = lua_newstate(allocate, nullptr);
    if (!L) return false;
    luaL_openlibs(L);
    luaL_sandbox(L);

    int status = 0;
    {
        Array<u8> bytes;  // scoped: freed before anything below can longjmp
        if (!fs::read_asset(asset_path, bytes)) {
            lua_close(L);
            return false;
        }
        status = detail::load_chunk(L, bytes.data(), bytes.size(), asset_path);
    }
    if (status == 0) status = lua_pcall(L, 0, 1, 0);
    bool ok = status == 0 && lua_istable(L, -1);
    if (status != 0) {
        set_error(lua_tostring(L, -1));
    } else if (!ok) {
        set_error("conf.luau must return a table");
    } else {
        lua_getfield(L, -1, "title");
        if (lua_isstring(L, -1)) SDL_strlcpy(out.title, lua_tostring(L, -1), sizeof(out.title));
        lua_pop(L, 1);
        out.width     = static_cast<i32>(detail::field_f32(L, -1, "width", static_cast<f32>(out.width)));
        out.height    = static_cast<i32>(detail::field_f32(L, -1, "height", static_cast<f32>(out.height)));
        out.resizable = detail::field_bool(L, -1, "resizable", out.resizable);
        out.vsync     = detail::field_bool(L, -1, "vsync", out.vsync);
        out.min_width = static_cast<i32>(detail::field_f32(L, -1, "min_width", 0.0f));
        out.min_height = static_cast<i32>(detail::field_f32(L, -1, "min_height", 0.0f));
        out.tick_rate = SDL_clamp(detail::field_f32(L, -1, "tick_rate", out.tick_rate), 1.0f, 1000.0f);
        config_string(L, "organization", out.organization, sizeof(out.organization));
        config_string(L, "identity", out.identity, sizeof(out.identity));
        config_string(L, "icon", out.icon, sizeof(out.icon));
        config_string(L, "version", out.version, sizeof(out.version));
        config_string(L, "company", out.company, sizeof(out.company));
        config_string(L, "copyright", out.copyright, sizeof(out.copyright));
        out.width     = SDL_clamp(out.width, 160, 16384);
        out.height    = SDL_clamp(out.height, 120, 16384);
    }
    lua_close(L);
    return ok;
}

}  // namespace nether::lua
