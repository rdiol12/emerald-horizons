-- A wild Pokémon wandering on the map: walking into it starts the fight
-- right there (its "!" and cry first), with no battle screen.
dofile(INSTANCE_DIR .. "/../driver_lib.lua")
local D, K = Driver, Driver.KEY

-- The nearest wandering wild Pokémon (local ids 249-252): x, y or nil.
local function nearestWild()
    local best, bx, by
    local px, py = D.read16(D.SYM.gObjectEvents + 16), D.read16(D.SYM.gObjectEvents + 18)
    for id = 1, 63 do
        local a = D.SYM.gObjectEvents + id * 36
        local lid = D.read8(a + 8)
        if (D.read8(a) & 1) == 1 and lid >= 249 and lid <= 252 then
            local x, y = D.read16(a + 16), D.read16(a + 18)
            local d = math.abs(x - px) + math.abs(y - py)
            if not best or d < best then best, bx, by = d, x, y end
        end
    end
    return bx, by, px, py
end

D.run(function()
    D.boot()
    D.wait(60)
    D.write8(D.SYM.gAliveShowcase + 2, 1) -- the living world (and its wild Pokémon) on a test boot
    D.scene(13, MAPS.MAP_ROUTE101, 10, 12)
    D.fastText()
    -- They appear around the player in the grass while walking.
    D.waitFor("a wild Pokémon on the map", 6000, function() return nearestWild() ~= nil end, function(i)
        D.setKeys((i // 48) % 2 == 0 and K.RIGHT or K.LEFT)
    end)
    D.setKeys(0)
    D.shot("owe-wandering")
    -- Walk toward it until the fight starts.
    D.waitFor("the fight", 3000, D.inCombat, function(i)
        local x, y, px, py = nearestWild()
        if not x then D.setKeys(0) return end
        if i % 32 < 16 then
            if x < px then D.setKeys(K.LEFT) elseif x > px then D.setKeys(K.RIGHT)
            elseif y < py then D.setKeys(K.UP) else D.setKeys(K.DOWN) end
        else
            if y < py then D.setKeys(K.UP) elseif y > py then D.setKeys(K.DOWN)
            elseif x < px then D.setKeys(K.LEFT) else D.setKeys(K.RIGHT) end
        end
    end)
    D.setKeys(0)
    D.wait(10)
    D.shot("owe-fight")
    D.fightOnMap("owe-fight", 20, 0)
    D.log("outcome " .. D.combatOutcome())
    D.wait(20)
    D.shot("owe-after")
    D.hold(K.DOWN, 20)
    D.result("owe outcome=" .. D.combatOutcome() .. " locked=" .. D.read8(D.SYM.sLockFieldControls))
end)
