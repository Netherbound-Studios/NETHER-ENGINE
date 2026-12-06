-- Orb Runner: a tiny game written entirely in Luau on the NETHER runtime.
-- Fly with WASD / left stick, collect blue orbs, avoid red mines.
-- Space / A restarts after a crash. F5 reloads the scripts.

local orbs = require("orbs")
local g, input, audio = nether.graphics, nether.input, nether.audio

local ship_texture, pickup_sound, crash_sound
local ship, things, state
local score, best, time_left = 0, 0, 0

local function reset()
    ship = { x = 0, y = 0, vx = 0, vy = 0, angle = 0 }
    things = {}
    for _ = 1, 40 do orbs.spawn(things, "orb") end
    for _ = 1, 25 do orbs.spawn(things, "mine") end
    score = 0
    time_left = 45
    state = "playing"
end

function nether.init()
    g.set_background(0x0b0f1aff)
    ship_texture = g.load_texture("gfx/ship.png", "nearest")
    pickup_sound = audio.load_sound("sfx/pulse.wav")
    crash_sound = pickup_sound

    input.bind("left", "key:a", "key:left", "axis:leftx-", "pad:left")
    input.bind("right", "key:d", "key:right", "axis:leftx+", "pad:right")
    input.bind("up", "key:w", "key:up", "axis:lefty-", "pad:up")
    input.bind("down", "key:s", "key:down", "axis:lefty+", "pad:down")
    input.bind("restart", "key:space", "pad:south")
    input.bind("quit", "key:escape", "pad:back")

    best = 0
    reset()
end

local ACCEL, DRAG, MAX_SPEED = 900, 2.5, 420

function nether.update(dt)
    if input.pressed("quit") then nether.quit() end

    if state ~= "playing" then
        if input.pressed("restart") then reset() end
        return
    end

    local ax = input.axis("left", "right")
    local ay = input.axis("up", "down")
    ship.vx += (ax * ACCEL - ship.vx * DRAG) * dt
    ship.vy += (ay * ACCEL - ship.vy * DRAG) * dt
    local speed = math.sqrt(ship.vx * ship.vx + ship.vy * ship.vy)
    if speed > MAX_SPEED then
        ship.vx, ship.vy = ship.vx / speed * MAX_SPEED, ship.vy / speed * MAX_SPEED
    end
    ship.x = math.clamp(ship.x + ship.vx * dt, -orbs.WORLD, orbs.WORLD)
    ship.y = math.clamp(ship.y + ship.vy * dt, -orbs.WORLD, orbs.WORLD)
    if speed > 20 then ship.angle = math.atan2(ship.vx, -ship.vy) end

    orbs.update(things, dt)

    for i = #things, 1, -1 do
        local o = things[i]
        local dx, dy = o.x - ship.x, o.y - ship.y
        if dx * dx + dy * dy < (o.radius + 14) ^ 2 then
            if o.kind == "orb" then
                table.remove(things, i)
                score += 1
                orbs.spawn(things, "orb")
                audio.play(pickup_sound, { pitch = 1 + score * 0.02, volume = 0.6 })
            else
                state = "crashed"
                audio.play(crash_sound, { pitch = 0.4, volume = 1 })
                input.rumble(0.8, 0.4, 0.3)
            end
        end
    end

    time_left -= dt
    if time_left <= 0 then
        time_left = 0
        state = "time"
    end
    best = math.max(best, score)
end

local function draw_grid()
    local step = 100
    for x = -orbs.WORLD, orbs.WORLD, step do
        g.line(x, -orbs.WORLD, x, orbs.WORLD, 1, 0xffffff10)
    end
    for y = -orbs.WORLD, orbs.WORLD, step do
        g.line(-orbs.WORLD, y, orbs.WORLD, y, 1, 0xffffff10)
    end
    local w = orbs.WORLD * 2
    g.rect_outline(-orbs.WORLD, -orbs.WORLD, w, w, 3, 0x5ab4f088)
end

local function centered(text, y, color, scale)
    local w = g.measure_text(text, nil, scale)
    g.text(text, (g.width() - w) / 2, y, color, scale)
end

function nether.draw()
    g.set_camera(ship.x, ship.y, 1.5)
    draw_grid()
    orbs.draw(things)
    g.sprite(ship_texture, ship.x, ship.y, {
        w = 32, h = 32, ox = 0.5, oy = 0.5, rotation = ship.angle,
        color = if state == "crashed" then 0xff6060ff else 0xffffffff,
    })

    g.set_screen_space()
    g.text(string.format("SCORE %d", score), 20, 16, 0x7fd8ffff, 2)
    g.text(string.format("BEST  %d", best), 20, 46, 0xc8d0e0ff)
    local t = string.format("%.1f", time_left)
    local tw = g.measure_text(t, nil, 2)
    g.text(t, g.width() - tw - 20, 16, if time_left < 10 then 0xff6070ff else 0xffffffff, 2)

    if state ~= "playing" then
        g.rect(0, 0, g.width(), g.height(), 0x00000088)
        local title = if state == "crashed" then "CRASHED" else "TIME UP"
        centered(title, g.height() / 2 - 60, 0xffffffff, 4)
        centered(string.format("%d orbs", score), g.height() / 2, 0x7fd8ffff, 2)
        centered("Space / A to fly again", g.height() / 2 + 40, 0xc8d0e0ff)
    end
end
