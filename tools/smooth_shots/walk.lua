-- Test boot into Oldale Town as TEST1, then walk around (for the smooth-graphics GIF).
-- Addresses from pokeemerald.map; record.sh fills them in.
local MB, GMAIN, CB2_OVERWORLD = @MB@, @GMAIN@, @CB2@
local A, START, RIGHT, LEFT, UP, DOWN = 0, 3, 4, 5, 6, 7
local plan = { {-1, 60}, {RIGHT, 50}, {DOWN, 40}, {LEFT, 100}, {UP, 60}, {RIGHT, 50}, {DOWN, 30}, {LEFT, 30}, {RIGHT, 50}, {UP, 40}, {LEFT, 60}, {DOWN, 40}, {RIGHT, 80} }
local f, start = 0, nil
callbacks:add("frame", function()
    f = f + 1
    if f < 3000 and emu:read32(MB) == 0x4E4D4B50 then emu:write8(MB + 0x0D1, 0xB1) end
    local keys = 0
    if not start then
        if f > 200 and emu:read32(GMAIN + 4) == (CB2_OVERWORLD | 1) or emu:read32(GMAIN + 4) == CB2_OVERWORLD then
            start = f
        elseif f % 40 < 4 then
            keys = (f % 80 < 40) and (1 << START) or (1 << A)
        end
    else
        local t = f - start
        for _, step in ipairs(plan) do
            if t < step[2] then keys = step[1] >= 0 and (1 << step[1]) or 0; break end
            t = t - step[2]
        end
        if t >= 0 and keys == 0 and f - start > 60 then start = f end -- loop the walk
    end
    emu:setKeys(keys)
end)
