-- Uses the API the way games do: nether_luau_check must find no errors here
-- against nether.d.luau (strict mode, so the definitions are really exercised).
--!strict

local g, input, audio = nether.graphics, nether.input, nether.audio
local util = require("./util")

local ship: number = 0
local canvas = 0
local name = ""
local voice = 0

function nether.init()
    ship = g.load_texture("gfx/ship.png", "nearest")
    canvas = g.new_texture(320, 180, { target = true, filter = "nearest", wrap = "clamp" })
    local w, h = g.texture_size(ship)
    local pixels, iw, ih = g.load_image("gfx/ship.png")
    if pixels and iw and ih then g.update_texture(canvas, pixels) end
    g.set_background(0x101020ff)
    input.bind("jump", "key:space", "pad:south", "axis:lefty-")
    local snd = audio.load_sound("sfx/jump.wav")
    voice = audio.play(snd, { volume = 0.5, loop = true, bus = "ambient" })
    audio.play_music("music/theme.ogg", { fade_in = 2 })
    audio.set_bus_volume("music", 0.7)
    nether.window.set_title(`ship {w}x{h}`)
    local saved = nether.save.read("save.json")
    if saved then nether.log("info", saved) end
    for _, file in nether.fs.list("levels") do
        print(file, nether.fs.exists("levels/" .. file))
    end
    if nether.dev.enabled() then nether.dev.write_file("out.txt", "x") end
    local discord = nether.ext.discord
    if discord then discord.set_activity("menus") end
end

function nether.tick()
    if input.pressed("jump") then audio.set_pitch(voice, 1.2) end
    name ..= input.text_typed()
    if input.key_pressed("f1") then input.start_text_input() end
    local x, y = input.left_stick(1)
    local kind = input.gamepad_type()
    local device, player = input.last_device()
    util.use(x + y, kind, device, player)
end

function nether.update(dt: number)
    util.use(dt, nether.time(), nether.tick_alpha())
end

function nether.draw()
    g.set_target(canvas, { 0, 0, 0, 1 })
    g.sprite(ship, 10, 10, { ox = 0.5, oy = 0.5, rotation = 0.3, color = g.rgba(255, 255, 255, 128) })
    g.blit(ship, 0, 0, 16, 16, 0, 0, 8, 8)
    g.set_blend("additive")
    local fx = g.new_shader("float4 effect(float2 uv, float4 color, float2 pixel) { return tex(uv) * color; }")
    if g.shaders_supported() then g.set_shader(fx, { 1, 0.5 }) end
    g.set_shader()
    g.destroy_shader(fx)
    g.circle_outline(50, 50, 10, 0xffffffff, 2)
    g.set_target()
    g.set_camera(0, 0, 2)
    local mx, my = g.screen_to_world(input.mouse_position())
    g.rect(mx, my, 4, 4)
    g.set_screen_space()
    local tw = g.measure_text(name)
    g.text(name, g.width() - tw, 8, 0xffffffff, 2, g.default_font())
end

function nether.shutdown()
    nether.save.write("save.json", name)
end
