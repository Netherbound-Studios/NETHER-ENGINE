--!strict
-- Grassland: a level made in Tiled (maps/level1.tmj, open it in Tiled to edit it),
-- loaded with nether.tilemap and played with nether.physics.
-- Arrows / A-D / left stick to walk, Space / Up / pad A to jump, R restarts,
-- Tab shows the collision shapes.

local g, input, p, t = nether.graphics, nether.input, nether.physics, nether.tilemap

local ZOOM = 2
local SPEED, JUMP, GRAVITY, MAX_FALL = 2.2, 6.4, 0.3, 7

local map: TileMap
local player: PhysicsBody
local vy, coyote = 0, 0
local coins, total = 0, 0
local won, debug_view = false, false
local camera_x, camera_y = 0, 0

local function start()
    if map then map:destroy() end
    p.clear()
    map = t.load("maps/level1.tmj")
    map:collide()  -- ground, slopes (Tiled collision shapes), platforms, water (a sensor)

    local spawn = map:find("spawn") :: MapObject
    player = p.body({ kind = "character", x = spawn.x, y = spawn.y - 22, w = 10, h = 22, tag = "player" })
    player.on_hit = function(other: PhysicsBody)
        if other.tag == "coin" then
            other:destroy()
            coins += 1
        elseif other.tag == "goal" and coins == total then
            won = true
        end
    end

    coins, total, won, vy = 0, 0, false, 0
    for _, c in map:objects_of("Coin") do
        p.body({ x = c.x, y = c.y, r = c.w / 2, sensor = true, tag = "coin" })
        total += 1
    end
    for _, c in map:objects_of("Crate") do
        p.body({ kind = "physics", x = c.x, y = c.y, w = c.w, h = c.h, tag = "crate", friction = 0.4 })
    end
    local goal = map:find("goal") :: MapObject
    p.body({ x = goal.x, y = goal.y, w = goal.w, h = goal.h, sensor = true, tag = "goal" })
    camera_x, camera_y = player.cx, player.cy
end

function nether.init()
    g.set_background(0x8ecbf0ff)
    input.bind("left", "key:left", "key:a", "axis:leftx-", "pad:left")
    input.bind("right", "key:right", "key:d", "axis:leftx+", "pad:right")
    input.bind("jump", "key:space", "key:up", "key:w", "pad:south")
    input.bind("restart", "key:r", "pad:start")
    input.bind("debug", "key:tab", "pad:back")
    start()
end

function nether.tick()
    if input.pressed("restart") then start() end
    if input.pressed("debug") then debug_view = not debug_view end

    local swimming = player:touching("water")
    local dx = 0
    if input.down("left") then dx -= SPEED end
    if input.down("right") then dx += SPEED end
    coyote = if player.on_ground then 6 else math.max(coyote - 1, 0)
    if input.pressed("jump") and (coyote > 0 or swimming) then
        vy = if swimming then -JUMP * 0.6 else -JUMP
        coyote = 0
    end
    vy = math.min(vy + (if swimming then GRAVITY * 0.3 else GRAVITY), if swimming then 1.5 else MAX_FALL)
    player:move(dx, vy)
    if (player.on_ground and vy > 0) or (player.on_ceiling and vy < 0) then vy = 0 end
    if player.y > map.height then start() end

    -- the camera eases toward the player and stays inside the map
    local half_w, half_h = 960 / ZOOM / 2, 540 / ZOOM / 2
    camera_x += (player.cx - camera_x) * 0.15
    camera_y += (player.cy - camera_y) * 0.15
    camera_x = math.clamp(camera_x, half_w, map.width - half_w)
    camera_y = math.clamp(camera_y, half_h, map.height - half_h)
end

function nether.draw()
    g.set_camera(math.floor(camera_x), math.floor(camera_y), ZOOM)
    map:draw()
    for _, body in p.query_rect(camera_x - 300, camera_y - 200, 600, 400) do
        if body.tag == "coin" then
            body:draw(0xffd84aff)
        elseif body.tag == "crate" then
            body:draw(0xb07840ff)
        elseif body.tag == "goal" then
            body:draw(if coins == total then 0x60e08080 else 0xffffff30)
        end
    end
    player:draw(0xe8506aff)
    if debug_view then p.draw_debug() end

    g.set_screen_space()
    local text = if won then "You made it! R to play again"
        elseif coins == total then "All coins! Find the exit on the right"
        else `coins {coins}/{total}`
    g.text(text, 16, 14, 0xffffffff, 2)
    g.text("arrows move, space jumps, R restarts, Tab shows collision", 16, 44, 0x30406aff)
end
