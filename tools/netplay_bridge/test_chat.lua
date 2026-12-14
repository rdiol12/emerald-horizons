-- lua5.4 tools/netplay_bridge/test_chat.lua
package.path = (arg[0]:match("^(.*[/\\])") or "./") .. "?.lua;" .. package.path
local Chat = require("netplay_chat")

local failures = 0
local function eq(a, b, what)
    if a ~= b then
        failures = failures + 1
        print(("FAIL %s: got %s, want %s"):format(what, tostring(a), tostring(b)))
    end
end

local function bytesOf(t) local s = {} for i, b in ipairs(t) do s[i] = ("%02X"):format(b) end return table.concat(s, " ") end

-- Game -> wire
eq(Chat.toWire({ 0xC2, 0xDD, 0xAB, 0x00, 0xF9, 0xE7, 0xFF, 0xBB }), "Hi! :heart:", "letters, emoji, stops at EOS")
eq(Chat.toWire({ 0xF0, 0x5D, 0x00, 0xA2, 0xA3 }), ":happy: 12", "typed :) becomes an emoji")
eq(Chat.toWire({ 0x86, 0xF0, 0x5C }), ":angry:", ">:( before :(")
eq(Chat.toWire({ 0x85, 0xA4 }), ":heart:", "<3")
eq(Chat.toWire({ 0x00, 0x00, 0xBB, 0x00, 0x00 }), "A", "spaces squeezed")

-- Wire -> game
eq(bytesOf(Chat.toGame("Hi :fire:!")), "C2 DD 00 F9 ED AB", "letters and emoji")
eq(bytesOf(Chat.toGame("a:nope:")), "D5 F0 E2 E3 E4 D9 F0", "unknown code stays text")
eq(#Chat.toGame(("x"):rep(60)), 40, "cut at 40 characters")
eq(#Chat.toGame((":heart:"):rep(40)), 62, "emoji fit the 64-byte box")
eq(bytesOf(Chat.toGame("$#@")), "", "characters the game lacks are dropped")

-- Mailbox round trip
local ram = {}
local mem = {
    read8 = function(a) return ram[a] or 0 end,
    read16 = function(a) return (ram[a] or 0) | ((ram[a + 1] or 0) << 8) end,
    read32 = function(a)
        return (ram[a] or 0) | ((ram[a + 1] or 0) << 8) | ((ram[a + 2] or 0) << 16) | ((ram[a + 3] or 0) << 24)
    end,
    write8 = function(a, v) ram[a] = v & 0xFF end,
    write16 = function(a, v) ram[a] = v & 0xFF; ram[a + 1] = (v >> 8) & 0xFF end,
}
local base = 0x02010000
local function w32(a, v) for i = 0, 3 do ram[a + i] = (v >> (8 * i)) & 0xFF end end
w32(base, 0x4E4D4B50)
w32(base + 4, 0x31544843)
local sent = {}
local chat = Chat.new(function(line) sent[#sent + 1] = line end)
for _ = 1, 60 do chat:onFrame(mem) end
eq(sent[1], "TALK", "asks for the talk key")
eq(chat.base, base, "finds the mailbox")
-- The game says something.
for i, b in ipairs({ 0xC2, 0xD9, 0xE0, 0xE0, 0xE3, 0xFF }) do ram[base + 0x0C + i - 1] = b end
ram[base + 0x09] = (ram[base + 0x09] or 0) + 1
chat:onFrame(mem)
eq(sent[#sent], "SAY Hello", "SAY goes out")
chat:onFrame(mem)
eq(#sent, 2, "only once")
-- The server says something back.
eq(chat:onLine({ "SAY", "7", "yo", ":star:" }, "SAY 7 yo :star:"), true, "SAY handled")
eq(mem.read8(base + 0x0A), 1, "ring head moved")
eq(mem.read16(base + 0x4C), 7, "speaker id")
eq(bytesOf({ mem.read8(base + 0x50), mem.read8(base + 0x51), mem.read8(base + 0x52), mem.read8(base + 0x53), mem.read8(base + 0x54), mem.read8(base + 0x55) }),
    "ED E3 00 F9 19 FF", "text and EOS")
for i = 1, 10 do chat:onLine({ "SAY", "7", "x" }, "SAY 7 x") end
eq(mem.read8(base + 0x0A), 7, "a full ring drops lines")
local key
chat.onKey = function(k, port) key = k .. ":" .. port end
chat:onLine({ "TALKKEY", "abc", "8080" }, "TALKKEY abc 8080")
eq(key, "abc:8080", "talk key")
eq(chat:onLine({ "WELCOME", "3" }, "WELCOME 3"), false, "WELCOME passes on")
chat:onFrame(mem)
eq(sent[#sent], "TALK", "asks again after reconnecting")

-- No microphone in this emulator: a mic switched on shows crossed out.
ram[base + 0x26C] = 1
chat:onFrame(mem)
eq(mem.read8(base + 0x26D), 2, "no voice API: mic unavailable")
ram[base + 0x26C] = 0
chat:onFrame(mem)
eq(mem.read8(base + 0x26D), 0, "mic off again")

-- Voice with a fake _voice API.
local calls = {}
local fake = {
    st = 0, queue = {},
    available = function() return 1 end,
    start = function() calls[#calls + 1] = "start" end,
    stop = function() calls[#calls + 1] = "stop" end,
    read = nil, play = nil,
}
fake.state = function() return fake.st end
fake.read = function() return table.remove(fake.queue, 1) or "" end
fake.play = function(id, vol, pan, data) calls[#calls + 1] = ("play %d %.2f %.2f %s"):format(id, vol, pan, data) end
sent = {}
local v = Chat.new(function(line) sent[#sent + 1] = line end, fake)
v:onLine({ "WELCOME", "4" }, "WELCOME 4")
for _ = 1, 60 do v:onFrame(mem) end
eq(v.base, base, "voice chat finds the mailbox")
local hear = 0
for _, l in ipairs(sent) do if l == "HEAR 1" then hear = hear + 1 end end
eq(hear, 1, "HEAR 1 sent once")
ram[base + 0x26C] = 1
v:onFrame(mem)
eq(calls[1], "start", "mic switched on in game starts recording")
eq(mem.read8(base + 0x26D), 0, "starting: no state yet")
fake.st = 2
fake.queue = { "-", "QUJD", "" }
v:onFrame(mem)
eq(mem.read8(base + 0x26D), 1, "live")
eq(sent[#sent], "VOICE QUJD", "a spoken frame goes out, silence does not")
eq(mem.read16(base + 0x270), 4, "the player shows as talking")
v:onLine({ "VOICE", "9", "50", "-100", "QUJD" }, "VOICE 9 50 -100 QUJD")
eq(calls[#calls], "play 9 0.50 -1.00 QUJD", "voice played with volume and pan")
local seq = mem.read16(base + 0x26E)
v:onFrame(mem)
eq(mem.read16(base + 0x270) .. "," .. mem.read16(base + 0x272), "4,9", "both talking")
eq(mem.read16(base + 0x26E), (seq + 1) % 0x10000, "talkSeq bumped")
for _ = 1, 20 do v:onFrame(mem) end
eq(mem.read16(base + 0x270), 0, "quiet again")
fake.st = -1
v:onFrame(mem)
eq(mem.read8(base + 0x26D), 2, "no microphone: unavailable")
ram[base + 0x26C] = 0
v:onFrame(mem)
eq(calls[#calls], "stop", "mic switched off stops recording")
eq(mem.read8(base + 0x26D), 0, "mic off")

if failures > 0 then
    print(failures .. " failed")
    os.exit(1)
end
print("chat: all passed")
