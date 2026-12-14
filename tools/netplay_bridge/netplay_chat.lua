-- Chat balloons for the netplay bridge (docs/talk.md): copies the ROM's chat
-- mailbox (gPlayerChatMailbox, include/player_chat.h) to and from the
-- server's SAY lines (server/talk.py).
--
-- Going out, a line the player typed in game (game charset) becomes ASCII
-- with emoji as :name: codes. Coming in, SAY <player id> <text> goes the
-- other way into the mailbox's ring, and the game draws the balloon.
--
-- On desktop mGBA it also asks the server for this player's talk key and
-- prints the link to the talk page (talk.html next to this script), which
-- adds typed chat from the keyboard, emoji and proximity voice.
--
-- netplay_bridge.lua loads this file from its own folder; the server's
-- bridge download has it appended; the phone app runs it from host.lua.

local EWRAM_START = 0x02000000
local EWRAM_END = 0x02040000
local MAGIC_LO = 0x4E4D4B50 -- "PKMN"
local MAGIC_HI = 0x31544843 -- "CHT1"

local OFF_OUT_SEQ = 0x009
local OFF_IN_HEAD = 0x00A
local OFF_IN_TAIL = 0x00B
local OFF_OUT_TEXT = 0x00C
local TEXT_SIZE = 64
local OFF_RING = 0x04C
local RING_SIZE = 8
local ENTRY_SIZE = 4 + TEXT_SIZE
local SCAN_INTERVAL = 60
local MAX_CHARS = 40
local EOS = 0xFF

-- Emoji: wire code <-> second byte after 0xF9 (charmap.txt EMOJI_*), and the
-- typed shortcuts the game's keyboard can make. Same codes as server/talk.py.
local EMOJI = {
    happy = 0xF6, grin = 0xF9, wink = 0xF5, meh = 0xFC, annoyed = 0xF4,
    tired = 0xFB, shock = 0xF8, scared = 0xFD, angry = 0xF7, rage = 0xFE,
    evil = 0xFA, heart = 0xE7, star = 0x19, note = 0xE9, fire = 0xED,
    water = 0xEE, bolt = 0xEB, leaf = 0xEC, moon = 0xE8, ball = 0xEA,
    fist = 0xEF,
}
local EMOJI_NAME = {}
for name, b in pairs(EMOJI) do EMOJI_NAME[b] = name end

local SHORTCUTS = {
    { ">:(", "angry" }, { ":)", "happy" }, { ":D", "grin" }, { ";)", "wink" },
    { ":|", "meh" }, { ":(", "tired" }, { ":O", "shock" }, { "<3", "heart" },
}

local TO_GAME = {
    [" "] = 0x00, ["&"] = 0x2D, ["+"] = 0x2E, ["="] = 0x35, [";"] = 0x36,
    ["~"] = 0x39, ["%"] = 0x5B, ["("] = 0x5C, [")"] = 0x5D, ["<"] = 0x85,
    [">"] = 0x86, ["!"] = 0xAB, ["?"] = 0xAC, ["."] = 0xAD, ["-"] = 0xAE,
    ['"'] = 0xB1, ["'"] = 0xB4, [","] = 0xB8, ["/"] = 0xBA, [":"] = 0xF0,
}
local FROM_GAME = {}
for ch, b in pairs(TO_GAME) do FROM_GAME[b] = ch end
FROM_GAME[0xB2] = '"'
FROM_GAME[0xB3] = "'"
FROM_GAME[0xB0] = "..."
FROM_GAME[0xAF] = "."
FROM_GAME[0xB9] = "x"

local Chat = {}
Chat.__index = Chat

-- Game charset bytes -> wire text (printable ASCII, emoji as :name:).
function Chat.toWire(bytes)
    local out = {}
    local i = 1
    while i <= #bytes do
        local b = bytes[i]
        if b == EOS then break end
        if b >= 0xA1 and b <= 0xAA then
            out[#out + 1] = string.char(b - 0xA1 + 48)
        elseif b >= 0xBB and b <= 0xD4 then
            out[#out + 1] = string.char(b - 0xBB + 65)
        elseif b >= 0xD5 and b <= 0xEE then
            out[#out + 1] = string.char(b - 0xD5 + 97)
        elseif b == 0xF9 and bytes[i + 1] then
            local name = EMOJI_NAME[bytes[i + 1]]
            if name then out[#out + 1] = ":" .. name .. ":" end
            i = i + 1
        elseif FROM_GAME[b] then
            out[#out + 1] = FROM_GAME[b]
        end
        i = i + 1
    end
    local text = table.concat(out)
    for _, s in ipairs(SHORTCUTS) do
        text = text:gsub(s[1]:gsub("%p", "%%%0"), ":" .. s[2] .. ":")
    end
    return (text:gsub("%s+", " "):match("^%s*(.-)%s*$"))
end

-- Wire text -> game charset bytes (no EOS), at most TEXT_SIZE - 1 of them.
function Chat.toGame(text)
    local out = {}
    local i = 1
    local chars = 0
    while i <= #text and chars < MAX_CHARS do
        local code = text:match("^:(%l+):", i)
        local bytes
        if code and EMOJI[code] then
            bytes = { 0xF9, EMOJI[code] }
            i = i + #code + 2
        else
            local ch = text:sub(i, i)
            local b = ch:byte()
            if b >= 48 and b <= 57 then bytes = { b - 48 + 0xA1 }
            elseif b >= 65 and b <= 90 then bytes = { b - 65 + 0xBB }
            elseif b >= 97 and b <= 122 then bytes = { b - 97 + 0xD5 }
            elseif TO_GAME[ch] then bytes = { TO_GAME[ch] }
            end
            i = i + 1
        end
        if bytes then
            if #out + #bytes > TEXT_SIZE - 1 then break end
            for _, b in ipairs(bytes) do out[#out + 1] = b end
            chars = chars + 1
        end
    end
    return out
end

function Chat.new(send)
    return setmetatable({ send = send, base = nil, frame = 0, asked = false }, Chat)
end

function Chat:find(mem)
    for addr = EWRAM_START, EWRAM_END - 8, 4 do
        if mem.read32(addr) == MAGIC_LO and mem.read32(addr + 4) == MAGIC_HI then
            return addr
        end
    end
    return nil
end

function Chat:onFrame(mem)
    self.frame = self.frame + 1
    self.mem = mem
    if not self.asked then
        self.asked = true
        self.send("TALK")
    end
    if self.base and (mem.read32(self.base) ~= MAGIC_LO or mem.read32(self.base + 4) ~= MAGIC_HI) then
        self.base = nil
    end
    if not self.base then
        if self.frame % SCAN_INTERVAL ~= 5 then return end
        self.base = self:find(mem)
        if not self.base then return end
        self.lastSeq = mem.read8(self.base + OFF_OUT_SEQ)
    end
    local seq = mem.read8(self.base + OFF_OUT_SEQ)
    if seq ~= self.lastSeq then
        self.lastSeq = seq
        local bytes = {}
        for i = 0, TEXT_SIZE - 1 do bytes[#bytes + 1] = mem.read8(self.base + OFF_OUT_TEXT + i) end
        local text = Chat.toWire(bytes)
        if text ~= "" then self.send("SAY " .. text) end
    end
end

-- Puts a line in the game's ring; the game draws it above that player.
function Chat:deliver(id, text)
    local mem, base = self.mem, self.base
    if not (mem and base) then return end
    local head, tail = mem.read8(base + OFF_IN_HEAD), mem.read8(base + OFF_IN_TAIL)
    if (head + 1) % RING_SIZE == tail then return end -- full: the game is busy, drop it
    local entry = base + OFF_RING + head * ENTRY_SIZE
    local bytes = Chat.toGame(text)
    mem.write16(entry, id)
    for i, b in ipairs(bytes) do mem.write8(entry + 4 + i - 1, b) end
    mem.write8(entry + 4 + #bytes, EOS)
    mem.write8(base + OFF_IN_HEAD, (head + 1) % RING_SIZE) -- head last: publishes it
end

function Chat:onLine(args, line)
    if args[1] == "WELCOME" then
        self.asked = false -- a new connection: ask for a new talk key
        return false
    elseif args[1] == "SAY" and args[2] then
        self:deliver(tonumber(args[2]) or 0, line:match("^SAY%s+%S+%s+(.*)$") or "")
        return true
    elseif args[1] == "TALKKEY" then
        self.key = args[2]
        if self.onKey then self.onKey(self.key, tonumber(args[3]) or 0) end
        return true
    end
    return false
end

-- Once only: the server's bridge download has this file appended, and the
-- bridge loads it from its folder too.
if NetplayBridge ~= nil and not NetplayChatLoaded then
    NetplayChatLoaded = true
    local chat = Chat.new(NetplayBridge.send)
    NetplayChat = chat
    if console ~= nil and NetplayBridge.host then
        local dir = (script and script.dir) or "."
        chat.onKey = function(key, httpPort)
            if httpPort == 0 then return end
            local host = NetplayBridge.host()
            local path = dir:gsub("\\", "/")
            if path:sub(1, 1) ~= "/" then path = "/" .. path end
            console:log(string.format(
                "netplay: chat and voice: open file://%s/talk.html#%s:%d:%s in your browser"
                    .. " (or http://%s:%d/talk#%s:%d:%s)",
                path, host, httpPort, key, host, httpPort, host, httpPort, key))
        end
    end
    NetplayBridge.addHook({
        onLine = function(args, line) return chat:onLine(args, line) end,
        onFrame = function(mem) chat:onFrame(mem) end,
    })
end

if emu == nil then
    return Chat
end
