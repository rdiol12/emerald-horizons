#!/usr/bin/env python3
"""Headless screenshots of real-time combat on the map (src/field_combat.c,
docs/field_combat.md).

Usage: run.py <scenario.lua> <out dir> [frames]

The mechanics shots runner (tools/mechanics_shots/run.py: Driver.mech makes
a wild Pokémon) plus Driver.combat* helpers that read gFieldCombat.
"""
import importlib.util
import os
import sys

here = os.path.dirname(os.path.abspath(__file__))
# Both runners are called run.py: load the world one under its usual name
# (the mechanics one imports it as "run"), then the mechanics one.
sys.path.insert(0, os.path.join(here, "..", "world_shots"))
import run as world_run  # noqa: E402
_spec = importlib.util.spec_from_file_location("mechanics_run", os.path.join(here, "..", "mechanics_shots", "run.py"))
mech_run = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(mech_run)
world_run.SYMBOLS += ["gFieldCombat", "gObjectEvents", "gPlayerAvatar", "gSprites", "gNumSafariBalls"]
world_run.HELPERS += """
function Driver.setKeys(keys) E.setKeys(keys) end

-- gFieldCombat (include/field_combat.h)
function Driver.combatState() return E.read8(Driver.SYM.gFieldCombat) end
function Driver.combatKind() return E.read8(Driver.SYM.gFieldCombat + 1) end
function Driver.combatOutcome() return E.read8(Driver.SYM.gFieldCombat + 2) end
function Driver.combatEnemyHp() return E.read16(Driver.SYM.gFieldCombat + 4) end
function Driver.combatPlayerHp() return E.read16(Driver.SYM.gFieldCombat + 8) end
function Driver.combatHits() return E.read16(Driver.SYM.gFieldCombat + 12), E.read16(Driver.SYM.gFieldCombat + 14) end
function Driver.inCombat() return Driver.combatState() == 2 end

-- The two Pokémon on the map (gObjectEvents: 0x24 bytes each, currentCoords
-- at 0x10). nil if that one isn't out.
function Driver.combatObjXY(offset)
    local id = E.read8(Driver.SYM.gFieldCombat + offset)
    if id >= 64 then return nil end
    local o = Driver.SYM.gObjectEvents + id * 0x24
    local function s16(v) if v >= 0x8000 then return v - 0x10000 end return v end
    return s16(E.read16(o + 0x10)), s16(E.read16(o + 0x12))
end
function Driver.allyXY() return Driver.combatObjXY(0x10) end
function Driver.enemyXY() return Driver.combatObjXY(3) end

-- Plays the fight the way a person would: walks the Pokémon up to the
-- opponent and presses A every `every` frames once in range (`range`
-- tiles, 1 for contact moves), until the fight is over. Takes a
-- screenshot every shotEvery frames (0: none), at most `maxShots`.
function Driver.fightOnMap(name, every, shotEvery, range, maxShots)
    local n, still, detour, lastX, lastY = 0, 0, 0, nil, nil
    range = range or 1
    maxShots = maxShots or 8
    Driver.waitFor("the fight to start", 600, Driver.inCombat)
    Driver.waitFor("the fight to end", 9000, function() return Driver.combatState() == 0 end, function(i)
        local ax, ay = Driver.allyXY()
        local ex, ey = Driver.enemyXY()
        local keys = 0
        if ax and ex then
            local dx, dy = ex - ax, ey - ay
            if ax == lastX and ay == lastY then still = still + 1 else still = 0 end
            lastX, lastY = ax, ay
            if still > 24 then detour = 20 end -- blocked (by the trainer?): go around
            if math.abs(dx) + math.abs(dy) > range then
                if detour > 0 then
                    detour = detour - 1
                    if math.abs(dx) >= math.abs(dy) then keys = Driver.KEY.UP else keys = Driver.KEY.LEFT end
                elseif math.abs(dx) >= math.abs(dy) then
                    keys = dx < 0 and Driver.KEY.LEFT or Driver.KEY.RIGHT
                else
                    keys = dy < 0 and Driver.KEY.UP or Driver.KEY.DOWN
                end
            elseif i % every == 0 then
                keys = Driver.KEY.A
            end
        elseif i % every == 0 then
            keys = Driver.KEY.A -- the switch menu after a faint: send the next one out
        end
        E.setKeys(keys)
        if i % 120 == 0 then
            Driver.log("fight: ally " .. tostring(ax) .. "," .. tostring(ay) .. " foe " .. tostring(ex) .. "," .. tostring(ey)
                .. " hp " .. Driver.combatPlayerHp() .. "/" .. Driver.combatEnemyHp())
        end
        if shotEvery > 0 and i % shotEvery == 0 and n < maxShots and Driver.combatState() ~= 0 then
            n = n + 1
            Driver.shot(name .. "-" .. n)
        end
    end)
    E.setKeys(0)
end
"""

if __name__ == "__main__":
    world_run.main()
