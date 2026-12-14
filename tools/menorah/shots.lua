-- Oldale Square's menorah and October 7 memorial, for the GIF in the PR:
-- walks up to the memorial stone at dusk, reads it, then reads the menorah.
-- Run: python3 tools/world_shots/run.py tools/menorah/shots.lua OUT
-- A shot every 4 frames; message pages are held for a few frames each.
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

local function idle(steps)
    for _ = 1, steps do D.wait(4); snap() end
end

local function read(dir, pages)
    D.hold(dir, 2)
    D.wait(6)
    D.press(K.A, 10)
    for _ = 1, pages do
        idle(14)
        snap(6)
        D.press(K.A, 10)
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
    read(K.UP, 5)
    walk(K.LEFT, 1)
    walk(K.UP, 3) -- the menorah's base blocks the third step
    walk(K.RIGHT, 1)
    read(K.UP, 3)
    idle(10)
    D.result("menorah gif ok")
end)
