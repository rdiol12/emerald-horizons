-- A short clip of each roaming weather for the GIF in docs/images: the
-- rainstorm over Route 118, the sandstorm over Route 117 and the snow
-- squall over Route 116, walking a few steps in each. A shot every 4 frames.
dofile(INSTANCE_DIR .. "/../driver_lib.lua")
local D, K = Driver, Driver.KEY

local CLIPS = {
    { "rain", 15, MAPS.MAP_ROUTE118, 52, 10, K.LEFT },
    { "sand", 7, MAPS.MAP_ROUTE117, 30, 16, K.RIGHT },
    { "snow", 7, MAPS.MAP_ROUTE116, 8, 15, K.RIGHT },
}

D.run(function()
    D.boot()
    D.wait(60)
    for _, c in ipairs(CLIPS) do
        D.scene(c[2], c[3], c[4], c[5])
        D.wait(400)
        for n = 1, 45 do
            if n > 10 and n <= 30 then D.hold(c[6], 4) else D.wait(4) end
            D.shot(string.format("%s-%02d", c[1], n))
        end
    end
    D.result("weather gif ok")
end)
