-- Orbs to collect and mines to avoid. Loaded with require("orbs").

local orbs = {}

local WORLD = 1200 -- half-size of the play area

local function random_point()
    return math.random(-WORLD, WORLD), math.random(-WORLD, WORLD)
end

function orbs.spawn(list, kind)
    local x, y = random_point()
    table.insert(list, {
        x = x,
        y = y,
        kind = kind,
        phase = math.random() * math.pi * 2,
        radius = if kind == "orb" then 10 else 14,
    })
end

function orbs.update(list, dt)
    for _, o in list do
        o.phase += dt * (if o.kind == "orb" then 3 else 1.5)
    end
end

function orbs.draw(list)
    local g = nether.graphics
    for _, o in list do
        local pulse = 1 + math.sin(o.phase) * 0.15
        if o.kind == "orb" then
            g.circle(o.x, o.y, o.radius * pulse * 1.8, 0x5ab4f033)
            g.circle(o.x, o.y, o.radius * pulse, 0x7fd8ffff)
        else
            g.circle(o.x, o.y, o.radius * pulse, 0xff4d5aff, 6)
            g.circle(o.x, o.y, o.radius * 0.4, 0x300810ff, 6)
        end
    end
end

orbs.WORLD = WORLD
return orbs
