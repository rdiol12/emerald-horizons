# Real-time combat on the map

Battles no longer open a separate, turn-based battle screen. A fight
happens right where you are on the overworld, and the game keeps running.
Pokémon fight Pokémon: when a fight starts, your Pokémon steps out in
front of your trainer and the D-pad now moves your Pokémon. Your trainer
walks behind it, along the path it took, 5 steps back (running to catch
up), and the camera goes with them. The code is `src/field_combat.c`.

![Mudkip fighting a wild Linoone that shows "!" before attacking; the switch menu; Mudkip against a trainer's Zigzagoon](images/field-combat.png)

## How a fight works

- **Your Pokémon** is the first healthy one in your party. You steer it
  around the map; it can get up to 7 tiles left or right of your trainer, 4
  up and 3 down, before it has to wait for them (it stays on screen). It hops down ledges and can leap over your
  trainer in a narrow path.
- **The opponent** appears a few steps ahead (a wild Pokémon you bumped
  into fights where it stands; a trainer's Pokémon appears next to the
  trainer). It walks around trees, ledges and people to reach your Pokémon.
- **Dodging:** the opponent rears up with a "!" before each attack, and the
  hit lands about a third of a second later. If your Pokémon is out of range
  by then, it dodges.
- **Range:** contact moves need the two Pokémon side by side; other moves
  reach 4 tiles.
- **Cooldowns:** every attack has a short cooldown. Stronger moves take
  longer, and faster Pokémon attack more often. A faster opponent closes in
  at a run.
- **Damage** uses the usual formula: level, Attack/Defense or Sp. Atk/Sp.
  Def, STAB, type effectiveness and the 85–100% roll. Moves can miss.
  Status moves aren't used yet: a Pokémon that only knows status moves
  attacks with a 40-power hit.
- **Hits** knock the target back a tile and stun it for a moment. There is
  a puff of dust (a splash for Water moves), sparkles when it is super
  effective, and the screen shakes on a big hit.
- **The box** at the bottom left shows the opponent and your Pokémon, their
  HP bars (which drain smoothly), and one dot per party Pokémon (green: can
  fight, red: fainted). The last line shows what just happened, your
  selected move, or the switch menu.

| Button | In a fight |
| --- | --- |
| D-pad | Move your Pokémon (your trainer follows it) |
| A | Attack with the selected move |
| L | Select the next move |
| R | Open the switch menu: LEFT/RIGHT pick, A sends out, B or R closes |
| B | Run (wild Pokémon only) |
| SELECT | Throw a Poké Ball (wild Pokémon only; it uses Poké, then Great, then Ultra Balls) |

While a fight is on, you can't talk to people, open the START menu, use
doors or be spotted by other trainers. A menu or message that opens (an
online invite, say) pauses the fight until it closes.

## The rules

They follow the single battles of the games:

- One Pokémon out per side, and up to six in a party. A trainer sends their
  Pokémon out one at a time, in party order; two trainers at once fight one
  after the other.
- You can switch any time from the switch menu, but not to a fainted
  Pokémon or the one already out, and the new one can't attack straight
  away.
- When your Pokémon faints, the switch menu opens and you pick who goes
  next (the opponent waits). B in that menu tries to run from a wild
  Pokémon.
- Experience is split between the Pokémon that fought the opponent and
  are still standing, as on the battle screen.
- Running works only against wild Pokémon, with the old odds: always if
  your Pokémon is faster, otherwise better with each try. You can't run from
  a trainer, Birch's battle or a scripted wild battle (a legendary), except
  roamers.

## Ending a fight

- **Win:** the opponent faints and your Pokémon get experience (levels
  and new moves included; evolution after a fight isn't done yet).
- **Catch:** the chance depends on the Pokémon's catch rate, its HP left and
  the ball. A caught Pokémon goes to your party, or the PC when it is full.
- **Run:** B, see above.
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
while a fight is on; while `FieldCombat_ControlsPokemon()`,
`DoCB1_Overworld` walks the player with `FieldCombat_GetTrainerStep`
instead of the D-pad. The opponent's Pokémon uses local id 230
and yours 231; the following Pokémon is hidden (not removed) meanwhile,
and Pokémon walk through it.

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
