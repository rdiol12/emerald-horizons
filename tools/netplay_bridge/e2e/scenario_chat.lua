-- Chat balloons and proximity voice (docs/talk.md). Two players meet in
-- Oldale Town. Player 1 opens the emote wheel, presses SELECT and types
-- "Hi :)" on the keyboard: both games show it in a balloon above player 1,
-- the smile as the game's emoji. Then player 2's talk page (talk_page.mjs)
-- sends a long line with emoji: it wraps over two lines above player 2.
-- Last, player 2 talks on the page's microphone while walking away from
-- player 1, and player 1's page hears it get quieter.
-- Run with run_chat_e2e.py.

dofile(INSTANCE_DIR .. "/../driver_lib.lua")
local D = Driver
local K = D.KEY
local CHAT = D.SYM.gPlayerChatMailbox

local function inHead() return emu:read8(CHAT + 0x0A) end
local function inTail() return emu:read8(CHAT + 0x0B) end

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

local function walk(desc, key, pred)
    D.waitFor(desc, 900, pred, function() D.setKeys(key) end)
    D.setKeys(0)
    D.wait(10)
end

D.run(function()
    D.boot()
    D.waitFor("the server", 600, D.online)
    D.waitFor("the other player", 600, function() return D.remoteCount() > 0 end)
    D.wait(60)

    if INSTANCE == 1 then
        D.press(K.L, 30)
        D.shot("wheel")
        D.wait(30)
        D.shot("wheel")
        D.press(K.SELECT, 10)
        D.waitFor("the keyboard", 600, function() return not D.inOverworld() end)
        D.wait(120)
        D.shot("keyboard")
        -- Upper case page, cursor on A. H is on the second row; after the
        -- first capital the keyboard turns to lower case by itself.
        D.press(K.DOWN, 8)
        D.press(K.RIGHT, 8)
        D.press(K.A, 50) -- H, then the page turns
        D.shot("type-H")
        D.press(K.RIGHT, 8)
        D.press(K.A, 8) -- i
        D.shot("type-i")
        for _ = 1, 4 do D.press(K.RIGHT, 8) end
        D.press(K.A, 8) -- space
        D.shot("type-space")
        D.press(K.SELECT, 50) -- symbols; the cursor is now on their last column
        D.shot("type-symbols")
        D.press(K.UP, 8)
        D.press(K.A, 8) -- :
        D.shot("type-colon")
        D.press(K.DOWN, 8)
        D.press(K.A, 8) -- )
        D.shot("type-paren")
        D.wait(20)
        D.shot("typed")
        D.press(K.START, 20) -- to OK
        D.press(K.A, 20)
        D.waitFor("the overworld", 900, D.inOverworld)
        waitForLines("my own line back", 1)
        burst("my-balloon", 10, 3)
    else
        waitForLines("player 1's line", 1, 3000)
        D.wait(14)
        D.shot("sees-hi")
    end

    -- Player 2's talk page says a long line.
    waitForLines("the talk page's line", 2, 3000)
    burst("long-line", 10, 3)
    D.wait(90)

    -- Voice: player 2 talks on the page while walking east, away from
    -- player 1, then comes back.
    if INSTANCE == 2 then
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
        D.wait(300)
        D.shot("far")
    else
        D.wait(240 + 600 + 300)
    end
    D.shot("end")
end)
