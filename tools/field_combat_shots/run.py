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
world_run.SYMBOLS += ["gFieldCombat"]
world_run.HELPERS += """
-- gFieldCombat (include/field_combat.h)
function Driver.combatState() return E.read8(Driver.SYM.gFieldCombat) end
function Driver.combatKind() return E.read8(Driver.SYM.gFieldCombat + 1) end
function Driver.combatOutcome() return E.read8(Driver.SYM.gFieldCombat + 2) end
function Driver.combatEnemyHp() return E.read16(Driver.SYM.gFieldCombat + 4) end
function Driver.combatPlayerHp() return E.read16(Driver.SYM.gFieldCombat + 8) end
function Driver.combatHits() return E.read16(Driver.SYM.gFieldCombat + 12), E.read16(Driver.SYM.gFieldCombat + 14) end
function Driver.inCombat() return Driver.combatState() == 2 end

-- Fights the current opponent: presses A every `every` frames (and
-- `extra` keys in between) until the fight is over. Takes a screenshot
-- every shotEvery frames (0: none), named name-N.
function Driver.fightOnMap(name, every, shotEvery, extra)
    local n = 0
    Driver.waitFor("the fight to start", 600, Driver.inCombat)
    Driver.waitFor("the fight to end", 6000, function() return Driver.combatState() == 0 end, function(i)
        if i % every == 0 then
            E.setKeys(Driver.KEY.A)
        elseif extra and i % every == math.floor(every / 2) then
            E.setKeys(extra)
        else
            E.setKeys(0)
        end
        if shotEvery > 0 and i % shotEvery == 0 and n < 8 and Driver.combatState() ~= 0 then
            n = n + 1
            Driver.shot(name .. "-" .. n)
        end
    end)
    E.setKeys(0)
end
"""

if __name__ == "__main__":
    world_run.main()
