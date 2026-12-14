-- Weather on the scenery (docs/life.md): the trees and grass of Route 102
-- follow the weather on the map, not only the season. Snow starts and stops
-- while the player stands there (frames for a GIF), then a rain front in
-- winter, a winter snowfall, a sandstorm and autumn rain.
dofile(INSTANCE_DIR .. "/../driver_lib.lua")
local D = Driver
local SUNNY, RAIN, SNOW, SANDSTORM = 2, 3, 4, 8

local function season(n) D.write8(D.SYM.gLifeShowcase + 2, n) end
local function forceOnNextMap(w) D.write8(D.SYM.gAliveShowcase + 3, w) end
-- The weather changes on the map now, as when a roaming front arrives:
-- the saved weather (gSaveBlock1.weather), and SetNextWeather's writes to
-- gWeather (finishStep = 0, nextWeather).
local function weatherNow(w)
    D.write8(D.read32(D.SYM.gSaveBlock1Ptr) + 46, w)
    D.write8(D.SYM.gWeather + 526, 0)
    D.write8(D.SYM.gWeather + 527, 0)
    D.write8(D.SYM.gWeather + 529, w)
end
local function frames(prefix, count, every)
    for i = 1, count do
        D.shot(string.format("%s-%02d", prefix, i))
        D.wait(every)
    end
end

D.run(function()
    D.boot()
    D.wait(60)
    D.write8(D.SYM.gAliveShowcase + 2, 1) -- the living world (snow on the ground, puddles)

    -- Summer, clear sky.
    season(2)
    forceOnNextMap(SUNNY)
    D.scene(13, MAPS.MAP_ROUTE102, 30, 9)
    D.wait(450)
    D.shot("summer-clear")
    -- It starts to snow: the leaves whiten and the ground snows over in
    -- patches, over about 12 seconds.
    weatherNow(SNOW)
    frames("live-snow", 32, 30)
    D.wait(120)
    D.shot("summer-snowing")
    -- The snow stops: it melts in patches, meltwater pools form, and they
    -- dry up one by one after a while.
    weatherNow(SUNNY)
    frames("live-thaw", 45, 40)
    D.shot("summer-thawed")
    -- A rain shower: puddles form one by one, and drain when it stops.
    weatherNow(RAIN)
    frames("live-rain", 16, 40)
    weatherNow(SUNNY)
    frames("live-dry", 14, 40)

    -- Winter: a rain front shows bare, wet trees, not snowy ones.
    season(4)
    forceOnNextMap(RAIN)
    D.scene(13, MAPS.MAP_ROUTE102, 30, 9)
    D.wait(450)
    D.shot("winter-rain")
    -- Winter with a clear sky gets its snow, and with it the white trees.
    forceOnNextMap(SUNNY)
    D.scene(13, MAPS.MAP_ROUTE102, 30, 9)
    D.wait(450)
    D.shot("winter-snow")

    -- A sandstorm dusts the trees, and autumn rain soaks the red leaves.
    season(2)
    forceOnNextMap(SANDSTORM)
    D.scene(13, MAPS.MAP_ROUTE102, 30, 9)
    D.wait(450)
    D.shot("summer-sandstorm")
    season(3)
    forceOnNextMap(RAIN)
    D.scene(13, MAPS.MAP_ROUTE102, 30, 9)
    D.wait(450)
    D.shot("autumn-rain")
    forceOnNextMap(SUNNY)
    D.scene(13, MAPS.MAP_ROUTE102, 30, 9)
    D.wait(450)
    D.shot("autumn-clear")
end)
