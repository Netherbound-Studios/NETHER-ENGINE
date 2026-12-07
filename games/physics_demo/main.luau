--!strict
-- Box Hopper: nether.physics in one file. Run with `nether games/physics_demo`.
-- Arrows / A-D / left stick to walk, Space / Up / pad A to jump. Collect every coin;
-- push the crates around; R restarts. Tab shows the physics debug view.

local p, g, input = nether.physics, nether.graphics, nether.input

local player: PhysicsBody
local vy = 0
local coins_left = 0
local coyote = 0           -- ticks you can still jump after walking off a ledge
local debug_view = false

local SPEED, JUMP, GRAVITY, MAX_FALL = 3.2, 9.5, 0.45, 12

local function level()
    p.clear()
    -- the ground and walls (static is the default kind)
    p.body{ x = 0, y = 500, w = 960, h = 40, tag = "ground" }
    p.body{ x = -20, y = 0, w = 20, h = 540 }
    p.body{ x = 960, y = 0, w = 20, h = 540 }
    -- a ramp, platforms you can jump up through, a ledge
    p.body{ x = 560, y = 470, w = 200, h = 16, angle = -0.3, tag = "ground" }
    p.body{ x = 120, y = 400, w = 140, h = 10, one_way = true }
    p.body{ x = 300, y = 320, w = 140, h = 10, one_way = true }
    p.body{ x = 740, y = 300, w = 220, h = 24, tag = "ground" }
    -- crates and a ball: real physics
    for i = 0, 3 do
        p.body{ kind = "physics", x = 420 + i * 30, y = 460 - i * 40, w = 28, h = 28, tag = "crate" }
    end
    p.body{ kind = "physics", x = 200, y = 300, r = 14, bounce = 0.6, tag = "ball" }
    -- coins: sensors detect the player without blocking it
    coins_left = 0
    for _, spot in { {180, 370}, {360, 290}, {820, 260}, {900, 260}, {60, 470}, {650, 380} } do
        p.body{ x = spot[1], y = spot[2], r = 8, sensor = true, tag = "coin" }
        coins_left += 1
    end
    player = p.body{ kind = "character", x = 60, y = 420, w = 18, h = 28, tag = "player" }
    player.on_hit = function(other: PhysicsBody)
        if other.tag == "coin" then
            other:destroy()
            coins_left -= 1
        end
    end
    vy = 0
end

function nether.init()
    g.set_background(0x1b1d2bff)
    input.bind("left", "key:left", "key:a", "axis:leftx-", "pad:left")
    input.bind("right", "key:right", "key:d", "axis:leftx+", "pad:right")
    input.bind("jump", "key:space", "key:up", "key:w", "pad:south")
    input.bind("restart", "key:r", "pad:start")
    input.bind("debug", "key:tab", "pad:back")
    level()
end

function nether.tick()
    if input.pressed("restart") then level() end
    if input.pressed("debug") then debug_view = not debug_view end

    local dx = 0
    if input.down("left") then dx -= SPEED end
    if input.down("right") then dx += SPEED end

    coyote = if player.on_ground then 6 else math.max(coyote - 1, 0)
    if input.pressed("jump") and coyote > 0 then
        vy = -JUMP
        coyote = 0
    end
    vy = math.min(vy + GRAVITY, MAX_FALL)

    player:move(dx, vy)
    if player.on_ground and vy > 0 then vy = 0 end
    if player.on_ceiling and vy < 0 then vy = 0 end
    if player.y > 600 then level() end -- fell out of the world
end

function nether.draw()
    for _, body in p.query_rect(-50, -50, 1060, 700) do
        if body.tag == "coin" then
            body:draw(0xffd84aff)
        elseif body.tag == "crate" then
            body:draw(0xc8823cff)
        elseif body.tag == "ball" then
            body:draw(0x5ab0ffff)
        elseif body ~= player then
            body:draw(0x4a5070ff)
        end
    end
    player:draw(if player.on_ground then 0x6ee68aff else 0xa0f0b4ff)
    if debug_view then p.draw_debug() end

    local text = if coins_left > 0 then `coins left: {coins_left}` else "all coins! R to play again"
    g.text(text, 16, 14, 0xffffffff, 2)
    g.text("arrows/A-D move, space jumps, R restarts, Tab debug view", 16, 44, 0x9aa0c0ff)
end
