// nether.input: keys, mouse, gamepads and actions, all by name.
//
//   nether.input.key_pressed("space")
//   nether.input.bind("jump", "key:space", "pad:south")
//   nether.input.bind("left", "key:a", "key:left", "axis:leftx-")
//   if nether.input.pressed("jump") then ... end
//   local x = nether.input.axis("left", "right")
//
// Players are 1..4 (gamepad slots); omit the player for "any".

#include "lua_internal.h"

#include "nether/input/input.h"

#include <SDL3/SDL_keyboard.h>

namespace nether::lua {
namespace {

struct Name {
    const char* name;
    u32         value;
};

constexpr Name kKeyAliases[] = {
    {"esc", SDL_SCANCODE_ESCAPE},      {"enter", SDL_SCANCODE_RETURN},  {"shift", SDL_SCANCODE_LSHIFT},
    {"lshift", SDL_SCANCODE_LSHIFT},   {"rshift", SDL_SCANCODE_RSHIFT}, {"ctrl", SDL_SCANCODE_LCTRL},
    {"lctrl", SDL_SCANCODE_LCTRL},     {"rctrl", SDL_SCANCODE_RCTRL},   {"alt", SDL_SCANCODE_LALT},
    {"lalt", SDL_SCANCODE_LALT},       {"ralt", SDL_SCANCODE_RALT},
};

constexpr Name kMouseButtons[] = {
    {"left", SDL_BUTTON_LEFT}, {"middle", SDL_BUTTON_MIDDLE}, {"right", SDL_BUTTON_RIGHT},
    {"x1", SDL_BUTTON_X1},     {"x2", SDL_BUTTON_X2},
};

// Positional names, plus the Xbox letters for convenience.
constexpr Name kPadButtons[] = {
    {"south", SDL_GAMEPAD_BUTTON_SOUTH},
    {"east", SDL_GAMEPAD_BUTTON_EAST},
    {"west", SDL_GAMEPAD_BUTTON_WEST},
    {"north", SDL_GAMEPAD_BUTTON_NORTH},
    {"a", SDL_GAMEPAD_BUTTON_SOUTH},
    {"b", SDL_GAMEPAD_BUTTON_EAST},
    {"x", SDL_GAMEPAD_BUTTON_WEST},
    {"y", SDL_GAMEPAD_BUTTON_NORTH},
    {"back", SDL_GAMEPAD_BUTTON_BACK},
    {"guide", SDL_GAMEPAD_BUTTON_GUIDE},
    {"start", SDL_GAMEPAD_BUTTON_START},
    {"ls", SDL_GAMEPAD_BUTTON_LEFT_STICK},
    {"rs", SDL_GAMEPAD_BUTTON_RIGHT_STICK},
    {"lb", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER},
    {"rb", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER},
    {"up", SDL_GAMEPAD_BUTTON_DPAD_UP},
    {"down", SDL_GAMEPAD_BUTTON_DPAD_DOWN},
    {"left", SDL_GAMEPAD_BUTTON_DPAD_LEFT},
    {"right", SDL_GAMEPAD_BUTTON_DPAD_RIGHT},
};

constexpr Name kPadAxes[] = {
    {"leftx", SDL_GAMEPAD_AXIS_LEFTX},   {"lefty", SDL_GAMEPAD_AXIS_LEFTY},
    {"rightx", SDL_GAMEPAD_AXIS_RIGHTX}, {"righty", SDL_GAMEPAD_AXIS_RIGHTY},
    {"lt", SDL_GAMEPAD_AXIS_LEFT_TRIGGER}, {"rt", SDL_GAMEPAD_AXIS_RIGHT_TRIGGER},
};

template <usize N>
bool find(const Name (&names)[N], const char* name, u32& out) {
    for (const Name& n : names) {
        if (SDL_strcasecmp(n.name, name) == 0) {
            out = n.value;
            return true;
        }
    }
    return false;
}

// Key names: SDL's ("space", "a", "1", "left", "return", "f1", ...) plus aliases.
bool parse_key(const char* name, input::Key& out) {
    u32 code = 0;
    if (!find(kKeyAliases, name, code)) code = SDL_GetScancodeFromName(name);
    if (code == SDL_SCANCODE_UNKNOWN || code >= SDL_SCANCODE_COUNT) return false;
    out = static_cast<input::Key>(code);
    return true;
}

input::Key arg_key(lua_State* L, int i) {
    input::Key k = input::Key::Unknown;
    if (!parse_key(luaL_checkstring(L, i), k)) luaL_argerror(L, i, "unknown key name");
    return k;
}

input::MouseButton arg_mouse(lua_State* L, int i) {
    u32 b = 0;
    if (!find(kMouseButtons, luaL_optstring(L, i, "left"), b)) luaL_argerror(L, i, "unknown mouse button");
    return static_cast<input::MouseButton>(b);
}

input::GamepadButton arg_pad_button(lua_State* L, int i) {
    u32 b = 0;
    if (!find(kPadButtons, luaL_checkstring(L, i), b)) luaL_argerror(L, i, "unknown gamepad button");
    return static_cast<input::GamepadButton>(b);
}

// Lua players are 1..4; nil = any.
i32 arg_player(lua_State* L, int i) {
    if (lua_isnoneornil(L, i)) return input::kAnyPlayer;
    const int p = luaL_checkinteger(L, i);
    luaL_argcheck(L, p >= 1 && p <= input::kMaxGamepads, i, "player must be 1..4");
    return p - 1;
}

// An action by name (created on first use) or by handle.
input::Action arg_action(lua_State* L, int i) {
    if (lua_type(L, i) == LUA_TNUMBER) return detail::arg_handle(L, i);
    const input::Action a = input::action(luaL_checkstring(L, i));
    if (a == input::kInvalidAction) luaL_argerror(L, i, "invalid action name (too long, or too many actions)");
    return a;
}

// ---- keyboard / mouse ----

int l_key_down(lua_State* L) {
    lua_pushboolean(L, input::key_down(arg_key(L, 1)));
    return 1;
}
int l_key_pressed(lua_State* L) {
    lua_pushboolean(L, input::key_pressed(arg_key(L, 1)));
    return 1;
}
int l_key_released(lua_State* L) {
    lua_pushboolean(L, input::key_released(arg_key(L, 1)));
    return 1;
}
int l_key_repeated(lua_State* L) {
    lua_pushboolean(L, input::key_repeated(arg_key(L, 1)));
    return 1;
}
int l_mouse_down(lua_State* L) {
    lua_pushboolean(L, input::mouse_down(arg_mouse(L, 1)));
    return 1;
}
int l_mouse_pressed(lua_State* L) {
    lua_pushboolean(L, input::mouse_pressed(arg_mouse(L, 1)));
    return 1;
}
int l_mouse_released(lua_State* L) {
    lua_pushboolean(L, input::mouse_released(arg_mouse(L, 1)));
    return 1;
}
int l_mouse_position(lua_State* L) {
    const Vec2 p = input::mouse_position();
    lua_pushnumber(L, p.x);
    lua_pushnumber(L, p.y);
    return 2;
}
int l_mouse_delta(lua_State* L) {
    const Vec2 d = input::mouse_delta();
    lua_pushnumber(L, d.x);
    lua_pushnumber(L, d.y);
    return 2;
}
int l_mouse_wheel(lua_State* L) {
    lua_pushnumber(L, input::mouse_wheel());
    return 1;
}

// ---- text input ----

int l_start_text_input(lua_State*) {
    input::start_text_input();
    return 0;
}

int l_stop_text_input(lua_State*) {
    input::stop_text_input();
    return 0;
}

int l_text_input_active(lua_State* L) {
    lua_pushboolean(L, input::text_input_active());
    return 1;
}

int l_text_typed(lua_State* L) {
    lua_pushstring(L, input::text_typed());
    return 1;
}

// ---- gamepads ----

int l_gamepad_count(lua_State* L) {
    lua_pushinteger(L, input::gamepad_count());
    return 1;
}
int l_gamepad_connected(lua_State* L) {
    lua_pushboolean(L, input::gamepad_connected(arg_player(L, 1)));
    return 1;
}
int l_gamepad_name(lua_State* L) {
    lua_pushstring(L, input::gamepad_name(arg_player(L, 1)));
    return 1;
}

// gamepad_type(player?) -> "xbox" | "playstation" | "nintendo" | "other" | nil
// With no player: the pad used last.
int l_gamepad_type(lua_State* L) {
    const i32 pad = lua_isnoneornil(L, 1) ? input::last_gamepad() : arg_player(L, 1);
    switch (input::gamepad_type(pad)) {
        case input::GamepadType::Xbox: lua_pushstring(L, "xbox"); break;
        case input::GamepadType::PlayStation: lua_pushstring(L, "playstation"); break;
        case input::GamepadType::Nintendo: lua_pushstring(L, "nintendo"); break;
        case input::GamepadType::Other: lua_pushstring(L, "other"); break;
        default: lua_pushnil(L); break;
    }
    return 1;
}

// last_device() -> "keyboard" | "gamepad", plus the player (1..4) for a gamepad
int l_last_device(lua_State* L) {
    if (input::last_device() == input::Device::Gamepad && input::last_gamepad() >= 0) {
        lua_pushstring(L, "gamepad");
        lua_pushinteger(L, input::last_gamepad() + 1);
        return 2;
    }
    lua_pushstring(L, "keyboard");
    return 1;
}
// gamepad_down(button, player?)
int l_gamepad_down(lua_State* L) {
    const input::GamepadButton b = arg_pad_button(L, 1);
    lua_pushboolean(L, input::gamepad_down(arg_player(L, 2), b));
    return 1;
}
int l_gamepad_pressed(lua_State* L) {
    const input::GamepadButton b = arg_pad_button(L, 1);
    lua_pushboolean(L, input::gamepad_pressed(arg_player(L, 2), b));
    return 1;
}
// left_stick(player?) -> x, y
int l_left_stick(lua_State* L) {
    const Vec2 v = input::gamepad_left_stick(arg_player(L, 1));
    lua_pushnumber(L, v.x);
    lua_pushnumber(L, v.y);
    return 2;
}
int l_right_stick(lua_State* L) {
    const Vec2 v = input::gamepad_right_stick(arg_player(L, 1));
    lua_pushnumber(L, v.x);
    lua_pushnumber(L, v.y);
    return 2;
}
// rumble(low, high, seconds, player?)
int l_rumble(lua_State* L) {
    const f32 low = detail::arg_f32(L, 1), high = detail::arg_f32(L, 2), seconds = detail::arg_f32(L, 3);
    const i32 player = arg_player(L, 4);
    input::gamepad_rumble(player == input::kAnyPlayer ? 0 : player, low, high,
                          static_cast<u32>(SDL_clamp(seconds, 0.0f, 60.0f) * 1000.0f));
    return 0;
}

// ---- actions ----

// bind(action, "key:space", "mouse:left", "pad:south", "axis:leftx+", ...)
int l_bind(lua_State* L) {
    const input::Action a = arg_action(L, 1);
    const int           n = lua_gettop(L);
    for (int i = 2; i <= n; ++i) {
        const char* spec  = luaL_checkstring(L, i);
        const char* colon = SDL_strchr(spec, ':');
        char        kind[8] = {};
        const char* name    = spec;
        if (colon) {
            const usize len = static_cast<usize>(colon - spec);
            if (len >= sizeof(kind)) luaL_argerror(L, i, "expected 'key:', 'mouse:', 'pad:' or 'axis:'");
            SDL_memcpy(kind, spec, len);
            name = colon + 1;
        } else {
            SDL_strlcpy(kind, "key", sizeof(kind));
        }

        u32  value = 0;
        bool ok    = false;
        if (SDL_strcasecmp(kind, "key") == 0) {
            input::Key k = input::Key::Unknown;
            ok           = parse_key(name, k) && input::bind(a, k);
        } else if (SDL_strcasecmp(kind, "mouse") == 0) {
            ok = find(kMouseButtons, name, value) && input::bind(a, static_cast<input::MouseButton>(value));
        } else if (SDL_strcasecmp(kind, "pad") == 0) {
            ok = find(kPadButtons, name, value) && input::bind(a, static_cast<input::GamepadButton>(value));
        } else if (SDL_strcasecmp(kind, "axis") == 0) {
            char        axis[16] = {};
            const usize len      = SDL_strlen(name);
            const char  sign     = len > 0 ? name[len - 1] : '\0';
            if ((sign == '+' || sign == '-') && len - 1 < sizeof(axis)) {
                SDL_memcpy(axis, name, len - 1);
                ok = find(kPadAxes, axis, value) &&
                     input::bind(a, static_cast<input::GamepadAxis>(value), sign == '+' ? 1.0f : -1.0f);
            }
        }
        if (!ok) luaL_argerror(L, i, "unknown binding (or too many bindings for this action)");
    }
    lua_pushnumber(L, a);
    return 1;
}

int l_clear_bindings(lua_State* L) {
    input::clear_bindings(arg_action(L, 1));
    return 0;
}

int l_action(lua_State* L) {
    lua_pushnumber(L, arg_action(L, 1));
    return 1;
}

int l_down(lua_State* L) {
    const input::Action a = arg_action(L, 1);
    lua_pushboolean(L, input::action_down(a, arg_player(L, 2)));
    return 1;
}
int l_pressed(lua_State* L) {
    const input::Action a = arg_action(L, 1);
    lua_pushboolean(L, input::action_pressed(a, arg_player(L, 2)));
    return 1;
}
int l_released(lua_State* L) {
    const input::Action a = arg_action(L, 1);
    lua_pushboolean(L, input::action_released(a, arg_player(L, 2)));
    return 1;
}
int l_value(lua_State* L) {
    const input::Action a = arg_action(L, 1);
    lua_pushnumber(L, input::action_value(a, arg_player(L, 2)));
    return 1;
}
// axis(negative, positive, player?) -> -1..1
int l_axis(lua_State* L) {
    const input::Action neg = arg_action(L, 1);
    const input::Action pos = arg_action(L, 2);
    lua_pushnumber(L, input::action_axis(neg, pos, arg_player(L, 3)));
    return 1;
}

}  // namespace

namespace detail {

void open_input(lua_State* L) {
    static const Function kFunctions[] = {
        {"key_down", l_key_down},
        {"key_pressed", l_key_pressed},
        {"key_released", l_key_released},
        {"key_repeated", l_key_repeated},
        {"mouse_down", l_mouse_down},
        {"mouse_pressed", l_mouse_pressed},
        {"mouse_released", l_mouse_released},
        {"mouse_position", l_mouse_position},
        {"mouse_delta", l_mouse_delta},
        {"mouse_wheel", l_mouse_wheel},
        {"start_text_input", l_start_text_input},
        {"stop_text_input", l_stop_text_input},
        {"text_input_active", l_text_input_active},
        {"text_typed", l_text_typed},
        {"gamepad_count", l_gamepad_count},
        {"gamepad_connected", l_gamepad_connected},
        {"gamepad_name", l_gamepad_name},
        {"gamepad_type", l_gamepad_type},
        {"last_device", l_last_device},
        {"gamepad_down", l_gamepad_down},
        {"gamepad_pressed", l_gamepad_pressed},
        {"left_stick", l_left_stick},
        {"right_stick", l_right_stick},
        {"rumble", l_rumble},
        {"bind", l_bind},
        {"clear_bindings", l_clear_bindings},
        {"action", l_action},
        {"down", l_down},
        {"pressed", l_pressed},
        {"released", l_released},
        {"value", l_value},
        {"axis", l_axis},
        {nullptr, nullptr},
    };
    lua_getglobal(L, "nether");
    push_library(L, kFunctions);
    lua_setfield(L, -2, "input");
    lua_pop(L, 1);
}

}  // namespace detail
}  // namespace nether::lua
