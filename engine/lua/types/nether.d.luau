-- Type definitions of the NETHER Lua API, for editors (the Luau Language Server,
-- luau-lsp) and `nether check`. `nether new` / `nether editor` put a copy in a game's
-- .nether/ folder. Every function here is documented in docs/lua-api.md; lua_test
-- fails if one is missing from either. `export type`s (PhysicsBody, BodyDef, RayHit,
-- BodyKind, TileMap, MapObject, MapLayer, CollideOptions, AnimationSheet, Animation,
-- DrawFrameOptions) can be named in game scripts:
-- `local player: PhysicsBody`.

type Color = number | { number }
type Texture = number
type Font = number
type Shader = number
type Sound = number
type Voice = number
type Action = string | number
type Filter = "linear" | "nearest"
type Wrap = "clamp" | "repeat"
type Blend = "alpha" | "additive" | "multiply" | "opaque"
type Bus = "sfx" | "music" | "ui" | "ambient"

type TextureOptions = {
    pixels: buffer?,
    filter: Filter?,
    wrap: Wrap?,
    target: boolean?,
}

type SpriteOptions = {
    w: number?,
    h: number?,
    sx: number?,
    sy: number?,
    sw: number?,
    sh: number?,
    ox: number?,
    oy: number?,
    rotation: number?,
    color: Color?,
    flip_x: boolean?,
    flip_y: boolean?,
}

type PlayOptions = {
    volume: number?,
    pan: number?,
    pitch: number?,
    loop: boolean?,
    bus: Bus?,
    fade_in: number?,
}

type MusicOptions = {
    volume: number?,
    fade_in: number?,
    loop: boolean?,
}

type NetherGraphics = {
    load_texture: (path: string, filter: Filter?) -> Texture,
    new_texture: (width: number, height: number, options: TextureOptions?) -> Texture,
    update_texture: (texture: Texture, pixels: buffer) -> boolean,
    load_image: (path: string) -> (buffer?, number?, number?),
    read_texture: (texture: Texture) -> (buffer?, number?, number?),
    set_sampling: (texture: Texture, filter: Filter, wrap: Wrap) -> (),
    texture_size: (texture: Texture) -> (number, number),
    destroy_texture: (texture: Texture) -> (),
    load_font: (path: string, size: number, filter: Filter?) -> Font,
    default_font: () -> Font,
    text: (text: string, x: number, y: number, color: Color?, scale: number?, font: Font?) -> (),
    measure_text: (text: string, font: Font?, scale: number?) -> (number, number),
    line_height: (font: Font?) -> number,
    destroy_font: (font: Font) -> (),
    rect: (x: number, y: number, width: number, height: number, color: Color?) -> (),
    rect_outline: (x: number, y: number, width: number, height: number, thickness: number, color: Color?) -> (),
    line: (x1: number, y1: number, x2: number, y2: number, thickness: number?, color: Color?) -> (),
    circle: (x: number, y: number, radius: number, color: Color?, segments: number?) -> (),
    circle_outline: (x: number, y: number, radius: number, color: Color?, thickness: number?, segments: number?) -> (),
    triangle: (x1: number, y1: number, x2: number, y2: number, x3: number, y3: number, color: Color?) -> (),
    sprite: (texture: Texture, x: number, y: number, options: SpriteOptions?) -> (),
    blit: (
        texture: Texture,
        x: number,
        y: number,
        width: number,
        height: number,
        sx: number?,
        sy: number?,
        sw: number?,
        sh: number?,
        color: Color?
    ) -> (),
    width: () -> number,
    height: () -> number,
    set_background: (color: Color) -> (),
    set_camera: (x: number, y: number, zoom: number?, rotation: number?) -> (),
    set_screen_space: () -> (),
    screen_to_world: (x: number, y: number) -> (number, number),
    world_to_screen: (x: number, y: number) -> (number, number),
    set_blend: (mode: Blend) -> (),
    load_shader: (path: string) -> Shader,
    new_shader: (source: string, name: string?) -> Shader,
    set_shader: (shader: Shader?, params: { number }?) -> (),
    destroy_shader: (shader: Shader) -> (),
    shaders_supported: () -> boolean,
    set_target: (texture: Texture?, clear_color: Color?) -> (),
    rgba: (r: number, g: number, b: number, a: number?) -> number,
}

type NetherInput = {
    bind: (action: Action, ...string) -> number,
    clear_bindings: (action: Action) -> (),
    action: (name: string) -> number,
    down: (action: Action, player: number?) -> boolean,
    pressed: (action: Action, player: number?) -> boolean,
    released: (action: Action, player: number?) -> boolean,
    value: (action: Action, player: number?) -> number,
    axis: (negative: Action, positive: Action, player: number?) -> number,
    key_down: (key: string) -> boolean,
    key_pressed: (key: string) -> boolean,
    key_released: (key: string) -> boolean,
    key_repeated: (key: string) -> boolean,
    mouse_position: () -> (number, number),
    mouse_delta: () -> (number, number),
    mouse_wheel: () -> number,
    mouse_down: (button: string?) -> boolean,
    mouse_pressed: (button: string?) -> boolean,
    mouse_released: (button: string?) -> boolean,
    start_text_input: () -> (),
    stop_text_input: () -> (),
    text_input_active: () -> boolean,
    text_typed: () -> string,
    gamepad_count: () -> number,
    gamepad_connected: (player: number) -> boolean,
    gamepad_name: (player: number) -> string,
    gamepad_type: (player: number?) -> ("xbox" | "playstation" | "nintendo" | "other")?,
    last_device: () -> ("keyboard" | "gamepad", number?),
    gamepad_down: (button: string, player: number?) -> boolean,
    gamepad_pressed: (button: string, player: number?) -> boolean,
    left_stick: (player: number?) -> (number, number),
    right_stick: (player: number?) -> (number, number),
    rumble: (low: number, high: number, seconds: number, player: number?) -> (),
}

type NetherAudio = {
    load_sound: (path: string) -> Sound,
    play: (sound: Sound, options: PlayOptions?) -> Voice,
    stop: (voice: Voice, fade_out: number?) -> (),
    is_playing: (voice: Voice) -> boolean,
    set_volume: (voice: Voice, volume: number) -> (),
    set_pan: (voice: Voice, pan: number) -> (),
    set_pitch: (voice: Voice, pitch: number) -> (),
    set_paused: (voice: Voice, paused: boolean) -> (),
    stop_all: (fade_out: number?) -> (),
    sound_duration: (sound: Sound) -> number,
    destroy_sound: (sound: Sound) -> (),
    play_music: (path: string, options: MusicOptions?) -> boolean,
    stop_music: (fade_out: number?) -> (),
    music_playing: () -> boolean,
    set_music_volume: (volume: number) -> (),
    set_bus_volume: (bus: Bus, volume: number) -> (),
    bus_volume: (bus: Bus) -> number,
    set_master_volume: (volume: number) -> (),
    master_volume: () -> number,
}

export type DrawFrameOptions = {
    flip_x: boolean?,
    flip_y: boolean?,
    scale: number?,
    scale_x: number?,
    scale_y: number?,
    rotation: number?,
    color: Color?,
}

export type Animation = {
    animation: string?,
    frame: number,
    length: number,
    time: number,
    finished: boolean,
    speed: number,
    paused: boolean,
    sheet: AnimationSheet,
    on_end: ((name: string) -> ())?,
    play: (self: Animation, name: string, restart: boolean?) -> (),
    draw: (self: Animation, x: number, y: number, options: DrawFrameOptions?) -> (),
    restart: (self: Animation) -> (),
}

export type AnimationSheet = {
    width: number,
    height: number,
    animations: { string },
    player: (self: AnimationSheet, name: string?) -> Animation,
    duration: (self: AnimationSheet, name: string) -> number,
    draw_frame: (self: AnimationSheet, frame: number, x: number, y: number, options: DrawFrameOptions?) -> (),
    destroy: (self: AnimationSheet) -> (),
}

type NetherAnimation = {
    load: (path: string) -> AnimationSheet,
}

export type BodyKind = "static" | "character" | "physics"

export type BodyDef = {
    kind: BodyKind?,
    x: number?,
    y: number?,
    w: number?,
    h: number?,
    r: number?,
    points: { number }?,
    angle: number?,
    tag: string?,
    sensor: boolean?,
    one_way: boolean?,
    fixed_rotation: boolean?,
    friction: number?,
    bounce: number?,
    density: number?,
    gravity_scale: number?,
    step: number?,
}

export type PhysicsBody = {
    x: number,
    y: number,
    cx: number,
    cy: number,
    w: number,
    h: number,
    r: number?,
    angle: number,
    vx: number,
    vy: number,
    spin: number,
    on_ground: boolean,
    on_wall: boolean,
    on_ceiling: boolean,
    kind: BodyKind,
    tag: string?,
    mass: number,
    alive: boolean,
    on_hit: ((other: PhysicsBody) -> ())?,
    on_leave: ((other: PhysicsBody) -> ())?,
    move: (self: PhysicsBody, dx: number, dy: number) -> (number, number),
    touching: (self: PhysicsBody, other: PhysicsBody | string) -> boolean,
    touching_list: (self: PhysicsBody) -> { PhysicsBody },
    impulse: (self: PhysicsBody, x: number, y: number) -> (),
    force: (self: PhysicsBody, x: number, y: number) -> (),
    ignore: (self: PhysicsBody, tag: string) -> (),
    draw: (self: PhysicsBody, color: Color?) -> (),
    sprite: (self: PhysicsBody, texture: Texture, options: SpriteOptions?) -> (),
    destroy: (self: PhysicsBody) -> (),
    [string]: any, -- your own fields
}

export type RayHit = {
    body: PhysicsBody,
    x: number,
    y: number,
    nx: number,
    ny: number,
    fraction: number,
}

type NetherPhysics = {
    body: (def: BodyDef) -> PhysicsBody,
    raycast: (x1: number, y1: number, x2: number, y2: number, tag: string?) -> RayHit?,
    query_rect: (x: number, y: number, w: number, h: number, tag: string?) -> { PhysicsBody },
    query_point: (x: number, y: number, tag: string?) -> { PhysicsBody },
    set_gravity: (x: number, y: number) -> (),
    gravity: () -> (number, number),
    set_scale: (pixels_per_meter: number) -> (),
    draw_debug: () -> (),
    clear: () -> (),
    count: () -> number,
}

export type MapLayer = {
    name: string,
    kind: "tiles" | "objects" | "intgrid",
    properties: { [string]: any },
}

export type MapObject = {
    name: string,
    type: string,
    layer: string,
    id: number,
    x: number,
    y: number,
    w: number,
    h: number,
    rotation: number,
    shape: "rect" | "ellipse" | "point" | "polygon" | "polyline" | "tile",
    points: { number }?,
    tile: number,
    properties: { [string]: any },
}

export type CollideOptions = {
    layer: string?,
    tag: string?,
    x: number?,
    y: number?,
}

export type TileMap = {
    width: number,
    height: number,
    tile_w: number,
    tile_h: number,
    columns: number,
    rows: number,
    properties: { [string]: any },
    layers: { MapLayer },
    objects: { MapObject },
    draw: (self: TileMap, x: number?, y: number?) -> (),
    draw_layer: (self: TileMap, name: string, x: number?, y: number?) -> (),
    show_layer: (self: TileMap, name: string, visible: boolean?) -> (),
    layer_visible: (self: TileMap, name: string) -> boolean,
    collide: (self: TileMap, options: CollideOptions?) -> number,
    clear_collision: (self: TileMap) -> (),
    find: (self: TileMap, name: string) -> MapObject?,
    objects_of: (self: TileMap, type: string) -> { MapObject },
    tile: (self: TileMap, layer: string, column: number, row: number) -> number,
    tile_properties: (self: TileMap, tile: number) -> { [string]: any },
    destroy: (self: TileMap) -> (),
}

type NetherTilemap = {
    load: (path: string, level: string?) -> TileMap,
}

type NetherWindow = {
    set_fullscreen: (on: boolean) -> (),
    is_fullscreen: () -> boolean,
    set_title: (title: string) -> (),
    set_min_size: (width: number, height: number) -> (),
    size: () -> (number, number),
}

type NetherSave = {
    write: (name: string, data: string | buffer) -> boolean,
    read: (name: string) -> string?,
    exists: (name: string) -> boolean,
    remove: (name: string) -> boolean,
    folder: () -> string,
}

type NetherFs = {
    read: (path: string) -> string?,
    exists: (path: string) -> boolean,
    list: (folder: string?) -> { string },
}

type NetherDev = {
    enabled: () -> boolean,
    write_file: (path: string, data: string | buffer) -> boolean,
    getenv: (name: string) -> string?,
}

declare nether: {
    version: string,
    time: () -> number,
    frame: () -> number,
    tick_count: () -> number,
    tick_alpha: () -> number,
    quit: () -> (),
    log: (level: "info" | "warn" | "error" | "trace", message: string) -> (),

    graphics: NetherGraphics,
    input: NetherInput,
    audio: NetherAudio,
    animation: NetherAnimation,
    physics: NetherPhysics,
    tilemap: NetherTilemap,
    window: NetherWindow,
    save: NetherSave,
    fs: NetherFs,
    dev: NetherDev,
    ext: { [string]: any },

    -- callbacks the game defines
    init: (() -> ())?,
    tick: (() -> ())?,
    update: ((dt: number) -> ())?,
    draw: (() -> ())?,
    shutdown: (() -> ())?,
}
