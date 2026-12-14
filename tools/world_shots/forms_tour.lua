-- The regional forms for the README GIF: each one following the player at
-- home (Starfall Isle or Amberwood Hollow). A shot every 4 frames.
dofile(INSTANCE_DIR .. "/../driver_lib.lua")
local D, K = Driver, Driver.KEY

local FORMS = {
    { "WINGULL_STARFALL", MAPS.MAP_STARFALL_ISLE, 40, 28, K.LEFT },
    { "PELIPPER_STARFALL", MAPS.MAP_STARFALL_ISLE, 40, 28, K.LEFT },
    { "LUVDISC_STARFALL", MAPS.MAP_STARFALL_ISLE, 40, 28, K.LEFT },
    { "TEDDIURSA_AMBERWOOD", MAPS.MAP_AMBERWOOD_HOLLOW, 33, 10, K.LEFT },
    { "URSARING_AMBERWOOD", MAPS.MAP_AMBERWOOD_HOLLOW, 33, 10, K.LEFT },
}

D.run(function()
    D.boot()
    D.wait(60)
    for _, f in ipairs(FORMS) do
        D.scene(14, f[2], f[3], f[4], { give = f[1], level = 40, lead = true })
        D.wait(60)
        local tag = f[1]:lower():gsub("_", "-")
        for n = 1, 28 do
            if n > 4 and n <= 20 then D.hold(f[5], 4) else D.wait(4) end
            D.shot(string.format("%s-%02d", tag, n))
        end
    end
    D.result("forms tour ok")
end)
