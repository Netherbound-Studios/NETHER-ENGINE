#include "app_internal.h"

#include "audio/audio_internal.h"
#include "core/fs_internal.h"
#include "gfx/gfx_internal.h"
#include "input/input_internal.h"
#include "nova/core/log.h"
#include "nova/core/memory.h"

#include <SDL3/SDL.h>

namespace nova {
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
    bool        game_started = false;  // config.init succeeded, so shutdown must run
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

namespace detail {

void early_init() { fs::detail::mount_defaults(); }

bool app_init(const AppConfig& config) {
    g_app        = {};
    g_app.config = config;

    SDL_SetAppMetadata(config.title, nullptr, nullptr);
#if NOVA_DEBUG
    SDL_SetLogPriorities(SDL_LOG_PRIORITY_DEBUG);
#endif

    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
        NOVA_ERROR("SDL_Init failed: %s", SDL_GetError());
        return false;
    }

    SDL_WindowFlags flags = SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (config.resizable) {
        flags |= SDL_WINDOW_RESIZABLE;
    }
    g_app.window = SDL_CreateWindow(config.title, config.width, config.height, flags);
    if (!g_app.window) {
        NOVA_ERROR("SDL_CreateWindow failed: %s", SDL_GetError());
        return false;
    }

    if (!gfx::detail::init(g_app.window, config.vsync)) {
        return false;
    }
    audio::detail::init(/*open_device=*/true);  // never fatal: runs silently without a device

    g_app.start_ns = SDL_GetTicksNS();
    g_app.last_ns  = g_app.start_ns;

    if (config.init && !config.init(config.user)) {
        NOVA_ERROR("game init failed");
        return false;
    }
    g_app.game_started = true;
    return true;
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
        NOVA_WARN("%lld allocation(s) still live at shutdown", static_cast<long long>(leaks));
    }
    NOVA_INFO("shutdown (%s) after %llu frames", result == SDL_APP_FAILURE ? "failure" : "ok",
              static_cast<unsigned long long>(g_app.frame));
    // SDL_Quit() is called by SDL after this returns.
}

}  // namespace detail
}  // namespace nova
