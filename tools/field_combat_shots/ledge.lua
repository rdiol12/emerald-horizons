-- Knockback and the map: on Route 102 a wild Geodude appears just above
-- the ledge (row 6, x 20-25); Mudkip gets north of it and Tackles it, and
-- Geodude is pushed off the ledge and falls down it.
dofile(INSTANCE_DIR .. "/../driver_lib.lua")
local D, K = Driver, Driver.KEY
local OFF = 7 -- MAP_OFFSET

D.run(function()
    D.boot()
    D.wait(60)
    D.scene(13, MAPS.MAP_ROUTE102, 18, 5)
    D.fastText()
    D.press(K.RIGHT, 1) -- face east: the Geodude appears 3 tiles ahead
    D.wait(20)
    D.mech({ species = "GEODUDE", level = 20, wild = true, moves = { "TACKLE" } })
    D.waitFor("the fight", 600, D.inCombat)
    local shooting, fell, shots, after, lastEy, lastEx = false, false, 0, -1, nil, nil
    D.waitFor("a fall down the ledge", 4000, function() return shots >= 40 end, function(i)
        local ax, ay = D.allyXY()
        local ex, ey = D.enemyXY()
        local keys = 0
        if ax and ex then
            ax, ay, ex, ey = ax - OFF, ay - OFF, ex - OFF, ey - OFF
            if lastEy == 6 and ey == 7 and ex >= 20 and ex <= 25 and not fell then
                fell = true
                after = 40
                D.log("fell: foe from row 5 to row 7 at x " .. ex)
            end
            if ey ~= lastEy or ex ~= lastEx then
                local h1, h2 = D.combatHits()
                D.log(string.format("f%d foe %d,%d ally %d,%d hits %d/%d", i, ex, ey, ax, ay, h1, h2))
            end
            lastEy, lastEx = ey, ex
            local tx, ty
            if ey == 5 and ex >= 20 and ex <= 25 then
                tx, ty = ex, 4 -- get north of it
            else
                tx, ty = 22, 4 -- wait above the ledge
            end
            if ax ~= tx or ay ~= ty then
                if ax ~= tx then keys = ax < tx and K.RIGHT or K.LEFT
                else keys = ay < ty and K.DOWN or K.UP end
                if ex == ax + (keys == K.RIGHT and 1 or keys == K.LEFT and -1 or 0)
                   and ey == ay + (keys == K.DOWN and 1 or keys == K.UP and -1 or 0) then
                    keys = K.UP -- go around it
                end
            elseif tx == ex and ty == ey - 1 then
                keys = (i % 2 == 0) and K.DOWN or K.A
            end
            if fell and ey == 5 then shooting = true end
            if shooting and i % 3 == 0 and shots < 40 then
                shots = shots + 1
                D.shot(string.format("ledge-%02d", shots))
            end
        end
        if not ax and i % 20 == 0 then keys = K.A end -- fainted: send the next one
        if fell and after > 0 then after = after - 1 end
        D.setKeys(keys)
        if i % 120 == 0 then
            D.log("ally " .. tostring(ax) .. "," .. tostring(ay) .. " foe " .. tostring(ex) .. "," .. tostring(ey))
        end
    end)
    D.setKeys(0)
    D.result("ledge fell=" .. tostring(fell))
end)
