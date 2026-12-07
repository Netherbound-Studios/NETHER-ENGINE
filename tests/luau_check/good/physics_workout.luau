--!strict
-- nether.physics as documented (docs/lua-api.md): must type-check cleanly.
local p, input = nether.physics, nether.input

local player: PhysicsBody
local vy = 0
local coins = 0

local function setup()
    p.set_gravity(0, 980)
    p.body({ x = 0, y = 400, w = 640, h = 32, tag = "floor" })
    p.body({ x = 300, y = 300, w = 96, h = 8, one_way = true })
    local crate = p.body({ x = 400, y = 200, w = 24, h = 24, kind = "physics", bounce = 0.2 })
    crate:impulse(50, 0)
    p.body({ x = 200, y = 360, r = 8, sensor = true, tag = "coin" })
    player = p.body({ x = 100, y = 300, w = 16, h = 24, kind = "character", tag = "player" })
    player.on_hit = function(other: PhysicsBody)
        if other.tag == "coin" then
            coins += 1
            other:destroy()
        end
    end
    player.health = 3
    player:ignore("ghost")
end

local function tick()
    local dx = 0
    if input.down("left") then dx -= 3 end
    if input.down("right") then dx += 3 end
    if input.pressed("jump") and player.on_ground then vy = -9 end
    vy += 0.5
    local mx, _ = player:move(dx, vy)
    if player.on_ground or player.on_ceiling then vy = 0 end
    if mx == 0 and player:touching("floor") then vy = 0 end
    local hit = p.raycast(player.cx, player.cy, player.cx, player.cy + 100, "floor")
    if hit then
        local _, _, _ = hit.body.tag, hit.nx, hit.fraction
    end
    for _, b in p.query_rect(0, 0, 100, 100) do
        if b.kind == "physics" then b.vx = 0 end
    end
    local _, _, _ = #p.query_point(10, 10), p.count(), #player:touching_list()
end

local function draw()
    p.draw_debug()
    player:draw(0x50e080ff)
    local gx, gy = p.gravity()
    nether.graphics.text(`coins {coins} gravity {gx},{gy}`, 8, 8)
end

nether.init = setup
nether.tick = tick
nether.draw = draw
