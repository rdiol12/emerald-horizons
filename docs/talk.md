# Chat balloons and proximity voice

Players online can talk to each other three ways:

- **Type a line.** It pops up in a speech balloon above your head for
  everyone on your map, for a few seconds (longer lines stay longer).
- **Emoji.** Lines can carry the game's own emoji: faces, a heart, a star, a
  music note, fire, water, a bolt, a leaf, the moon, a Poké Ball and a fist.
  The big animated emotes on the emote wheel (**L**) are still there too.
- **Voice.** Turn your mic on and players standing near you hear you, louder
  the closer they are, and from the left or right depending on where you
  stand. Past about 12 steps they don't hear you at all.

Everything happens in the game itself: typing opens a slim strip at the
bottom of the screen, so the map stays in view and the world keeps moving,
and the mic is a switch on the emote wheel.

![Typing on the strip at the bottom of the map, and the balloon](images/talk-typing.gif)

## Typing in the game

Press **L** for the emote wheel, then **SELECT**. A strip opens where the
message box usually is: the line so far on top, a row of keys under it.

- **LEFT / RIGHT** pick a key, **UP / DOWN** (or **SELECT**) switch the row:
  capitals, small letters, numbers and symbols, emoji.
- **A** types the key, **B** deletes (or closes the strip when it's empty),
  **START** sends.

Up to 32 characters. `:)` `:(` `:D` `:O` `<3` and friends also turn into
emoji when the line is sent. You stand still while typing; everything else
on the map goes on.

## Voice

Press **L**, then **START**, to switch your mic on (and again to switch it
off). A mic shows in the top right corner: plain while it listens, with
green waves while you talk, crossed out in red if there's no microphone or
you said no to the permission. Anyone talking near you, you included, gets
a little speaker next to their head. You always hear others near you; the
mic only decides whether they hear you.

![Player 2 switches the mic on and talks; player 1 sees and hears them](images/talk-voice.gif)

- **On a computer**, our mGBA build records and plays the voice itself (see
  `emulator/README.md`, `_voice`). The first time, your system may ask to
  allow the microphone for mGBA.
- **On a phone**, the app does it. The first time, the phone asks for
  permission.

## On a phone

While you're online, **💬** at the top opens a slim typing bar right under
the game screen (on its top edge when the phone is sideways), with the
phone's own keyboard and a row of emoji (😊 shows them; swipe for more).
**Send** puts the line above your head. The in-game strip works too.

## Other emulators

An emulator without our voice support still has typing and balloons, and
the mic shows crossed out. As a fallback, mGBA's scripting window then
prints a link to a talk page (`tools/netplay_bridge/talk.html`, also at
`http://<server>:<web port>/talk#…`) with a chat log, typing and a mic in
the browser. Browsers only allow the microphone on https pages or pages
opened from disk.

## How it works

```
 game (player_chat.c)        <->  bridge (netplay_chat.lua)  <->  server (talk.py)
   balloons, typing strip,          text, mic state, VOICE          SAY, VOICE relay
   mic switch and icons               |
                                   _voice: mGBA fork (Qt audio) or phone app (chat.js)
```

- **Server** (`server/talk.py`). `SAY <text>` goes to everyone on the map
  and room, the sender included (their game shows its own balloon when the
  line comes back). Lines are printable ASCII, up to 40 characters with
  emoji as `:name:` codes; at most 3 at once, then one every 1.5 s.
  `VOICE <base64>` is one 20 ms frame of 8 kHz µ-law (160 bytes). The
  server sends it on to players on the same map and room within 12 tiles
  who listen (bridges with voice send `HEAR 1`; talk pages always listen), as
  `VOICE <id> <volume 1-100> <pan -100..100> <base64>`: full volume within
  1.5 tiles, fading to nothing at 12, and panned by the east-west distance.
  A speaker may send at most real time (12 kB/s). `TALK` answers
  `TALKKEY <key> <web port>`.
- **Talk page** (`tools/netplay_bridge/talk.html`). A WebSocket to
  `/talk/ws` on the web port; it sends `JOIN <key>`, then the same `SAY`
  and `VOICE` lines, and gets `JOINED <id> <name>`, `SAY <id> <name> <text>`,
  `VOICE …`, or `NOKEY` when the key is wrong or the game went offline.
- **Voice in mGBA** (`emulator/patches/0002-pokimon-voice.patch`): the
  `_voice` Lua API. The Qt player records with QtMultimedia; the C side
  averages it down to 8 kHz, gates it (only frames with voice, plus 0.3 s
  after), encodes µ-law and base64, and mixes incoming frames per speaker
  with volume, equal-power pan and a 100 ms jitter buffer.
- **Voice in the app** (`mobile/www/chat.js`) gives the bridge the same
  `_voice` API on top of `tools/netplay_bridge/talk_voice.js` (an
  AudioWorklet mic, Web Audio playback), which the talk page uses too.
- **Bridge** (`tools/netplay_bridge/netplay_chat.lua`). Finds the game's
  chat mailbox, sends what the player typed as `SAY` (game charset to ASCII,
  `:)` and friends to emoji codes), and writes incoming `SAY` lines into the
  mailbox's ring in the game's charset (emoji codes to the game's `0xF9`
  glyphs). With a `_voice` API it follows the game's mic switch (starts and
  stops recording, sends frames as `VOICE`, plays what comes in) and writes
  back `micState` and who is talking. Without one it marks the mic
  unavailable and prints the talk page link.
- **Game** (`src/player_chat.c`). Each overworld frame it reads the ring and
  draws a balloon for each line above that player's avatar (or the player).
  A balloon is two 64×32 sprites drawn with the small font: up to two lines,
  wrapped at spaces and ended with "…" if it doesn't fit, a rounded box
  and a tail. Up to four balloons at once, one per person; a new line
  replaces that person's balloon. It stays 3 s plus 0.1 s a character (7 s
  at most) and blinks before it goes. It also runs the typing strip (a
  window on BG0 over the message box spot; the player is frozen, the map
  isn't), the mic sprite in the corner and the speakers by talkers' heads.

### Chat mailbox (`gPlayerChatMailbox`, `include/player_chat.h`)

| Offset | Size | Writer | Field |
|-------:|-----:|--------|-------|
| 0x000 | 8 | ROM | magic `"PKMNCHT1"` |
| 0x008 | 1 | ROM | version (2) |
| 0x009 | 1 | ROM | out seq: bumped once `out text` holds a new line |
| 0x00A | 1 | bridge | ring head (0–7) |
| 0x00B | 1 | ROM | ring tail (0–7) |
| 0x00C | 64 | ROM | out text, game charset, `0xFF` terminated |
| 0x04C | 8×68 | bridge | ring: u16 player id, 2 pad, 64 bytes of text |
| 0x26C | 1 | ROM | mic on (the wheel's START) |
| 0x26D | 1 | voice | mic state: 0 none yet, 1 live, 2 unavailable |
| 0x26E | 2 | voice | talk seq: bumped when `talking` changes |
| 0x270 | 8×2 | voice | ids of players talking now (the player too), 0 = empty |

The ring is empty when head equals tail; the bridge drops lines while it's
full.

Tests: `python3 -m unittest server.test_talk` (from `server/`),
`lua5.4 tools/netplay_bridge/test_chat.lua`, and end to end
`NETPLAY_FPS=60 python3 tools/netplay_bridge/e2e/run_chat_e2e.py`: two
games, all in game. Player 1 types "Hi" and a smile on the strip; both see
the balloon. Player 2 switches the mic on from the wheel (a test tone
stands in for the microphone) and walks away; player 1 must see them
talking and hear them loud next to them and quiet far away.
