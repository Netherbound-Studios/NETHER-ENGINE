-- Mistakes the definitions must catch (nova_luau_check must fail here).
--!strict
function nova.init()
    nova.graphics.rectt(0, 0, 1, 1)         -- no such function
    nova.graphics.rect("x", 0, 1, 1)        -- wrong argument type
    local t: string = nova.graphics.load_texture("a.png") -- a texture is a number
    print(t)
end
