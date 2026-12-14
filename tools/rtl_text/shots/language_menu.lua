-- New game: the language choice, then Birch's welcome in the chosen language.
-- LANG_CHOICE (0 English, 1 Hebrew, 2 Arabic) picks the menu entry.
-- Run: SHOT_EXTRA_SYMBOLS=gTasks,Task_NewGameBirchSpeech_ChooseLanguage \
--      python3 tools/world_shots/run.py tools/rtl_text/shots/language_menu.lua /tmp/rtl_menu
dofile(INSTANCE_DIR .. "/../driver_lib.lua")
local D, K = Driver, Driver.KEY
local choice = tonumber(os.getenv("LANG_CHOICE") or "1")
local pages = tonumber(os.getenv("PAGES") or "12")

local function taskRunning(fn)
    for i = 0, 15 do
        local t = D.SYM.gTasks + i * 40
        if D.read8(t + 4) == 1 and (D.read32(t) & ~1) == (fn & ~1) then return true end
    end
    return false
end

D.run(function()
    -- intro, title screen, main menu (A = NEW GAME), until Birch asks for the language
    D.waitFor("the language menu", 6000, function() return taskRunning(D.SYM.Task_NewGameBirchSpeech_ChooseLanguage) end,
        function(i) if i % 60 == 0 then D.press(i % 120 == 0 and K.START or K.A, 0) end end)
    D.wait(30)
    D.shot("menu")
    for _ = 1, choice do D.press(K.DOWN, 10) end
    D.shot("menu-choice")
    D.press(K.A, 30)
    for p = 1, pages do
        D.wait(140)
        D.shot("birch-" .. p)
        D.press(K.A, 10)
    end
end)
