-- Wild Pokémon fought on the map: the player's Pokémon steps out and the
-- D-pad moves it (the player stays put); the wild one chases it, rears up
-- before each attack, and hits knock the target back. R opens the switch
-- menu. Then a weak one is caught with SELECT.
dofile(INSTANCE_DIR .. "/../driver_lib.lua")
local D, K = Driver, Driver.KEY

D.run(function()
    D.boot()
    D.wait(60)
    D.scene(13, MAPS.MAP_ROUTE101, 10, 12, { item = "POKE_BALL" })
    D.fastText()

    D.mech({ species = "LINOONE", level = 30, wild = true })
    D.waitFor("the fight", 600, D.inCombat)
    D.wait(10)
    D.shot("wild-appears")
    local ax, ay = D.allyXY()
    local ex, ey = D.enemyXY()
    D.log("ally " .. tostring(ax) .. "," .. tostring(ay) .. " enemy " .. tostring(ex) .. "," .. tostring(ey))
    -- The Pokémon walks; the player doesn't.
    D.hold(K.LEFT, 20)
    D.wait(4)
    local bx, by = D.allyXY()
    D.log("ally moved to " .. tostring(bx) .. "," .. tostring(by))
    D.shot("wild-move")
    -- Swap to the second Pokémon: R, then A.
    D.press(K.R, 2) D.wait(6)
    D.shot("wild-switch-menu")
    D.press(K.A, 2) D.wait(20)
    D.shot("wild-switched")
    D.log("slot " .. D.read8(D.SYM.gFieldCombat + 0x11))
    D.fightOnMap("wild-fight", 20, 40, 1)
    local landed, taken = D.combatHits()
    D.result("fight outcome=" .. D.combatOutcome() .. " landed=" .. landed .. " taken=" .. taken
        .. " moved=" .. tostring(bx ~= ax or by ~= ay))
    D.wait(90)
    D.shot("after-fight")

    -- Catching: a weak one, a ball thrown every half second.
    D.mech({ species = "ZIGZAGOON", level = 3, wild = true })
    D.waitFor("the fight", 600, D.inCombat)
    D.wait(10)
    D.waitFor("the catch", 3000, function() return D.combatState() == 0 end, function(i)
        if i % 30 == 0 then D.setKeys(K.SELECT) else D.setKeys(0) end
    end)
    D.result("catch outcome=" .. D.combatOutcome() .. " party=" .. D.partyCount())
    D.wait(30)
    D.shot("after-catch")
end)
