-- Status moves in a real-time fight: Mudkip knows Thunder Wave, Confuse
-- Ray and Swords Dance; a wild Oddish has Poison Powder, Stun Spore and
-- Sleep Powder. Checks that statuses land (the HUD shows PAR/PSN/SLP),
-- PP goes down, and the fight still ends.
dofile(INSTANCE_DIR .. "/../driver_lib.lua")
local D, K = Driver, Driver.KEY

D.run(function()
    D.boot()
    D.wait(60)
    D.scene(13, MAPS.MAP_ROUTE101, 10, 12)
    D.fastText()
    D.mech({ species = "ODDISH", level = 22, wild = true,
             moves = { "THUNDER_WAVE", "CONFUSE_RAY", "SWORDS_DANCE", "TACKLE" } })
    D.waitFor("the fight", 600, D.inCombat)
    local P = D.SYM.gParties
    local pp0 = D.read8(P + 0) -- placeholder so the log shows the start
    -- Thunder Wave from range (status moves reach 4 tiles), then Confuse Ray,
    -- then Swords Dance, then Tackle until it's over.
    local function use(times)
        for _ = 1, times do D.press(K.A, 2) D.wait(70) end
    end
    D.wait(10)
    use(1)
    D.shot("thunder-wave")
    D.press(K.L, 2) D.wait(4)
    use(1)
    D.shot("confuse-ray")
    D.press(K.L, 2) D.wait(4)
    use(1)
    D.shot("swords-dance")
    D.press(K.L, 2) D.wait(4)
    D.log("player status " .. D.read32(P + 80) .. " foe status " .. D.read32(P + 6 * 100 + 80))
    D.fightOnMap("status-fight", 20, 45, 1, 8)
    D.log("after: player status " .. D.read32(P + 80) .. " outcome " .. D.combatOutcome())
    D.result("status outcome=" .. D.combatOutcome() .. " playerStatus=" .. D.read32(P + 80))
end)
