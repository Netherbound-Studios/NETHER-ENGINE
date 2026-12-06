-- Mistakes the definitions must catch (nether_luau_check must fail here).
--!strict
function nether.init()
    nether.graphics.rectt(0, 0, 1, 1)         -- no such function
    nether.graphics.rect("x", 0, 1, 1)        -- wrong argument type
    local t: string = nether.graphics.load_texture("a.png") -- a texture is a number
    print(t)
end
