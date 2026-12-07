--!nocheck
-- nether.tilemap: map objects over the engine's tilemap bindings (lua_tilemap.cpp,
-- which passes its C functions in as `c`). Documented in docs/lua-api.md, typed in
-- nether.d.luau (TileMap).
--
--   local map = nether.tilemap.load("maps/level1.tmj")   -- or "world.ldtk", "Level_2"
--   map:collide()                                          -- walls become physics bodies
--   local spawn = map:find("spawn")                        -- objects from the editor
--   map:draw()                                             -- in nether.draw

local c = ...

local tilemap = {}
local Map = {}
Map.__index = Map

local function layer_index(map, name)
	if type(name) ~= "string" then error("tilemap: give the layer's name", 3) end
	local index = rawget(map, "_layers")[name]
	if not index then
		local names = {}
		for _, l in map.layers do table.insert(names, `"{l.name}"`) end
		error(`tilemap: no layer named "{name}" (layers: {table.concat(names, ", ")})`, 3)
	end
	return index
end

function tilemap.load(path, level)
	if type(path) ~= "string" then
		error('tilemap.load takes the map\'s path: tilemap.load("maps/level1.tmj")', 2)
	end
	local h, err = c.load(path, level)
	if h == 0 then error(`tilemap.load: {err}`, 2) end
	local map = c.info(h)
	map._h = h
	map.columns = if map.tile_w > 0 then math.floor(map.width / map.tile_w) else 0
	map.rows = if map.tile_h > 0 then math.floor(map.height / map.tile_h) else 0
	local index = {}
	for i, l in map.layers do index[l.name] = i - 1 end
	map._layers = index
	return setmetatable(map, Map)
end

function Map.draw(self, x, y)
	c.draw(self._h, x or 0, y or 0)
end

function Map.draw_layer(self, name, x, y)
	c.draw_layer(self._h, layer_index(self, name), x or 0, y or 0)
end

function Map.show_layer(self, name, visible)
	c.set_visible(self._h, layer_index(self, name), visible ~= false)
end

function Map.layer_visible(self, name)
	return c.visible(self._h, layer_index(self, name))
end

function Map.collide(self, options)
	options = options or {}
	if options.layer ~= nil then layer_index(self, options.layer) end
	return c.collide(self._h, options.layer, options.tag, options.x, options.y)
end

function Map.clear_collision(self)
	c.clear_collision(self._h)
end

function Map.tile(self, layer, column, row)
	return c.tile(self._h, layer_index(self, layer), column, row)
end

function Map.tile_properties(self, tile)
	return c.tile_properties(self._h, tile)
end

function Map.objects_of(self, type_name)
	local list = {}
	for _, o in self.objects do
		if o.type == type_name then table.insert(list, o) end
	end
	return list
end

function Map.find(self, name)
	for _, o in self.objects do
		if o.name == name then return o end
	end
	return nil
end

function Map.destroy(self)
	c.destroy(self._h)
end

return tilemap
