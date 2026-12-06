#include "input_internal.h"

#include "nether/app.h"
#include "nether/core/log.h"

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_keyboard.h>

namespace nether::input {
namespace {

constexpr f32 kTriggerDeadzone = 0.05f;
constexpr f32 kActionThreshold = 0.5f;  // analog value at which an action counts as down

// True while the app runs a fixed-timestep tick: edge queries then report
// everything since the previous tick, so presses are never lost on frames that
// run no tick (high refresh rates) or doubled on frames that run several.
bool g_in_tick = false;

// Held state plus edges for a set of buttons: per frame, and latched per tick.
template <usize N>
struct Buttons {
    bool down[N]          = {};
    bool pressed[N]       = {};
    bool released[N]      = {};
    bool repeated[N]      = {};  // pressed, or held long enough for the OS to auto-repeat
    bool tick_pressed[N]  = {};
    bool tick_released[N] = {};
    bool tick_repeated[N] = {};

    void press(usize i) {
        if (i >= N) return;
        if (!down[i]) {
            pressed[i] = tick_pressed[i] = true;
            repeated[i] = tick_repeated[i] = true;
        }
        down[i] = true;
    }
    void repeat(usize i) {
        if (i < N) repeated[i] = tick_repeated[i] = true;
    }
    void release(usize i) {
        if (i >= N) return;
        if (down[i]) released[i] = tick_released[i] = true;
        down[i] = false;
    }
    void clear_edges() {
        SDL_memset(pressed, 0, sizeof(pressed));
        SDL_memset(released, 0, sizeof(released));
        SDL_memset(repeated, 0, sizeof(repeated));
    }
    void clear_tick_edges() {
        SDL_memset(tick_pressed, 0, sizeof(tick_pressed));
        SDL_memset(tick_released, 0, sizeof(tick_released));
        SDL_memset(tick_repeated, 0, sizeof(tick_repeated));
    }
    bool is_down(usize i) const { return i < N && down[i]; }
    bool is_pressed(usize i) const { return i < N && (g_in_tick ? tick_pressed[i] : pressed[i]); }
    bool is_released(usize i) const { return i < N && (g_in_tick ? tick_released[i] : released[i]); }
    bool is_repeated(usize i) const { return i < N && (g_in_tick ? tick_repeated[i] : repeated[i]); }
};

struct Pad {
    SDL_Gamepad*                                          handle = nullptr;
    SDL_JoystickID                                        id     = 0;
    Buttons<static_cast<usize>(SDL_GAMEPAD_BUTTON_COUNT)> buttons;
};

struct DeviceState {
    Buttons<static_cast<usize>(SDL_SCANCODE_COUNT)> keys;
    Buttons<8>                                      mouse;  // indexed by SDL_BUTTON_* (1..5)
    Vec2                                            mouse_pos;
    Vec2                                            mouse_delta;
    f32                                             wheel          = 0.0f;
    Pad                                             pads[kMaxGamepads];
    f32                                             stick_deadzone = 0.15f;
    Device                                          last_device    = Device::KeyboardMouse;
    i32                                             last_pad       = -1;
};

// Text typed this frame and since the last tick. Whole SDL text events only, so a
// full buffer never cuts a UTF-8 character in half.
struct TypedText {
    char  chars[256] = {};
    usize length     = 0;

    void append(const char* s) {
        const usize n = SDL_strlen(s);
        if (length + n >= sizeof(chars)) return;  // a frame's worth of typing never gets here
        SDL_memcpy(chars + length, s, n + 1);
        length += n;
    }
    void clear() {
        chars[0] = '\0';
        length   = 0;
    }
};

TypedText g_text_frame;
TypedText g_text_tick;
bool      g_text_active = false;

DeviceState g;

// ---- Gamepad helpers ----

Pad* pad_at(i32 pad) {
    if (pad < 0 || pad >= kMaxGamepads || !g.pads[pad].handle) return nullptr;
    return &g.pads[pad];
}

Pad* find_pad(SDL_JoystickID id) {
    for (Pad& p : g.pads) {
        if (p.handle && p.id == id) return &p;
    }
    return nullptr;
}

// True if test(pad) holds for the given pad, or for any connected pad with kAnyPlayer.
template <typename Test>
bool any_pad(i32 pad, Test test) {
    if (pad == kAnyPlayer) {
        for (const Pad& p : g.pads) {
            if (p.handle && test(p)) return true;
        }
        return false;
    }
    const Pad* p = pad_at(pad);
    return p && test(*p);
}

f32 apply_deadzone(f32 v, f32 deadzone) {
    const f32 a = SDL_fabsf(v);
    if (a <= deadzone) return 0.0f;
    const f32 scaled = clamp((a - deadzone) / (1.0f - deadzone), 0.0f, 1.0f);
    return v < 0.0f ? -scaled : scaled;
}

f32 raw_axis(const Pad& p, GamepadAxis axis) {
    const i16 raw = SDL_GetGamepadAxis(p.handle, static_cast<SDL_GamepadAxis>(axis));
    return clamp(static_cast<f32>(raw) / 32767.0f, -1.0f, 1.0f);
}

f32 read_axis(const Pad& p, GamepadAxis axis) {
    const bool trigger = axis == GamepadAxis::LeftTrigger || axis == GamepadAxis::RightTrigger;
    return apply_deadzone(raw_axis(p, axis), trigger ? kTriggerDeadzone : g.stick_deadzone);
}

// Radial deadzone: keeps diagonal movement smooth, unlike per-axis deadzones.
Vec2 read_stick(const Pad& p, GamepadAxis x_axis, GamepadAxis y_axis) {
    const Vec2 v   = {raw_axis(p, x_axis), raw_axis(p, y_axis)};
    const f32  len = length(v);
    if (len <= g.stick_deadzone) return {};
    const f32 scaled = clamp((len - g.stick_deadzone) / (1.0f - g.stick_deadzone), 0.0f, 1.0f);
    return v * (scaled / len);
}

Vec2 stick(i32 pad, GamepadAxis x_axis, GamepadAxis y_axis) {
    if (pad != kAnyPlayer) {
        const Pad* p = pad_at(pad);
        return p ? read_stick(*p, x_axis, y_axis) : Vec2{};
    }
    Vec2 best;
    for (const Pad& p : g.pads) {
        if (!p.handle) continue;
        const Vec2 v = read_stick(p, x_axis, y_axis);
        if (dot(v, v) > dot(best, best)) best = v;
    }
    return best;
}

// Largest value of axis * direction (clamped at 0) across the selected pads.
f32 directional_axis(i32 pad, GamepadAxis axis, f32 direction) {
    f32 best = 0.0f;
    any_pad(pad, [&](const Pad& p) {
        const f32 v = read_axis(p, axis) * direction;
        if (v > best) best = v;
        return false;  // keep scanning every pad
    });
    return best;
}

void open_gamepad(SDL_JoystickID id) {
    if (find_pad(id)) return;
    for (i32 i = 0; i < kMaxGamepads; ++i) {
        Pad& p = g.pads[i];
        if (p.handle) continue;
        p        = {};
        p.handle = SDL_OpenGamepad(id);
        if (!p.handle) {
            NETHER_WARN("failed to open gamepad: %s", SDL_GetError());
            return;
        }
        p.id = id;
        NETHER_INFO("gamepad %d connected: %s", i, SDL_GetGamepadName(p.handle));
        return;
    }
    NETHER_WARN("gamepad ignored: all %d slots are in use", kMaxGamepads);
}

void close_gamepad(SDL_JoystickID id) {
    for (i32 i = 0; i < kMaxGamepads; ++i) {
        Pad& p = g.pads[i];
        if (p.handle && p.id == id) {
            NETHER_INFO("gamepad %d disconnected", i);
            SDL_CloseGamepad(p.handle);
            p = {};
            return;
        }
    }
}

// ---- Actions ----

enum class BindingType : u8 { Key, Mouse, PadButton, PadAxis };

struct Binding {
    BindingType type      = BindingType::Key;
    u16         code      = 0;
    f32         direction = 0.0f;  // PadAxis only
};

struct ActionState {
    f32  value         = 0.0f;
    bool down          = false;
    bool pressed       = false;
    bool released      = false;
    bool tick_pressed  = false;  // latched until the next fixed tick ends
    bool tick_released = false;
};

// state[0] is kAnyPlayer; state[1 + n] is player n.
constexpr i32 kActionSlots = kMaxGamepads + 1;

struct ActionDef {
    char        name[kMaxActionNameBytes] = {};
    Binding     bindings[kMaxBindings];
    i32         binding_count = 0;
    ActionState state[kActionSlots];
};

ActionDef g_actions[kMaxActions];
i32       g_action_count = 0;

ActionDef* get_action(Action action) {
    if (action == kInvalidAction || action > static_cast<Action>(g_action_count)) return nullptr;
    return &g_actions[action - 1];
}

const ActionState* action_state(Action action, i32 player) {
    const ActionDef* def = get_action(action);
    if (!def || player < kAnyPlayer || player >= kMaxGamepads) return nullptr;
    return &def->state[player + 1];  // kAnyPlayer (-1) maps to slot 0
}

bool add_binding(Action action, const Binding& binding) {
    ActionDef* def = get_action(action);
    if (!def) return false;
    for (i32 i = 0; i < def->binding_count; ++i) {
        const Binding& b = def->bindings[i];
        if (b.type == binding.type && b.code == binding.code && b.direction == binding.direction) {
            return true;  // already bound
        }
    }
    if (def->binding_count >= kMaxBindings) {
        NETHER_WARN("action '%s' already has %d bindings", def->name, kMaxBindings);
        return false;
    }
    def->bindings[def->binding_count++] = binding;
    return true;
}

void resolve_action(ActionDef& def) {
    for (i32 slot = 0; slot < kActionSlots; ++slot) {
        const i32  player            = slot - 1;  // slot 0 -> kAnyPlayer
        const bool keyboard_and_mouse = player == kAnyPlayer || player == 0;

        f32  value = 0.0f;
        bool tap   = false;  // a digital binding went down this frame (catches sub-frame taps)

        for (i32 i = 0; i < def.binding_count; ++i) {
            const Binding& b = def.bindings[i];
            switch (b.type) {
                case BindingType::Key:
                    if (!keyboard_and_mouse) break;
                    if (g.keys.is_down(b.code)) value = 1.0f;
                    if (g.keys.is_pressed(b.code)) tap = true;
                    break;
                case BindingType::Mouse:
                    if (!keyboard_and_mouse) break;
                    if (g.mouse.is_down(b.code)) value = 1.0f;
                    if (g.mouse.is_pressed(b.code)) tap = true;
                    break;
                case BindingType::PadButton: {
                    const auto button = static_cast<GamepadButton>(b.code);
                    if (gamepad_down(player, button)) value = 1.0f;
                    if (gamepad_pressed(player, button)) tap = true;
                    break;
                }
                case BindingType::PadAxis: {
                    const f32 v = directional_axis(player, static_cast<GamepadAxis>(b.code), b.direction);
                    if (v > value) value = v;
                    break;
                }
            }
        }

        ActionState& s   = def.state[slot];
        const bool   was = s.down;
        s.value          = clamp(value, 0.0f, 1.0f);
        s.down           = s.value >= kActionThreshold;
        s.pressed        = !was && (s.down || tap);
        s.released       = (was && !s.down) || (!was && !s.down && tap);
        s.tick_pressed   = s.tick_pressed || s.pressed;
        s.tick_released  = s.tick_released || s.released;
    }
}

}  // namespace

// ---- Keyboard ----

bool key_down(Key key) { return g.keys.is_down(static_cast<usize>(key)); }
bool key_pressed(Key key) { return g.keys.is_pressed(static_cast<usize>(key)); }
bool key_released(Key key) { return g.keys.is_released(static_cast<usize>(key)); }
bool key_repeated(Key key) { return g.keys.is_repeated(static_cast<usize>(key)); }

// ---- Mouse ----

void start_text_input() {
    if (g_text_active) return;
    g_text_active = true;
    if (SDL_Window* w = nether::window()) SDL_StartTextInput(w);
}

void stop_text_input() {
    if (!g_text_active) return;
    g_text_active = false;
    if (SDL_Window* w = nether::window()) SDL_StopTextInput(w);
    g_text_frame.clear();
    g_text_tick.clear();
}

bool        text_input_active() { return g_text_active; }
const char* text_typed() { return g_in_tick ? g_text_tick.chars : g_text_frame.chars; }

bool mouse_down(MouseButton button) { return g.mouse.is_down(static_cast<usize>(button)); }
bool mouse_pressed(MouseButton button) { return g.mouse.is_pressed(static_cast<usize>(button)); }
bool mouse_released(MouseButton button) { return g.mouse.is_released(static_cast<usize>(button)); }
Vec2 mouse_position() { return g.mouse_pos; }
Vec2 mouse_delta() { return g.mouse_delta; }
f32  mouse_wheel() { return g.wheel; }

// ---- Gamepads ----

bool gamepad_connected(i32 pad) { return pad_at(pad) != nullptr; }

i32 gamepad_count() {
    i32 n = 0;
    for (const Pad& p : g.pads) {
        if (p.handle) ++n;
    }
    return n;
}

const char* gamepad_name(i32 pad) {
    const Pad*  p    = pad_at(pad);
    const char* name = p ? SDL_GetGamepadName(p->handle) : nullptr;
    return name ? name : "";
}

GamepadType gamepad_type(i32 pad) {
    const Pad* p = pad_at(pad);
    if (!p) return GamepadType::Unknown;
    switch (SDL_GetGamepadType(p->handle)) {
        case SDL_GAMEPAD_TYPE_XBOX360:
        case SDL_GAMEPAD_TYPE_XBOXONE: return GamepadType::Xbox;
        case SDL_GAMEPAD_TYPE_PS3:
        case SDL_GAMEPAD_TYPE_PS4:
        case SDL_GAMEPAD_TYPE_PS5: return GamepadType::PlayStation;
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return GamepadType::Nintendo;
        default: return GamepadType::Other;
    }
}

Device last_device() { return g.last_device; }
i32    last_gamepad() { return pad_at(g.last_pad) ? g.last_pad : -1; }

bool gamepad_down(i32 pad, GamepadButton button) {
    return any_pad(pad, [&](const Pad& p) { return p.buttons.is_down(static_cast<usize>(button)); });
}

bool gamepad_pressed(i32 pad, GamepadButton button) {
    return any_pad(pad, [&](const Pad& p) { return p.buttons.is_pressed(static_cast<usize>(button)); });
}

bool gamepad_released(i32 pad, GamepadButton button) {
    return any_pad(pad, [&](const Pad& p) { return p.buttons.is_released(static_cast<usize>(button)); });
}

f32 gamepad_axis(i32 pad, GamepadAxis axis) {
    f32 best = 0.0f;
    any_pad(pad, [&](const Pad& p) {
        const f32 v = read_axis(p, axis);
        if (SDL_fabsf(v) > SDL_fabsf(best)) best = v;
        return false;
    });
    return best;
}

Vec2 gamepad_left_stick(i32 pad) { return stick(pad, GamepadAxis::LeftX, GamepadAxis::LeftY); }
Vec2 gamepad_right_stick(i32 pad) { return stick(pad, GamepadAxis::RightX, GamepadAxis::RightY); }

void gamepad_rumble(i32 pad, f32 low_freq, f32 high_freq, u32 duration_ms) {
    const auto low  = static_cast<u16>(clamp(low_freq, 0.0f, 1.0f) * 65535.0f);
    const auto high = static_cast<u16>(clamp(high_freq, 0.0f, 1.0f) * 65535.0f);
    any_pad(pad, [&](const Pad& p) {
        SDL_RumbleGamepad(p.handle, low, high, duration_ms);
        return false;
    });
}

void set_stick_deadzone(f32 deadzone) { g.stick_deadzone = clamp(deadzone, 0.0f, 0.95f); }

// ---- Actions ----

Action find_action(const char* name) {
    if (!name) return kInvalidAction;
    for (i32 i = 0; i < g_action_count; ++i) {
        if (SDL_strcmp(g_actions[i].name, name) == 0) return static_cast<Action>(i + 1);
    }
    return kInvalidAction;
}

Action action(const char* name) {
    if (!name || !*name) {
        NETHER_WARN("input::action: empty name");
        return kInvalidAction;
    }
    if (const Action existing = find_action(name)) return existing;
    if (SDL_strlen(name) >= static_cast<usize>(kMaxActionNameBytes)) {
        NETHER_WARN("input::action: name '%s' is longer than %d bytes", name, kMaxActionNameBytes - 1);
        return kInvalidAction;
    }
    if (g_action_count >= kMaxActions) {
        NETHER_WARN("input::action: limit of %d actions reached", kMaxActions);
        return kInvalidAction;
    }
    ActionDef& def = g_actions[g_action_count++];
    def            = {};
    SDL_strlcpy(def.name, name, sizeof(def.name));
    return static_cast<Action>(g_action_count);
}

const char* action_name(Action action) {
    const ActionDef* def = get_action(action);
    return def ? def->name : "";
}

bool bind(Action action, Key key) {
    return add_binding(action, {BindingType::Key, static_cast<u16>(key), 0.0f});
}

bool bind(Action action, MouseButton button) {
    return add_binding(action, {BindingType::Mouse, static_cast<u16>(button), 0.0f});
}

bool bind(Action action, GamepadButton button) {
    return add_binding(action, {BindingType::PadButton, static_cast<u16>(button), 0.0f});
}

bool bind(Action action, GamepadAxis axis, f32 direction) {
    return add_binding(action, {BindingType::PadAxis, static_cast<u16>(axis), direction < 0.0f ? -1.0f : 1.0f});
}

void clear_bindings(Action action) {
    if (ActionDef* def = get_action(action)) def->binding_count = 0;
}

bool action_down(Action action, i32 player) {
    const ActionState* s = action_state(action, player);
    return s && s->down;
}

bool action_pressed(Action action, i32 player) {
    const ActionState* s = action_state(action, player);
    return s && (g_in_tick ? s->tick_pressed : s->pressed);
}

bool action_released(Action action, i32 player) {
    const ActionState* s = action_state(action, player);
    return s && (g_in_tick ? s->tick_released : s->released);
}

f32 action_value(Action action, i32 player) {
    const ActionState* s = action_state(action, player);
    return s ? s->value : 0.0f;
}

f32 action_axis(Action negative, Action positive, i32 player) {
    return action_value(positive, player) - action_value(negative, player);
}

// ---- Engine lifecycle ----

namespace detail {

void handle_event(const SDL_Event& e) {
    switch (e.type) {
        case SDL_EVENT_KEY_DOWN:
            if (e.key.repeat) {
                g.keys.repeat(static_cast<usize>(e.key.scancode));
            } else {
                g.keys.press(static_cast<usize>(e.key.scancode));
                g.last_device = Device::KeyboardMouse;
            }
            break;
        case SDL_EVENT_KEY_UP:
            g.keys.release(static_cast<usize>(e.key.scancode));
            break;

        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            g.mouse.press(e.button.button);
            g.last_device = Device::KeyboardMouse;
            break;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            g.mouse.release(e.button.button);
            break;
        case SDL_EVENT_MOUSE_MOTION: {
            // SDL reports window coordinates; convert to pixels so the mouse
            // lines up with draw::set_screen_space() on scaled (high-DPI) displays.
            SDL_Window* window  = SDL_GetWindowFromID(e.motion.windowID);
            const f32   density = window ? SDL_GetWindowPixelDensity(window) : 1.0f;
            const f32   scale   = density > 0.0f ? density : 1.0f;
            g.mouse_pos         = Vec2{e.motion.x, e.motion.y} * scale;
            g.mouse_delta += Vec2{e.motion.xrel, e.motion.yrel} * scale;
            break;
        }
        case SDL_EVENT_MOUSE_WHEEL:
            g.wheel += e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -e.wheel.y : e.wheel.y;
            break;
        case SDL_EVENT_TEXT_INPUT:
            if (g_text_active && e.text.text) {
                g_text_frame.append(e.text.text);
                g_text_tick.append(e.text.text);
            }
            break;

        // SDL also sends GAMEPAD_ADDED at startup for pads that are already plugged in.
        case SDL_EVENT_GAMEPAD_ADDED:
            open_gamepad(e.gdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_REMOVED:
            close_gamepad(e.gdevice.which);
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            if (Pad* p = find_pad(e.gbutton.which)) {
                p->buttons.press(e.gbutton.button);
                g.last_device = Device::Gamepad;
                g.last_pad    = static_cast<i32>(p - g.pads);
            }
            break;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
            // A real push (not stick drift) makes this pad the active device.
            if (Pad* p = find_pad(e.gaxis.which); p && (e.gaxis.value > 16000 || e.gaxis.value < -16000)) {
                g.last_device = Device::Gamepad;
                g.last_pad    = static_cast<i32>(p - g.pads);
            }
            break;
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
            if (Pad* p = find_pad(e.gbutton.which)) p->buttons.release(e.gbutton.button);
            break;

        default:
            break;
    }
}

void begin_frame() {
    for (i32 i = 0; i < g_action_count; ++i) {
        resolve_action(g_actions[i]);
    }
}

void begin_tick() { g_in_tick = true; }

void end_tick() {
    g_in_tick = false;
    g_text_tick.clear();
    g.keys.clear_tick_edges();
    g.mouse.clear_tick_edges();
    for (Pad& p : g.pads) p.buttons.clear_tick_edges();
    for (i32 i = 0; i < g_action_count; ++i) {
        for (ActionState& s : g_actions[i].state) s.tick_pressed = s.tick_released = false;
    }
}

void end_frame() {
    g.keys.clear_edges();
    g.mouse.clear_edges();
    for (Pad& p : g.pads) {
        p.buttons.clear_edges();
    }
    g.mouse_delta = {};
    g.wheel       = 0.0f;
    g_text_frame.clear();
}

void shutdown() {
    for (Pad& p : g.pads) {
        if (p.handle) SDL_CloseGamepad(p.handle);
    }
    stop_text_input();
    g              = {};
    g_action_count = 0;
    g_in_tick      = false;
}

}  // namespace detail
}  // namespace nether::input
