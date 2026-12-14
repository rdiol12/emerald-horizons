-- Two players online in Oldale Town for the README GIF: TEST2 walks up and
-- around TEST1, who watches (a shot every 4 frames on TEST1's screen).
dofile(INSTANCE_DIR .. "/../lib.lua")
local D, K = Driver, Driver.KEY

D.run(function()
    D.boot()
    D.waitFor("the server", 600, D.online)
    if INSTANCE == 2 then
        D.scene(12, MAPS.MAP_OLDALE_TOWN, 6, 12, {})
        D.wait(240)
        local path = { K.RIGHT, K.RIGHT, K.RIGHT, K.DOWN, K.DOWN, K.RIGHT, K.RIGHT,
                       K.DOWN, K.LEFT, K.LEFT, K.LEFT, K.UP, K.UP, K.UP, K.RIGHT, K.RIGHT }
        for _ = 1, 3 do
            for _, k in ipairs(path) do D.hold(k, 16) end
        end
        D.wait(600)
        D.result("ok")
        return
    end
    D.scene(12, MAPS.MAP_OLDALE_TOWN, 11, 14, {})
    D.wait(200)
    for n = 1, 150 do
        D.wait(4)
        if n % 50 == 25 then D.hold(K.UP, 2) end
        D.shot(string.format("together-%03d", n))
    end
    D.result("ok")
end)
