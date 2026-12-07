--!nocheck
-- nether.physics: body objects over the engine's physics bindings (lua_physics.cpp,
-- which passes its C functions in as `c`). Embedded in the engine and run once per
-- VM; documented in docs/lua-api.md, typed in nether.d.luau (PhysicsBody).
--
--   local p = nether.physics
--   local player = p.body{ kind = "character", x = 100, y = 100, w = 16, h = 24, tag = "player" }
--   player.on_hit = function(other) if other.tag == "coin" then other:destroy() end end
--   player:move(dx, dy)  -- in nether.tick; then player.on_ground, player.on_wall...

local c, graphics = ...

local physics = {}
local objects = {} -- handle -> body object
local Body = {}    -- methods
local meta = {}

local KINDS = { static = true, character = true, physics = true }
local KIND_COLORS = { static = 0x8890a0ff, character = 0x50e080ff, physics = 0xffa040ff }

local function handle(self)
	return rawget(self, "_h")
end

-- Fields that read live state from the engine.
local readers = {
	x = function(self) local x = c.position(handle(self)) return x end,
	y = function(self) local _, y = c.position(handle(self)) return y end,
	cx = function(self) local x = c.center(handle(self)) return x end,
	cy = function(self) local _, y = c.center(handle(self)) return y end,
	angle = function(self) return c.angle(handle(self)) end,
	vx = function(self)
		if self.kind ~= "physics" then return 0 end
		local x = c.velocity(handle(self)) return x
	end,
	vy = function(self)
		if self.kind ~= "physics" then return 0 end
		local _, y = c.velocity(handle(self)) return y
	end,
	spin = function(self) return c.spin(handle(self)) end,
	mass = function(self) return c.mass(handle(self)) end,
	alive = function(self) return c.valid(handle(self)) end,
	on_ground = function(self) local _, _, g = c.last_move(handle(self)) return g end,
	on_wall = function(self) local _, _, _, w = c.last_move(handle(self)) return w end,
	on_ceiling = function(self) local _, _, _, _, ceil = c.last_move(handle(self)) return ceil end,
}

-- Fields that write to the engine when assigned.
local writers = {
	x = function(self, v) local _, y = c.position(handle(self)) c.set_position(handle(self), v, y) end,
	y = function(self, v) local x = c.position(handle(self)) c.set_position(handle(self), x, v) end,
	angle = function(self, v) c.set_angle(handle(self), v) end,
	spin = function(self, v) c.set_spin(handle(self), v) end,
	vx = function(self, v) local _, y = c.velocity(handle(self)) c.set_velocity(handle(self), v, y) end,
	vy = function(self, v) local x = c.velocity(handle(self)) c.set_velocity(handle(self), x, v) end,
}

local READ_ONLY = {
	cx = true, cy = true, mass = true, alive = true, on_ground = true, on_wall = true, on_ceiling = true,
	kind = true, tag = true, w = true, h = true, r = true, _h = true,
}

meta.__index = function(self, key)
	local method = Body[key]
	if method then return method end
	local read = readers[key]
	if read then return read(self) end
	return nil
end

meta.__newindex = function(self, key, value)
	if READ_ONLY[key] then
		error(`physics: body.{key} can't be changed`, 2)
	end
	-- characters and static bodies keep vx/vy as plain fields: their speed is yours to manage
	if (key == "vx" or key == "vy") and self.kind ~= "physics" then
		rawset(self, key, value)
		return
	end
	local write = writers[key]
	if write then
		if type(value) ~= "number" then error(`physics: body.{key} must be a number`, 2) end
		write(self, value)
		return
	end
	rawset(self, key, value)
end

meta.__tostring = function(self)
	local tag = self.tag and ` "{self.tag}"` or ""
	return `<{self.kind} body{tag}>`
end

-- The object for a handle. Bodies made outside Lua (tilemap collision, C++) get one
-- the first time scripts meet them, so callbacks, queries and raycasts see them too.
local function object_of(h)
	local o = objects[h]
	if o or h == 0 or not c.valid(h) then return o end
	local w, height = c.size(h)
	o = setmetatable({ _h = h, kind = c.kind(h), tag = c.tag(h), w = w, h = height }, meta)
	objects[h] = o
	return o
end

local function wrap_list(handles)
	local list = {}
	for _, h in handles do
		local o = object_of(h)
		if o then table.insert(list, o) end
	end
	return list
end

-- ---- body methods

function Body.move(self, dx, dy)
	if self.kind ~= "character" then
		error(`physics: move() is for characters (kind = "character"); this body is "{self.kind}"`, 2)
	end
	local mx, my = c.move(handle(self), dx or 0, dy or 0)
	return mx, my
end

function Body.destroy(self)
	local h = handle(self)
	c.destroy(h)
	objects[h] = nil
end

function Body.draw(self, color)
	c.draw_body(handle(self), color or KIND_COLORS[self.kind])
end

function Body.sprite(self, texture, options)
	local cx, cy = c.center(handle(self))
	local o = {
		w = self.w, h = self.h, ox = 0.5, oy = 0.5, rotation = c.angle(handle(self)),
	}
	if options then
		for k, v in options do o[k] = v end
	end
	graphics.sprite(texture, cx, cy, o)
end

function Body.impulse(self, x, y)
	c.impulse(handle(self), x, y)
end

function Body.force(self, x, y)
	c.force(handle(self), x, y)
end

function Body.touching(self, other)
	if type(other) == "string" then
		return c.touching_tag(handle(self), other)
	elseif type(other) == "table" and rawget(other, "_h") then
		return c.touching(handle(self), rawget(other, "_h"))
	end
	error("physics: touching() takes a body or a tag name", 2)
end

function Body.touching_list(self)
	return wrap_list(c.touching_list(handle(self)))
end

function Body.ignore(self, tag)
	if type(tag) ~= "string" then error("physics: ignore() takes a tag name", 2) end
	c.ignore(handle(self), tag)
end

-- ---- nether.physics

function physics.body(def)
	if type(def) ~= "table" then
		error("physics.body() takes a table: physics.body{ x = 0, y = 0, w = 16, h = 16 }", 2)
	end
	local kind = def.kind or "static"
	if not KINDS[kind] then
		error(`physics.body: kind must be "static", "character" or "physics", not "{tostring(kind)}"`, 2)
	end
	if def.tag ~= nil and type(def.tag) ~= "string" then
		error("physics.body: tag must be a string", 2)
	end
	if def.points ~= nil and (type(def.points) ~= "table" or #def.points < 6 or #def.points > 16) then
		error("physics.body: points must be 3 to 8 x, y pairs: { x1, y1, x2, y2, x3, y3 }", 2)
	end
	local h = c.create(def)
	if h == 0 then error("physics.body: could not create the body (see the log)", 2) end
	local w, height = c.size(h)  -- as the engine made it (polygons: their bounds)
	local self = {
		_h = h,
		kind = kind,
		tag = def.tag,
		w = w,
		h = height,
		r = if def.points then nil else def.r,
	}
	setmetatable(self, meta)
	objects[h] = self
	return self
end

function physics.raycast(x1, y1, x2, y2, tag)
	local h, x, y, nx, ny, fraction = c.raycast(x1, y1, x2, y2, tag)
	local body = object_of(h)
	if not body then return nil end
	return { body = body, x = x, y = y, nx = nx, ny = ny, fraction = fraction }
end

function physics.query_rect(x, y, w, h, tag)
	return wrap_list(c.query_rect(x, y, w, h, tag))
end

function physics.query_point(x, y, tag)
	return wrap_list(c.query_point(x, y, tag))
end

function physics.set_gravity(x, y)
	c.set_gravity(x, y)
end

function physics.gravity()
	return c.gravity()
end

function physics.set_scale(pixels_per_meter)
	c.set_scale(pixels_per_meter)
end

function physics.draw_debug()
	c.draw_debug()
end

function physics.clear()
	c.clear()
	table.clear(objects)
end

function physics.count()
	return c.count()
end

-- Run by the engine after each nether.tick(): simulates, then calls on_hit/on_leave.
local function step(dt)
	c.step(dt)
	local list = c.contacts()
	for i = 1, #list, 3 do
		local self = objects[list[i]] -- only bodies scripts made (or met) can have callbacks
		if self then
			local callback = rawget(self, if list[i + 2] then "on_hit" else "on_leave")
			local other = object_of(list[i + 1])
			if callback and other then callback(other) end
		end
	end
end

return physics, step
