#include "app_internal.h"

#include "audio/audio_internal.h"
#include "core/fs_internal.h"
#include "gfx/gfx_internal.h"
#include "input/input_internal.h"
#include "nether/core/log.h"
#include "nether/core/memory.h"
#include "nether/core/save.h"
#include "nether/physics/physics.h"
#include "nether/tilemap/tilemap.h"
#include "nether/gfx/animation.h"

#include <SDL3/SDL.h>

namespace nether {
namespace {

// Longest frame we simulate in one step, so a breakpoint or a window drag
// doesn't hand the game a huge dt.
constexpr f32 kMaxDeltaSeconds = 0.25f;

struct AppState {
    AppConfig   config;
    SDL_Window* window       = nullptr;
    u64         start_ns     = 0;
    u64         last_ns      = 0;
    u64         frame        = 0;
    bool        quit         = false;
    bool        failed       = false;  // exit with a failure code
    u64         tick         = 0;
    f64         tick_accumulator = 0.0;
    f32         tick_alpha   = 0.0f;
    bool        game_started = false;  // config.init succeeded, so shutdown must run
    bool        tool_run     = false;  // AppConfig::exit_code: nether_main already finished
};

AppState g_app;

}  // namespace

void request_quit(bool failure) {
    g_app.quit = true;
    g_app.failed = g_app.failed || failure;
}

SDL_Window* window() { return g_app.window; }

f64 time_seconds() { return static_cast<f64>(SDL_GetTicksNS() - g_app.start_ns) / 1e9; }

u64 frame_index() { return g_app.frame; }
u64 tick_index() { return g_app.tick; }
f32 tick_alpha() { return g_app.tick_alpha; }

void set_fullscreen(bool on) {
    if (g_app.window) SDL_SetWindowFullscreen(g_app.window, on);  // borderless desktop-sized
}
bool is_fullscreen() {
    return g_app.window && (SDL_GetWindowFlags(g_app.window) & SDL_WINDOW_FULLSCREEN) != 0;
}
void set_window_min_size(i32 width, i32 height) {
    if (g_app.window) SDL_SetWindowMinimumSize(g_app.window, width, height);
}
void set_window_title(const char* title) {
    if (g_app.window && title) SDL_SetWindowTitle(g_app.window, title);
}
bool set_window_icon(const void* rgba, u32 width, u32 height) {
    if (!g_app.window || !rgba || width == 0 || height == 0) return false;
    SDL_Surface* surface = SDL_CreateSurfaceFrom(static_cast<int>(width), static_cast<int>(height), SDL_PIXELFORMAT_RGBA32,
                                                 const_cast<void*>(rgba), static_cast<int>(width * 4));
    if (!surface) return false;
    const bool ok = SDL_SetWindowIcon(g_app.window, surface);  // copies the pixels
    SDL_DestroySurface(surface);
    return ok;
}
Vec2 window_size() {
    int w = 0, h = 0;
    if (g_app.window) SDL_GetWindowSizeInPixels(g_app.window, &w, &h);
    return {static_cast<f32>(w), static_cast<f32>(h)};
}

namespace detail {

void early_init() { fs::detail::mount_defaults(); }

SDL_AppResult app_init(const AppConfig& config) {
    g_app        = {};
    g_app.config = config;
    if (config.exit_code >= 0) {  // a command-line tool run: no window, no shutdown log
        g_app.tool_run = true;
        return config.exit_code == 0 ? SDL_APP_SUCCESS : SDL_APP_FAILURE;
    }

    SDL_SetAppMetadata(config.title, nullptr, nullptr);
    save::set_identity(config.organization, config.identity ? config.identity : config.title);
#if NETHER_DEBUG
    SDL_SetLogPriorities(SDL_LOG_PRIORITY_DEBUG);
#endif

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        NETHER_ERROR("SDL_Init failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (config.resizable) {
        flags |= SDL_WINDOW_RESIZABLE;
    }
    g_app.window = SDL_CreateWindow(config.title, config.width, config.height, flags);
    if (!g_app.window) {
        NETHER_ERROR("SDL_CreateWindow failed: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }

    if (!gfx::detail::init(g_app.window, config.vsync)) {
        return SDL_APP_FAILURE;
    }
    audio::detail::init(/*open_device=*/true);  // never fatal: runs silently without a device

    g_app.start_ns = SDL_GetTicksNS();
    g_app.last_ns  = g_app.start_ns;

    if (config.init && !config.init(config.user)) {
        NETHER_ERROR("game init failed");
        return SDL_APP_FAILURE;
    }
    g_app.game_started = true;
    return SDL_APP_CONTINUE;
}

SDL_AppResult app_iterate() {
    if (g_app.quit) {
        return g_app.failed ? SDL_APP_FAILURE : SDL_APP_SUCCESS;
    }

    const u64 now = SDL_GetTicksNS();
    f32       dt  = static_cast<f32>(static_cast<f64>(now - g_app.last_ns) / 1e9);
    g_app.last_ns = now;
    if (dt > kMaxDeltaSeconds) {
        dt = kMaxDeltaSeconds;
    }

    const AppConfig& cfg = g_app.config;

    input::detail::begin_frame();
    if (cfg.update) {
        cfg.update(cfg.user, dt);
    }

    // Fixed timestep: the simulation advances in whole 1/fixed_hz steps whatever
    // the display refresh rate. dt is already clamped, so a stall can't spiral.
    if (cfg.fixed_update) {
        const f64 step = 1.0 / static_cast<f64>(cfg.fixed_hz > 0.0f ? cfg.fixed_hz : 60.0f);
        g_app.tick_accumulator += static_cast<f64>(dt);
        while (g_app.tick_accumulator >= step && !g_app.quit) {
            input::detail::begin_tick();
            cfg.fixed_update(cfg.user);
            input::detail::end_tick();
            g_app.tick_accumulator -= step;
            ++g_app.tick;
        }
        g_app.tick_alpha = static_cast<f32>(g_app.tick_accumulator / step);
    }

    gfx::Frame frame;
    if (!gfx::detail::begin_frame(frame)) {
        return SDL_APP_FAILURE;
    }
    if (cfg.render) {
        cfg.render(cfg.user, frame);
    }
    gfx::detail::end_frame(frame);
    input::detail::end_frame();
    audio::detail::update();

    ++g_app.frame;
    if (g_app.quit) return g_app.failed ? SDL_APP_FAILURE : SDL_APP_SUCCESS;
    return SDL_APP_CONTINUE;
}

SDL_AppResult app_event(const SDL_Event& event) {
    if (event.type == SDL_EVENT_QUIT) {
        g_app.quit = true;
    }
    input::detail::handle_event(event);
    if (g_app.config.event) {
        g_app.config.event(g_app.config.user, event);
    }
    if (g_app.quit) return g_app.failed ? SDL_APP_FAILURE : SDL_APP_SUCCESS;
    return SDL_APP_CONTINUE;
}

void app_quit(SDL_AppResult result) {
    // Runs even when app_init failed partway, so every step checks its own state.
    if (g_app.game_started && g_app.config.shutdown) {
        g_app.config.shutdown(g_app.config.user);
    }
    animation::detail::shutdown();
    tilemap::detail::shutdown();  // before physics: maps own collision bodies
    physics::detail::shutdown();
    audio::detail::shutdown();
    input::detail::shutdown();
    gfx::detail::shutdown();
    if (g_app.window) {
        SDL_DestroyWindow(g_app.window);
        g_app.window = nullptr;
    }
    fs::detail::shutdown();

    const i64 leaks = mem::live_allocations();
    if (leaks != 0) {
        NETHER_WARN("%lld allocation(s) still live at shutdown", static_cast<long long>(leaks));
    }
    if (!g_app.tool_run) NETHER_INFO("shutdown (%s) after %llu frames", result == SDL_APP_FAILURE ? "failure" : "ok",
              static_cast<unsigned long long>(g_app.frame));
    // SDL_Quit() is called by SDL after this returns.
}

}  // namespace detail
}  // namespace nether
