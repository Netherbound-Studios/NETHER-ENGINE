-- ext_game: checks native extensions from the script side. Run through ctest
-- with --frames; any failed assert exits with 1.

local sample = nova.ext.sample

function nova.init()
    assert(sample, "nova.ext.sample missing")
    assert(sample.NAME == "sample", "open() hook did not run")
    assert(sample.add(2, 3) == 5, "extension function")
    assert(nova.ext.nowhere == nil, "an extension for another platform must be absent")
end

function nova.update()
    if nova.frame() == 20 then
        assert(sample.updates() >= 19, `update hook ran {sample.updates()} times`)
    end
end
