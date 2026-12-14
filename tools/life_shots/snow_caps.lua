-- Snow on heads (docs/alive.md): standing still in the snow in Oldale Town,
-- the player and the Pokémon around collect snow on their heads; walking
-- off shakes it off.
dofile(INSTANCE_DIR .. "/../driver_lib.lua")
local D, K = Driver, Driver.KEY
local SNOW = 4

D.run(function()
    D.boot()
    D.wait(60)
    D.write8(D.SYM.gAliveShowcase + 2, 1) -- the living world (wild Pokémon about)
    D.write8(D.SYM.gLifeShowcase + 2, 4)  -- winter
    D.write8(D.SYM.gAliveShowcase + 3, SNOW)
    D.scene(13, MAPS.MAP_OLDALE_TOWN, 10, 14)
    D.wait(30)
    for i = 1, 16 do
        D.shot(string.format("still-%02d", i))
        D.wait(60)
    end
    -- Walk off: the pile bursts.
    D.setKeys(K.DOWN)
    for i = 1, 20 do
        D.shot(string.format("walk-%02d", i))
        D.wait(2)
    end
    D.setKeys(0)
    D.wait(60)
    D.shot("walked")
    -- The follower and the player collect snow again.
    for i = 1, 14 do
        D.wait(60)
        D.shot(string.format("again-%02d", i))
    end
end)
