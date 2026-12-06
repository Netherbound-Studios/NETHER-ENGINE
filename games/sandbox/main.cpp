// Sandbox: the engine's test bed.
//
//   Move  (WASD / arrows / left stick / d-pad)   fly the ship; the camera follows
//   Pulse (Space / left click / South button)    push nearby stars away, flash, rumble
//   Zoom  (mouse wheel / shoulder buttons)
//   Mute  (M / Y-Triangle button)
//   Quit  (Escape / Back button)
//   --frames N on the command line quits after N frames (smoke tests).

#include <nether/nether.h>

#include <SDL3/SDL_stdinc.h>

using namespace nether;

namespace {

constexpr int   kStars      = 400;
constexpr f32   kWorldHalf  = 480.0f;
constexpr f32   kTile       = 32.0f;
constexpr f32   kShipSpeed  = 220.0f;
constexpr f32   kPulseRange = 160.0f;

struct Actions {
    input::Action move_left, move_right, move_up, move_down;
    input::Action pulse, zoom_in, zoom_out, mute, quit;
};

struct Star {
    Vec2       position;
    Vec2       velocity;
    f32        rotation;
    f32        spin;
    gfx::Color color;
};

struct Sandbox {
    u64            quit_after_frames = 0;
    Actions        act               = {};
    gfx::Texture   ship              = {};
    audio::Sound   pulse_sound       = {};
    audio::Sound   hum_sound         = {};
    audio::Voice   engine_voice      = {};
    bool           muted             = false;
    Vec2           player            = {};
    f32            player_angle      = 0.0f;
    draw::Camera2D camera            = {{}, 3.0f, 0.0f};
    Star           stars[kStars]     = {};
    f32            flash             = 0.0f;
    f32            fps_timer         = 0.0f;
    u32            fps_count         = 0;
    u32            fps_shown         = 0;
};

Sandbox g_sandbox;

f32 random_range(f32 lo, f32 hi) { return lo + (hi - lo) * SDL_randf(); }

void bind_actions(Actions& a) {
    using input::GamepadAxis;
    using input::GamepadButton;
    using input::Key;

    a.move_left  = input::action("move_left");
    a.move_right = input::action("move_right");
    a.move_up    = input::action("move_up");
    a.move_down  = input::action("move_down");
    a.pulse      = input::action("pulse");
    a.zoom_in    = input::action("zoom_in");
    a.zoom_out   = input::action("zoom_out");
    a.mute       = input::action("mute");
    a.quit       = input::action("quit");

    input::bind(a.mute, Key::M);
    input::bind(a.mute, GamepadButton::North);

    input::bind(a.move_left, Key::A);
    input::bind(a.move_left, Key::Left);
    input::bind(a.move_left, GamepadButton::DpadLeft);
    input::bind(a.move_left, GamepadAxis::LeftX, -1.0f);

    input::bind(a.move_right, Key::D);
    input::bind(a.move_right, Key::Right);
    input::bind(a.move_right, GamepadButton::DpadRight);
    input::bind(a.move_right, GamepadAxis::LeftX, +1.0f);

    input::bind(a.move_up, Key::W);
    input::bind(a.move_up, Key::Up);
    input::bind(a.move_up, GamepadButton::DpadUp);
    input::bind(a.move_up, GamepadAxis::LeftY, -1.0f);  // stick up is negative

    input::bind(a.move_down, Key::S);
    input::bind(a.move_down, Key::Down);
    input::bind(a.move_down, GamepadButton::DpadDown);
    input::bind(a.move_down, GamepadAxis::LeftY, +1.0f);

    input::bind(a.pulse, Key::Space);
    input::bind(a.pulse, input::MouseButton::Left);
    input::bind(a.pulse, GamepadButton::South);

    input::bind(a.zoom_in, GamepadButton::RightShoulder);
    input::bind(a.zoom_in, Key::Equals);
    input::bind(a.zoom_out, GamepadButton::LeftShoulder);
    input::bind(a.zoom_out, Key::Minus);

    input::bind(a.quit, Key::Escape);
    input::bind(a.quit, GamepadButton::Back);
}

bool init(void* user) {
    auto& s = *static_cast<Sandbox*>(user);
    bind_actions(s.act);

    s.ship = gfx::load_texture("ship.png", gfx::Filter::Nearest);
    if (!gfx::texture_valid(s.ship)) return false;

    s.pulse_sound = audio::load_sound("pulse.wav");
    s.hum_sound   = audio::load_sound("hum.wav");
    // Ambient drone, plus the same hum pitched up as the ship's engine (silent until moving).
    audio::play(s.hum_sound, {.volume = 0.25f, .loop = true, .bus = audio::Bus::Ambient, .fade_in = 2.0f});
    s.engine_voice = audio::play(s.hum_sound, {.volume = 0.0f, .pitch = 2.0f, .loop = true});

    for (Star& star : s.stars) {
        star.position = {random_range(-kWorldHalf, kWorldHalf), random_range(-kWorldHalf, kWorldHalf)};
        star.velocity = {random_range(-30, 30), random_range(-30, 30)};
        star.rotation = random_range(0, 2 * kPi);
        star.spin     = random_range(-2, 2);
        star.color    = {random_range(0.5f, 1.0f), random_range(0.5f, 1.0f), random_range(0.5f, 1.0f), 0.8f};
    }

    NETHER_INFO("sandbox: init (backend %s)", gfx::backend_name());
    return true;
}

void update(void* user, f32 dt) {
    auto& s = *static_cast<Sandbox*>(user);

    if (input::action_pressed(s.act.quit)) request_quit();

    // Ship movement: normalize so diagonals aren't faster.
    Vec2 move = {input::action_axis(s.act.move_left, s.act.move_right),
                 input::action_axis(s.act.move_up, s.act.move_down)};
    if (const f32 len = length(move); len > 1.0f) move = move / len;
    s.player += move * (kShipSpeed * dt);
    s.player.x = clamp(s.player.x, -kWorldHalf, kWorldHalf);
    s.player.y = clamp(s.player.y, -kWorldHalf, kWorldHalf);
    if (length(move) > 0.1f) s.player_angle = SDL_atan2f(move.x, -move.y);  // sprite faces up

    // Engine sound follows the throttle.
    const f32 throttle = length(move);
    audio::set_volume(s.engine_voice, throttle * 0.35f);
    audio::set_pitch(s.engine_voice, 1.6f + throttle * 0.8f);

    if (input::action_pressed(s.act.mute)) {
        s.muted = !s.muted;
        audio::set_master_volume(s.muted ? 0.0f : 1.0f);
    }

    // Camera: follow smoothly, zoom with wheel / shoulders.
    s.camera.position += (s.player - s.camera.position) * clamp(dt * 6.0f, 0.0f, 1.0f);
    f32 zoom_steps = input::mouse_wheel();
    if (input::action_down(s.act.zoom_in)) zoom_steps += dt * 4.0f;
    if (input::action_down(s.act.zoom_out)) zoom_steps -= dt * 4.0f;
    s.camera.zoom = clamp(s.camera.zoom * SDL_powf(1.15f, zoom_steps), 1.0f, 8.0f);

    // Pulse: push nearby stars away.
    if (input::action_pressed(s.act.pulse)) {
        s.flash = 1.0f;
        input::gamepad_rumble(input::kAnyPlayer, 0.4f, 0.8f, 150);
        audio::play(s.pulse_sound, {.volume = 0.8f, .pitch = random_range(0.9f, 1.1f)});
        for (Star& star : s.stars) {
            const Vec2 d    = star.position - s.player;
            const f32  dist = length(d);
            if (dist > 0.0f && dist < kPulseRange) {
                star.velocity += d * ((kPulseRange - dist) * 4.0f / dist);
                star.spin *= 4.0f;
            }
        }
    }
    s.flash = clamp(s.flash - dt * 3.0f, 0.0f, 1.0f);

    // Stars drift, bounce off the world edge and slow down.
    for (Star& star : s.stars) {
        star.position += star.velocity * dt;
        if (star.position.x < -kWorldHalf || star.position.x > kWorldHalf) star.velocity.x = -star.velocity.x;
        if (star.position.y < -kWorldHalf || star.position.y > kWorldHalf) star.velocity.y = -star.velocity.y;
        star.position.x = clamp(star.position.x, -kWorldHalf, kWorldHalf);
        star.position.y = clamp(star.position.y, -kWorldHalf, kWorldHalf);
        // Friction after a pulse, but never slower than a gentle drift.
        star.velocity   = star.velocity * (1.0f - clamp(dt * 0.8f, 0.0f, 1.0f));
        const f32 speed = length(star.velocity);
        if (speed > 0.0f && speed < 15.0f) star.velocity = star.velocity * (15.0f / speed);
        star.rotation += star.spin * dt;
        star.spin = lerp(star.spin, clamp(star.spin, -2.0f, 2.0f), clamp(dt, 0.0f, 1.0f));
    }

    s.fps_timer += dt;
    ++s.fps_count;
    if (s.fps_timer >= 1.0f) {
        const draw::Stats st = draw::last_stats();
        NETHER_TRACE("fps: %u | draw calls %u, vertices %u", s.fps_count, st.draw_calls, st.vertices);
        s.fps_shown = s.fps_count;
        s.fps_timer = 0.0f;
        s.fps_count = 0;
    }

    if (s.quit_after_frames != 0 && frame_index() + 1 >= s.quit_after_frames) request_quit();
}

void render(void* user, gfx::Frame& frame) {
    const auto& s = *static_cast<Sandbox*>(user);

    draw::Pass pass;
    pass.clear       = true;
    pass.clear_color = gfx::rgba(0x0b0e1aff);
    draw::begin(frame, pass);

    // ---- world ----
    draw::set_camera(s.camera);

    const gfx::Color tile_a = gfx::rgba(0x141a2eff);
    const gfx::Color tile_b = gfx::rgba(0x111628ff);
    int              row    = 0;
    for (f32 y = -kWorldHalf; y < kWorldHalf; y += kTile, ++row) {
        int col = 0;
        for (f32 x = -kWorldHalf; x < kWorldHalf; x += kTile, ++col) {
            draw::rect({x, y, kTile, kTile}, ((row + col) & 1) ? tile_a : tile_b);
        }
    }
    draw::rect_outline({-kWorldHalf, -kWorldHalf, kWorldHalf * 2, kWorldHalf * 2}, 2.0f, gfx::rgba(0x3a4a80ff));

    for (const Star& star : s.stars) {
        draw::sprite({.texture  = s.ship,
                      .position = star.position,
                      .size     = {8, 8},
                      .origin   = {0.5f, 0.5f},
                      .rotation = star.rotation,
                      .color    = star.color});
    }

    if (s.flash > 0.0f) {
        draw::circle(s.player, kPulseRange * (1.0f - s.flash), {0.6f, 0.8f, 1.0f, 0.25f * s.flash}, 48);
    }
    draw::sprite({.texture  = s.ship,
                  .position = s.player,
                  .size     = {16, 16},
                  .origin   = {0.5f, 0.5f},
                  .rotation = s.player_angle});

    // Mouse crosshair in world space.
    const Vec2 mouse = draw::screen_to_world(s.camera, input::mouse_position());
    draw::line(mouse - Vec2{4, 0}, mouse + Vec2{4, 0}, 1.0f, gfx::rgba(0xffffffaa));
    draw::line(mouse - Vec2{0, 4}, mouse + Vec2{0, 4}, 1.0f, gfx::rgba(0xffffffaa));

    // ---- HUD ----
    draw::set_screen_space();
    const f32 w = static_cast<f32>(frame.width);
    const f32 h = static_cast<f32>(frame.height);

    draw::text("NETHER SANDBOX", {16, 14}, gfx::rgba(0x5ab4f0ff), 2.0f);
    draw::rect({16, 48, 220, 6}, gfx::rgba(0x00000088));
    draw::rect({17, 49, 218 * (1.0f - s.flash), 4}, gfx::rgba(0x5ab4f0ff));

    const draw::Stats st = draw::last_stats();
    draw::textf({16, 62}, gfx::rgba(0xc8d0e0ff), "%u fps | %u draw calls | %u vertices", s.fps_shown, st.draw_calls,
                st.vertices);
    draw::textf({16, 78}, gfx::rgba(0xc8d0e0ff), "zoom %.1fx | audio %s%s", static_cast<double>(s.camera.zoom),
                audio::device_open() ? "on" : "off (no device)", s.muted ? " (muted)" : "");

    if (input::gamepad_count() > 0) {
        const char* pad = input::gamepad_name(0);
        const Vec2  sz  = gfx::measure_text(gfx::default_font(), pad);
        draw::circle({w - sz.x - 32, 22}, 5, gfx::kGreen);
        draw::text(pad, {w - sz.x - 20, 15}, gfx::rgba(0xc8d0e0ff));
    }

    const char* help = "WASD/stick: fly   Space/A: pulse   Wheel/LB/RB: zoom   M/Y: mute   Esc: quit";
    const Vec2  hs   = gfx::measure_text(gfx::default_font(), help);
    draw::rect({(w - hs.x) * 0.5f - 8, h - hs.y - 20, hs.x + 16, hs.y + 8}, gfx::rgba(0x00000099));
    draw::text(help, {(w - hs.x) * 0.5f, h - hs.y - 16}, gfx::rgba(0xffffffcc));

    draw::end();
}

void shutdown(void* user) {
    auto& s = *static_cast<Sandbox*>(user);
    gfx::destroy_texture(s.ship);
    audio::destroy_sound(s.pulse_sound);
    audio::destroy_sound(s.hum_sound);
    NETHER_INFO("sandbox: shutdown");
}

}  // namespace

AppConfig nether_main(int argc, char** argv) {
    for (int i = 1; i + 1 < argc; ++i) {
        if (SDL_strcmp(argv[i], "--frames") == 0) {
            g_sandbox.quit_after_frames = SDL_strtoull(argv[i + 1], nullptr, 10);
        }
    }

    AppConfig cfg;
    cfg.title    = "NETHER Sandbox";
    cfg.user     = &g_sandbox;
    cfg.init     = init;
    cfg.update   = update;
    cfg.render   = render;
    cfg.shutdown = shutdown;
    return cfg;
}
