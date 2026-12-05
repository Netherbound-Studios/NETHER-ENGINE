// nova::lua tests: VM lifecycle, callbacks, errors, sandbox, require, bytecode.
// No window or GPU needed; graphics calls outside a draw pass are no-ops.

#include "test.h"

#include "nova/lua/lua.h"
#include "nova/nova.h"

#include <lua.h>

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_iostream.h>

using namespace nova;

namespace {

// Reads global `name` from the script as a number.
f64 global_number(const char* name) {
    lua_State* L = lua::state();
    lua_getglobal(L, name);
    const f64 v = lua_tonumber(L, -1);
    lua_pop(L, 1);
    return v;
}

bool error_contains(const char* text) { return SDL_strstr(lua::last_error(), text) != nullptr; }

}  // namespace

NOVA_TEST(runs_code_and_callbacks) {
    CHECK(lua::init());
    CHECK(lua::run_string("x = 1 + 2\n"
                          "function nova.update(dt) x += dt end\n"
                          "function nova.init() inited = true end"));
    CHECK(global_number("x") == 3.0);
    CHECK(lua::has_callback("update"));
    CHECK(!lua::has_callback("draw"));
    CHECK(lua::call("update", 0.5));
    CHECK(global_number("x") == 3.5);
    CHECK(lua::call("draw"));  // missing callback: not an error
    CHECK(lua::last_error()[0] == '\0');
    lua::shutdown();
}

NOVA_TEST(errors_have_tracebacks_and_recover) {
    CHECK(lua::init());
    CHECK(!lua::run_string("local function boom() error('kaboom') end\n"
                           "function nova.update() boom() end\n"
                           "nova.update()",
                           "boom.luau"));
    CHECK(error_contains("kaboom"));
    CHECK(error_contains("boom.luau:1"));
    CHECK(error_contains("stack traceback"));

    lua::clear_error();
    CHECK(!lua::run_string("this is not lua", "syntax.luau"));
    CHECK(error_contains("syntax.luau"));

    // The VM still works after errors.
    CHECK(lua::run_string("y = 42"));
    CHECK(global_number("y") == 42.0);

    // Bad arguments to bindings are Lua errors, not crashes.
    CHECK(!lua::run_string("nova.input.key_down('not a key')"));
    CHECK(error_contains("unknown key name"));
    CHECK(!lua::run_string("nova.input.bind('jump', 'pad:banana')"));
    CHECK(error_contains("unknown binding"));
    CHECK(!lua::run_string("nova.graphics.rect(1, 2, 'wide')"));
    CHECK(!lua::run_string("nova.audio.set_bus_volume('loud', 1)"));
    lua::shutdown();
}

NOVA_TEST(sandbox_protects_builtins) {
    CHECK(lua::init());
    CHECK(!lua::run_string("string.upper = nil"));  // read-only library
    CHECK(lua::run_string("assert(string.upper('a') == 'A')"));
    CHECK(lua::run_string("math = 5"));  // shadows only in the game's own globals
    lua::shutdown();
    CHECK(lua::init());
    CHECK(lua::run_string("assert(type(math) == 'table')"));  // a fresh VM is clean
    lua::shutdown();
}

NOVA_TEST(stale_handles_are_noops) {
    CHECK(lua::init());
    CHECK(lua::run_string("nova.graphics.destroy_texture(123456)\n"
                          "nova.graphics.sprite(99, 0, 0)\n"
                          "nova.audio.play(77)\n"
                          "nova.audio.stop(5)\n"
                          "assert(nova.graphics.load_texture('missing.png') == 0)\n"
                          "assert(nova.audio.is_playing(1) == false)\n"
                          "local w, h = nova.graphics.texture_size(-1)\n"
                          "assert(w == 0 and h == 0)"));
    lua::shutdown();
}

NOVA_TEST(actions_from_lua) {
    CHECK(lua::init());
    CHECK(lua::run_string("a = nova.input.bind('lua_jump', 'key:space', 'pad:south', 'axis:leftx+', 'mouse:left')\n"
                          "b = nova.input.action('lua_jump')\n"
                          "assert(a == b and a ~= 0)\n"
                          "assert(nova.input.down('lua_jump') == false)\n"
                          "assert(nova.input.axis('lua_left', 'lua_right') == 0)"));
    CHECK(input::find_action("lua_jump") == static_cast<input::Action>(global_number("a")));
    lua::shutdown();
}

NOVA_TEST(require_loads_modules_once) {
    fs::set_asset_root(NOVA_TEST_LUA_GAME_DIR);
    CHECK(lua::init());
    CHECK(lua::run_string("local o = require('orbs')\n"
                          "assert(type(o.spawn) == 'function')\n"
                          "assert(require('orbs') == o)\n"
                          "local list = {}\n"
                          "o.spawn(list, 'orb')\n"
                          "assert(#list == 1)"));
    CHECK(!lua::run_string("require('does.not.exist')"));
    CHECK(error_contains("not found"));
    lua::shutdown();

    lua::GameConfig cfg;
    CHECK(lua::load_config("conf.luau", cfg));
    CHECK(SDL_strstr(cfg.title, "Orb Runner") != nullptr);
    CHECK(cfg.width == 1280 && cfg.height == 720);
    fs::set_asset_root(nullptr);
}

NOVA_TEST(bytecode_round_trip) {
    const char* source = "function nova.init() answer = 6 * 7 end";
    Array<u8>   bytecode;
    char        error[256] = {};
    CHECK(lua::compile(source, SDL_strlen(source), "answer.luau", bytecode, error, sizeof(error)));
    CHECK(bytecode.size() > 0);

    CHECK(!lua::compile("local = 1", 9, "bad.luau", bytecode, error, sizeof(error)));
    CHECK(SDL_strstr(error, "bad.luau") != nullptr);

    // Load the precompiled chunk through the same path the runtime uses.
    CHECK(lua::compile(source, SDL_strlen(source), "answer.luau", bytecode, error, sizeof(error)));
    CHECK(lua::init());
    CHECK(bytecode[0] == 0x1b);  // ESC "Luau" signature
    CHECK(lua::run_buffer(bytecode.data(), bytecode.size(), "answer.luau"));
    CHECK(lua::call("init"));
    CHECK(global_number("answer") == 42.0);
    lua::shutdown();
}

// What shipped games do: scripts in data.pak are precompiled bytecode files.
NOVA_TEST(precompiled_files_load_like_source) {
    char dir[512];
    SDL_snprintf(dir, sizeof(dir), "%s", NOVA_TEST_TMP_DIR);
    SDL_CreateDirectory(dir);

    const char* sources[][2] = {
        {"main.luau", "local m = require('helper')\nfunction nova.init() answer = m.value() end"},
        {"helper.luau", "return { value = function() return 99 end }"},
    };
    for (const auto& s : sources) {
        Array<u8> bytecode;
        char      error[256] = {};
        CHECK(lua::compile(s[1], SDL_strlen(s[1]), s[0], bytecode, error, sizeof(error)));
        char path[700];
        SDL_snprintf(path, sizeof(path), "%s%s", dir, s[0]);
        SDL_IOStream* io = SDL_IOFromFile(path, "wb");
        SDL_WriteIO(io, bytecode.data(), bytecode.size());
        SDL_CloseIO(io);
    }

    fs::set_asset_root(dir);
    CHECK(lua::init());
    CHECK(lua::run_file("main.luau"));
    CHECK(lua::call("init"));
    CHECK(global_number("answer") == 99.0);
    lua::shutdown();
    fs::set_asset_root(nullptr);
}

NOVA_TEST(no_leaks_after_shutdown) {
    const i64 before = mem::live_allocations();
    CHECK(lua::init());
    CHECK(lua::run_string("local t = {} for i = 1, 10000 do t[i] = {i, tostring(i)} end"));
    CHECK(mem::live_allocations() > before);
    lua::shutdown();
    CHECK(mem::live_allocations() == before);
}

int main(int, char**) { return nova_test::run_all(); }
