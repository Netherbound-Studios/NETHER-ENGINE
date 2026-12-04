// Sandbox: the engine's test bed. Opens a window and cycles the clear color.
// Escape quits.

#include <nova/nova.h>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_stdinc.h>

using namespace nova;

namespace {

struct Sandbox {
    u64 quit_after_frames = 0;  // --frames N: quit after N frames (smoke tests)
    f32 time      = 0.0f;
    f32 fps_timer = 0.0f;
    u32 fps_count = 0;
};

Sandbox g_sandbox;

bool init(void*) {
    NOVA_INFO("sandbox: init (backend %s)", gfx::backend_name());
    return true;
}

void update(void* user, f32 dt) {
    auto& s = *static_cast<Sandbox*>(user);
    s.time += dt;

    s.fps_timer += dt;
    ++s.fps_count;
    if (s.fps_timer >= 1.0f) {
        NOVA_TRACE("fps: %u", s.fps_count);
        s.fps_timer = 0.0f;
        s.fps_count = 0;
    }

    if (s.quit_after_frames != 0 && frame_index() + 1 >= s.quit_after_frames) {
        request_quit();
    }
}

void render(void* user, gfx::Frame& frame) {
    const auto& s = *static_cast<Sandbox*>(user);
    const f32   t = s.time * 0.5f;
    gfx::clear(frame, {0.10f + 0.10f * SDL_sinf(t),
                       0.12f + 0.10f * SDL_sinf(t + 2.1f),
                       0.20f + 0.10f * SDL_sinf(t + 4.2f),
                       1.0f});
}

void event(void*, const SDL_Event& e) {
    if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE) {
        request_quit();
    }
}

void shutdown(void*) { NOVA_INFO("sandbox: shutdown"); }

}  // namespace

AppConfig nova_main(int argc, char** argv) {
    for (int i = 1; i + 1 < argc; ++i) {
        if (SDL_strcmp(argv[i], "--frames") == 0) {
            g_sandbox.quit_after_frames = SDL_strtoull(argv[i + 1], nullptr, 10);
        }
    }

    AppConfig cfg;
    cfg.title    = "NOVA Sandbox";
    cfg.user     = &g_sandbox;
    cfg.init     = init;
    cfg.update   = update;
    cfg.render   = render;
    cfg.event    = event;
    cfg.shutdown = shutdown;
    return cfg;
}
