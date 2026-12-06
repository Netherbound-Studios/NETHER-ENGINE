-- Run by ctest through the runtime: draws into a render target from Lua
-- (blend modes, pixel-buffer textures, repeat wrap, blit, circle outlines, shaders), then
-- reads it back on the next frame and checks pixels. Any failed assert exits the runtime with 1.

local g = nether.graphics
local target, tile, shapes, shaded, swap, green
local ticks, checked = 0, false

function nether.init()
    target = g.new_texture(16, 16, { target = true })
    shapes = g.new_texture(32, 32, { target = true })
    local px = buffer.create(2 * 1 * 4) -- 2x1: red, green
    buffer.writeu32(px, 0, 0xff0000ff)  -- little-endian bytes: ff 00 00 ff = r,g,b,a
    buffer.writeu32(px, 4, 0xff00ff00)
    tile = g.new_texture(2, 1, { pixels = px, filter = "nearest", wrap = "repeat" })
    assert(g.texture_size(tile) == 2)
    -- shaders: from a file, from a string; mistakes raise with file and line
    assert(g.shaders_supported(), "shaders unsupported")
    shaded = g.new_texture(20, 4, { target = true })
    swap = g.load_shader("swap.hlsl")
    green = g.new_shader("float4 effect(float2 uv, float4 color, float2 pixel) { return float4(0, 1, 0, 1); }", "green.hlsl")
    local ok, err = pcall(g.new_shader, "float4 effect(float2 uv, float4 color, float2 pixel) {\n  return oops;\n}", "broken.hlsl")
    assert(not ok and err:find("broken.hlsl", 1, true) and err:find("oops", 1, true), `shader error: {err}`)
    ok, err = pcall(g.load_shader, "missing.hlsl")
    assert(not ok and err:find("missing.hlsl", 1, true), `missing shader: {err}`)
end

function nether.tick()
    ticks += 1
end

local function pixel(b, w, x, y)
    local o = (y * w + x) * 4
    return buffer.readu8(b, o), buffer.readu8(b, o + 1), buffer.readu8(b, o + 2), buffer.readu8(b, o + 3)
end

function nether.update()
    if nether.frame() == 2 then
        local b, w = g.read_texture(target)
        assert(b, "read_texture failed")
        local r, gg, bb = pixel(b, w, 1, 1) -- additive: 64 + 128 red
        assert(r >= 190 and r <= 194 and gg == 0 and bb == 0, `additive pixel {r},{gg},{bb}`)
        r, gg = pixel(b, w, 1, 12) -- tiled: texel 0 red at x 0..3
        assert(r == 255 and gg == 0, `tile0 {r},{gg}`)
        r, gg = pixel(b, w, 5, 12) -- texel 1 green at x 4..7
        assert(r == 0 and gg == 255, `tile1 {r},{gg}`)
        r, gg = pixel(b, w, 9, 12) -- repeated: red again
        assert(r == 255 and gg == 0, `tile2 {r},{gg}`)
        -- blit: source rects pick single texels, color tints
        local s, sw = g.read_texture(shapes)
        assert(s, "read_texture(shapes) failed")
        r, gg, bb = pixel(s, sw, 1, 1)
        assert(r == 0 and gg == 255 and bb == 0, `blit texel 1 {r},{gg},{bb}`)
        r, gg, bb = pixel(s, sw, 5, 1)
        assert(r == 255 and gg == 0 and bb == 0, `blit texel 0 {r},{gg},{bb}`)
        r, gg, bb = pixel(s, sw, 9, 1) -- green texel tinted half: 0,128,0
        assert(r == 0 and gg >= 126 and gg <= 129 and bb == 0, `blit tint {r},{gg},{bb}`)
        -- circle_outline: a ring of radius 8, 2px thick, around (20, 20); the middle stays clear
        r, gg, bb = pixel(s, sw, 28, 19)
        assert(r == 255 and gg == 255 and bb == 255, `ring {r},{gg},{bb}`)
        r, gg, bb = pixel(s, sw, 20, 20)
        assert(r == 0 and gg == 0 and bb == 0, `ring middle {r},{gg},{bb}`)
        -- shaders: red drawn through swap is blue; params add green; set_target resets
        local sh, shw = g.read_texture(shaded)
        r, gg, bb = pixel(sh, shw, 1, 1)
        assert(r == 0 and gg == 0 and bb == 255, `swap {r},{gg},{bb}`)
        r, gg, bb = pixel(sh, shw, 5, 1)
        assert(r == 0 and gg >= 126 and gg <= 129 and bb == 255, `swap + params {r},{gg},{bb}`)
        r, gg, bb = pixel(sh, shw, 9, 1)
        assert(r == 0 and gg == 255 and bb == 0, `string shader {r},{gg},{bb}`)
        r, gg, bb = pixel(sh, shw, 13, 1)
        assert(r == 255 and gg == 0 and bb == 0, `default after set_shader() {r},{gg},{bb}`)
        r, gg, bb = pixel(sh, shw, 17, 1)
        assert(r == 255 and gg == 0 and bb == 0, `reset by set_target {r},{gg},{bb}`)
        checked = true
    elseif nether.frame() == 58 then
        assert(checked, "pixels were never checked")
        -- 60 ticks per second of real time: some must have run by now
        assert(nether.tick_count() > 0 or nether.time() < 1 / 60, "nether.tick never ran")
        assert(math.abs(nether.tick_count() - ticks) == 0, "tick_count matches calls")
    end
end

function nether.draw()
    if nether.frame() == 1 then
        g.set_target(target, g.rgba(64, 0, 0, 255))
        g.set_blend("additive")
        g.rect(0, 0, 16, 8, g.rgba(255, 0, 0, 128))
        g.set_blend("alpha")
        g.sprite(tile, 0, 8, { w = 16, h = 8, sw = 4, sh = 1 })
        g.set_target(shapes, g.rgba(0, 0, 0, 255))
        g.blit(tile, 0, 0, 4, 4, 1, 0, 1, 1)
        g.blit(tile, 4, 0, 4, 4, 0, 0, 1, 1)
        g.blit(tile, 8, 0, 4, 4, 1, 0, 1, 1, g.rgba(128, 128, 128, 255))
        g.circle_outline(20, 20, 8, g.rgba(255, 255, 255, 255), 2, 48)
        g.set_target(shaded, g.rgba(0, 0, 0, 255))
        g.set_shader(swap)
        g.rect(0, 0, 4, 4, g.rgba(255, 0, 0, 255))
        g.set_shader(swap, { 0, 0.5 })
        g.rect(4, 0, 4, 4, g.rgba(255, 0, 0, 255))
        g.set_shader(green)
        g.rect(8, 0, 4, 4, g.rgba(255, 0, 0, 255))
        g.set_shader()
        g.rect(12, 0, 4, 4, g.rgba(255, 0, 0, 255))
        g.set_shader(swap)
        g.set_target(shaded) -- switching targets resets the shader: plain red
        g.rect(16, 0, 4, 4, g.rgba(255, 0, 0, 255))
        g.set_target(nil)
    end
    g.sprite(target, 0, 0, { w = 64, h = 64 })
end
