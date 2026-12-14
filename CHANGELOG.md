# Changelog

What changed in each release of Emerald Horizons (released as Pokimon Multi).
Downloads and install steps are on the [Releases page](https://github.com/rdiol12/emerald-horizons/releases).

## 0.8.8 (2026-12-14)

The biggest update yet: battles now happen in real time right on the map,
the weather changes the world around you, you can talk to other players,
and the whole game can be played in Hebrew or Arabic.

### Real-time battles on the map

The turn-based battle screen is gone. Every fight now happens on the overworld
while the game keeps running.

- **Your Pokémon fights on the map.** Your lead Pokémon steps out and you steer it
  with the D-pad. The opponent chases you, shows "!" before each attack so you can
  dodge, and paths around ledges, trees and people.
- **Controls:** **A** attacks, **L** picks the next move, **R** opens the switch menu,
  **SELECT** throws a Poké Ball (wild Pokémon only), **B** runs from wild Pokémon.
  Walk 10 or more tiles away to flee.
- **Real damage rules:** stats, STAB, the type chart, accuracy and the usual damage roll.
  Contact moves need you next to the target; other moves reach 4 tiles. Stronger moves
  take longer to recharge, and faster Pokémon attack more often.
- **Hits feel like hits:** knockback hops, dust, splashes, sparkles and screen shake,
  with a hit effect for each move type. A Pokémon knocked toward a ledge falls down it,
  and one pushed into a tree or rock bumps into it.
- **Status moves and conditions:** sleep, poison and bad poison, burn, frostbite,
  paralysis, freeze, confusion, stat changes from −6 to +6, and healing moves like
  Recover and Rest. Statuses show on the Pokémon itself on the map (a purple tint for
  poison, a red tint and smoke for burn, a confused Pokémon stumbles, and so on).
- **Drain moves heal you:** Absorb, Mega Drain, Giga Drain, Drain Punch, Leech Life,
  Horn Leech, Parabolic Charge, Draining Kiss and Dream Eater (which only works on a
  sleeping target).
- **PP counts:** every move spends PP. With none left, your Pokémon uses Struggle.
- **Evolution after a fight:** a Pokémon that leveled up and can evolve does so right
  after the fight.
- **Everything is on the map:** wild Pokémon, trainers, gym leaders, the Elite Four,
  rivals, legendaries, Birch's first battle, the Battle Frontier, Battle Tents,
  Safari Zone, Battle Pyramid, Trainer Hill, secret bases and rematches.
  In the Safari Zone, **SELECT** throws Safari Balls.
- **Battle other players in real time:** talk to another player online and pick
  **Battle**. Both send out a Pokémon where you stand and each steers their own.
  It's a friendly match: parties are healed for the fight and restored afterwards.
  Press **B** twice to give up. Results count on the PvP ladder.
- The old battle engine has been deleted (about 227,000 lines). Cable Club and Union
  Room battles now point you to battling on the map online, and recorded-battle
  playback and online replays are gone.

### Weather changes the world

- **Scenery follows the weather, not just the season.** Snow turns trees and grass
  white only while it is snowing. Rain soaks the colours darker, sandstorms dust
  everything tan, and drought dries out the grass.
- **Changes build up gradually.** Snow whitens the ground evenly, then drifts pile up.
  When it stops, the ground greens up again and leaves meltwater pools that dry one by
  one. Rain puddles form and dry the same way.
- **Snow on heads:** stand still in the snow and it piles up on you and the Pokémon
  around you. Walk off to shake it off. Sandstorm dust does the same.
- **More weather life:** rain drips off players and Pokémon, wind gusts blow snow and
  rain sideways and rustle the tall grass, raindrops ripple puddles and ponds, and
  water Pokémon come out to splash in rain puddles.
- **Frozen ponds are real ice.** After snow has lain for a while, small ponds freeze
  into slippery ice you slide across, and they thaw once the snow stops. Ponds only
  freeze after you have the Balance Badge (Surf), so they never open a shortcut early.

### Talk to other players

- **Chat balloons:** what you say pops up in a speech balloon above your head for
  everyone on the map.
- **Type without leaving the map:** press **L** then **SELECT** to open a typing strip
  with letters, numbers, symbols and emoji. **START** sends. On a phone you can also
  tap 💬 to type with the phone's keyboard.
- **Emoji** in chat, and `:)` and `<3` turn into emoji too.
- **Proximity voice:** press **L** then **START** to turn your mic on or off. Players
  within about 12 steps hear you, louder the closer they stand. A speaker icon shows
  over whoever is talking. Works in the Pokimon desktop emulator and the phone apps.

### Play in English, Hebrew or Arabic

- A new game starts with a language choice: **English, עברית or العربية**.
- The whole game is translated: dialogue, menus, battle messages, Pokédex entries,
  moves, abilities, items and names (over 27,000 lines per language).
- Hebrew and Arabic text is drawn right to left, with joined Arabic letters.

### Smooth graphics

- Every player (desktop and phone) now draws the game with a smooth pixel-art filter,
  so trees, roofs and characters get rounded edges instead of blocky steps.
  It's on by default.
- To turn it off: **☰ > Smooth graphics** in the phone app,
  **Audio/Video > Smooth graphics** in the desktop emulator, or `-C pkxSmooth=0`
  in the SDL player. Devices that can't run the filter show plain pixels as before.
- Fixed a crash on exit in the SDL player.

### More Pokémon in the wild

- Every real Pokémon family can now be caught in the wild: 158 families that were
  missing got places to be found, and 105 Hoenn encounter tables gained new species.

### Remembering October 7

- **Oldale Square** has a large Hanukkah menorah with flickering flames, three
  October 7 memorial stones (one for the day, one for Yosef Hai "Yossi" Tahar,
  and one with some of the names), and yellow ribbon posts around the square.
- **The Nova festival memorial grove:** a guide by the stones takes you there.
  24 people murdered at the festival each have their own memorial with their story,
  as their families and public tributes tell it. The grove also has a circle of red
  flowers, the roadside shelter covered in posters, and a cloth of forty butterflies
  for those taken hostage.

### README

- The README has been rewritten for players, with GIFs of real-time battles, playing
  together online, a tour of the new maps, the regional forms and the weather.

### Known issues

- In Hebrew and Arabic, some headers drawn as images stay in English (PROFILE,
  ABILITY, MOVES, type badges), a few long lines are cut off in small windows,
  and the naming keyboard is Latin only.
- Proximity voice has not yet been tested with real microphones. If an iPhone shows
  the mic crossed out, the app may not be allowed to use the microphone.

## 0.8.4 and earlier

See the [Releases page](https://github.com/rdiol12/emerald-horizons/releases)
and the merged pull requests up to #40.
