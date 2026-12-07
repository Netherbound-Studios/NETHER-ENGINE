// nether: the generic runtime for games written entirely in Lua (Luau).
//
//   nether.exe <game folder> [--frames N]
//   nether.exe new | package | --help     (tools.cpp; nether.exe only, not nether_player)
//
// A game folder contains main.luau (required) and conf.luau (optional window
// settings), plus any assets. Without a folder argument, the runtime looks for
// a "game" folder next to the executable, then for "assets".
//
// nether.update(dt) runs once per frame; nether.tick() at a fixed rate (conf tick_rate,
// default 60/s) for deterministic gameplay; nether.draw() renders.
//
// Native extensions listed in nether_add_lua_game(... EXTENSIONS ...) start before
// the scripts and appear to them as nether.ext.<name> (see nether/lua/extension.h).
//
// Dev conveniences: F5 reloads all scripts; a script error shows an error
// screen instead of closing the game. With --frames N, the runtime quits after
// N frames and exits with a failure code if a script error happened (for CI).

#include "nether/lua/extension.h"
#include "nether/lua/lua.h"
#include "nether/nether.h"

#include <SDL3/SDL_filesystem.h>

#if NETHER_RUNTIME_TOOLS  // nether.exe only: nether new / package / --help (tools.cpp)
#include "tools.h"
#endif

using namespace nether;

// Generated per game by nether_link_extensions(): registers its native extensions.
void nether_register_extensions();

namespace {

struct Runtime {
    lua::GameConfig config;
    bool            failed       = false;
    u64             frames_limit = 0;
    char            root[1024]   = {};
};

Runtime g_rt;

bool start_scripts() {
    g_rt.failed = !lua::init() || !lua::run_file("main.luau") || !lua::call("init");
    return !g_rt.failed;
}

void stop_scripts() {
    if (lua::initialized() && !g_rt.failed) lua::call("shutdown");
    lua::shutdown();
}

// conf.luau's icon (a PNG) on the window; `nether package` also makes it the exe's icon.
void apply_window_icon() {
    if (!g_rt.config.icon[0]) return;
    Array<u8> file, rgba;
    u32       w = 0, h = 0;
    if (!fs::read_asset(g_rt.config.icon, file) || !gfx::decode_image(file.data(), file.size(), rgba, w, h)) {
        NETHER_WARN("conf.luau: cannot load icon '%s'", g_rt.config.icon);
        return;
    }
    set_window_icon(rgba.data(), w, h);
}

bool on_init(void*) {
    if (g_rt.config.min_width > 0 && g_rt.config.min_height > 0) {
        set_window_min_size(g_rt.config.min_width, g_rt.config.min_height);
    }
    apply_window_icon();
    lua::extensions_init();  // before the scripts, so nether.ext is filled in
    start_scripts();         // errors show on the error screen
    return true;
}

void on_update(void*, f32 dt) {
    if (input::key_pressed(input::Key::F5)) {
        NETHER_INFO("reloading scripts");
        stop_scripts();
        lua::clear_error();
        start_scripts();
    }
    lua::extensions_update(dt);
    if (!g_rt.failed && !lua::update(dt)) g_rt.failed = true;

    if (g_rt.frames_limit && nether::frame_index() + 1 >= g_rt.frames_limit) {
        request_quit(g_rt.failed);
    }
}

// Fixed-rate simulation step: nether.tick() runs config.tick_rate times per
// second (60 by default) whatever the display refresh rate.
void on_tick(void*) {
    if (!g_rt.failed && !lua::tick(1.0f / g_rt.config.tick_rate)) g_rt.failed = true;
}

void draw_error_screen() {
    const Vec2 size = draw::target_size();
    draw::rect({0, 0, size.x, size.y}, gfx::rgba(0x1a0c10ff));
    draw::text("Script error", {24, 20}, gfx::rgba(0xff6070ff), 2.0f);
    draw::text(lua::last_error(), {24, 64}, gfx::rgba(0xe8e0e0ff));
    draw::text("Fix the script and press F5 to reload.", {24, size.y - 36}, gfx::rgba(0xa09090ff));
}

void on_render(void*, gfx::Frame& frame) {
    if (!g_rt.failed && !lua::draw_frame(frame)) g_rt.failed = true;
    if (g_rt.failed) {
        draw::begin(frame, {.clear = true, .clear_color = gfx::kBlack});
        draw_error_screen();
        draw::end();
    }
}

void on_shutdown(void*) {
    stop_scripts();
    lua::extensions_shutdown();
}

bool file_exists(const char* path) {
    SDL_PathInfo info;
    return SDL_GetPathInfo(path, &info) && info.type == SDL_PATHTYPE_FILE;
}

// Picks where the game comes from:
//  1. a folder given on the command line (development)
//  2. the mounted sources: data.pak next to the exe (shipped games) or "assets/"
//  3. a "game" folder next to the exe
bool choose_game_folder(const char* arg) {
    char candidate[1024];
    if (arg) {
        const usize len = SDL_strlen(arg);
        const bool  sep = len > 0 && (arg[len - 1] == '/' || arg[len - 1] == '\\');
        SDL_snprintf(g_rt.root, sizeof(g_rt.root), "%s%s", arg, sep ? "" : "/");
        SDL_snprintf(candidate, sizeof(candidate), "%smain.luau", g_rt.root);
        if (!file_exists(candidate)) {
            NETHER_ERROR("no main.luau in '%s'. Usage: nether <game folder> [--frames N]; nether --help for more", g_rt.root);
            return false;
        }
        fs::unmount_all();  // an explicit folder replaces any data.pak/mods next to the exe
        fs::set_asset_root(g_rt.root);
        lua::set_dev_root(g_rt.root);  // dev tools may write into the source folder
        return true;
    }
    if (fs::asset_exists("main.luau")) return true;

    SDL_snprintf(g_rt.root, sizeof(g_rt.root), "%sgame/", SDL_GetBasePath());
    SDL_snprintf(candidate, sizeof(candidate), "%smain.luau", g_rt.root);
    if (!file_exists(candidate)) {
        NETHER_ERROR("no game found (data.pak, assets/ or game/). Usage: nether <game folder> [--frames N]; nether --help for more");
        return false;
    }
    fs::set_asset_root(g_rt.root);
    return true;
}

}  // namespace

AppConfig nether_main(int argc, char** argv) {
#if NETHER_RUNTIME_TOOLS
    if (argc >= 2 && SDL_strcmp(argv[1], "animate") == 0) {  // a tool with a window
        AppConfig cfg;
        animate_config(argc, argv, cfg);
        return cfg;
    }
    const int tool_result = run_tool(argc, argv);
    if (tool_result >= 0) {
        AppConfig cfg;
        cfg.exit_code = tool_result;
        return cfg;
    }
#endif
    const char* folder = nullptr;
    for (int i = 1; i < argc; ++i) {
        if (SDL_strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
            g_rt.frames_limit = SDL_strtoull(argv[++i], nullptr, 10);
        } else if (argv[i][0] != '-') {
            folder = argv[i];
        }
    }

    nether_register_extensions();

    AppConfig cfg;
    if (!choose_game_folder(folder)) {
        cfg.exit_code = 1;  // nothing to run: exit without opening a window
        return cfg;
    }
    if (fs::asset_exists("conf.luau")) lua::load_config("conf.luau", g_rt.config);

    cfg.title     = g_rt.config.title;
    cfg.width     = g_rt.config.width;
    cfg.height    = g_rt.config.height;
    cfg.resizable = g_rt.config.resizable;
    cfg.vsync     = g_rt.config.vsync;
    cfg.init      = on_init;
    cfg.update    = on_update;
    cfg.fixed_update = on_tick;
    cfg.fixed_hz  = g_rt.config.tick_rate;
    cfg.organization = g_rt.config.organization;
    cfg.identity  = g_rt.config.identity[0] ? g_rt.config.identity : nullptr;
    cfg.render    = on_render;
    cfg.shutdown  = on_shutdown;
    return cfg;
}
