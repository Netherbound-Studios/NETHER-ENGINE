// Input system tests: feed synthetic SDL events through the engine's input
// layer and check device and action state across frames. No window needed.

#include "input/input_internal.h"
#include "test.h"

#include <SDL3/SDL_events.h>

using namespace nether;
using namespace nether::input;

namespace {

void key_event(Key key, bool down, bool repeat = false) {
    SDL_Event e     = {};
    e.type          = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    e.key.scancode  = static_cast<SDL_Scancode>(key);
    e.key.down      = down;
    e.key.repeat    = repeat;
    detail::handle_event(e);
}

void mouse_button_event(MouseButton button, bool down) {
    SDL_Event e     = {};
    e.type          = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.button = static_cast<Uint8>(button);
    e.button.down   = down;
    detail::handle_event(e);
}

void mouse_motion_event(f32 x, f32 y, f32 dx, f32 dy) {
    SDL_Event e   = {};
    e.type        = SDL_EVENT_MOUSE_MOTION;
    e.motion.x    = x;
    e.motion.y    = y;
    e.motion.xrel = dx;
    e.motion.yrel = dy;
    detail::handle_event(e);
}

void mouse_wheel_event(f32 y) {
    SDL_Event e       = {};
    e.type            = SDL_EVENT_MOUSE_WHEEL;
    e.wheel.y         = y;
    e.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
    detail::handle_event(e);
}

// Runs one frame boundary: whatever events were sent become this frame's state.
// `body` sees the state the way a game's update() would.
template <typename Body>
void frame(Body body) {
    detail::begin_frame();
    body();
    detail::end_frame();
}

void reset() { detail::shutdown(); }

}  // namespace

NETHER_TEST(key_press_hold_release) {
    reset();
    key_event(Key::Space, true);
    frame([] {
        CHECK(key_down(Key::Space));
        CHECK(key_pressed(Key::Space));
        CHECK(!key_released(Key::Space));
    });
    frame([] {
        CHECK(key_down(Key::Space));
        CHECK(!key_pressed(Key::Space));  // pressed only lasts one frame
    });
    key_event(Key::Space, false);
    frame([] {
        CHECK(!key_down(Key::Space));
        CHECK(key_released(Key::Space));
    });
    frame([] { CHECK(!key_released(Key::Space)); });
}

NETHER_TEST(key_repeat_is_ignored) {
    reset();
    key_event(Key::A, true);
    frame([] { CHECK(key_pressed(Key::A)); });
    key_event(Key::A, true, /*repeat=*/true);
    frame([] {
        CHECK(key_down(Key::A));
        CHECK(!key_pressed(Key::A));
    });
}

NETHER_TEST(sub_frame_tap_is_not_lost) {
    reset();
    key_event(Key::J, true);
    key_event(Key::J, false);  // down and up before the next frame
    frame([] {
        CHECK(!key_down(Key::J));
        CHECK(key_pressed(Key::J));
        CHECK(key_released(Key::J));
    });
}

NETHER_TEST(mouse_buttons_motion_wheel) {
    reset();
    mouse_button_event(MouseButton::Right, true);
    mouse_motion_event(100.0f, 50.0f, 3.0f, -2.0f);
    mouse_motion_event(104.0f, 49.0f, 4.0f, -1.0f);
    mouse_wheel_event(1.0f);
    frame([] {
        CHECK(mouse_down(MouseButton::Right));
        CHECK(mouse_pressed(MouseButton::Right));
        CHECK(!mouse_down(MouseButton::Left));
        CHECK(mouse_position().x == 104.0f && mouse_position().y == 49.0f);
        CHECK(mouse_delta().x == 7.0f && mouse_delta().y == -3.0f);  // accumulated
        CHECK(mouse_wheel() == 1.0f);
    });
    frame([] {
        CHECK(mouse_delta().x == 0.0f && mouse_delta().y == 0.0f);  // reset per frame
        CHECK(mouse_wheel() == 0.0f);
        CHECK(mouse_position().x == 104.0f);  // position persists
    });
}

NETHER_TEST(action_create_find_and_limits) {
    reset();
    const Action jump = action("jump");
    CHECK(jump != kInvalidAction);
    CHECK(action("jump") == jump);  // find-or-create returns the same handle
    CHECK(find_action("jump") == jump);
    CHECK(find_action("missing") == kInvalidAction);
    CHECK(SDL_strcmp(action_name(jump), "jump") == 0);
    CHECK(action("") == kInvalidAction);
    CHECK(action("this_name_is_definitely_longer_than_thirty_one_bytes") == kInvalidAction);
    CHECK(!bind(kInvalidAction, Key::Space));
    CHECK(!action_down(kInvalidAction));
    CHECK(!action_down(jump, 99));  // out-of-range player
}

NETHER_TEST(action_from_multiple_keys) {
    reset();
    const Action jump = action("jump");
    bind(jump, Key::Space);
    bind(jump, Key::W);
    bind(jump, Key::Space);  // duplicate is ignored

    key_event(Key::Space, true);
    frame([&] {
        CHECK(action_down(jump));
        CHECK(action_pressed(jump));
        CHECK(action_value(jump) == 1.0f);
    });
    // Second key while the first is held: no new press edge.
    key_event(Key::W, true);
    frame([&] { CHECK(action_down(jump) && !action_pressed(jump)); });
    // Release one key: still held by the other.
    key_event(Key::Space, false);
    frame([&] { CHECK(action_down(jump) && !action_released(jump)); });
    key_event(Key::W, false);
    frame([&] {
        CHECK(!action_down(jump));
        CHECK(action_released(jump));
    });
}

NETHER_TEST(action_sub_frame_tap) {
    reset();
    const Action fire = action("fire");
    bind(fire, MouseButton::Left);
    mouse_button_event(MouseButton::Left, true);
    mouse_button_event(MouseButton::Left, false);
    frame([&] {
        CHECK(action_pressed(fire));
        CHECK(action_released(fire));
        CHECK(!action_down(fire));
    });
    frame([&] { CHECK(!action_pressed(fire) && !action_released(fire)); });
}

NETHER_TEST(keyboard_counts_for_player_zero_only) {
    reset();
    const Action jump = action("jump");
    bind(jump, Key::Space);
    key_event(Key::Space, true);
    frame([&] {
        CHECK(action_down(jump, kAnyPlayer));
        CHECK(action_down(jump, 0));
        CHECK(!action_down(jump, 1));
    });
}

NETHER_TEST(action_axis_and_clear_bindings) {
    reset();
    const Action left  = action("left");
    const Action right = action("right");
    bind(left, Key::A);
    bind(right, Key::D);

    key_event(Key::D, true);
    frame([&] { CHECK(action_axis(left, right) == 1.0f); });
    key_event(Key::A, true);
    frame([&] { CHECK(action_axis(left, right) == 0.0f); });  // both held cancel out
    key_event(Key::D, false);
    frame([&] { CHECK(action_axis(left, right) == -1.0f); });

    clear_bindings(left);
    frame([&] { CHECK(action_axis(left, right) == 0.0f); });
}

NETHER_TEST(action_binding_limit) {
    reset();
    const Action a = action("many");
    const Key keys[] = {Key::A, Key::B, Key::C, Key::D, Key::E, Key::F, Key::G, Key::H, Key::I};
    int ok = 0;
    for (Key k : keys) ok += bind(a, k) ? 1 : 0;
    CHECK(ok == kMaxBindings);
}

NETHER_TEST(no_gamepads_is_safe) {
    reset();
    CHECK(gamepad_count() == 0);
    CHECK(!gamepad_connected(0));
    CHECK(SDL_strcmp(gamepad_name(0), "") == 0);
    CHECK(!gamepad_down(kAnyPlayer, GamepadButton::South));
    CHECK(gamepad_axis(kAnyPlayer, GamepadAxis::LeftX) == 0.0f);
    CHECK(gamepad_left_stick(0).x == 0.0f);
    gamepad_rumble(kAnyPlayer, 1.0f, 1.0f, 10);  // must not crash
    const Action move = action("move");
    bind(move, GamepadAxis::LeftX, 1.0f);
    frame([&] { CHECK(action_value(move) == 0.0f); });
}

// With a fixed timestep, presses are latched until a tick consumes them: a frame
// that runs no tick (high refresh rate) must not lose a press, and a frame that
// runs two ticks must not report it twice.
NETHER_TEST(tick_latched_presses) {
    reset();
    const Action fire = action("fire");
    bind(fire, Key::Space);

    key_event(Key::Space, true);
    frame([] {});  // a frame with no tick: the frame edge is gone after it
    frame([&] {
        CHECK(!key_pressed(Key::Space));  // frame view: old news
        detail::begin_tick();
        CHECK(key_pressed(Key::Space));  // tick view: still unseen by any tick
        CHECK(action_pressed(fire));
        detail::end_tick();
        detail::begin_tick();  // second tick in the same frame
        CHECK(!key_pressed(Key::Space));
        CHECK(!action_pressed(fire));
        CHECK(key_down(Key::Space));
        detail::end_tick();
    });

    key_event(Key::Space, false);
    frame([&] {
        detail::begin_tick();
        CHECK(key_released(Key::Space));
        CHECK(action_released(fire));
        detail::end_tick();
    });
}

NETHER_TEST(key_repeat) {
    reset();
    key_event(Key::Down, true);
    frame([] {
        CHECK(key_pressed(Key::Down));
        CHECK(key_repeated(Key::Down));
    });
    frame([] { CHECK(!key_repeated(Key::Down)); });  // held, no OS repeat yet
    key_event(Key::Down, true, /*repeat=*/true);
    frame([] {
        CHECK(key_repeated(Key::Down));
        CHECK(!key_pressed(Key::Down));  // repeats are not presses
    });
}

void text_event(const char* text) {
    SDL_Event e = {};
    e.type      = SDL_EVENT_TEXT_INPUT;
    e.text.text = text;
    detail::handle_event(e);
}

NETHER_TEST(text_input_per_frame_and_tick) {
    reset();
    text_event("ignored");  // text input is off
    frame([] { CHECK(SDL_strcmp(text_typed(), "") == 0); });

    start_text_input();
    CHECK(text_input_active());
    text_event("h");
    text_event("\xc3\xa9");  // é, as an IME would send it
    frame([] {
        CHECK(SDL_strcmp(text_typed(), "h\xc3\xa9") == 0);
        detail::begin_tick();
        CHECK(SDL_strcmp(text_typed(), "h\xc3\xa9") == 0);
        detail::end_tick();
        detail::begin_tick();  // a second tick: already consumed
        CHECK(SDL_strcmp(text_typed(), "") == 0);
        detail::end_tick();
    });
    frame([] { CHECK(SDL_strcmp(text_typed(), "") == 0); });

    // a frame without a tick: the next tick still gets the text
    text_event("x");
    frame([] {});
    frame([] {
        detail::begin_tick();
        CHECK(SDL_strcmp(text_typed(), "x") == 0);
        detail::end_tick();
    });

    stop_text_input();
    CHECK(!text_input_active());
    text_event("y");
    frame([] { CHECK(SDL_strcmp(text_typed(), "") == 0); });
}

NETHER_TEST(last_device_follows_keyboard) {
    reset();
    CHECK(last_device() == Device::KeyboardMouse);
    CHECK(last_gamepad() == -1);
    CHECK(gamepad_type(0) == GamepadType::Unknown);
    mouse_button_event(MouseButton::Left, true);
    CHECK(last_device() == Device::KeyboardMouse);
}

int main() {
    const int result = nether_test::run_all();
    detail::shutdown();
    return result;
}
