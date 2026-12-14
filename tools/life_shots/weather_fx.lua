-- Weather on people, wind, ripples, puddle Pokémon and frozen ponds
-- (docs/alive.md), on Route 102.
dofile(INSTANCE_DIR .. "/../driver_lib.lua")
local D, K = Driver, Driver.KEY
local SUNNY, RAIN, SNOW, SANDSTORM = 2, 3, 4, 8

local function season(n) D.write8(D.SYM.gLifeShowcase + 2, n) end
local function forceOnNextMap(w) D.write8(D.SYM.gAliveShowcase + 3, w) end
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
local function walk(key, prefix, count)
    D.setKeys(key)
    for i = 1, count do
        D.shot(string.format("%s-%02d", prefix, i))
        D.wait(3)
    end
    D.setKeys(0)
end

D.run(function()
    D.boot()
    D.wait(60)
    D.write8(D.SYM.gAliveShowcase + 2, 1) -- the living world

    -- Rain: drips, ripples, Pokémon in the puddles, then walking off.
    season(2)
    forceOnNextMap(RAIN)
    D.scene(13, MAPS.MAP_ROUTE102, 38, 12)
    frames("rain", 30, 30)
    walk(K.DOWN, "rain-walk", 16)
    frames("rain-after", 6, 20)

    -- Sandstorm: dust piles up, shaken off brown.
    forceOnNextMap(SANDSTORM)
    D.scene(13, MAPS.MAP_ROUTE102, 37, 8)
    frames("sand", 12, 50)
    walk(K.DOWN, "sand-walk", 16)

    -- Snow with wind gusts: the flakes blow sideways, the tall grass rustles.
    forceOnNextMap(SNOW)
    D.scene(13, MAPS.MAP_ROUTE102, 37, 8)
    frames("wind", 80, 8)

    -- Snow lying: the pond is frozen over and walkable; when the snow stops
    -- it thaws once nobody is on it.
    forceOnNextMap(SNOW)
    D.scene(13, MAPS.MAP_ROUTE102, 37, 6)
    D.wait(120)
    D.shot("frozen")
    walk(K.RIGHT, "ice-walk", 24)
    D.wait(30)
    D.shot("on-ice")
    weatherNow(SUNNY)
    frames("thaw-on-ice", 6, 60)
    walk(K.LEFT, "off-ice", 24)
    frames("thaw", 8, 60)
end)
