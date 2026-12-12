# Real-time combat on the map

Battles no longer open a separate, turn-based battle screen. A fight
happens right where you are on the overworld, and the game keeps running:
you can walk, run and dodge while your Pokémon and the opponent attack each
other on their own cooldowns. The code is `src/field_combat.c`.

![A wild Linoone chasing the player; a trainer's Taillow; a catch](images/field-combat.png)

## How a fight works

- **Your fighter** is your lead Pokémon, the one following you. When it
  faints, the next healthy Pokémon steps out.
- **The opponent** appears on the map next to you (a wild Pokémon you bumped
  into stays where it is). It chases you and attacks when it is in range.
- **Range:** contact moves need you next to the opponent; other moves reach
  4 tiles.
- **Cooldowns:** every attack has a short cooldown. Stronger moves take
  longer, and faster Pokémon attack more often.
- **Damage** uses the usual formula: level, Attack/Defense or Sp. Atk/Sp.
  Def, STAB, type effectiveness and the 85–100% roll. Moves can miss.
  Status moves aren't used yet: a Pokémon that only knows status moves
  attacks with a 40-power hit.
- **The box** at the bottom left shows the opponent and your Pokémon with
  their HP, then what just happened or your selected move.

| Button | In a fight |
| --- | --- |
| D-pad, B | Walk and run, as usual |
| A | Attack with the selected move |
| L | Select the next move |
| R | Switch to your next healthy Pokémon |
| SELECT | Throw a Poké Ball (wild Pokémon only; it uses Poké, then Great, then Ultra Balls) |

While a fight is on, you can't talk to people, open the START menu, use
doors or be spotted by other trainers. A menu or message that opens (an
online invite, say) pauses the fight until it closes.

## Ending a fight

- **Win:** the opponent faints and your Pokémon gets experience (levels
  and new moves included; evolution after a fight isn't done yet).
- **Catch:** the chance depends on the Pokémon's catch rate, its HP left and
  the ball. A caught Pokémon goes to your party, or the PC when it is full.
- **Run:** get more than 10 tiles away from it.
- **Lose:** all your Pokémon faint and you white out, as before.

## What uses it

| Battle | Now |
| --- | --- |
| Wild Pokémon on the map (touching one or pressing A on it) | Fought where it stands |
| Wild Pokémon from grass, caves and water, roamers | Appear next to you |
| Scripted wild battles: legendaries, Regis, Latis, `setwildbattle`/`dowildbattle` | Appear next to you; the script continues with the result in `VAR_RESULT` (`B_OUTCOME_*`) |
| Birch's battle with your new starter | On Route 101; you can't lose it |
| Trainers, gym leaders, the Elite Four, rivals, two trainers at once | Each trainer sends out their Pokémon one at a time next to them. Beating them gives the prize money and their defeated line, then their script goes on as after a battle |
| Battles between players (talking to a player, the quick-match desk) | Removed |

Still on the old battle screen for now: the Battle Frontier and its
facilities (Tower, Pyramid, Pike, Trainer Hill...), the Safari Zone, the
Silph Scope ghost, the old man and Wally tutorials, secret base battles,
battles with an NPC partner following you, and the online modes that are
built on link battles (draft battles, tournaments, the Battle Tower online,
and the like).

## How it works

`FieldCombat_Start*` set the fight up from the old battle entry points in
`src/battle_setup.c` and `src/wild_encounter_ow.c`. A fight that a script
started (a trainer's `trainerbattle`, `dowildbattle`, a legendary's
`special`) takes the script out of the global context with
`ScriptContext_Detach`, so the player is free to move, and gives it back
with `ScriptContext_Resume` when the fight ends, as the end of a battle
did. A beaten trainer's defeated line runs first, from
`FieldCombat_EventScript_TrainerDefeated` (`data/scripts/field_combat.inc`).

`FieldCombat_Update` runs every overworld frame from `DoCB1_Overworld`, and
`ProcessPlayerFieldInput` hands its input to `FieldCombat_ProcessInput`
while a fight is on. A Pokémon the fight puts on the map uses local id 230.

`gFieldCombat` (`include/field_combat.h`) has the fight's state, the HP of
both sides and how many hits landed, for tests and tools.

## Screenshots

`tools/field_combat_shots/run.py` runs a scenario headlessly (it needs a
built ROM and `emulator/build.sh headless`):

```
python3 tools/field_combat_shots/run.py tools/field_combat_shots/wild.lua out/wild
python3 tools/field_combat_shots/run.py tools/field_combat_shots/trainer.lua out/trainer
```

`wild.lua` fights a wild Linoone and catches a Zigzagoon on Route 101;
`trainer.lua` walks into Youngster Allen's view on Route 102 and beats both
of his Pokémon.
