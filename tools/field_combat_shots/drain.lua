-- Drain moves: a hurt Mudkip with Giga Drain fights a wild Snorlax; each
-- hit gives it back half the damage dealt (its HP goes up mid-fight).
dofile(INSTANCE_DIR .. "/../driver_lib.lua")
local D, K = Driver, Driver.KEY

D.run(function()
    D.boot()
    D.wait(60)
    D.scene(13, MAPS.MAP_ROUTE101, 10, 12)
    D.fastText()
    D.mech({ species = "SNORLAX", level = 30, wild = true, hurt = true, moves = { "GIGA_DRAIN" } })
    D.waitFor("the fight", 600, D.inCombat)
    local last, gained, shots = D.combatPlayerHp(), 0, 0
    D.log("start hp " .. last)
    D.waitFor("the fight to end", 6000, function() return D.combatState() == 0 end, function(i)
        local ax, ay = D.allyXY()
        local ex, ey = D.enemyXY()
        local keys = 0
        if ax and ex then
            local dx, dy = ex - ax, ey - ay
            if math.abs(dx) + math.abs(dy) > 3 then
                if math.abs(dx) >= math.abs(dy) then keys = dx < 0 and K.LEFT or K.RIGHT
                else keys = dy < 0 and K.UP or K.DOWN end
            elseif i % 20 == 0 then keys = K.A end
        elseif i % 20 == 0 then keys = K.A end
        D.setKeys(keys)
        local hp = D.combatPlayerHp()
        if hp > last and last > 0 then
            gained = gained + (hp - last)
            D.log(string.format("f%d drained: hp %d -> %d", i, last, hp))
            if shots < 3 then shots = shots + 1 D.wait(6) D.shot("drain-" .. shots) end
        end
        last = hp
    end)
    D.setKeys(0)
    D.result("drain gained=" .. gained .. " outcome=" .. D.combatOutcome())
end)
