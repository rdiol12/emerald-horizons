# Emerald Horizons

**Pokémon Emerald, but you're not alone anymore.** Explore Hoenn with
other players, fight in real time right on the map, and keep going long
after the credits: new areas, a second region, new Pokémon forms, and
weather that changes as you play.

![A real-time battle in Amberwood Hollow and on Starfall Isle](docs/images/field-combat-regional.gif)

## What's new

### Battles happen right on the map
No more cutting to a battle screen. When a fight starts, your Pokémon jumps
out and **you steer it** while your trainer follows a few steps behind. Dodge
attacks, get in close, and knock the other Pokémon back. Shove it into a tree
and it bumps off. Shove it near a ledge and it falls right off.

![Tackling a Geodude off a ledge](docs/images/field-combat-ledge.gif)

The usual rules still apply: six Pokémon in your party, one out at a time,
and you can switch whenever you want. Statuses show on the Pokémon itself:
poison turns it purple, a burn turns it red, paralysis makes it twitch,
sleep and ice freeze it in place, and confusion sends it stumbling around
with a big **?** over its head.

![Statuses on the map](docs/images/field-combat-status.png)

### Play together
Everyone you see walking around is a real player. Trade Pokémon, sell them
on the market board in any Poké Mart, team up, join guilds, race, fish
together and climb the ladders. Story events, gifts and legendaries are
there for everyone, so nobody misses out.

![Other players on the map](docs/images/netplay-overview.png)

### Talk to each other
Say something and it pops up in a speech balloon over your head, emoji
included. On a phone tap 💬, on a computer use the chat page the game
links to, or press **L** then **SELECT** in the game. Turn on your mic and
players standing near you can hear you, louder the closer they are.
([How it works](docs/talk.md))

![Typing a line and seeing it above your head](docs/images/talk-balloons.gif)

### A bigger world
Twenty-plus new places to explore, each with quests, trainers and secrets.
Among them: Elderwood Forest, Ember Springs, Sunscar Desert, Hollowmere
Manor, Coralline Reef, the Nimbus Isles, Mt. Frostcrown, Ironmoor Prison,
Starfall Isle and Amberwood Hollow. After the Hoenn League, a ship takes you
to **Solmara**, a whole second region.

### New Pokémon forms
Starfall Wingull, Pelipper and Luvdisc, and Amberwood Teddiursa and
Ursaring, each with its own look and typing.

![Regional forms](docs/images/adventure-regional-forms.png)

### Weather, seasons and day and night
Storms drift across Hoenn hour by hour: a rainstorm, a sandstorm and a
snow squall, each moving from route to route. Some Pokémon only show up in
the right weather. The seasons change
the whole map, and day turns into night.

![Rain, sandstorm and snow roaming the routes](docs/images/weather.gif)

### Lots to do
Dungeons that go deeper every floor, crafting, a Pokémon ranch, treasure
maps, daily quests, mining, a photo safari, cooking and bug-catching
contests, a carnival, a museum, festivals, New Game+... and **the
Stormwild**, an online run into the storm where you grab what you can and
try to get out alive.

![The Stormwild](docs/images/stormwild.png)

## How to play

You need your own copy of **Pokémon Emerald (USA)**. The game itself is
never shared here, only the changes.

Grab the newest version from the
[Releases page](https://github.com/rdiol12/emerald-horizons/releases/latest):

- **Android:** install the `.apk`, open it, and pick your Emerald ROM.
- **iPhone / iPad:** install the `.ipa` with AltStore or Sideloadly, then
  pick your Emerald ROM. ([More help](mobile/README.md))
- **Windows, Mac or Linux:** download the emulator package for your
  computer.
- **Your own emulator:** apply the `.bps` patch to your Emerald ROM with any
  patcher, for example [Rom Patcher JS](https://www.marcrobledo.com/RomPatcher.js/).

To play online, pick **JOIN ONLINE** on the title screen.

![Playing on a phone](docs/images/mobile-overview.png)

## Want to see more?

Every feature has its own page with pictures in the [docs](docs/) folder.
A good place to start is [real-time battles](docs/field_combat.md),
[the new areas](docs/areas.md), [online play](docs/online.md) and
[Solmara](docs/solmara.md).

## For developers

Emerald Horizons is built on
[pokeemerald-expansion](https://github.com/rh-hideout/pokeemerald-expansion)
1.17.1. To build it yourself, follow [INSTALL.md](INSTALL.md) and run
`make`. The ROM ends up in `pokeemerald.gba`. See [CREDITS.md](CREDITS.md)
for everyone behind the engine.

The engine was brought in from the `expansion/1.17.1` tag as a single
commit. To update it, diff the two tags upstream and apply the patch here.
