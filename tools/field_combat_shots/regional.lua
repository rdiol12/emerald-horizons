-- Real-time fights in the new areas with the regional forms: an Amberwood
-- Ursaring against a wild Amberwood Teddiursa in Amberwood Hollow, then a
-- Starfall Pelipper against a wild Starfall Wingull on Starfall Isle.
-- Shots every 4 frames, for the GIF in docs/images.
dofile(INSTANCE_DIR .. "/../driver_lib.lua")
local D, K = Driver, Driver.KEY

local FIGHTS = {
    { "amberwood", MAPS.MAP_AMBERWOOD_HOLLOW, 33, 10, 16, "URSARING_AMBERWOOD", "TEDDIURSA_AMBERWOOD" },
    { "starfall", MAPS.MAP_STARFALL_ISLE, 40, 28, 13, "PELIPPER_STARFALL", "WINGULL_STARFALL" },
}

D.run(function()
    D.boot()
    D.wait(60)
    for _, f in ipairs(FIGHTS) do
        local name, map, x, y, hour, mine, wild = f[1], f[2], f[3], f[4], f[5], f[6], f[7]
        D.scene(hour, map, x, y, { give = mine, level = 30, lead = true })
        D.fastText()
        D.wait(30)
        D.mech({ species = wild, level = 24, wild = true })
        D.fightOnMap(name, 14, 4, 1, 110)
        D.log(name .. " outcome " .. D.combatOutcome())
        D.wait(60)
    end
    D.result("regional ok")
end)
