-- Chat balloons and proximity voice (docs/talk.md), all inside the game. Two
-- players meet in Oldale Town. Player 1 opens the emote wheel, presses
-- SELECT and types "Hi" and a smile on the typing strip at the bottom of the
-- map (the map stays in view): both games show it in a balloon above player
-- 1. Then player 2 switches the mic on from the wheel (START) and talks (the
-- harness's test tone stands in for the microphone): player 2 sees the mic
-- in the corner, player 1 sees a speaker over player 2's head and hears it,
-- loud next to each other and fading as player 2 walks away.
-- Run with run_chat_e2e.py.

dofile(INSTANCE_DIR .. "/../driver_lib.lua")
local D = Driver
local K = D.KEY
local CHAT = D.SYM.gPlayerChatMailbox

local function inTail() return emu:read8(CHAT + 0x0B) end
local function micState() return emu:read8(CHAT + 0x26D) end
local function talking(i) return emu:read16(CHAT + 0x270 + 2 * (i or 0)) end

-- Waits until the game has shown `n` lines in all.
local function waitForLines(desc, n, timeout)
    D.waitFor(desc, timeout or 1800, function() return inTail() >= n end)
end

-- A few shots in a row, for the docs' GIF.
local function burst(name, count, every)
    for i = 1, count do
        D.shot(name .. i)
        D.wait(every)
    end
end

local function times(n, key, name)
    for _ = 1, n do
        D.press(key, 4)
        if name then D.shot(name) end
    end
end

D.run(function()
    D.boot()
    D.waitFor("the server", 600, D.online)
    D.waitFor("the other player", 600, function() return D.remoteCount() > 0 end)
    D.wait(60)

    if INSTANCE == 1 then
        D.press(K.L, 30)
        D.shot("wheel")
        D.press(K.SELECT, 20)
        D.shot("strip")
        -- ABC row, cursor on A: H is 7 to the right.
        times(7, K.RIGHT, "type-move")
        D.press(K.A, 8)
        D.shot("type-H")
        D.press(K.DOWN, 8) -- abc row, same column (h)
        D.press(K.RIGHT, 8) -- i
        D.press(K.A, 8)
        D.shot("type-i")
        D.press(K.DOWN, 8)
        D.press(K.DOWN, 8) -- emoji row
        D.shot("type-emoji-row")
        times(8, K.LEFT, "type-emoji-move") -- the smile, first on the row
        D.press(K.A, 8)
        D.shot("typed")
        D.wait(20)
        D.shot("typed")
        D.press(K.START, 10)
        waitForLines("my own line back", 1)
        burst("my-balloon", 10, 3)
    else
        waitForLines("player 1's line", 1, 3000)
        D.wait(14)
        D.shot("sees-hi")
    end
    D.wait(120)

    -- Voice.
    if INSTANCE == 2 then
        D.press(K.L, 30)
        D.press(K.START, 20)
        D.waitFor("the mic", 300, function() return micState() == 1 end)
        D.waitFor("my own talking icon", 300, function() return talking(0) ~= 0 end)
        burst("talking", 8, 4)
        D.wait(240)
        -- Away from player 1, around whoever stands in the way: east, and
        -- south for a moment when blocked, as far as the town goes.
        local x0, y0 = D.pos()
        local stuck, last, dodge = 0, nil, 0
        for _ = 1, 1500 do
            local x, y = D.pos()
            if math.abs(x - x0) + math.abs(y - y0) >= 12 then break end
            local here = x * 1000 + y
            stuck = (here == last) and stuck + 1 or 0
            last = here
            if stuck > 30 then dodge, stuck = 20, 0 end
            if dodge > 0 then
                dodge = dodge - 1
                D.setKeys(K.DOWN)
            else
                D.setKeys(K.RIGHT)
            end
            D.wait(1)
        end
        D.setKeys(0)
        D.wait(120)
        D.shot("far")
        io.open(INSTANCE_DIR .. "/../p2-far", "w"):close()
        D.wait(600)
        D.press(K.L, 30)
        D.press(K.START, 20)
        D.waitFor("the mic off", 120, function() return micState() == 0 end)
        D.shot("mic-off")
        D.log("VOICE-DONE")
        D.wait(60)
    else
        -- Hear player 2: every half second, how many frames came and the loudest.
        D.waitFor("player 2 talking", 900, function() return talking(0) ~= 0 end)
        D.wait(10)
        burst("hears", 8, 4)
        local samples = {}
        local function farYet()
            local f = io.open(INSTANCE_DIR .. "/../p2-far")
            if f then f:close() end
            return f ~= nil
        end
        _voice.stats()
        local farAt
        for i = 1, 200 do
            D.wait(30)
            local frames, peak = _voice.stats():match("(%d+) (%d+)")
            samples[i] = { tonumber(frames), tonumber(peak) }
            if not farAt and farYet() then farAt = i end
            if farAt and i >= farAt + 8 then break end
        end
        if not farAt then D.fail("player 2 never got far away") end
        local near, far = 0, 0
        local line = {}
        for i, s in ipairs(samples) do
            line[#line + 1] = s[1] .. "/" .. s[2]
            if i <= 6 then near = math.max(near, s[2]) end
            if i > farAt + 1 then far = math.max(far, s[2]) end
        end
        D.log("heard (frames/peak every 0.5 s): " .. table.concat(line, " "))
        if near < 80 then D.fail("too quiet next to each other: " .. near) end
        if far > 30 then D.fail("still loud far away: " .. far) end
        D.log(("voice near %d far %d"):format(near, far))
    end
    D.shot("end")
end)
