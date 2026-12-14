-- A quick tour of the new areas for the README GIF: a few seconds walking
-- in each, the living world on (wild Pokémon about). A shot every 4 frames.
dofile(INSTANCE_DIR .. "/../driver_lib.lua")
local D, K = Driver, Driver.KEY

local AREAS = {
    { "ember-springs", MAPS.MAP_EMBER_SPRINGS, 19, 3, K.DOWN },
    { "sunscar-desert", MAPS.MAP_SUNSCAR_DESERT, 40, 23, K.LEFT },
    { "coralline-reef", MAPS.MAP_CORALLINE_REEF, 28, 17, K.LEFT },
    { "gullwing-point", MAPS.MAP_GULLWING_POINT, 19, 35, K.UP },
    { "mirebough-marsh", MAPS.MAP_MIREBOUGH_MARSH, 36, 41, K.LEFT },
    { "sunfair-carnival", MAPS.MAP_SUNFAIR_CARNIVAL, 39, 27, K.LEFT },
    { "mt-frostcrown", MAPS.MAP_MT_FROSTCROWN, 19, 70, K.UP },
    { "nimbus-isle", MAPS.MAP_NIMBUS_ISLE, 13, 21, K.UP },
    { "skyrope-canyon", MAPS.MAP_SKYROPE_CANYON, 8, 44, K.UP },
    { "prism-caverns", MAPS.MAP_PRISM_CAVERNS, 44, 37, K.LEFT },
    { "ironmoor-isle", MAPS.MAP_IRONMOOR_ISLE, 22, 13, K.LEFT },
    { "starfall-isle", MAPS.MAP_STARFALL_ISLE, 35, 38, K.UP },
    { "amberwood-hollow", MAPS.MAP_AMBERWOOD_HOLLOW, 19, 7, K.DOWN },
    { "port-solace", MAPS.MAP_PORT_SOLACE, 24, 7, K.DOWN },
}

D.run(function()
    D.boot()
    D.wait(60)
    D.write8(D.SYM.gAliveShowcase + 2, 1) -- the living world: wild Pokémon about
    for _, a in ipairs(AREAS) do
        D.scene(12, a[2], a[3], a[4])
        D.wait(20)
        for n = 1, 30 do
            if n > 6 and n <= 24 then D.hold(a[5] | K.B, 4) else D.wait(4) end
            D.shot(string.format("%s-%02d", a[1], n))
        end
    end
    D.result("areas tour ok")
end)
