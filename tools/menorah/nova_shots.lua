-- The Nova festival memorial grove (tools/areas/nova.py), for the GIF in
-- the PR: the guide in Oldale Square takes you there, then a walk up the
-- path, the memorial stone, one person's memorial, the flower circle, the shelter and
-- the butterflies.
-- Run: python3 tools/world_shots/run.py tools/menorah/nova_shots.lua OUT
dofile(INSTANCE_DIR .. "/../driver_lib.lua")
local D, K = Driver, Driver.KEY
local n = 0

local function snap(frames)
    for _ = 1, frames or 1 do
        n = n + 1
        D.shot(string.format("f%03d", n))
    end
end

local function idle(steps)
    for _ = 1, steps do D.wait(4); snap() end
end

-- Walks until the player stands on column x (or row y).
local function walkTo(x, y)
    for _ = 1, 300 do
        local px, py = D.pos()
        local key
        if x and px ~= x then key = px < x and K.RIGHT or K.LEFT
        elseif y and py ~= y then key = py < y and K.DOWN or K.UP
        else break end
        D.hold(key, 4)
        snap()
    end
    D.setKeys(0)
    D.wait(8)
end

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
    D.scene(16, MAPS.MAP_OLDALE_TOWN, 21, 12)
    D.wait(200)
    idle(6)
    read(K.RIGHT)                 -- the guide: yes, take me there
    D.waitFor("the grove", 900, Driver.inOverworld)
    D.wait(60)
    idle(16)
    walkTo(nil, 22)
    walkTo(18, nil)
    read(K.RIGHT)                 -- the memorial stone
    walkTo(16, nil)
    walkTo(nil, 14)
    idle(8)
    walkTo(13, nil)
    read(K.UP)                    -- a memorial (Ori Danino, 13,13)
    walkTo(16, nil)
    walkTo(nil, 7)
    idle(10)
    walkTo(7, nil)
    walkTo(nil, 6)
    read(K.UP)                    -- the shelter
    walkTo(24, nil)
    walkTo(nil, 6)
    read(K.UP)                    -- the butterflies
    idle(10)
    D.result("nova gif ok")
end)
