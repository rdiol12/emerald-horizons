-- Frozen ponds are real ice: one tap and the player slides across
-- (docs/alive.md), on Route 102's pond.
dofile(INSTANCE_DIR .. "/../driver_lib.lua")
local D, K = Driver, Driver.KEY
local SNOW = 4

local function season(n) D.write8(D.SYM.gLifeShowcase + 2, n) end
local function forceOnNextMap(w) D.write8(D.SYM.gAliveShowcase + 3, w) end
local n = 0
local function film(count, every)
    for i = 1, count do
        n = n + 1
        D.shot(string.format("ice-%03d", n))
        D.wait(every)
    end
end
local function tap(key)
    D.setKeys(key)
    D.wait(8)
    D.setKeys(0)
end

D.run(function()
    D.boot()
    D.wait(60)
    D.write8(D.SYM.gAliveShowcase + 2, 1) -- the living world (it freezes ponds)
    season(2)
    forceOnNextMap(SNOW)
    -- Ponds only freeze once the player can Surf (the Balance Badge).
    local sb = D.read32(D.SYM.gSaveBlock1Ptr)
    D.write8(sb + 4989, D.read8(sb + 4989) | 8) -- FLAG_BADGE05_GET
    D.scene(13, MAPS.MAP_ROUTE102, 39, 5)
    D.wait(120)
    for _ = 1, 3 do D.press(K.B, 30) end -- the badge's guide notice
    tap(K.RIGHT); film(4, 6)
    tap(K.RIGHT); film(40, 3)
    tap(K.UP);    film(30, 3)
    tap(K.LEFT);  film(40, 3)
    tap(K.DOWN);  film(30, 3)
    tap(K.LEFT);  film(30, 3)
    film(6, 6)
end)
