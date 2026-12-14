-- How statuses look on the map: the two Pokémon are given a status in turn
-- (poison, burn, paralysis, sleep, freezing) and shot while it shows: the
-- tint, the effect that pops up on them and the HUD tag.
dofile(INSTANCE_DIR .. "/../driver_lib.lua")
local D, K = Driver, Driver.KEY

D.run(function()
    D.boot()
    D.wait(60)
    D.scene(13, MAPS.MAP_ROUTE101, 10, 12)
    D.fastText()
    D.mech({ species = "ODDISH", level = 5, wild = true })
    D.waitFor("the fight", 600, D.inCombat)
    local P = D.SYM.gParties
    local ALLY, FOE = P + 80, P + 6 * 100 + 80
    local looks = {
        { "poison-burn", 8, 16 },     -- foe poisoned, ally burned
        { "paralysis-toxic", 64, 128 },
        { "sleep-freeze", 7, 32 },
    }
    D.wait(30)
    for _, l in ipairs(looks) do
        D.write8(FOE, l[2])
        D.write8(ALLY, l[3])
        -- A shot every 3 frames for the GIF; -a and -b are the stills.
        for n = 1, 30 do
            D.wait(3)
            D.shot(string.format("%s-%02d", l[1], n))
        end
        D.log(l[1] .. ": foe status " .. D.read32(FOE) .. " ally status " .. D.read32(ALLY))
    end
    D.write8(FOE, 0)
    D.write8(ALLY, 0)
    D.wait(30)
    D.shot("cleared")
    D.fightOnMap("finish", 20, 0, 1, 0)
    D.wait(60)
    D.shot("after")
    D.result("status_looks outcome=" .. D.combatOutcome())
end)
