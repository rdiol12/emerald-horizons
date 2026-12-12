-- Wild Pokémon fought on the map: it appears next to the player, chases
-- them, both sides attack in real time, and the map keeps going. Then one
-- is worn down and caught with SELECT.
dofile(INSTANCE_DIR .. "/../driver_lib.lua")
local D, K = Driver, Driver.KEY

D.run(function()
    D.boot()
    D.wait(60)
    D.scene(13, MAPS.MAP_ROUTE101, 10, 12, { item = "POKE_BALL" })
    D.fastText()

    -- A close fight: the wild one is nearly as strong.
    D.mech({ species = "LINOONE", level = 30, wild = true })
    D.waitFor("the fight", 600, D.inCombat)
    D.wait(10)
    D.shot("wild-appears")
    D.log("kind " .. D.combatKind() .. " enemy hp " .. D.combatEnemyHp() .. " player hp " .. D.combatPlayerHp())
    -- Run away a few steps: it chases.
    D.hold(K.LEFT, 24)
    D.wait(20)
    D.shot("wild-chases")
    D.fightOnMap("wild-fight", 25, 40)
    local landed, taken = D.combatHits()
    D.log("outcome " .. D.combatOutcome() .. " hits landed " .. landed .. " taken " .. taken)
    D.result("fight outcome=" .. D.combatOutcome() .. " landed=" .. landed .. " taken=" .. taken)
    D.wait(90)

    -- Catching: a weak one, a ball thrown every half second.
    D.mech({ species = "ZIGZAGOON", level = 3, wild = true })
    D.waitFor("the fight", 600, D.inCombat)
    D.wait(10)
    D.waitFor("the catch", 3000, function() return D.combatState() == 0 end, function(i)
        if i % 30 == 0 then D.setKeys(K.SELECT) else D.setKeys(0) end
        if i == 61 then D.shot("catch-throw") end
    end)
    D.log("catch outcome " .. D.combatOutcome() .. " party " .. D.partyCount())
    D.result("catch outcome=" .. D.combatOutcome() .. " party=" .. D.partyCount())
    D.wait(30)
    D.shot("after-catch")
end)
