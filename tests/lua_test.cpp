// nether::lua tests: VM lifecycle, callbacks, errors, sandbox, require, bytecode.
// No window or GPU needed; graphics calls outside a draw pass are no-ops.

#include "test.h"

#include "nether/lua/extension.h"
#include "nether/lua/lua.h"
#include "nether/nether.h"

#include <lua.h>

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_iostream.h>

using namespace nether;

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

NETHER_TEST(runs_code_and_callbacks) {
    CHECK(lua::init());
    CHECK(lua::run_string("x = 1 + 2\n"
                          "function nether.update(dt) x += dt end\n"
                          "function nether.init() inited = true end"));
    CHECK(global_number("x") == 3.0);
    CHECK(lua::has_callback("update"));
    CHECK(!lua::has_callback("draw"));
    CHECK(lua::call("update", 0.5));
    CHECK(global_number("x") == 3.5);
    CHECK(lua::call("draw"));  // missing callback: not an error
    CHECK(lua::last_error()[0] == '\0');
    lua::shutdown();
}

NETHER_TEST(errors_have_tracebacks_and_recover) {
    CHECK(lua::init());
    CHECK(!lua::run_string("local function boom() error('kaboom') end\n"
                           "function nether.update() boom() end\n"
                           "nether.update()",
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
    CHECK(!lua::run_string("nether.input.key_down('not a key')"));
    CHECK(error_contains("unknown key name"));
    CHECK(!lua::run_string("nether.input.bind('jump', 'pad:banana')"));
    CHECK(error_contains("unknown binding"));
    CHECK(!lua::run_string("nether.graphics.rect(1, 2, 'wide')"));
    CHECK(!lua::run_string("nether.audio.set_bus_volume('loud', 1)"));
    lua::shutdown();
}

NETHER_TEST(sandbox_protects_builtins) {
    CHECK(lua::init());
    CHECK(!lua::run_string("string.upper = nil"));  // read-only library
    CHECK(lua::run_string("assert(string.upper('a') == 'A')"));
    CHECK(lua::run_string("math = 5"));  // shadows only in the game's own globals
    lua::shutdown();
    CHECK(lua::init());
    CHECK(lua::run_string("assert(type(math) == 'table')"));  // a fresh VM is clean
    lua::shutdown();
}

NETHER_TEST(stale_handles_are_noops) {
    CHECK(lua::init());
    CHECK(lua::run_string("nether.graphics.destroy_texture(123456)\n"
                          "nether.graphics.sprite(99, 0, 0)\n"
                          "nether.audio.play(77)\n"
                          "nether.audio.stop(5)\n"
                          "assert(nether.graphics.load_texture('missing.png') == 0)\n"
                          "assert(nether.audio.is_playing(1) == false)\n"
                          "local w, h = nether.graphics.texture_size(-1)\n"
                          "assert(w == 0 and h == 0)"));
    lua::shutdown();
}

NETHER_TEST(actions_from_lua) {
    CHECK(lua::init());
    CHECK(lua::run_string("a = nether.input.bind('lua_jump', 'key:space', 'pad:south', 'axis:leftx+', 'mouse:left')\n"
                          "b = nether.input.action('lua_jump')\n"
                          "assert(a == b and a ~= 0)\n"
                          "assert(nether.input.down('lua_jump') == false)\n"
                          "assert(nether.input.axis('lua_left', 'lua_right') == 0)"));
    CHECK(input::find_action("lua_jump") == static_cast<input::Action>(global_number("a")));
    lua::shutdown();
}

NETHER_TEST(require_loads_modules_once) {
    fs::set_asset_root(NETHER_TEST_LUA_GAME_DIR);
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

NETHER_TEST(bytecode_round_trip) {
    const char* source = "function nether.init() answer = 6 * 7 end";
    Array<u8>   bytecode;
    char        error[256] = {};
    CHECK(lua::compile(source, SDL_strlen(source), "answer.luau", bytecode, error, sizeof(error)));
    CHECK(bytecode.size() > 0);

    CHECK(!lua::compile("local = 1", 9, "bad.luau", bytecode, error, sizeof(error)));
    CHECK(SDL_strstr(error, "bad.luau:1:") != nullptr);

    // Load the precompiled chunk through the same path the runtime uses.
    CHECK(lua::compile(source, SDL_strlen(source), "answer.luau", bytecode, error, sizeof(error)));
    CHECK(lua::init());
    CHECK(bytecode[0] == 0x1b);  // ESC "Luau" signature
    CHECK(lua::run_buffer(bytecode.data(), bytecode.size(), "answer.luau"));
    CHECK(lua::call("init"));
    CHECK(global_number("answer") == 42.0);
    lua::shutdown();
}

// require("./x") and "../x" resolve from the calling script's folder, and share
// the module cache with root-relative names.
NETHER_TEST(require_relative_paths) {
    char dir[512];
    SDL_snprintf(dir, sizeof(dir), "%srequire/", NETHER_TEST_TMP_DIR);
    char sub[600];
    SDL_snprintf(sub, sizeof(sub), "%sscenes/", dir);
    SDL_CreateDirectory(sub);
    const char* files[][2] = {
        {"main.luau", "local game = require('./scenes/game')\n"
                      "same = require('scenes.game') == game and require('scenes/game.luau') == game\n"
                      "value = game.value"},
        {"scenes/game.luau", "local util = require('../util')\n"
                             "assert(require('./../util') == util)\n"
                             "return { value = util.n + require('./menu').n }"},
        {"scenes/menu.luau", "return { n = 2 }"},
        {"util.luau", "return { n = 40 }"},
        {"escape.luau", "return require('../outside')"},
    };
    for (const auto& f : files) {
        char path[700];
        SDL_snprintf(path, sizeof(path), "%s%s", dir, f[0]);
        SDL_IOStream* io = SDL_IOFromFile(path, "wb");
        SDL_WriteIO(io, f[1], SDL_strlen(f[1]));
        SDL_CloseIO(io);
    }

    fs::set_asset_root(dir);
    CHECK(lua::init());
    CHECK(lua::run_file("main.luau"));
    CHECK(global_number("value") == 42.0);
    lua_State* L = lua::state();
    lua_getglobal(L, "same");
    CHECK(lua_toboolean(L, -1));
    lua_pop(L, 1);
    CHECK(!lua::run_file("escape.luau"));
    CHECK(error_contains("leaves the game folder"));
    lua::shutdown();
    fs::set_asset_root(nullptr);
}

// What shipped games do: scripts in data.pak are precompiled bytecode files.
NETHER_TEST(precompiled_files_load_like_source) {
    char dir[512];
    SDL_snprintf(dir, sizeof(dir), "%s", NETHER_TEST_TMP_DIR);
    SDL_CreateDirectory(dir);

    const char* sources[][2] = {
        {"main.luau", "local m = require('helper')\nfunction nether.init() answer = m.value() end"},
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

NETHER_TEST(save_round_trip) {
    save::set_identity("NETHER", "nether_lua_test");
    CHECK(lua::init());
    CHECK(lua::run_string("assert(nether.save.write('sub/slot.json', '{\"hp\":3}'))\n"
                          "assert(nether.save.exists('sub/slot.json'))\n"
                          "local b = buffer.create(3) buffer.writeu8(b, 1, 0)\n"
                          "assert(nether.save.write('raw.bin', b))\n"
                          "assert(#nether.save.read('raw.bin') == 3)\n"
                          "text = nether.save.read('sub/slot.json')\n"
                          "missing = nether.save.read('nope.json') == nil\n"
                          "assert(nether.save.remove('sub/slot.json'))\n"
                          "assert(nether.save.remove('raw.bin'))\n"
                          "gone = not nether.save.exists('sub/slot.json')\n"
                          "escape = nether.save.write('../evil.txt', 'x')\n"
                          "folder = nether.save.folder()"));
    lua_State* L = lua::state();
    lua_getglobal(L, "text");
    CHECK(SDL_strcmp(lua_tostring(L, -1), "{\"hp\":3}") == 0);
    lua_getglobal(L, "missing");
    CHECK(lua_toboolean(L, -1));
    lua_getglobal(L, "gone");
    CHECK(lua_toboolean(L, -1));
    lua_getglobal(L, "escape");
    CHECK(!lua_toboolean(L, -1));
    lua_getglobal(L, "folder");
    CHECK(SDL_strstr(lua_tostring(L, -1), "nether_lua_test") != nullptr);
    lua_pop(L, 5);
    lua::shutdown();
}

NETHER_TEST(dev_write_only_when_enabled) {
    CHECK(lua::init());
    CHECK(lua::run_string("a = nether.dev.enabled() or nether.dev.write_file('x.txt', 'x')"));
    CHECK(global_number("a") == 0.0);  // false
    lua::shutdown();

    char root[1024];
    SDL_snprintf(root, sizeof(root), "%s/", NETHER_TEST_TMP_DIR);
    lua::set_dev_root(root);
    CHECK(lua::init());
    CHECK(lua::run_string("ok = nether.dev.write_file('dev_out.json', '{}')\n"
                          "bad = nether.dev.write_file('../dev_out.json', '{}')"));
    lua_State* L = lua::state();
    lua_getglobal(L, "ok");
    CHECK(lua_toboolean(L, -1));
    lua_getglobal(L, "bad");
    CHECK(!lua_toboolean(L, -1));
    lua_pop(L, 2);
    lua::shutdown();
    lua::set_dev_root(nullptr);

    char path[1100];
    SDL_snprintf(path, sizeof(path), "%sdev_out.json", root);
    Array<u8> bytes;
    CHECK(fs::read_file(path, bytes) && bytes.size() == 2);
    SDL_RemovePath(path);
}

NETHER_TEST(dev_write_creates_folders_and_getenv_is_dev_only) {
    SDL_SetEnvironmentVariable(SDL_GetEnvironment(), "NETHER_LUA_TEST_VAR", "hello", true);
    CHECK(lua::init());
    CHECK(lua::run_string("off = nether.dev.getenv('NETHER_LUA_TEST_VAR') == nil"));
    lua_State* L = lua::state();
    lua_getglobal(L, "off");
    CHECK(lua_toboolean(L, -1));  // shipped games never see the environment
    lua_pop(L, 1);
    lua::shutdown();

    char root[1024];
    SDL_snprintf(root, sizeof(root), "%s/", NETHER_TEST_TMP_DIR);
    lua::set_dev_root(root);
    CHECK(lua::init());
    CHECK(lua::run_string("v = nether.dev.getenv('NETHER_LUA_TEST_VAR')\n"
                          "missing = nether.dev.getenv('NETHER_LUA_TEST_NOT_SET') == nil\n"
                          "ok = nether.dev.write_file('dev_dir/sub/out.bin', buffer.create(3))"));
    L = lua::state();
    lua_getglobal(L, "v");
    CHECK(lua_isstring(L, -1) && SDL_strcmp(lua_tostring(L, -1), "hello") == 0);
    lua_getglobal(L, "missing");
    CHECK(lua_toboolean(L, -1));
    lua_getglobal(L, "ok");
    CHECK(lua_toboolean(L, -1));
    lua_pop(L, 3);
    lua::shutdown();
    lua::set_dev_root(nullptr);

    char path[1100];
    SDL_snprintf(path, sizeof(path), "%sdev_dir/sub/out.bin", root);
    Array<u8> bytes;
    CHECK(fs::read_file(path, bytes) && bytes.size() == 3);
    SDL_RemovePath(path);
    SDL_snprintf(path, sizeof(path), "%sdev_dir/sub", root);
    SDL_RemovePath(path);
    SDL_snprintf(path, sizeof(path), "%sdev_dir", root);
    SDL_RemovePath(path);
}

NETHER_TEST(fs_reads_game_files) {
    fs::set_asset_root(NETHER_TEST_LUA_GAME_DIR);
    CHECK(lua::init());
    CHECK(lua::run_string("has = nether.fs.exists('conf.luau')\n"
                          "text = nether.fs.read('conf.luau')\n"
                          "none = nether.fs.read('nope.txt') == nil and not nether.fs.exists('nope.txt')\n"
                          "listed = table.concat(nether.fs.list('gfx'), ',') == 'ship.png'\n"
                          "      and table.find(nether.fs.list(), 'gfx/') ~= nil\n"
                          "      and table.find(nether.fs.list(), 'main.luau') ~= nil\n"
                          "      and #nether.fs.list('nope') == 0"));
    lua_State* L = lua::state();
    lua_getglobal(L, "has");
    CHECK(lua_toboolean(L, -1));
    lua_getglobal(L, "text");
    CHECK(lua_isstring(L, -1) && SDL_strstr(lua_tostring(L, -1), "return") != nullptr);
    lua_getglobal(L, "none");
    CHECK(lua_toboolean(L, -1));
    lua_getglobal(L, "listed");
    CHECK(lua_toboolean(L, -1));
    lua_pop(L, 4);
    lua::shutdown();
}

NETHER_TEST(load_image_gives_rgba_buffer) {
    fs::set_asset_root(NETHER_TEST_LUA_GAME_DIR);
    CHECK(lua::init());
    CHECK(lua::run_string("local b, w, h = nether.graphics.load_image('gfx/ship.png')\n"
                          "ok = buffer.len(b) == w * h * 4 and w > 0\n"
                          "none = nether.graphics.load_image('nope.png') == nil"));
    lua_State* L = lua::state();
    lua_getglobal(L, "ok");
    CHECK(lua_toboolean(L, -1));
    lua_getglobal(L, "none");
    CHECK(lua_toboolean(L, -1));
    lua_pop(L, 2);
    // Argument errors are script errors, not crashes.
    CHECK(!lua::run_string("nether.graphics.new_texture(0, 4)"));
    CHECK(!lua::run_string("nether.graphics.new_texture(2, 2, {pixels = buffer.create(3)})"));
    CHECK(!lua::run_string("nether.graphics.set_blend('glow')"));
    CHECK(lua::run_string("nether.graphics.set_target(nil)"));  // outside draw: no-op
    lua::shutdown();
}

// ---- extensions

namespace {

int g_ext_updates   = 0;
int g_ext_shutdowns = 0;
int g_ext_order     = 0;  // which extension shut down last: 1 = "good", 2 = "second"

int l_ext_add(lua_State* L) {
    lua_pushnumber(L, luaL_checknumber(L, 1) + luaL_checknumber(L, 2));
    return 1;
}
const lua::ExtFunction kExtFunctions[] = {{"add", l_ext_add}, {nullptr, nullptr}};

lua::Extension make_ext(const char* name) {
    lua::Extension e;
    e.name = name;
    return e;
}

}  // namespace

NETHER_TEST(extensions_appear_in_nether_ext) {
    lua::Extension good = make_ext("good");
    good.functions      = kExtFunctions;
    good.init           = [] { return true; };
    good.open           = [](lua_State* L) {
        lua_pushinteger(L, 7);
        lua_setfield(L, -2, "VERSION");
        lua_pushinteger(L, 99);  // left on the stack on purpose: the engine must cope
    };
    good.update   = [](f32) { ++g_ext_updates; };
    good.shutdown = [] {
        ++g_ext_shutdowns;
        g_ext_order = 1;
    };
    lua::Extension failing = make_ext("failing");
    failing.functions      = kExtFunctions;
    failing.init           = [] { return false; };
    failing.shutdown       = [] { ++g_ext_shutdowns; };  // never started: never shut down
    lua::Extension second  = make_ext("second");
    second.shutdown        = [] {
        ++g_ext_shutdowns;
        g_ext_order = 2;
    };

    lua::register_extension(good);
    lua::register_extension(failing);
    lua::register_extension(second);
    lua::register_extension(good);                  // duplicate: rejected
    lua::register_extension(make_ext("bad name"));  // not an identifier: rejected
    lua::extensions_init();
    CHECK(lua::extension_active("good"));
    CHECK(!lua::extension_active("failing"));
    CHECK(lua::extension_active("second"));
    CHECK(!lua::extension_active("bad name"));

    // the tables exist on every VM start (startup and F5 reloads)
    for (int run = 0; run < 2; ++run) {
        CHECK(lua::init());
        CHECK(lua::run_string("sum = nether.ext.good.add(2, 3)\n"
                              "version = nether.ext.good.VERSION\n"
                              "missing = nether.ext.failing == nil and nether.ext.nope == nil\n"
                              "empty = type(nether.ext.second) == 'table'"));
        CHECK(global_number("sum") == 5.0);
        CHECK(global_number("version") == 7.0);
        lua_State* L = lua::state();
        lua_getglobal(L, "missing");
        CHECK(lua_toboolean(L, -1));
        lua_getglobal(L, "empty");
        CHECK(lua_toboolean(L, -1));
        lua_pop(L, 2);
        CHECK(!lua::run_string("nether.ext.good.add('x')"));  // bad args: a script error, not a crash
        lua::shutdown();
    }

    lua::extensions_update(0.016f);
    lua::extensions_update(0.016f);
    CHECK(g_ext_updates == 2);
    lua::extensions_shutdown();
    CHECK(g_ext_shutdowns == 2);  // good + second, not the failed one
    CHECK(g_ext_order == 1);      // reverse order: "good" (registered first) shuts down last
    CHECK(!lua::extension_active("good"));

    // after shutdown the registry is empty: nether.ext is an empty table
    CHECK(lua::init());
    CHECK(lua::run_string("none = next(nether.ext) == nil"));
    lua_State* L = lua::state();
    lua_getglobal(L, "none");
    CHECK(lua_toboolean(L, -1));
    lua_pop(L, 1);
    lua::shutdown();
}

// Every function scripts can call has an entry in docs/lua-api.md ("nether.graphics.rect(").
NETHER_TEST(every_api_function_is_documented) {
    size_t doc_size = 0;
    char*  doc      = static_cast<char*>(SDL_LoadFile(NETHER_TEST_LUA_API_DOC, &doc_size));
    CHECK(doc != nullptr);
    if (!doc) return;

    CHECK(lua::init());
    CHECK(lua::run_string(R"(
        local names = {}
        for k, v in nether do
            if type(v) == "function" then
                table.insert(names, `nether.{k}(`)
            elseif type(v) == "table" and k ~= "ext" then
                for f, fn in v do
                    if type(fn) == "function" then table.insert(names, `nether.{k}.{f}(`) end
                end
            end
        end
        api_names = table.concat(names, "\n")
        api_count = #names
    )"));
    CHECK(global_number("api_count") > 90);
    lua_State* L = lua::state();
    lua_getglobal(L, "api_names");
    const char* names   = lua_tostring(L, -1);
    int         missing = 0;
    for (const char* line = names; line && *line;) {
        const char* end = SDL_strchr(line, '\n');
        const usize len = end ? static_cast<usize>(end - line) : SDL_strlen(line);
        char        name[128];
        SDL_snprintf(name, sizeof(name), "%.*s", static_cast<int>(len), line);
        if (!SDL_strstr(doc, name)) {
            printf("  undocumented: %s...) (add it to docs/lua-api.md)\n", name);
            ++missing;
        }
        line = end ? end + 1 : nullptr;
    }
    lua_pop(L, 1);
    CHECK(missing == 0);
    lua::shutdown();
    SDL_free(doc);
}

// engine/lua/types/nether.d.luau (editor types) matches the bindings both ways:
// nether.<lib>.<fn> is a field of the `type Nether<Lib> = {` block, nether.<fn> of the
// `declare nether: {` block, and nothing is declared that scripts can't call.
NETHER_TEST(type_definitions_match_the_api) {
    size_t defs_size = 0;
    char*  defs      = static_cast<char*>(SDL_LoadFile(NETHER_TEST_LUA_DEFINITIONS, &defs_size));
    CHECK(defs != nullptr);
    if (!defs) return;

    CHECK(lua::init());
    lua_State* L = lua::state();
    lua_pushlstring(L, defs, defs_size);
    lua_setglobal(L, "defs");
    SDL_free(defs);
    const char* script = R"LUA(
        local text = defs:gsub("\r", "")
        local function block(header)
            local s, e = text:find(header, 1, true)
            if not s then return nil end
            local close = text:find("\n}", e, true)
            return text:sub(e + 1, close)
        end
        local function declared(body)  -- function fields of a block
            local set = {}
            for name, ty in body:gmatch("\n    ([%w_]+): ([^\n]*)") do
                if ty:sub(1, 1) == "(" and ty:sub(1, 2) ~= "((" then set[name] = true end
            end
            return set
        end
        local problems = {}
        local function compare(label, runtime, body)
            if not body then
                table.insert(problems, `no block for {label}`)
                return
            end
            local types = declared(body)
            for f, fn in runtime do
                if type(fn) == "function" and not types[f] then table.insert(problems, `missing: {label}.{f}`) end
            end
            for f in types do
                if type(runtime[f]) ~= "function" then table.insert(problems, `stale: {label}.{f}`) end
            end
        end
        local core = {}
        for k, v in nether do
            if type(v) == "function" then
                core[k] = v
            elseif type(v) == "table" and k ~= "ext" then
                local typename = "Nether" .. k:sub(1, 1):upper() .. k:sub(2)
                compare(`nether.{k}`, v, block(`type {typename} = \{`))
                local decl = block("declare nether: {") or ""
                if not decl:find(`\n    {k}: {typename},`, 1, true) then
                    table.insert(problems, `declare nether lacks {k}: {typename}`)
                end
            end
        end
        compare("nether", core, block("declare nether: {"))
        for _, p in problems do print("  nether.d.luau: " .. p) end
        problem_count = #problems
    )LUA";
    CHECK(lua::run_string(script));
    CHECK(global_number("problem_count") == 0.0);
    lua::shutdown();
}

// A chunk loaded after another sets a global sees later changes to it (Luau would
// otherwise freeze `counter.value` at the chunk's load time: see load_chunk).
NETHER_TEST(globals_are_read_live_across_chunks) {
    CHECK(lua::init());
    CHECK(lua::run_string("counter = { value = 1 } score = 1"));
    CHECK(lua::run_string(R"(
        local before = counter.value
        counter.value = 3
        same_chunk = counter.value
        function read_later() return score, counter.value end
    )"));
    CHECK(lua::run_string("score = 2 counter = { value = 99 } later_score, later_value = read_later()"));
    CHECK(global_number("same_chunk") == 3.0);
    CHECK(global_number("later_score") == 2.0);
    CHECK(global_number("later_value") == 99.0);
    // built-ins still resolve (and stay fast)
    CHECK(lua::run_string("floor_ok = math.floor(2.7) == 2 and 1 or 0"));
    CHECK(global_number("floor_ok") == 1.0);
    lua::shutdown();
}

// nether.physics from scripts: body objects, fields, character movement, on_hit
// callbacks after the tick, destroying inside a callback, queries, errors.
NETHER_TEST(physics_from_lua) {
    CHECK(lua::init());
    CHECK(lua::run_string(R"(
        local p = nether.physics
        hits, leaves, coins = 0, 0, 0
        floor = p.body{ x = 0, y = 400, w = 640, h = 32, tag = "floor" }
        coin = p.body{ x = 140, y = 380, r = 6, sensor = true, tag = "coin" }
        crate = p.body{ x = 500, y = 300, w = 20, h = 20, kind = "physics" }
        player = p.body{ x = 100, y = 376, w = 16, h = 24, kind = "character", tag = "player" }
        player.health = 3                       -- own fields
        player.on_hit = function(other)
            hits += 1
            if other.tag == "coin" then coins += 1; other:destroy() end
        end
        player.on_leave = function() leaves += 1 end
        player.vy = 0                           -- a character's vy is a plain field
        function nether.tick()
            player.vy += 0.5
            player:move(3, player.vy)
            if player.on_ground then player.vy = 0 end
        end
    )"));
    for (int i = 0; i < 60; ++i) CHECK(lua::tick(1.0f / 60.0f));
    CHECK(lua::run_string(R"(
        local p = nether.physics
        on_ground = player.on_ground and 1 or 0
        player_x, player_y = player.x, player.y
        coin_alive = coin.alive and 1 or 0
        crate_y = crate.y
        crate_vy = crate.vy
        health = player.health
        kind_ok = (player.kind == "character" and crate.kind == "physics") and 1 or 0
        touching_floor = player:touching("floor") and player:touching(floor) and 1 or 0
        local hit = p.raycast(300, 0, 300, 1000)  -- straight down onto the floor
        ray_ok = (hit and hit.body == floor) and 1 or 0
        query_count = #p.query_rect(0, 0, 640, 420)
        body_count = p.count()
        str = tostring(player)
        player.x = 50                           -- teleports
        teleported = player.x
        ok_ro, err_ro = pcall(function() player.on_ground = true end)
        ok_move, err_move = pcall(function() floor:move(1, 0) end)
        ok_kind, err_kind = pcall(function() p.body{ kind = "dynamic" } end)
    )"));
    CHECK(global_number("on_ground") == 1.0);
    CHECK(global_number("coins") == 1.0);
    CHECK(global_number("hits") >= 2.0);  // the floor and the coin
    CHECK(global_number("coin_alive") == 0.0);
    CHECK(SDL_fabs(global_number("player_y") - 376.0) < 1.0);
    CHECK(global_number("player_x") > 200.0);
    CHECK(SDL_fabs(global_number("crate_y") - 380.0) < 1.5);  // fell onto the floor
    CHECK(global_number("health") == 3.0);
    CHECK(global_number("kind_ok") == 1.0);
    CHECK(global_number("touching_floor") == 1.0);
    CHECK(global_number("ray_ok") == 1.0);
    CHECK(global_number("query_count") == 3.0);  // floor, crate, player (the coin is gone)
    CHECK(global_number("body_count") == 3.0);
    CHECK(SDL_fabs(global_number("teleported") - 50.0) < 0.01);
    lua_State* L = lua::state();
    lua_getglobal(L, "str");
    CHECK(SDL_strcmp(lua_tostring(L, -1), "<character body \"player\">") == 0);
    lua_pop(L, 1);
    lua_getglobal(L, "err_move");
    CHECK(SDL_strstr(lua_tostring(L, -1), "move() is for characters") != nullptr);
    lua_pop(L, 1);
    lua_getglobal(L, "err_kind");
    CHECK(SDL_strstr(lua_tostring(L, -1), "kind must be") != nullptr);
    lua_pop(L, 1);
    lua_getglobal(L, "ok_ro");
    CHECK(!lua_toboolean(L, -1));
    lua_pop(L, 1);
    // an error inside on_hit is a script error, reported by lua::tick
    CHECK(lua::run_string(R"(
        trap = nether.physics.body{ x = 60, y = 380, w = 10, h = 10, sensor = true, tag = "trap" }
        player.on_hit = function(other) if other == trap then error("boom") end end
        player.x = 55
    )"));
    bool failed = false;
    for (int i = 0; i < 3 && !failed; ++i) failed = !lua::tick(1.0f / 60.0f);
    CHECK(failed);
    CHECK(error_contains("boom"));
    lua::shutdown();
    CHECK(physics::body_count() == 0);  // the VM's bodies go with it
}

// nether.tilemap from scripts: map data as tables, collision bodies that physics
// callbacks, raycasts and queries see like the script's own bodies.
NETHER_TEST(tilemap_from_lua) {
    fs::set_asset_root(NETHER_TEST_DIR);
    CHECK(lua::init());
    CHECK(lua::run_string(R"(
        local t, p = nether.tilemap, nether.physics
        map = t.load("tilemaps/tiled_basic.tmj")
        size_ok = (map.width == 128 and map.height == 96 and map.tile_w == 16 and map.columns == 8 and map.rows == 6) and 1 or 0
        props_ok = (map.properties.music == "theme.ogg" and map.properties.gravity == 0.5) and 1 or 0
        layers_ok = (#map.layers == 5 and map.layers[1].name == "Ground" and map.layers[4].kind == "objects"
                     and map.layers[1].properties.collision == true) and 1 or 0
        local spawn = map:find("spawn")
        spawn_ok = (spawn and spawn.type == "Player" and spawn.shape == "point" and spawn.x == 24) and 1 or 0
        coins = #map:objects_of("Coin")
        coin_value = map:objects_of("Coin")[1].properties.value
        zone_points = #map:find("zone").points
        tile_ok = (map:tile("Solid", 7, 4) == 3 and map:tile("Ground", 0, 5) == 1) and 1 or 0
        solid_ok = map:tile_properties(map:tile("Solid", 5, 3)).solid and 1 or 0
        bodies = map:collide()
        map:show_layer("Deco", false)
        hidden = map:layer_visible("Deco") and 0 or 1
        ok_layer, err_layer = pcall(function() map:draw_layer("Nope") end)
        ok_load, err_load = pcall(function() t.load("tilemaps/missing.tmj") end)

        hits = {}
        player = p.body{ kind = "character", x = 40, y = 0, w = 8, h = 12, tag = "player" }
        player.on_hit = function(other) table.insert(hits, other.tag or "?") end
        local vy = 0
        function nether.tick()
            vy += 0.3
            player:move(0, vy)
            if player.on_ground then vy = 0 end
        end
    )"));
    for (int i = 0; i < 60; ++i) CHECK(lua::tick(1.0f / 60.0f));
    CHECK(lua::run_string(R"(
        local p = nether.physics
        landed = player.on_ground and 1 or 0
        hit_ground = table.find(hits, "ground") and 1 or 0
        local ray = p.raycast(40, 0, 40, 200)       -- straight down onto the platform
        ray_ok = (ray and ray.body.tag == "ground" and ray.body.kind == "static") and 1 or 0
        found = #p.query_rect(0, 76, 128, 20, "ground")   -- the bottom row
        map:destroy()
        after = p.count()                                  -- only the player is left
    )"));
    CHECK(global_number("size_ok") == 1.0);
    CHECK(global_number("props_ok") == 1.0);
    CHECK(global_number("layers_ok") == 1.0);
    CHECK(global_number("spawn_ok") == 1.0);
    CHECK(global_number("coins") == 1.0 && global_number("coin_value") == 5.0);
    CHECK(global_number("zone_points") == 6.0);
    CHECK(global_number("tile_ok") == 1.0 && global_number("solid_ok") == 1.0);
    CHECK(global_number("bodies") == 8.0);
    CHECK(global_number("hidden") == 1.0);
    CHECK(global_number("landed") == 1.0);
    CHECK(global_number("hit_ground") == 1.0);  // on_hit got a body object for a map body
    CHECK(global_number("ray_ok") == 1.0);
    CHECK(global_number("found") >= 1.0);
    CHECK(global_number("after") == 1.0);
    lua_State* L = lua::state();
    lua_getglobal(L, "err_layer");
    CHECK(SDL_strstr(lua_tostring(L, -1), "no layer named \"Nope\"") != nullptr);
    lua_pop(L, 1);
    lua_getglobal(L, "err_load");
    CHECK(SDL_strstr(lua_tostring(L, -1), "cannot read") != nullptr);
    lua_pop(L, 1);
    lua::shutdown();
    fs::set_asset_root(nullptr);
}

// nether.animation from scripts: players advance in lua::update, on_end fires once,
// play() only restarts on a change, errors name the sheet's animations.
NETHER_TEST(animation_from_lua) {
    fs::set_asset_root(NETHER_TEST_DIR);
    CHECK(lua::init());
    CHECK(lua::run_string(R"(
        sheet = nether.animation.load("anim/hero.anim.json")
        info_ok = (sheet.width == 16 and #sheet.animations == 4 and sheet.animations[2] == "jump"
                   and math.abs(sheet:duration("idle") - 0.4) < 1e-6) and 1 or 0
        anim = sheet:player()            -- the first animation: idle
        first = anim.animation
        ended = {}
        anim.on_end = function(name) table.insert(ended, name) end
    )"));
    CHECK(lua::update(0.15f));
    CHECK(lua::run_string("frame_after = anim.frame  anim:play('idle')  still = anim.frame  anim:play('jump')"));
    for (int i = 0; i < 10; ++i) CHECK(lua::update(0.05f));
    CHECK(lua::run_string(R"(
        jump_done = anim.finished and 1 or 0
        ended_count = #ended
        ended_name = ended[1]
        anim.speed = 2
        anim:play("idle", true)
        nether.animation.load("anim/aseprite_array.json"):player("bounce")   -- a dropped player is fine
        ok_name, err_name = pcall(function() anim:play("dance") end)
        ok_load, err_load = pcall(function() nether.animation.load("anim/bad.anim.json") end)
    )"));
    CHECK(lua::update(0.1f));
    CHECK(lua::run_string("fast_frame = anim.frame"));
    CHECK(global_number("info_ok") == 1.0);
    CHECK(global_number("frame_after") == 2.0);   // 0.15 s at 10 fps: the second frame
    CHECK(global_number("still") == 2.0);         // play(current) didn't restart
    CHECK(global_number("jump_done") == 1.0);
    CHECK(global_number("ended_count") == 1.0);   // on_end once
    CHECK(global_number("fast_frame") == 3.0);    // speed 2: 0.1 s = two frames
    lua_State* L = lua::state();
    lua_getglobal(L, "first");
    CHECK(SDL_strcmp(lua_tostring(L, -1), "idle") == 0);
    lua_pop(L, 1);
    lua_getglobal(L, "ended_name");
    CHECK(SDL_strcmp(lua_tostring(L, -1), "jump") == 0);
    lua_pop(L, 1);
    lua_getglobal(L, "err_name");
    CHECK(SDL_strstr(lua_tostring(L, -1), "no animation named \"dance\"") && SDL_strstr(lua_tostring(L, -1), "\"wave\""));
    lua_pop(L, 1);
    lua_getglobal(L, "err_load");
    CHECK(SDL_strstr(lua_tostring(L, -1), "frame 99") != nullptr);
    lua_pop(L, 1);
    lua::shutdown();
    fs::set_asset_root(nullptr);
}

NETHER_TEST(no_leaks_after_shutdown) {
    const i64 before = mem::live_allocations();
    CHECK(lua::init());
    CHECK(lua::run_string("local t = {} for i = 1, 10000 do t[i] = {i, tostring(i)} end"));
    CHECK(mem::live_allocations() > before);
    lua::shutdown();
    CHECK(mem::live_allocations() == before);
}

int main(int, char**) { return nether_test::run_all(); }
