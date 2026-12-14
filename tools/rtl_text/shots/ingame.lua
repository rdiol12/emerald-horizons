-- The game in Hebrew or Arabic: start menu, party, summary, bag, a Pokémon
-- Center nurse, and a wild battle. LANG = 1 (Hebrew) or 2 (Arabic).
-- Run: LANG=1 python3 tools/mechanics_shots/run.py tools/rtl_text/shots/ingame.lua /tmp/rtl_ingame
dofile(INSTANCE_DIR .. "/../driver_lib.lua")
local D, K = Driver, Driver.KEY
local lang = tonumber(os.getenv("LANG_TEXT") or "1")

D.run(function()
    D.boot()
    D.wait(60)
    D.write8(D.read32(D.SYM.gSaveBlock2Ptr) + 0x95, lang)  -- gSaveBlock2Ptr->textLanguage
    D.fastText()
    D.scene(13, MAPS.MAP_OLDALE_TOWN_POKEMON_CENTER_1F, 7, 4)
    D.hold(K.UP, 2)
    D.wait(10)
    D.step(K.A, "nurse-1", 80)
    D.step(K.A, "nurse-2", 80)
    D.step(K.A, "nurse-3", 80)
    for _ = 1, 8 do D.press(K.B, 30) end
    D.wait(120)
    D.step(K.START, "start", 60)
    D.step(K.A, "party", 120)
    D.step(K.A, "party-menu", 30)
    D.step(K.A, "summary", 150)
    D.step(K.RIGHT, "summary-2", 60)
    D.step(K.RIGHT, "summary-3", 60)
    D.step(K.DOWN, "summary-move", 60)
    D.press(K.B, 90)
    D.press(K.B, 120)
    D.step(K.B, "start-again", 120)
    D.press(K.DOWN, 10)
    D.step(K.A, "bag", 150)
    D.step(K.RIGHT, "bag-2", 60)
    D.step(K.RIGHT, "bag-3", 60)
    D.press(K.B, 120)
    D.press(K.B, 60)
    D.wait(60)
    D.scene(13, MAPS.MAP_ROUTE119, 26, 40)
    D.mech({ species = "ZIGZAGOON", level = 5, wild = true })
    -- Battles happen on the map (real-time combat): A attacks
    for i = 1, 10 do
        D.wait(60)
        D.shot("battle-" .. i)
        D.press(K.A, 20)
    end
    D.result("ok")
end)
