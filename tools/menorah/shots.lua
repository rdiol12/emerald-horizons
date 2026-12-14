-- Oldale Square's menorah and October 7 memorial, for the GIF in the PR:
-- walks up to the memorial stone at dusk and reads it, then the stone for
-- Yossi Tahar and the names stone, then the menorah.
-- Run: python3 tools/world_shots/run.py tools/menorah/shots.lua OUT
-- A shot every 4 frames; each message page is held for a moment.
dofile(INSTANCE_DIR .. "/../driver_lib.lua")
local D, K = Driver, Driver.KEY
local n = 0

local function snap(frames)
    for _ = 1, frames or 1 do
        n = n + 1
        D.shot(string.format("f%03d", n))
    end
end

local function walk(dir, tiles)
    for _ = 1, tiles * 4 do
        D.hold(dir, 4)
        snap()
    end
    D.setKeys(0)
end

-- Walks left or right until the player stands on map column x.
local function walkToX(x)
    for _ = 1, 200 do
        local px = D.pos()
        if px == x then break end
        D.hold(px < x and K.RIGHT or K.LEFT, 4)
        snap()
    end
    D.setKeys(0)
    D.wait(8)
end

local function idle(steps)
    for _ = 1, steps do D.wait(4); snap() end
end

-- Reads the sign in direction dir: holds on each page until the message
-- closes (sLockFieldControls clears).
local function read(dir)
    D.wait(16)
    D.hold(dir, 6)
    D.setKeys(0)
    D.wait(16)
    D.press(K.A, 10)
    for _ = 1, 30 do
        idle(16)
        snap(4)
        D.press(K.A, 20)
        if D.read8(D.SYM.sLockFieldControls) == 0 then break end
    end
    idle(4)
end

D.run(function()
    D.boot()
    D.wait(60)
    D.scene(19, MAPS.MAP_OLDALE_TOWN, 27, 16)
    D.wait(200)
    idle(10)
    walk(K.UP, 3)
    idle(12)
    read(K.UP)
    walkToX(24)
    read(K.UP) -- Yossi Tahar
    walkToX(30)
    read(K.UP) -- the names
    walkToX(28)
    walk(K.UP, 2) -- between the stones, up to the menorah
    walkToX(27)
    read(K.UP)
    idle(10)
    D.result("menorah gif ok")
end)
