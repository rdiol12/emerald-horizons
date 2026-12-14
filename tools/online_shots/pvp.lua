-- Two players fight in real time on the map (src/field_combat.c, the talk
-- menu's Battle): TEST1 talks to TEST2 (next to them) and picks Battle, TEST2 accepts, and
-- both steer their Pokémon at the other's and attack until one side is out
-- of Pokémon. Shots every 3 frames on TEST1's screen, for the GIF.
dofile(INSTANCE_DIR .. "/../lib.lua")
local D, K = Driver, Driver.KEY
local FC = function() return D.SYM.gFieldCombat end
-- The driver's emulator calls (the same ones its helpers use).
local E = {}
for _, m in ipairs({ "read8", "read16", "setKeys" }) do
    E[m] = function(...) return coroutine.yield({ method = m, args = { ... } }) end
end

local function state() return E.read8(FC()) end
local function objXY(offset)
    local id = E.read8(FC() + offset)
    if id >= 64 then return nil end
    local o = D.SYM.gObjectEvents + id * 0x24
    local function s16(v) if v >= 0x8000 then return v - 0x10000 end return v end
    return s16(E.read16(o + 0x10)), s16(E.read16(o + 0x12))
end

-- Walks up to the other Pokémon and attacks, as a person would; A also
-- sends the next one out after a faint.
local function fight(shots)
    local n, still, detour, lastX, lastY = 0, 0, 0, nil, nil
    D.waitFor("the fight to end", 12000, function() return state() == 0 end, function(i)
        local ax, ay = objXY(0x10)
        local ex, ey = objXY(3)
        local keys = 0
        if ax and ex then
            local dx, dy = ex - ax, ey - ay
            if ax == lastX and ay == lastY then still = still + 1 else still = 0 end
            lastX, lastY = ax, ay
            if still > 30 then detour = 16 end
            if math.abs(dx) + math.abs(dy) > 1 then
                if detour > 0 then
                    detour = detour - 1
                    keys = math.abs(dx) >= math.abs(dy) and K.UP or K.LEFT
                elseif math.abs(dx) >= math.abs(dy) then
                    keys = dx < 0 and K.LEFT or K.RIGHT
                else
                    keys = dy < 0 and K.UP or K.DOWN
                end
            elseif i % 36 == 0 then
                keys = K.A
            end
        elseif i % 20 == 0 then
            keys = K.A
        end
        E.setKeys(keys)
        if i % 120 == 0 then
            D.log(string.format("fight: state %d ally %s,%s foe %s,%s hp %d/%d hits %d/%d", state(),
                tostring(ax), tostring(ay), tostring(ex), tostring(ey),
                E.read16(FC() + 8), E.read16(FC() + 4), E.read16(FC() + 12), E.read16(FC() + 14)))
        end
        if shots and i % 3 == 0 and n < 400 then
            n = n + 1
            D.shot(string.format("pvp-%03d", n))
        end
    end)
    E.setKeys(0)
end

D.run(function()
    D.boot()
    D.waitFor("the server", 600, D.online)
    if INSTANCE == 2 then
        D.scene(12, MAPS.MAP_OLDALE_TOWN, 12, 14, {})
        -- The invite: YES is picked first.
        D.waitFor("the fight to start", 5000, function() return state() ~= 0 end, function(i)
            if i == 1500 then D.shot("p2-invite") end
            if i % 40 == 20 then D.press(K.A, 0) end
        end)
        D.log("P2 kind " .. E.read8(FC() + 1))
        D.waitFor("the fight to go", 1800, function() return state() == 2 end)
        fight(false)
        D.log("P2 outcome " .. E.read8(FC() + 2))
        D.wait(300)
        D.result("ok")
        return
    end
    D.scene(12, MAPS.MAP_OLDALE_TOWN, 11, 14, {})
    D.wait(240)
    -- Online notices (a fishing tourney...) may be up: B closes them.
    for _ = 1, 6 do D.press(K.B, 30) end
    D.wait(120)
    for _ = 1, 4 do D.press(K.B, 30) end
    D.hold(K.RIGHT, 2)
    D.wait(20)
    D.press(K.A, 60)
    D.shot("pvp-menu")
    D.press(K.A, 20) -- Battle
    D.waitFor("the fight to start", 1800, function() return state() == 2 end, function(i)
        if i == 30 then D.shot("pvp-waiting") end
    end)
    D.log("P1 kind " .. E.read8(FC() + 1))
    D.wait(30)
    fight(true)
    D.log("P1 outcome " .. E.read8(FC() + 2))
    for k = 1, 30 do D.wait(4); D.shot(string.format("pvp-end-%02d", k)) end
    D.result("ok")
end)
