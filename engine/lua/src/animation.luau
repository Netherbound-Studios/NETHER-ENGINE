--!nocheck
-- nether.animation: sheet and player objects over the engine's animation bindings
-- (lua_animation.cpp passes its C functions in as `c`). Documented in
-- docs/lua-api.md, typed in nether.d.luau (AnimationSheet, Animation).
--
--   local hero = nether.animation.load("gfx/hero.anim.json")  -- or Aseprite's .json
--   local anim = hero:player()
--   anim:play("run")
--   anim:draw(x, y, { flip_x = facing < 0 })   -- in nether.draw; it advances by itself

local c = ...

local animation = {}
local Sheet = {}
Sheet.__index = Sheet
local Player = {}
local player_meta = {}
local live = setmetatable({}, { __mode = "k" }) -- every player not yet collected

function animation.load(path)
	if type(path) ~= "string" then
		error('animation.load takes the sheet\'s path: animation.load("gfx/hero.anim.json")', 2)
	end
	local h, err = c.load(path)
	if h == 0 then error(`animation.load: {err}`, 2) end
	local info = c.info(h)
	local index = {}
	for i, name in info.animations do index[name] = i - 1 end
	return setmetatable({
		_h = h,
		_index = index,
		width = info.width,
		height = info.height,
		animations = info.animations,
		_durations = info.durations,
		_lengths = info.lengths,
		_loops = info.loops,
	}, Sheet)
end

function Sheet.player(self, name)
	local p = setmetatable({ _sheet = self, _anim = -1, _time = 0, speed = 1, paused = false, finished = false }, player_meta)
	live[p] = true
	if name then p:play(name) end
	if not name and #self.animations > 0 then p:play(self.animations[1]) end
	return p
end

function Sheet.duration(self, name)
	local i = self._index[name]
	return if i then self._durations[i + 1] else 0
end

function Sheet.draw_frame(self, frame, x, y, options)
	c.draw(self._h, frame, x, y, options)
end

function Sheet.destroy(self)
	c.destroy(self._h)
end

-- ---- players

player_meta.__index = function(self, key)
	local method = Player[key]
	if method then return method end
	local sheet = rawget(self, "_sheet")
	if key == "animation" then
		local i = rawget(self, "_anim")
		return if i >= 0 then sheet.animations[i + 1] else nil
	elseif key == "frame" then
		local pos = c.frame(sheet._h, rawget(self, "_anim"), rawget(self, "_time"))
		return pos + 1
	elseif key == "length" then
		local i = rawget(self, "_anim")
		return if i >= 0 then sheet._lengths[i + 1] else 0
	elseif key == "time" then
		return rawget(self, "_time")
	elseif key == "sheet" then
		return sheet
	end
	return nil
end

function Player.play(self, name, restart)
	local sheet = rawget(self, "_sheet")
	local i = sheet._index[name]
	if not i then
		local names = {}
		for _, n in sheet.animations do table.insert(names, `"{n}"`) end
		error(`animation: no animation named "{tostring(name)}" (this sheet has {table.concat(names, ", ")})`, 2)
	end
	if i ~= rawget(self, "_anim") or restart then
		rawset(self, "_anim", i)
		rawset(self, "_time", 0)
		rawset(self, "finished", false)
	end
end

function Player.draw(self, x, y, options)
	local sheet = rawget(self, "_sheet")
	local _, frame = c.frame(sheet._h, rawget(self, "_anim"), rawget(self, "_time"))
	c.draw(sheet._h, frame, x, y, options)
end

function Player.restart(self)
	rawset(self, "_time", 0)
	rawset(self, "finished", false)
end

-- Run by the engine every frame, before nether.update: advances every live player.
local function advance(dt)
	for p in live do
		if not rawget(p, "paused") and rawget(p, "_anim") >= 0 and not rawget(p, "finished") then
			local sheet = rawget(p, "_sheet")
			local time, finished, event = c.advance(sheet._h, rawget(p, "_anim"), rawget(p, "_time"), dt, rawget(p, "speed"))
			rawset(p, "_time", time)
			if finished then
				rawset(p, "finished", true)
				local on_end = rawget(p, "on_end")
				if on_end and event then on_end(p.animation) end
			end
		end
	end
end

return animation, advance
