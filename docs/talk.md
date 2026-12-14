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

![Typing on the emote wheel's keyboard, the balloon, and a long line from the talk page](images/talk-balloons.gif)

## Typing in the game

Press **L** for the emote wheel, then **SELECT**. The keyboard opens (15
characters). The symbols page now has `:` `(` and `)`, so `:)` `:(` `:D`
`:O` and `:|` turn into emoji when the line is sent.

## On a phone

The app shows two new buttons at the top while you're online:

- **💬** opens a text box (40 characters) with an emoji bar. **Send** puts
  the line above your head.
- **🎤** turns your microphone on or off. The first time, the phone asks for
  permission. Others' voices play whenever they're near you.

## On a computer (mGBA)

When the game connects, mGBA's scripting window prints a line like

    netplay: chat and voice: open file:///…/talk.html#host:8080:3f9a0c21b7de in your browser

Open that link. The talk page is joined to your game (the key in the link
is new each time you connect) and has:

- a chat log of everything said on your map, with names;
- a text box and emoji bar (40 characters, the same as the phone);
- **🎤 Mic** (or hold **V**) and **🔊 Hearing**, with a level meter and who's
  talking.

![The talk page while a nearby player talks](images/talk-page.png)

Browsers only allow the microphone on https pages or pages opened from disk,
which is why the link points at `talk.html` next to the bridge script. The
same page is also at `http://<server>:<web port>/talk#…`, where typing and
hearing work but the mic only does when the server is behind https. The
talk page needs the server's web port (`--http-port`).

## How it works

```
 game (player_chat.c)  <->  bridge (netplay_chat.lua)  <->  server (talk.py)  <->  phone app / talk page
   balloons, keyboard         game charset <-> text          SAY, VOICE relay        typing, emoji, mic
```

- **Server** (`server/talk.py`). `SAY <text>` goes to everyone on the map
  and room, the sender included (their game shows its own balloon when the
  line comes back). Lines are printable ASCII, up to 40 characters with
  emoji as `:name:` codes; at most 3 at once, then one every 1.5 s.
  `VOICE <base64>` is one 20 ms frame of 8 kHz µ-law (160 bytes). The
  server sends it on to players on the same map and room within 12 tiles
  who listen (the phone app sends `HEAR 1`; talk pages always listen), as
  `VOICE <id> <volume 1-100> <pan -100..100> <base64>`: full volume within
  1.5 tiles, fading to nothing at 12, and panned by the east-west distance.
  A speaker may send at most real time (12 kB/s). `TALK` answers
  `TALKKEY <key> <web port>`.
- **Talk page** (`tools/netplay_bridge/talk.html`). A WebSocket to
  `/talk/ws` on the web port; it sends `JOIN <key>`, then the same `SAY`
  and `VOICE` lines, and gets `JOINED <id> <name>`, `SAY <id> <name> <text>`,
  `VOICE …`, or `NOKEY` when the key is wrong or the game went offline.
- **Text and voice code** (`tools/netplay_bridge/talk_voice.js`), shared by
  the talk page and the phone app (`mobile/www/chat.js`): emoji ↔ codes, the
  mic (an AudioWorklet, averaged down to 8 kHz, µ-law, sent only while
  there's voice) and playback (a gain and stereo panner per speaker that
  glide to each frame's volume and pan, with a 100 ms jitter buffer). The
  app takes `VOICE` lines off its connection before the Lua bridge sees
  them (`mobile/www/net.js`).
- **Bridge** (`tools/netplay_bridge/netplay_chat.lua`). Finds the game's
  chat mailbox, sends what the player typed as `SAY` (game charset to ASCII,
  `:)` and friends to emoji codes), and writes incoming `SAY` lines into the
  mailbox's ring in the game's charset (emoji codes to the game's `0xF9`
  glyphs). On desktop it asks for the talk key and prints the link.
- **Game** (`src/player_chat.c`). Each overworld frame it reads the ring and
  draws a balloon for each line above that player's avatar (or the player).
  A balloon is two 64×32 sprites drawn with the small font: up to two lines,
  wrapped at spaces and ended with "…" if it doesn't fit, a rounded box
  and a tail. Up to four balloons at once, one per person; a new line
  replaces that person's balloon. It stays 3 s plus 0.1 s a character (7 s
  at most) and blinks before it goes.

### Chat mailbox (`gPlayerChatMailbox`, `include/player_chat.h`)

| Offset | Size | Writer | Field |
|-------:|-----:|--------|-------|
| 0x000 | 8 | ROM | magic `"PKMNCHT1"` |
| 0x008 | 1 | ROM | version (1) |
| 0x009 | 1 | ROM | out seq: bumped once `out text` holds a new line |
| 0x00A | 1 | bridge | ring head (0–7) |
| 0x00B | 1 | ROM | ring tail (0–7) |
| 0x00C | 64 | ROM | out text, game charset, `0xFF` terminated |
| 0x04C | 8×68 | bridge | ring: u16 player id, 2 pad, 64 bytes of text |

The ring is empty when head equals tail; the bridge drops lines while it's
full.

Tests: `python3 -m unittest server.test_talk` (from `server/`),
`lua5.4 tools/netplay_bridge/test_chat.lua`, and end to end
`NETPLAY_FPS=60 python3 tools/netplay_bridge/e2e/run_chat_e2e.py`: two
games and their talk pages in headless Chromium with a fake microphone.
Player 1 types "Hi :)" on the keyboard, player 2's page sends a long line
with emoji, then talks while player 2 walks away; player 1's page must hear
it loud next to them and quiet far away.
