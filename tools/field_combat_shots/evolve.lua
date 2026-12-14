-- Evolution right after a fight: a Lv15 Torchic beats a Lv9 Chansey (lots of
-- experience), reaches Lv16 and evolves into Combusken before the player is
-- back on the map.
dofile(INSTANCE_DIR .. "/../driver_lib.lua")
local D, K = Driver, Driver.KEY

D.run(function()
    D.boot()
    D.wait(60)
    D.scene(13, MAPS.MAP_ROUTE101, 10, 12, { give = "TORCHIC", level = 15, lead = true })
    D.fastText()
    D.log("lead " .. D.partyMon(0).nickname .. " Lv" .. D.partyLevel(0, 0))
    D.mech({ species = "CHANSEY", level = 9, wild = true })
    D.fightOnMap("evolve-fight", 20, 0, 1)
    D.log("after fight: Lv" .. D.partyLevel(0, 0) .. " state " .. D.combatState())
    -- The evolution scene: press A/B through it until the map is back.
    local shots = 0
    D.waitFor("back on the map", 4000, function() return D.combatState() == 0 and D.inOverworld() end, function(i)
        if i % 40 == 0 then D.press(K.A, 0) end
        if i % 120 == 60 and shots < 4 then shots = shots + 1; D.shot("evolving-" .. shots) end
    end)
    D.wait(60)
    D.shot("after-evolution")
    D.log("lead now " .. D.partyMon(0).nickname .. " Lv" .. D.partyLevel(0, 0))
    D.result("evolve lead=" .. D.partyMon(0).nickname .. " level=" .. D.partyLevel(0, 0))
end)
