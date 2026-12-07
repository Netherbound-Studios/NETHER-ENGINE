# NETHER Lua API reference

Everything a game script can call. Scripts are [Luau](https://luau.org) (Lua 5.1 plus
types, `+=`, string interpolation `` `{x}` `` and more), interpreted, never JIT-compiled.

A game is a folder with `main.luau` (required), `conf.luau` (optional) and its assets.
Run it with `nether <folder>`; see [Getting started](https://netherbound-studios.github.io/NETHER-ENGINE/getting-started/) for the workflow.

- [Conventions](#conventions)
- [conf.luau](#confluau)
- [Callbacks](#callbacks)
- [nether](#nether): time, frames, quit, log, `print`, `require`
- [nether.graphics](#nethergraphics): textures, fonts, drawing, camera, render targets, shaders
- [nether.input](#netherinput): keyboard, mouse, gamepads, actions
- [nether.audio](#netheraudio): sounds, music, buses
- [nether.window](#netherwindow)
- [nether.save](#nethersave): player data
- [nether.fs](#netherfs): reading game files
- [nether.dev](#netherdev): development-only helpers
- [nether.ext](#netherext): native extensions

## Conventions

- **Units.** Positions and sizes are pixels of the window (or of the render target being
  drawn into), `(0, 0)` at the top-left, y down. Angles are radians, positive = clockwise.
  Times are seconds.
- **Colors** are a number `0xRRGGBBAA` (`0xff8800ff` is opaque orange) or a table
  `{r, g, b, a}` with 0..1 components (`a` optional). `nether.graphics.rgba(255, 136, 0)`
  builds the number from 0..255 components. Omitted colors are white.
- **Handles.** Loaded textures, fonts, sounds and playing voices are numbers. `0` means
  loading failed (the error is logged). Using a destroyed or invalid handle does nothing
  and never crashes.
- **Paths** are relative to the game folder, with `/` separators: `"gfx/ship.png"`.
  Shipped games read the same paths from `data.pak`, and mods override them.
- **Reloading.** F5 restarts the scripts: everything they loaded is freed, then
  `main.luau` runs again and `nether.init` is called.
- `?` marks optional arguments; `-> a, b` is what a function returns.

## conf.luau

Read once before the window opens. Returns a table; every field is optional.

```lua
return {
    title = "My Game",      -- window title; also names the save folder
    width = 1280,           -- window size in pixels
    height = 720,
    min_width = 640,        -- smallest size the player can resize to (0 = no limit)
    min_height = 360,
    resizable = true,
    vsync = true,
    tick_rate = 60,         -- nether.tick() calls per second (1..1000)
    organization = "Me",    -- save data goes in <user data>/<organization>/<identity>/
    identity = "my-game",   -- defaults to title
    icon = "icon.png",      -- window icon (a PNG; square, 256x256 is ideal); `nether package`
                            -- also makes it the exe's icon on Windows
    version = "1.2.0",      -- `nether package`: the exe's version (1 to 4 numbers; default 1.0.0)
    company = "Me",         -- `nether package`: the exe's company and copyright
    copyright = "(c) 2026 Me",
}
```

## Callbacks

Define these on the `nether` table in `main.luau`. All are optional.

| Callback | When |
|---|---|
| `nether.init()` | once, after the window opens: load assets, bind controls |
| `nether.tick()` | `tick_rate` times per second of real time (0..n per frame), before drawing. Put gameplay here: it runs at the same rate on every display, so it is deterministic |
| `nether.update(dt)` | once per frame, `dt` = seconds since the last frame. For things tied to frames, not to gameplay |
| `nether.draw()` | once per frame, after the ticks. Drawing functions only work in here |
| `nether.shutdown()` | once when the game closes (and before an F5 reload) |

Input "pressed"/"released" queries made inside `nether.tick` report what happened since the
previous tick, so no press is lost or seen twice whatever the frame rate. To draw smoothly
between ticks, interpolate with `nether.tick_alpha()`.

A script error stops the callbacks and shows the error on screen; fix it and press F5.

## nether

### nether.version
The runtime's version, a string such as `"0.3.5"`.

### nether.time() -> seconds
Seconds since the game started.

### nether.frame() -> number
Frames drawn so far.

### nether.tick_count() -> number
`nether.tick` calls so far.

### nether.tick_alpha() -> 0..1
How far real time is between the last tick and the next one. Draw moving things at
`prev + (current - prev) * nether.tick_alpha()` for motion that is smooth at any frame rate.

### nether.quit()
Closes the game after the current frame (`nether.shutdown` still runs).

### nether.log(level, message)
Writes to the log. `level`: `"info"`, `"warn"`, `"error"` or `"trace"`.

### print(...)
Logs its arguments, separated by tabs (like `nether.log("info", ...)`). The log shows in the
terminal that runs `nether`.

### require(name) -> module
Loads a module once and returns what it returned; later calls return the same value.

- `require("ui.button")` or `require("ui/button")`: `ui/button.luau` from the game's top folder.
- `require("./button")`, `require("../ui/button")`: relative to the folder of the script that
  calls `require` (it can't climb out of the game folder).

A folder name loads its `init.luau`; a trailing `.luau` is allowed. Every way of naming a
file gives the same module.

### Editor support
`engine/lua/types/nether.d.luau` (in the runtime download: `docs/nether.d.luau`) declares the
whole API for the Luau Language Server: autocomplete, signatures and type errors in VS Code.
`nether new` sets a game up for it; `nether editor <folder>` does it for an existing one, and
`nether check <folder>` reports type errors from the command line.

## nether.graphics

Drawing functions (`rect`, `sprite`, `text`, ...) only work inside `nether.draw()`;
elsewhere they do nothing. Draws are batched: thousands of sprites per frame are fine.

### Textures

#### nether.graphics.load_texture(path, filter?) -> texture
Loads an image (PNG, JPG, BMP, TGA). `filter`: `"linear"` (default, smooth when scaled) or
`"nearest"` (crisp pixels, for pixel art).

#### nether.graphics.new_texture(width, height, options?) -> texture
Creates a texture (1..8192 pixels per side). `options` fields:
- `pixels`: a `buffer` of `width * height * 4` bytes, RGBA, row 0 at the top. Omitted =
  undefined until written (clear a render target with `set_target`'s `clear_color`).
- `filter`: `"nearest"` (default here) or `"linear"`.
- `wrap`: `"clamp"` (default) or `"repeat"` (for source rectangles larger than the texture,
  e.g. scrolling backgrounds).
- `target`: `true` to make a render target (see `set_target`).

#### nether.graphics.update_texture(texture, pixels) -> ok
Replaces all pixels from a `buffer` of `width * height * 4` bytes.

#### nether.graphics.load_image(path) -> pixels, width, height
Decodes an image into a `buffer` (RGBA, row 0 at the top) without making a texture, or
returns `nil`. For reading level maps, collision masks or palettes.

#### nether.graphics.read_texture(texture) -> pixels, width, height
Copies a texture's pixels back from the GPU into a `buffer`, or `nil`. Slow (waits for
the GPU): for screenshots or load-time work, not every frame.

#### nether.graphics.set_sampling(texture, filter, wrap)
Changes how a texture is sampled: `filter` `"linear"`/`"nearest"`, `wrap` `"clamp"`/`"repeat"`.

#### nether.graphics.texture_size(texture) -> width, height
`0, 0` for an invalid texture.

#### nether.graphics.destroy_texture(texture)
Frees a texture now. (Everything is freed on reload and exit anyway.)

### Fonts and text

#### nether.graphics.load_font(path, size, filter?) -> font
Loads a TrueType/OpenType font (`.ttf`, `.otf`) at `size` pixels. `filter` as for textures
(`"nearest"` for pixel fonts).

#### nether.graphics.default_font() -> font
The built-in font (ProggyClean, 13 px). Used when a font argument is omitted.

#### nether.graphics.text(text, x, y, color?, scale?, font?)
Draws UTF-8 text with its top-left corner at `x, y`. `scale` multiplies the font size
(default 1).

#### nether.graphics.measure_text(text, font?, scale?) -> width, height
The size `text` would take when drawn.

#### nether.graphics.line_height(font?) -> pixels

#### nether.graphics.destroy_font(font)

### Shapes

#### nether.graphics.rect(x, y, width, height, color?)
A filled rectangle.

#### nether.graphics.rect_outline(x, y, width, height, thickness, color?)

#### nether.graphics.line(x1, y1, x2, y2, thickness?, color?)
`thickness` defaults to 1.

#### nether.graphics.circle(x, y, radius, color?, segments?)
A filled circle. `segments` (default 32) sets how round it is.

#### nether.graphics.circle_outline(x, y, radius, color?, thickness?, segments?)
A ring centered on `radius`. `thickness` defaults to 1, `segments` to 32.

#### nether.graphics.triangle(x1, y1, x2, y2, x3, y3, color?)

### Sprites

#### nether.graphics.sprite(texture, x, y, options?)
Draws a texture with its origin at `x, y`. All `options` fields are optional:
- `w`, `h`: size to draw (default: the source size).
- `sx`, `sy`, `sw`, `sh`: source rectangle in texture pixels, for sprite sheets
  (default: the whole texture).
- `ox`, `oy`: the origin, 0..1 of the size: `0, 0` = top-left (default), `0.5, 0.5` = center.
  It is the point placed at `x, y` and the pivot for rotation.
- `rotation`: radians, clockwise.
- `color`: tint, multiplied with the texture (`0xffffff80` = half transparent).
- `flip_x`, `flip_y`: mirror.

```lua
g.sprite(ship, x, y, { ox = 0.5, oy = 0.5, rotation = angle })
g.sprite(sheet, x, y, { sx = frame * 16, sy = 0, sw = 16, sh = 16, w = 64, h = 64 })
```

#### nether.graphics.blit(texture, x, y, width, height, sx?, sy?, sw?, sh?, color?)
A sprite without an options table: draws the source rectangle `sx, sy, sw, sh` (default:
the whole texture) stretched to `x, y, width, height`. Faster for many small draws
(tiles, particles, bitmap fonts).

### Frame and camera

#### nether.graphics.width() -> pixels
#### nether.graphics.height() -> pixels
The size of what is being drawn into: the window, or the current render target.

#### nether.graphics.set_background(color)
The color the window is cleared to before `nether.draw` (persists across frames).

#### nether.graphics.set_camera(x, y, zoom?, rotation?)
Draws in world space from here on: world point `x, y` appears at the center of the
target, magnified by `zoom` (default 1) and turned by `rotation` radians.

#### nether.graphics.set_screen_space()
Back to pixel coordinates (the default at the start of each frame and target), e.g. for
the HUD after drawing the world.

#### nether.graphics.screen_to_world(x, y) -> x, y
#### nether.graphics.world_to_screen(x, y) -> x, y
Convert between screen pixels (e.g. the mouse position) and world coordinates under the
last `set_camera`.

#### nether.graphics.set_blend(mode)
How the next draws combine with what's already drawn: `"alpha"` (default; normal
transparency), `"additive"` (glows, lasers, fire), `"multiply"` (shadows, tinting),
`"opaque"` (overwrite, ignoring alpha). Reset to `"alpha"` at the start of each frame and
by `set_target`.

### Render targets

#### nether.graphics.set_target(texture?, clear_color?)
Draws into `texture` (made with `new_texture(w, h, { target = true })`) instead of the
window, until the next `set_target`; `set_target(nil)` goes back to the window. With
`clear_color`, the target is cleared first. Only inside `nether.draw`. Camera, blend mode
and shader reset. Then draw the texture like any other.

The usual use is a low-resolution canvas scaled up for crisp pixel art:

```lua
local canvas
function nether.init()
    canvas = g.new_texture(320, 180, { target = true, filter = "nearest" })
end
function nether.draw()
    g.set_target(canvas, 0x000000ff)
    -- draw the game at 320x180 here
    g.set_target(nil)
    local s = math.max(1, math.floor(math.min(g.width() / 320, g.height() / 180)))
    g.sprite(canvas, (g.width() - 320 * s) // 2, (g.height() - 180 * s) // 2, { w = 320 * s, h = 180 * s })
end
```

### Shaders

Custom pixel shaders change how what you draw is colored: flashes, outlines, color
grading, dissolves, CRT screens (draw the game into a render target, then draw that with
a shader). A shader is a file with one HLSL function:

```hlsl
// shaders/flash.hlsl: tints toward white by params[0].x (0..1)
float4 effect(float2 uv, float4 color, float2 pixel) {
    float4 c = tex(uv) * color;              // what drawing does without a shader
    c.rgb = lerp(c.rgb, float3(1, 1, 1), params[0].x);
    return c;
}
```

| In the shader | What it is |
|---|---|
| `uv` | texture coordinate (0..1) of this pixel |
| `color` | the draw's color: sprite tint, shape color, text color |
| `pixel` | position in the target, in pixels ((0,0) = top-left) |
| `tex(uv)` | the texture being drawn (white for shapes) |
| `params[0]` .. `params[3]` | `float4`s: the numbers given to `set_shader` |
| `time` | seconds since the game started |
| `resolution` | the target's size in pixels (`float2`) |

The language is [HLSL](https://learn.microsoft.com/windows/win32/direct3dhlsl/dx-graphics-hlsl)
(shader model 5.1): `float2/3/4`, `lerp`, `sin`, `step`, `smoothstep`, `dot`... Shaders are
compiled when loaded, so F5 picks up changes. Supported with Direct3D 12 (Windows) and
Vulkan; check `shaders_supported()` to offer a fallback elsewhere.

#### nether.graphics.load_shader(path) -> shader
Compiles the shader file at `path`. A mistake in it raises an error with the file and
line, shown on the error screen like a script error.

#### nether.graphics.new_shader(source, name?) -> shader
Same, from a string of HLSL (`name` labels its errors).

#### nether.graphics.set_shader(shader?, params?)
Draws what follows with `shader` (`nil`: the default) until the next `set_shader`. Only
inside `nether.draw`; reset at the start of each frame and by `set_target`. `params`: up to
16 numbers, filling `params[0].x, .y, .z, .w, params[1].x`... (missing ones are 0).

```lua
g.set_shader(flash, { hit_timer / 0.2 })
g.sprite(enemy_texture, x, y)
g.set_shader()
```

#### nether.graphics.destroy_shader(shader)
Frees a shader. Shaders are also freed when the game stops or reloads.

#### nether.graphics.shaders_supported() -> boolean
Whether shaders work on this computer's graphics backend.

### Colors

#### nether.graphics.rgba(r, g, b, a?) -> color
A color number from 0..255 components; `a` defaults to 255.

## nether.input

Keys are named by [SDL scancode names](https://wiki.libsdl.org/SDL3/SDL_Scancode), lowercase
works: `"a"`, `"1"`, `"space"`, `"return"`, `"escape"`, `"tab"`, `"backspace"`, `"left"`,
`"right"`, `"up"`, `"down"`, `"f1"`, `"lshift"`, `"lctrl"`, `"lalt"`, ... plus the aliases
`"esc"`, `"enter"`, `"shift"`, `"ctrl"`, `"alt"`. Keys are physical positions: `"w"` is the
key at the QWERTY W position on any layout, so WASD works everywhere.

Mouse buttons: `"left"`, `"middle"`, `"right"`, `"x1"`, `"x2"`.

Gamepad buttons, by position: `"south"`, `"east"`, `"west"`, `"north"` (Xbox letters `"a"`,
`"b"`, `"x"`, `"y"` also work), `"back"`, `"guide"`, `"start"`, `"ls"`, `"rs"` (stick clicks),
`"lb"`, `"rb"`, `"up"`, `"down"`, `"left"`, `"right"` (d-pad). Gamepad axes: `"leftx"`,
`"lefty"`, `"rightx"`, `"righty"`, `"lt"`, `"rt"`.

Players are 1..4, one per connected gamepad. Omit the player to mean "any".

### Actions (recommended)

Name what the player does, bind it to any mix of keys, buttons and axes, and query the
name: the game then works with keyboard and gamepad alike, and remapping is one `bind`.

```lua
input.bind("jump", "key:space", "key:w", "pad:south")
input.bind("left", "key:a", "key:left", "axis:leftx-", "pad:left")
input.bind("right", "key:d", "key:right", "axis:leftx+", "pad:right")
-- in nether.tick:
if input.pressed("jump") then jump() end
local move = input.axis("left", "right") -- -1..1, analog on a stick
```

#### nether.input.bind(action, binding...) -> action
Adds bindings to `action` (created on first use). Each binding is `"key:<key>"`,
`"mouse:<button>"`, `"pad:<button>"` or `"axis:<axis>+"` / `"axis:<axis>-"` (one direction
of an axis). A bare key name means `"key:<key>"`. Returns the action's handle, which the
functions below accept in place of the name.

#### nether.input.clear_bindings(action)
Removes all of an action's bindings (before rebinding from a controls menu).

#### nether.input.action(name) -> action
The handle for an action name.

#### nether.input.down(action, player?) -> bool
Held now.

#### nether.input.pressed(action, player?) -> bool
Went down this frame (this tick, inside `nether.tick`).

#### nether.input.released(action, player?) -> bool
Went up this frame (this tick, inside `nether.tick`).

#### nether.input.value(action, player?) -> 0..1
How far the action is pressed: 0/1 for keys and buttons, analog for axes and triggers.

#### nether.input.axis(negative, positive, player?) -> -1..1
`value(positive) - value(negative)`: one call for left/right or up/down movement.

### Keyboard

#### nether.input.key_down(key) -> bool
#### nether.input.key_pressed(key) -> bool
#### nether.input.key_released(key) -> bool
#### nether.input.key_repeated(key) -> bool
True when pressed and on each auto-repeat while held (for menus and text fields).

### Mouse

#### nether.input.mouse_position() -> x, y
In window pixels (the same units as drawing to the window).

#### nether.input.mouse_delta() -> dx, dy
Movement since the last frame.

#### nether.input.mouse_wheel() -> number
Wheel movement since the last frame; positive = away from the player.

#### nether.input.mouse_down(button?) -> bool
#### nether.input.mouse_pressed(button?) -> bool
#### nether.input.mouse_released(button?) -> bool
`button` defaults to `"left"`.

### Text input

For name entry, chat, consoles: the text the player types, after the keyboard layout,
accents (dead keys) and input methods (Chinese, Japanese...) have done their work.

```lua
-- when the name field gets focus:
input.start_text_input()
-- in nether.tick:
name ..= input.text_typed()
if input.key_repeated("backspace") then name = name:sub(1, utf8.offset(name, -1) - 1) end
if input.key_pressed("return") then input.stop_text_input() end
```

#### nether.input.start_text_input()
Starts collecting typed text (and shows the on-screen keyboard on devices that have one).
Key and action queries keep working, so ignore gameplay keys while the player types.

#### nether.input.stop_text_input()

#### nether.input.text_input_active() -> bool

#### nether.input.text_typed() -> string
UTF-8 text typed this frame (since the last tick, inside `nether.tick`); `""` if none or when
text input is off. Editing keys (backspace, enter, arrows) don't produce text: read them
with `key_repeated` / `key_pressed`.

### Gamepads

#### nether.input.gamepad_count() -> number
#### nether.input.gamepad_connected(player) -> bool
#### nether.input.gamepad_name(player) -> string

#### nether.input.gamepad_type(player?) -> string?
`"xbox"`, `"playstation"`, `"nintendo"`, `"other"`, or `nil` if none. Without a player:
the pad used last. Use it to show the right button glyphs.

#### nether.input.last_device() -> "keyboard" | "gamepad", player?
What the player touched last (and which pad). Switch on-screen prompts with it.

#### nether.input.gamepad_down(button, player?) -> bool
#### nether.input.gamepad_pressed(button, player?) -> bool

#### nether.input.left_stick(player?) -> x, y
#### nether.input.right_stick(player?) -> x, y
-1..1 each, y down, with a dead zone.

#### nether.input.rumble(low, high, seconds, player?)
Vibrates a pad: `low`/`high` are the 0..1 strengths of the heavy and light motors.
Without a player: player 1.

## nether.audio

Sounds (WAV, OGG) are decoded fully when loaded: use them for effects. Music (OGG) is
streamed while it plays. Without an audio device everything still works, silently.

Every voice plays on a **bus**: `"sfx"` (default), `"music"`, `"ui"` or `"ambient"`, each
with its own volume, for an options menu.

### nether.audio.load_sound(path) -> sound

### nether.audio.play(sound, options?) -> voice
Plays a sound; returns the voice playing it. `options` fields: `volume` (default 1),
`pan` (-1 left .. 1 right), `pitch` (playback speed: 2 = an octave up), `loop` (bool),
`bus`, `fade_in` (seconds).

### nether.audio.stop(voice, fade_out?)
### nether.audio.is_playing(voice) -> bool
### nether.audio.set_volume(voice, volume)
### nether.audio.set_pan(voice, pan)
### nether.audio.set_pitch(voice, pitch)
### nether.audio.set_paused(voice, paused)
Control a playing voice (e.g. an engine hum's pitch following speed).

### nether.audio.stop_all(fade_out?)
Stops every sound (not the music).

### nether.audio.sound_duration(sound) -> seconds
### nether.audio.destroy_sound(sound)

### nether.audio.play_music(path, options?) -> ok
Streams a track; the previous one fades out as the new one fades in. `options`: `volume`,
`fade_in` (seconds), `loop` (default `true`).

### nether.audio.stop_music(fade_out?)
### nether.audio.music_playing() -> bool
### nether.audio.set_music_volume(volume)

### nether.audio.set_bus_volume(bus, volume)
### nether.audio.bus_volume(bus) -> volume
### nether.audio.set_master_volume(volume)
### nether.audio.master_volume() -> volume

## nether.animation

Sprite-sheet animations: a **sheet** is an image plus named animations (which frames, how
fast, looping or not), made with `nether animate` (NETHER's animation editor) or exported
from [Aseprite](https://www.aseprite.org). Each animated thing gets its own **player**.

```lua
local hero_sheet, hero

function nether.init()
    hero_sheet = nether.animation.load("gfx/hero.anim.json")  -- or Aseprite's "gfx/hero.json"
    hero = hero_sheet:player()                                -- starts the first animation
    hero.on_end = function(name)                              -- a "once" animation finished
        if name == "attack" then hero:play("idle") end
    end
end

function nether.tick()
    if moving then hero:play("run") else hero:play("idle") end  -- only restarts on a change
end

function nether.draw()
    hero:draw(player.cx, player.y + player.h, { flip_x = facing < 0 })
end
```

Players advance by themselves every frame (before `nether.update`); `hero.speed` and
`hero.paused` control that.

**Sheet files.** `nether animate gfx/hero.png` opens the editor: set the frame size, click
frames into animations, set their speed and looping, preview, save `gfx/hero.anim.json`.
The format is plain JSON if you'd rather write it:

```json
{ "image": "hero.png", "frame_width": 16, "frame_height": 24, "origin": [0.5, 1],
  "animations": [ { "name": "run", "frames": [4, 5, 6, 7], "fps": 12, "loop": "loop" },
                  { "name": "attack", "frames": [8, 9, 10], "durations": [60, 60, 200], "loop": "once" } ] }
```

`frames` count across the grid from the top-left (0, 1, 2... left to right, then the next
row); `loop` is `"loop"`, `"once"` or `"pingpong"`; `durations` (milliseconds per frame)
override `fps`; `origin` is the point placed at `x, y` when drawing, as fractions of the
frame (`[0.5, 1]`: bottom-center, feet on the ground). Optional: `margin`, `spacing`.

**Aseprite.** *File > Export Sprite Sheet*, tick *JSON Data* and *Tags* (array or hash).
Each tag becomes an animation (forward, reverse, ping-pong), with Aseprite's frame
durations; trimmed frames stay in place. Without tags, all frames play as `"default"`.

### nether.animation.load(path) -> sheet
Loads a `.anim.json` or Aseprite `.json` sheet. Stops with an error saying what's wrong if
it can't.

### Sheet fields and methods

| | |
|---|---|
| `sheet.width`, `sheet.height` | the frame size |
| `sheet.animations` | the animation names, in file order |
| `sheet:player(name?) -> player` | a new player, playing `name` (default: the first animation) |
| `sheet:duration(name) -> seconds` | one pass of an animation |
| `sheet:draw_frame(frame, x, y, options?)` | one sheet frame (0-based), without a player |
| `sheet:destroy()` | frees it and its image |

### Player fields and methods

`player:play(name, restart?)`: switches animation, from its first frame. Playing the
current one again does nothing (so calling it every tick is fine) unless `restart` is
`true`. An unknown name stops with an error listing the sheet's animations.

`player:draw(x, y, options?)`: draws the current frame with the sheet's origin at `x, y`.
`options`: `flip_x`, `flip_y` (mirror in place), `scale` (or `scale_x`, `scale_y`),
`rotation` (radians, around the origin), `color` (tint).

`player:restart()`: back to the first frame.

| Field | |
|---|---|
| `animation` | the current animation's name |
| `frame` | position in it, from 1 |
| `length` | its frame count |
| `time` | seconds into it |
| `finished` | a `"once"` animation reached its end |
| `speed` | `1` normal, `2` double, `0.5` slow motion |
| `paused` | `true` freezes it |
| `on_end` | set to `function(name)`: called when a `"once"` animation finishes |

## nether.physics

Collision and physics, built on [Box2D](https://box2d.org). Everything is in pixels with y
pointing down, like drawing. Make **bodies**; there are three kinds:

| `kind` | What it is | How it moves |
|---|---|---|
| `"static"` (default) | walls, floors, platforms, spikes | it doesn't |
| `"character"` | the player, enemies, moving platforms | only with `body:move(dx, dy)`, which slides along walls, walks slopes and pushes crates |
| `"physics"` | crates, balls, debris | on its own: falls, bounces, tumbles, gets pushed |

```lua
local p, input = nether.physics, nether.input
local player, vy = nil, 0

function nether.init()
    p.body{ x = 0, y = 400, w = 640, h = 32 }                          -- the floor
    p.body{ x = 300, y = 300, w = 96, h = 8, one_way = true }           -- jump up through it
    p.body{ x = 400, y = 200, w = 24, h = 24, kind = "physics" }        -- a crate
    p.body{ x = 200, y = 360, r = 8, sensor = true, tag = "coin" }      -- a coin
    player = p.body{ x = 100, y = 300, w = 16, h = 24, kind = "character", tag = "player" }
    player.on_hit = function(other)
        if other.tag == "coin" then other:destroy() end
    end
    input.bind("left", "key:left", "pad:left")
    input.bind("right", "key:right", "pad:right")
    input.bind("jump", "key:space", "pad:south")
end

function nether.tick()
    local dx = 0
    if input.down("left") then dx -= 3 end
    if input.down("right") then dx += 3 end
    if input.pressed("jump") and player.on_ground then vy = -9 end
    vy += 0.5                          -- gravity
    player:move(dx, vy)
    if player.on_ground or player.on_ceiling then vy = 0 end
end

function nether.draw()
    p.draw_debug()                     -- outlines of every body
end
```

The engine steps the simulation after every `nether.tick()` (at `tick_rate`), then calls
`on_hit` / `on_leave`, so it's safe to destroy or create bodies inside them.

### nether.physics.body(def) -> body
Creates a body. All `def` fields are optional:
- `kind`: `"static"` (default), `"character"` or `"physics"`.
- `x`, `y`: the top-left corner. `w`, `h`: the size (default 16 x 16). Or `r` instead of
  `w`/`h` for a circle of that radius (`x`, `y` is still the top-left of its bounds). Or
  `points = { x1, y1, x2, y2, x3, y3, ... }` (3 to 8 points, pixels from `x`, `y`) for a
  convex polygon: slopes, ramps, wedges. Static and physics bodies only.
- `tag`: a name for what it is (`"player"`, `"coin"`, `"spikes"`), used by callbacks,
  `touching`, `ignore` and queries. Up to 63 different tags.
- `sensor = true`: detects overlaps (`on_hit`, `touching`) but blocks nothing: coins,
  checkpoints, water, triggers.
- `one_way = true`: blocks only what comes from above (platforms you jump up through).
- Characters: `step`: ledges up to this many pixels high are climbed automatically while
  walking, like stairs (default: 30% of the height; `0` = never).
- Physics bodies: `bounce` (0..1), `friction` (default 0.6, 0 = ice), `density` (mass per
  area, default 1), `gravity_scale` (default 1, 0 = floats), `fixed_rotation = true` (never
  tips over), `angle` (radians, clockwise; also for static ramps).

### Body fields

| Field | |
|---|---|
| `x`, `y` | top-left corner. Assigning teleports the body |
| `cx`, `cy` | center (read-only) |
| `w`, `h`, `r` | size, radius for circles (read-only) |
| `angle` | radians, clockwise |
| `vx`, `vy` | physics bodies: velocity in pixels/second. Characters and static bodies: plain fields for your own use (start at 0) |
| `spin` | physics bodies: angular velocity, radians/second |
| `on_ground`, `on_wall`, `on_ceiling` | characters: what the latest `move` ended up touching (read-only) |
| `kind`, `tag`, `mass` | read-only |
| `alive` | false once destroyed |
| `on_hit` | set to `function(other)`: called when this body starts touching `other` |
| `on_leave` | set to `function(other)`: called when they stop touching |

Bodies are tables: add your own fields (`enemy.health = 3`).

### Body methods

`body:move(dx, dy) -> moved_x, moved_y`: characters only. Moves by up to `dx, dy` pixels,
sliding along walls and floors, walking up and down slopes, stepping up low ledges (`step`),
landing on one-way platforms from above and pushing physics bodies in the way. Then sets `on_ground`, `on_wall` and
`on_ceiling`. Call it once per tick with your speed (gravity included):

```lua
vy += 0.5
player:move(dx, vy)
if player.on_ground then vy = 0 end
```

`body:touching(other) -> bool`: whether it touches `other`, a body or a tag
(`player:touching("water")`).

`body:touching_list() -> {body}`: everything it touches right now.

`body:impulse(x, y)`: physics bodies: a kick (pixels/second times mass), e.g. an explosion.

`body:force(x, y)`: physics bodies: a push for the next step (engines, wind).

`body:ignore(tag)`: stops colliding with (and touching) every body with that tag; either
side ignoring the other is enough. `enemy:ignore("enemy")` lets enemies pass through each
other.

`body:draw(color?)`: draws the body's shape, rotated (default: a color per kind).

`body:sprite(texture, options?)`: draws a texture over the body: centered, sized and rotated
with it. `options` as in `nether.graphics.sprite` (`sx`, `sy`, `sw`, `sh` for animation
frames, `flip_x`, `color`...).

`body:destroy()`: removes it from the world. The table stays (with `alive == false`), so
other code holding it doesn't break.

### nether.physics.raycast(x1, y1, x2, y2, tag?) -> hit
The first body on the line from `x1, y1` to `x2, y2` (only bodies with `tag`, if given), or
`nil`. `hit` has `body`, the point `x`, `y`, the surface normal `nx`, `ny` and `fraction`
(0..1 along the line). For line of sight, lasers, ground checks.

### nether.physics.query_rect(x, y, w, h, tag?) -> {body}
Every body overlapping the rectangle (sensors included).

### nether.physics.query_point(x, y, tag?) -> {body}
Every body under the point: what's under the mouse cursor.

### nether.physics.set_gravity(x, y)
Gravity for physics bodies, in pixels/second² (default `0, 980`: down). `0, 0` for top-down
games. Characters don't use it: their gravity is the `vy` you add.

### nether.physics.gravity() -> x, y

### nether.physics.set_scale(pixels_per_meter)
How many pixels make a meter for the simulation's tuning (default 32: a 32 px crate behaves
like a 1 m crate). Raise it if your sprites are large and physics feels floaty; set it
before creating bodies.

### nether.physics.draw_debug()
Draws every body's outline inside `nether.draw`: static grey, characters green, physics
orange, sensors yellow, one-way platforms with a blue top.

### nether.physics.clear()
Destroys every body: for switching levels.

### nether.physics.count() -> number
How many bodies exist.

## nether.tilemap

Levels made in [Tiled](https://www.mapeditor.org) or [LDtk](https://ldtk.io), the two
popular free level editors: tile layers, objects you placed (spawn points, enemies, coins),
custom properties, and collision for `nether.physics`.

```lua
local map, player

function nether.init()
    map = nether.tilemap.load("maps/level1.tmj")  -- or nether.tilemap.load("world.ldtk", "Level_2")
    map:collide()                                  -- walls and platforms become physics bodies
    local spawn = map:find("spawn")                -- an object named "spawn" in the editor
    player = nether.physics.body{ kind = "character", x = spawn.x, y = spawn.y, w = 16, h = 24 }
    for _, c in map:objects_of("Coin") do          -- every object whose type/class is "Coin"
        nether.physics.body{ x = c.x, y = c.y, w = c.w, h = c.h, sensor = true, tag = "coin" }
    end
end

function nether.draw()
    nether.graphics.set_camera(player.cx, player.cy, 2)
    map:draw()                                     -- only the visible tiles are drawn
end
```

**Tiled**: save maps as JSON (`.tmj`, *File > Save As*, or *Edit > Preferences > Default map
format*), and tilesets either inside the map or as JSON (`.tsj`). Orthogonal maps,
finite or infinite; tile layer format CSV or Base64 (uncompressed, zlib or gzip; not zstd).
Flipped and rotated tiles, animated tiles, tile/object/group layers, custom properties and
tile collision shapes all work. Image layers and image-collection tilesets are skipped.

**LDtk**: `.ldtk` projects, levels in the file or in separate files. IntGrid, Tiles and
AutoLayer layers, entities with their fields.

Put the map, its tilesets and tileset images in your game folder, keeping the editor's
relative paths.

### What `map:collide()` makes solid

| Editor | Solid | Options |
|---|---|---|
| Tiled | tiles with the custom property `solid = true`; every tile of a layer with `collision = true`; the shapes drawn on tiles in Tiled's *tile collision editor* (boxes, ellipses, polygons: slopes); objects in an object layer with `collision = true` | on tiles/objects: `one_way = true` (platforms), `sensor = true`, `tag = "spikes"` |
| LDtk | every non-zero IntGrid cell | the value's name becomes the tag (`"wall"`, `"spikes"`); names `one_way` / `platform` make one-way platforms |

Neighbouring solid cells merge into bigger boxes: fewer bodies, and characters don't catch
on the seams. Everything else is tagged `"ground"` (or `options.tag`).

### nether.tilemap.load(path, level?) -> map
Loads a map (`.tmj`/`.json` from Tiled, `.ldtk` from LDtk; `level`: an LDtk level's name,
default the first). Stops with an error that says what's wrong if it can't.

### Map fields

| Field | |
|---|---|
| `width`, `height` | size in pixels |
| `tile_w`, `tile_h`, `columns`, `rows` | the grid |
| `properties` | the map's custom properties (LDtk: the level's fields): `map.properties.music` |
| `layers` | `{ {name, kind, properties} }`, bottom first; `kind`: `"tiles"`, `"objects"` or `"intgrid"` |
| `objects` | everything placed in object/entity layers: `{name, type, layer, id, x, y, w, h, rotation, shape, points, tile, properties}`. `type` is Tiled's class or the LDtk entity's name; `shape` is `"rect"`, `"ellipse"`, `"point"`, `"polygon"`, `"polyline"` or `"tile"`; `points` (polygons) are `{x1, y1, x2, y2, ...}` relative to `x, y`; LDtk entity fields are in `properties` |

### Map methods

`map:draw(x?, y?)`: draws every visible tile layer (and tile objects) at `x, y` (default
`0, 0`) in world coordinates, so with the current camera. Only the tiles on screen are
drawn: big maps are fine. Inside `nether.draw`.

`map:draw_layer(name, x?, y?)`: one layer, e.g. a foreground layer drawn after your sprites.

`map:show_layer(name, visible)`, `map:layer_visible(name) -> bool`: hide a layer from
`map:draw` (a secret area revealed, a debug layer).

`map:collide(options?) -> count`: creates static `nether.physics` bodies for what's solid
(see above) and returns how many. `options`: `layer` (only that one), `tag` (default
`"ground"`), `x`, `y` (where the map sits). They're real bodies: `on_hit`, `touching`,
raycasts and queries see them.

`map:clear_collision()`: removes those bodies.

`map:find(name) -> object`: the first object with that name, or `nil`.

`map:objects_of(type) -> {object}`: every object of a type (Tiled class, LDtk entity).

`map:tile(layer, column, row) -> number`: the tile in a cell (`0` = empty); IntGrid
layers give the cell's value.

`map:tile_properties(tile) -> table`: a tile's custom properties in Tiled
(`map:tile_properties(map:tile("Ground", 3, 4)).solid`).

`map:destroy()`: frees the map, its tileset images and its collision bodies.

## nether.window

### nether.window.set_fullscreen(on)
Borderless fullscreen at the desktop resolution, or back to a window.

### nether.window.is_fullscreen() -> bool
### nether.window.set_title(title)
### nether.window.set_min_size(width, height)
### nether.window.size() -> width, height
In pixels.

## nether.save

The player's data (settings, progress, high scores), in their user data folder (on
Windows `%APPDATA%/<organization>/<identity>/`, see conf.luau). Names are file names
such as `"settings.json"`. Contents are strings, so any format works; JSON is common.

### nether.save.write(name, data) -> ok
`data`: a string or a `buffer`. Replaces the file if it exists.

### nether.save.read(name) -> string?
`nil` if it doesn't exist.

### nether.save.exists(name) -> bool
### nether.save.remove(name) -> ok
### nether.save.folder() -> path
Where the files are (to show the player).

## nether.fs

Read-only access to the game's own files: the game folder, or `data.pak` and mods when
shipped.

### nether.fs.read(path) -> string?
The file's bytes, or `nil` if it doesn't exist. For data files: levels, dialogue, JSON.

### nether.fs.exists(path) -> bool

### nether.fs.list(folder?) -> { string }
The names in a folder (default: the top level), sorted, each once even when mods add or
replace files. Subfolders end with `/`. Empty if the folder doesn't exist.

```lua
for _, name in nether.fs.list("levels") do
    if name:match("%.json$") then table.insert(levels, "levels/" .. name) end
end
```

## nether.dev

Helpers for development tools (level editors, tuning panels, debug switches). They only
work when the game is run from its folder with `nether <folder>`; in a shipped game they do
nothing, so they are safe to leave in.

### nether.dev.enabled() -> bool
True when running from a folder.

### nether.dev.write_file(path, data) -> ok
Writes into the game's folder (creating subfolders), e.g. a level editor saving
`levels/3.json`. `path` must be relative and stay inside the folder.

### nether.dev.getenv(name) -> string?
An environment variable, for debug switches (`MYGAME_START_LEVEL=3 nether .`). Always `nil`
in shipped games.

## nether.ext

Native extensions: C++ code compiled into a game's executable (platform SDKs, Discord,
Steam...), each as a table `nether.ext.<name>`. The plain `nether` runtime has none; games that
build their own exe with CMake can add them (see the engine's `nether/lua/extension.h`).

An extension is `nil` on platforms it doesn't support or when it failed to start, so
always check:

```lua
local discord = nether.ext.discord
if discord then discord.set_activity("In the menus") end
```
