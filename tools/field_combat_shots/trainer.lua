-- A trainer battle on the map: the trainer spots the player, talks, then
-- sends out their Pokémon one at a time; after the last one the trainer's
-- script goes on as after a battle (prize money, their defeated line).
dofile(INSTANCE_DIR .. "/../driver_lib.lua")
local D, K = Driver, Driver.KEY

D.run(function()
    D.boot()
    D.wait(60)
    -- Youngster Allen on Route 102 looks down three tiles.
    D.scene(13, MAPS.MAP_ROUTE102, 19, 9)
    D.fastText()
    D.hold(K.UP, 34)
    D.waitFor("the trainer's fight", 1500, D.inCombat, function(i)
        if i % 30 == 0 then D.press(K.A, 0) end
    end)
    D.wait(20)
    D.shot("trainer-sends-out")
    D.log("kind " .. D.combatKind() .. " enemy hp " .. D.combatEnemyHp())
    D.fightOnMap("trainer-fight", 25, 30)
    local landed, taken = D.combatHits()
    D.log("outcome " .. D.combatOutcome() .. " landed " .. landed .. " taken " .. taken)
    D.wait(10)
    D.shot("trainer-after")
    D.wait(70)
    D.shot("trainer-defeated-text")
    D.waitFor("the trainer's script", 1200, function() return D.read8(D.SYM.sLockFieldControls) == 0 end, function(i)
        if i % 30 == 0 then D.press(K.A, 0) end
    end)
    D.result("trainer outcome=" .. D.combatOutcome() .. " landed=" .. landed .. " taken=" .. taken)
    D.hold(K.DOWN, 20)
    D.shot("walk-away")
end)
