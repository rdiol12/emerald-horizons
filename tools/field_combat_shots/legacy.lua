-- Battles that used to go to the battle screen, now on the map: the
-- Slateport Battle Tent referee's battle against a Battle Frontier trainer
-- (src/mechanics_battle.c, through FieldCombat_StartLegacy), then a Safari
-- Zone Pokémon caught with SAFARI BALLS.
dofile(INSTANCE_DIR .. "/../driver_lib.lua")
local D, K = Driver, Driver.KEY

D.run(function()
    D.boot()
    D.wait(60)
    D.scene(13, MAPS.MAP_SLATEPORT_CITY_BATTLE_TENT_LOBBY, 9, 7, { give = "BLAZIKEN", level = 50, lead = true })
    D.fastText()
    D.mech({ fixMoves = true, moves = { "FLAMETHROWER", "CLOSE_COMBAT", "BRAVE_BIRD", "EARTHQUAKE" } })
    D.hold(K.UP, 2)
    D.wait(10)
    for _ = 1, 4 do D.step(K.A, "intro") end
    D.step(K.A, "menu")
    D.step(K.A, "help")
    D.step(K.A, "help")
    D.step(K.A, "help")
    D.step(K.A, "ready")
    D.step(K.A, "opponent")
    D.step(K.A, "start", 60)
    D.waitFor("the fight on the map", 900, D.inCombat, function(i)
        if i % 30 == 0 then D.press(K.A, 0) end
    end)
    D.log("tent: kind " .. D.combatKind() .. ", in the overworld " .. tostring(D.inOverworld()))
    D.fightOnMap("tent", 24, 30, 1, 6)
    D.log("tent: outcome " .. D.combatOutcome())
    D.wait(60)
    D.shot("tent-after")
    D.step(K.A, "tent-after")
    D.step(K.A, "tent-after")
    for _ = 1, 4 do D.press(K.B, 20) end

    -- The Safari Zone: SAFARI BALLS (SELECT), not the bag's.
    D.scene(13, MAPS.MAP_SAFARI_ZONE_SOUTH, 32, 31, {})
    D.mech({ var = { 2188, 1 } }) -- FLAG_SYS_SAFARI_MODE
    D.write8(D.SYM.gNumSafariBalls, 3)
    D.mech({ species = "MAGIKARP", level = 5, wild = true })
    D.waitFor("the Safari fight", 900, D.inCombat)
    D.log("safari: kind " .. D.combatKind() .. ", balls " .. D.read8(D.SYM.gNumSafariBalls))
    D.wait(40)
    D.shot("safari-1")
    D.waitFor("the Safari fight to end", 3000, function() return D.combatState() == 0 end, function(i)
        if i % 60 == 0 then D.press(K.SELECT, 0) end
        if i % 60 == 20 then D.shot("safari-throw") end
    end)
    D.log("safari: outcome " .. D.combatOutcome() .. ", balls " .. D.read8(D.SYM.gNumSafariBalls))
    D.wait(120)
    D.shot("safari-after")
    D.result("ok")
end)
