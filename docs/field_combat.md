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
  Def with their stat stages, burns, STAB, type effectiveness and the
  85–100% roll. Moves can miss (accuracy and evasion stages count).
- **PP:** every use spends a PP; the box shows what's left. A move with
  no PP is skipped, and a Pokémon with none left at all uses Struggle (it
  loses a quarter of its HP each time).
- **Hits** knock the target back a tile and stun it for a moment. Each type
  has its look: a splash for Water, flying leaves for Grass and Bug, a burst
  of dust for Ground, Rock and Steel, smoke for Fire, bubbles for Poison,
  Ghost, Psychic and Dark, sparkles for Electric, Ice, Fairy and Dragon,
  and a puff of dust for the rest. Super effective hits sparkle too, and the
  screen shakes on a big hit.
- **Hits knock the target off its feet:** a short hop back rather than a
  slide. The trainer runs to keep up with their Pokémon whenever it gets
  more than a tile behind its spot (running shoes or not), so the camera
  keeps moving with the fight instead of stopping and starting.
- **The box never runs off its edge:** long lines switch to a narrower font
  or are cut short with "…", and the "R:Swap" hint is left out next to a
  long move name. The map name sign is put away when a fight starts (it
  slides by scrolling the whole text layer, which dragged the box and the
  season banners up with it).
- **Knockback follows the map.** Trees, rocks, fences, water, people and
  the edge of the trainer's reach stop it: the Pokémon bumps into them with
  a thud and a puff of dust and stays put. Pushed toward a ledge it can jump
  down, it falls down the ledge, the way the player jumps one. Pokémon never
  stand on a ledge or climb one, whether walking, chasing or being pushed.

![Mudkip tackles a Geodude off the ledge on Route 102](images/field-combat-ledge.gif)

![Mudkip tackles a Geodude off the ledge: before, the hit, the fall, below](images/field-combat-ledge.png)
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

## Status moves and conditions

A "turn" in a real-time fight is 2 seconds.

| Move or effect | What it does |
| --- | --- |
| Sleep (Sleep Powder, Hypnosis...) | 1–3 turns: it can't move or attack. Rest heals fully and sleeps 2 turns |
| Poison, bad poison (Poison Powder, Toxic) | Loses 1/8 of its HP each turn; bad poison 1/16 more each turn |
| Burn (Will-O-Wisp, Ember's 10%) | Loses 1/16 each turn; its physical moves do half damage |
| Paralysis (Thunder Wave, Stun Spore) | Half speed (it attacks less often and walks instead of running), and 1 in 4 attacks fail |
| Freeze (Ice Beam's 10%) | Can't move or attack; 1 in 5 chance each turn to thaw; a Fire hit thaws it |
| Confusion (Confuse Ray, Supersonic) | 2–5 turns; 1 in 3 attacks hit itself instead |
| Stat changes (Growl, Swords Dance, Crunch's 20%) | Stages from −6 to +6, as in the games, until it switches out |
| Recovery (Recover, Softboiled) | Half its HP back |
| Drain (Absorb, Mega Drain, Giga Drain, Drain Punch, Leech Life...) | The user gets back part of the damage it dealt (half for most), with a sparkle. Dream Eater works only on a sleeping target |

Fire, Poison/Steel, Electric and Ice types can't be burned, poisoned,
paralyzed or frozen; a Pokémon with a status can't get another. Sleep,
poison, burns, paralysis and freezing stay after the fight, as on the
battle screen; confusion and stat changes end with it. Flinching moves
knock the target off balance for a moment longer. Status moves reach 4
tiles; moves on the user itself (Swords Dance) work anywhere. The
opponent picks a status move at most twice per Pokémon, and not one that
can't work (Thunder Wave on a Pokémon that is already paralyzed). The box
shows SLP, PSN, BRN, PAR or FRZ in place of the level, and an emote above
the Pokémon shows what happened.

### How a status looks on the map

While the fight is on, a Pokémon with a status keeps showing it on the map:

| Status | On the map |
| --- | --- |
| Poison | Tinted purple, pulsing (darker when badly poisoned); bubbles rise from it |
| Burn | Tinted red, pulsing; puffs of smoke |
| Paralysis | Flashes yellow and twitches about every 2/3 s; sparks |
| Freeze | Icy blue and stands still, no walking animation; ice sparkles |
| Frostbite | Pulsing icy blue; sparkles |
| Sleep | A dark, sleepy shade, stands still, and a "..." now and then |
| Confusion | Sways from side to side and stumbles: about 1 step in 3 goes in a random direction, whatever you press, with a "?" over its head. A confused opponent staggers about too |

The tint is put over the map's own colors (time of day, weather) and taken
off as soon as the status ends, the Pokémon switches out or faints, or the
fight ends. Two Pokémon of the same species share colors on the map, so if
both are out, a tint shows on both.

![Status looks: a burned Mudkip (red), an asleep Oddish (dark) and a frozen Mudkip (icy blue)](images/field-combat-status.png)

![Every status in turn: poison and burn, paralysis and bad poison, sleep and freezing, then cleared](images/field-combat-status-all.png)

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

- **Win:** the opponent faints and your Pokémon get experience, with levels
  and new moves. A Pokémon that leveled up and can evolve does so right
  after the fight, in the usual evolution scene (B stops it), then you are
  back on the map and the trainer's script goes on.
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
| Battles between players: talk to another player and pick **Battle** | Both of you send your Pokémon out where you stand and fight on the map; see below. The quick-match desk is gone |

## Fighting another player

Talk to another player online and pick **Battle**; once they say yes, both
of you send your first Pokémon out where you stand, and each of you steers
your own. It plays like any fight (same controls, cooldowns, statuses,
knockback, switching with R), with a few differences:

- It is a friendly match, as at the cable club: both parties start at full
  health, and afterwards your party is exactly as it was before (HP, PP,
  statuses). Nobody blacks out, nothing is caught, and no experience is
  given.
- You win when the other player has no Pokémon left, gives up, or leaves.
  B twice (within two seconds) gives up.
- The result goes on the PvP ladder (START > ONLINE > LADDER).

![Two players fighting in Oldale Town](images/field-combat-pvp.gif)

Each game owns its own Pokémon: it moves it, ticks its statuses and keeps
its HP. The other game shows it where it is told (`PVP_STATE`, on every
change and three times a second), with its HP, status, stat stages and
confusion. An attack is rolled by the attacker's game, on its copy of the
target, exactly as against the computer; what it did (damage, a new status,
confusion, stat changes, flinching, which way to knock it back, and which
Pokémon it was aimed at) goes to the target's game in a `PVP_HIT` packet,
which applies it to the real one. A state that the sender sent before
seeing all our hits doesn't overwrite our copy's HP. At the start each game
sends its party (two packets a Pokémon: species, level, stats, moves, PP)
and then `PVP_READY`; `PVP_END` says the sender lost. The packets ride the
netplay session's link packets (`Netplay_SendSessionPacket`), so the
bridge and server need nothing new. `tools/online_shots/pvp.lua` plays a
whole fight between two games.

## Battle Frontier and the other special modes

Everything that used to set itself up for the battle screen is fought on
the map now, as a plain real-time fight (ron's pick: no doubles, and the
facilities' own rules are dropped):

| Mode | On the map |
| --- | --- |
| Battle Tower, Dome, Palace, Arena, Factory, Pike, Pyramid, Trainer Hill, Battle Tents, the Slateport tent referee | The facility's trainer sends their Pokémon out next to you, one at a time (both trainers' in a row for two). No experience, prize money or catching, and losing doesn't black you out: the facility's script deals with it, as before |
| Wild Pokémon in the Battle Pike and Pyramid | As above, no catching |
| Safari Zone | A normal wild fight; SELECT throws a SAFARI BALL. Out of balls ends it, with the usual announcement |
| Secret base owners, downloaded teams, e-Reader trainers | Their team, as a trainer fight |
| Rematches, battles with a partner following you (the partner watches), Team Eclipse and ghost trainers, rover tag battles and watching rovers (you steer the rover's Pokémon) | Trainer fights; their end-of-battle bookkeeping runs as before |
| The Wally and old man catching demonstrations | Skipped: there is no battle screen to show them on, so the Pokémon is just caught |

These go through `FieldCombat_StartLegacy` (`CreateBattleStartTask` in
`src/battle_setup.c` calls it): the battle is set up exactly as for the
battle screen (`gBattleTypeFlags`, the parties in `gParties`,
`gMain.savedCallback`), fought on the map, and then the saved end callback
runs as if the battle screen had just closed. Where it would go back to
the field (and the script), the fight simply ends there; a white-out runs
the white-out script; anywhere else (a warp) is left to it. After every
fight the map's `MAP_SCRIPT_ON_RESUME` script runs, as it did when the map
came back after a battle: that is how the Battle Pyramid and the Trainer
Hill see that you lost. `tools/field_combat_shots/legacy.lua` plays the
Slateport tent referee's battle and a Safari Zone catch.

The old battle screen and its engine are deleted. The Cable Club
colosseum and the Union Room no longer start link battles (they point you
to online battles on the map), and the Frontier's recorded-battle playback
and online replays are gone. What is left of the engine is the move and
type data, the battle animations (contests use them) and a few helpers in
`src/battle_util.c` that the map fight and the rest of the game call.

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
of his Pokémon. `status.lua` has a wild Oddish put Mudkip to sleep and paralyze
it while Mudkip uses Swords Dance; `evolve.lua` has a Lv15 Torchic beat a
Chansey and evolve into Combusken before it is back on the map.
`status_looks.lua` gives both Pokémon poison, burn, paralysis, bad poison,
sleep and freezing in turn and shoots how each looks; `ledge.lua` has
Mudkip tackle a wild Geodude off the Route 102 ledge; `drain.lua` has a
hurt Mudkip win back HP with Giga Drain; `regional.lua` fights
in Amberwood Hollow and on Starfall Isle with the regional forms (the GIF
below).

![Real-time fights in Amberwood Hollow and on Starfall Isle](images/field-combat-regional.gif)
