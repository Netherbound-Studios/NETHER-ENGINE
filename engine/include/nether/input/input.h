#pragma once

// Input: keyboard, mouse, gamepads, and named actions.
//
// Two ways to read input:
//
// 1. Devices directly:
//      if (input::key_pressed(input::Key::Space)) jump();
//
// 2. Actions (preferred for gameplay). Bind once, query by handle. Rebinding,
//    gamepad support and local multiplayer come for free:
//      Action jump = input::action("jump");
//      input::bind(jump, input::Key::Space);
//      input::bind(jump, input::GamepadButton::South);
//      ...
//      if (input::action_pressed(jump)) do_jump();
//
// down     = held right now
// pressed  = went down this frame
// released = went up this frame
// A tap that goes down and up between two frames still reports pressed.
// Inside a fixed-timestep tick (AppConfig::fixed_update), pressed and released
// mean "since the previous tick" instead, so no press is lost or seen twice.

#include "nether/core/math.h"
#include "nether/core/types.h"

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_mouse.h>
#include <SDL3/SDL_scancode.h>

namespace nether::input {

constexpr i32 kMaxGamepads = 4;
constexpr i32 kAnyPlayer   = -1;  // any gamepad, plus keyboard and mouse

// ---- Keyboard ---------------------------------------------------------------

// Physical key positions (scancodes): Key::W is the key where W sits on a US
// layout, so WASD stays WASD on AZERTY and other layouts.
enum class Key : u16 {
    Unknown = SDL_SCANCODE_UNKNOWN,

    A = SDL_SCANCODE_A, B = SDL_SCANCODE_B, C = SDL_SCANCODE_C, D = SDL_SCANCODE_D,
    E = SDL_SCANCODE_E, F = SDL_SCANCODE_F, G = SDL_SCANCODE_G, H = SDL_SCANCODE_H,
    I = SDL_SCANCODE_I, J = SDL_SCANCODE_J, K = SDL_SCANCODE_K, L = SDL_SCANCODE_L,
    M = SDL_SCANCODE_M, N = SDL_SCANCODE_N, O = SDL_SCANCODE_O, P = SDL_SCANCODE_P,
    Q = SDL_SCANCODE_Q, R = SDL_SCANCODE_R, S = SDL_SCANCODE_S, T = SDL_SCANCODE_T,
    U = SDL_SCANCODE_U, V = SDL_SCANCODE_V, W = SDL_SCANCODE_W, X = SDL_SCANCODE_X,
    Y = SDL_SCANCODE_Y, Z = SDL_SCANCODE_Z,

    Num1 = SDL_SCANCODE_1, Num2 = SDL_SCANCODE_2, Num3 = SDL_SCANCODE_3,
    Num4 = SDL_SCANCODE_4, Num5 = SDL_SCANCODE_5, Num6 = SDL_SCANCODE_6,
    Num7 = SDL_SCANCODE_7, Num8 = SDL_SCANCODE_8, Num9 = SDL_SCANCODE_9,
    Num0 = SDL_SCANCODE_0,

    Enter     = SDL_SCANCODE_RETURN,
    Escape    = SDL_SCANCODE_ESCAPE,
    Backspace = SDL_SCANCODE_BACKSPACE,
    Tab       = SDL_SCANCODE_TAB,
    Space     = SDL_SCANCODE_SPACE,

    Minus        = SDL_SCANCODE_MINUS,
    Equals       = SDL_SCANCODE_EQUALS,
    LeftBracket  = SDL_SCANCODE_LEFTBRACKET,
    RightBracket = SDL_SCANCODE_RIGHTBRACKET,
    Backslash    = SDL_SCANCODE_BACKSLASH,
    Semicolon    = SDL_SCANCODE_SEMICOLON,
    Apostrophe   = SDL_SCANCODE_APOSTROPHE,
    Grave        = SDL_SCANCODE_GRAVE,
    Comma        = SDL_SCANCODE_COMMA,
    Period       = SDL_SCANCODE_PERIOD,
    Slash        = SDL_SCANCODE_SLASH,
    CapsLock     = SDL_SCANCODE_CAPSLOCK,

    F1 = SDL_SCANCODE_F1, F2 = SDL_SCANCODE_F2, F3 = SDL_SCANCODE_F3,
    F4 = SDL_SCANCODE_F4, F5 = SDL_SCANCODE_F5, F6 = SDL_SCANCODE_F6,
    F7 = SDL_SCANCODE_F7, F8 = SDL_SCANCODE_F8, F9 = SDL_SCANCODE_F9,
    F10 = SDL_SCANCODE_F10, F11 = SDL_SCANCODE_F11, F12 = SDL_SCANCODE_F12,

    PrintScreen = SDL_SCANCODE_PRINTSCREEN,
    ScrollLock  = SDL_SCANCODE_SCROLLLOCK,
    Pause       = SDL_SCANCODE_PAUSE,
    Insert      = SDL_SCANCODE_INSERT,
    Home        = SDL_SCANCODE_HOME,
    PageUp      = SDL_SCANCODE_PAGEUP,
    Delete      = SDL_SCANCODE_DELETE,
    End         = SDL_SCANCODE_END,
    PageDown    = SDL_SCANCODE_PAGEDOWN,

    Right = SDL_SCANCODE_RIGHT,
    Left  = SDL_SCANCODE_LEFT,
    Down  = SDL_SCANCODE_DOWN,
    Up    = SDL_SCANCODE_UP,

    LeftCtrl   = SDL_SCANCODE_LCTRL,
    LeftShift  = SDL_SCANCODE_LSHIFT,
    LeftAlt    = SDL_SCANCODE_LALT,
    LeftGui    = SDL_SCANCODE_LGUI,
    RightCtrl  = SDL_SCANCODE_RCTRL,
    RightShift = SDL_SCANCODE_RSHIFT,
    RightAlt   = SDL_SCANCODE_RALT,
    RightGui   = SDL_SCANCODE_RGUI,

    Count = SDL_SCANCODE_COUNT
};

bool key_down(Key key);
bool key_pressed(Key key);
bool key_released(Key key);
bool key_repeated(Key key);  // pressed, or auto-repeating while held (text fields, menu scrolling)

// ---- Mouse ------------------------------------------------------------------

enum class MouseButton : u8 {
    Left   = SDL_BUTTON_LEFT,
    Middle = SDL_BUTTON_MIDDLE,
    Right  = SDL_BUTTON_RIGHT,
    X1     = SDL_BUTTON_X1,
    X2     = SDL_BUTTON_X2,
};

bool mouse_down(MouseButton button);
bool mouse_pressed(MouseButton button);
bool mouse_released(MouseButton button);
Vec2 mouse_position();  // pixels from the window's top-left (matches draw::set_screen_space)
Vec2 mouse_delta();     // movement this frame, in pixels
f32  mouse_wheel();     // vertical scroll this frame; positive = away from the user

// ---- Text input -------------------------------------------------------------
// Typed text, after the keyboard layout, dead keys and IMEs (accents, CJK) have
// done their work: what a text field should insert. Off by default; turn it on
// while a text field has focus (it shows the on-screen keyboard on devices that
// have one). Key queries keep working while it is on, so a game should ignore
// gameplay keys while the player types.

void        start_text_input();
void        stop_text_input();
bool        text_input_active();
const char* text_typed();  // UTF-8 typed this frame (this tick, inside fixed_update); "" if none

// ---- Gamepads -------------------------------------------------------------
// Gamepads fill slots 0..kMaxGamepads-1 in connection order and keep their slot
// until unplugged. Slot N is player N. Pass kAnyPlayer to read any gamepad.
// Button names are positional (South = A on Xbox, Cross on PlayStation).

enum class GamepadButton : u8 {
    South         = SDL_GAMEPAD_BUTTON_SOUTH,
    East          = SDL_GAMEPAD_BUTTON_EAST,
    West          = SDL_GAMEPAD_BUTTON_WEST,
    North         = SDL_GAMEPAD_BUTTON_NORTH,
    Back          = SDL_GAMEPAD_BUTTON_BACK,
    Guide         = SDL_GAMEPAD_BUTTON_GUIDE,
    Start         = SDL_GAMEPAD_BUTTON_START,
    LeftStick     = SDL_GAMEPAD_BUTTON_LEFT_STICK,
    RightStick    = SDL_GAMEPAD_BUTTON_RIGHT_STICK,
    LeftShoulder  = SDL_GAMEPAD_BUTTON_LEFT_SHOULDER,
    RightShoulder = SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
    DpadUp        = SDL_GAMEPAD_BUTTON_DPAD_UP,
    DpadDown      = SDL_GAMEPAD_BUTTON_DPAD_DOWN,
    DpadLeft      = SDL_GAMEPAD_BUTTON_DPAD_LEFT,
    DpadRight     = SDL_GAMEPAD_BUTTON_DPAD_RIGHT,

    Count = SDL_GAMEPAD_BUTTON_COUNT
};

enum class GamepadAxis : u8 {
    LeftX        = SDL_GAMEPAD_AXIS_LEFTX,
    LeftY        = SDL_GAMEPAD_AXIS_LEFTY,  // positive = down
    RightX       = SDL_GAMEPAD_AXIS_RIGHTX,
    RightY       = SDL_GAMEPAD_AXIS_RIGHTY,  // positive = down
    LeftTrigger  = SDL_GAMEPAD_AXIS_LEFT_TRIGGER,
    RightTrigger = SDL_GAMEPAD_AXIS_RIGHT_TRIGGER,

    Count = SDL_GAMEPAD_AXIS_COUNT
};

bool        gamepad_connected(i32 pad);
i32         gamepad_count();
const char* gamepad_name(i32 pad);  // "" if not connected

enum class GamepadType : u8 { Unknown, Xbox, PlayStation, Nintendo, Other };
GamepadType gamepad_type(i32 pad);  // for button prompts

// The device the player touched last (a key or click, or a pad button or real stick push).
// Use it to switch on-screen prompts between keyboard and gamepad glyphs.
enum class Device : u8 { KeyboardMouse, Gamepad };
Device last_device();
i32    last_gamepad();  // slot of the pad used last, or -1

bool gamepad_down(i32 pad, GamepadButton button);
bool gamepad_pressed(i32 pad, GamepadButton button);
bool gamepad_released(i32 pad, GamepadButton button);

// Sticks: -1..1 with the deadzone removed. Triggers: 0..1.
// With kAnyPlayer, returns the value with the largest magnitude.
f32  gamepad_axis(i32 pad, GamepadAxis axis);
Vec2 gamepad_left_stick(i32 pad);
Vec2 gamepad_right_stick(i32 pad);

void gamepad_rumble(i32 pad, f32 low_freq, f32 high_freq, u32 duration_ms);

void set_stick_deadzone(f32 deadzone);  // default 0.15

// ---- Actions ----------------------------------------------------------------
// An action is a named input ("jump", "move_left") bound to any number of keys,
// buttons and axes. Handles are plain integers, so scripts can hold them.

using Action                    = u32;
constexpr Action kInvalidAction = 0;

constexpr i32 kMaxActions         = 128;
constexpr i32 kMaxBindings        = 8;   // per action
constexpr i32 kMaxActionNameBytes = 32;  // including the terminator

Action action(const char* name);       // find or create
Action find_action(const char* name);  // kInvalidAction if it doesn't exist
const char* action_name(Action action);

// Return false if the action is invalid or already has kMaxBindings.
bool bind(Action action, Key key);
bool bind(Action action, MouseButton button);
bool bind(Action action, GamepadButton button);
// Axis bindings read one direction: bind(move_right, GamepadAxis::LeftX, +1.0f),
// bind(move_left, GamepadAxis::LeftX, -1.0f).
bool bind(Action action, GamepadAxis axis, f32 direction);
void clear_bindings(Action action);

// player: kAnyPlayer, or 0..kMaxGamepads-1. Keyboard and mouse count for
// kAnyPlayer and for player 0.
bool action_down(Action action, i32 player = kAnyPlayer);
bool action_pressed(Action action, i32 player = kAnyPlayer);
bool action_released(Action action, i32 player = kAnyPlayer);
f32  action_value(Action action, i32 player = kAnyPlayer);  // 0..1; digital = 0 or 1

// value(positive) - value(negative), in -1..1. For movement axes.
f32 action_axis(Action negative, Action positive, i32 player = kAnyPlayer);

}  // namespace nether::input
