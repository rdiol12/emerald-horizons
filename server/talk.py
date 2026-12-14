"""Chat balloons and proximity voice (docs/talk.md).

Text chat: a player says a line, and everyone on the same map and room
sees it in a balloon above that player's head (the sender too: their game
shows its own balloon when the line comes back). Emoji travel as :name:
codes (EMOJI below), which the bridge turns into the game's own emoji
glyphs and the apps into real emoji.

Voice: the phone app and the talk page send short frames of microphone
sound. The server passes each frame on only to players on the same map and
room within VOICE_RANGE tiles, with a volume that falls off with distance
and a left/right pan from where the speaker stands. Listeners just play it.

Game connection (the bridge, or the phone app next to it):
    SAY <text>                -> SAY <player id> <text> to everyone on the map, sender included
    TALK                      -> TALKKEY <key> <http port>: the key the talk page uses
                                 to join as this player, and where it is (0: no web page)
    HEAR 0|1                  this connection wants VOICE lines (the phone app)
    VOICE <base64>            one frame: 8 kHz 8-bit mu-law, 160 bytes (20 ms)
    VOICE <player id> <volume 1-100> <pan -100..100> <base64>   (to listeners in range)

The talk page (/talk, or talk.html next to the bridge script) opens a
WebSocket at /talk/ws, sends "JOIN <key>", then the same SAY and VOICE
lines. It gets SAY lines with the speaker's name added (SAY <id> <name>
<text>), VOICE lines, and "JOINED <name>" or "NOKEY".
"""

import base64
import binascii
import hashlib
import logging
import math
import re
import secrets
import time

log = logging.getLogger("netplay.talk")

MAX_SAY = 40  # characters, emoji codes counting as one
SAY_BURST = 3  # lines a player can say at once; one more each SAY_REFILL seconds
SAY_REFILL = 1.5
VOICE_RANGE = 12  # tiles
VOICE_FRAME = 180  # bytes of mu-law in one frame (20 ms at 8 kHz is 160); keeps a line under MAX_LINE
VOICE_RATE = 12000  # bytes a second a speaker may send (8000 + slack)
WS_PATH = "/talk/ws"
WS_GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
MAX_WS_MESSAGE = 4096

# Emoji the game can draw (charmap.txt, EMOJI_*), by wire code. The bridge
# and the apps keep the same list (tools/netplay_bridge/netplay_chat.lua,
# mobile/www/chat.js, server/static/talk.html).
EMOJI = (
    "happy", "grin", "wink", "meh", "annoyed", "tired", "shock", "scared",
    "angry", "rage", "evil", "heart", "star", "note", "fire", "water",
    "bolt", "leaf", "moon", "ball", "fist",
)
EMOJI_RE = re.compile(r":([a-z]+):")
TEXT_RE = re.compile(r"^[\x20-\x7e]*$")


def clean_text(words):
    """The text of a SAY line, or "" when there's nothing to say. Unknown
    :codes: lose their colons, and the line is cut to MAX_SAY characters."""
    text = " ".join(words)
    if not TEXT_RE.match(text):
        raise ValueError("bad text")
    text = EMOJI_RE.sub(lambda m: m.group(0) if m.group(1) in EMOJI else m.group(1), text)
    out, count = [], 0
    for token in re.findall(r":[a-z]+:|.", text):
        if count == MAX_SAY:
            break
        out.append(token)
        count += 1
    return "".join(out).strip()


def voice_mix(speaker, listener):
    """(volume 0-100, pan -100..100) of the speaker for the listener, or None
    when they are out of earshot."""
    if speaker.map is None or speaker.map != listener.map or speaker.room != listener.room:
        return None
    dx = speaker.pos[0] - listener.pos[0]
    dy = speaker.pos[1] - listener.pos[1]
    dist = math.hypot(dx, dy)
    if dist > VOICE_RANGE:
        return None
    # Full volume next to each other, then down to nothing at the range edge.
    near = 1.5
    volume = 1.0 if dist <= near else (1.0 - (dist - near) / (VOICE_RANGE - near)) ** 1.5
    pan = max(-1.0, min(1.0, dx / 6.0))
    return max(1, round(volume * 100)), round(pan * 100)


class TalkState:
    """Per-player talk state, kept on the Player as player.talk."""

    def __init__(self):
        self.key = None
        self.hear = False  # the game connection wants VOICE lines
        self.pages = set()  # open talk pages (WebSockets): objects with .send(line)
        self.say_tokens = SAY_BURST
        self.say_time = time.monotonic()
        self.voice_budget = VOICE_RATE
        self.voice_time = time.monotonic()


def talk_of(player):
    state = getattr(player, "talk", None)
    if state is None:
        state = player.talk = TalkState()
    return state


def say(server, player, words):
    state = talk_of(player)
    now = time.monotonic()
    state.say_tokens = min(SAY_BURST, state.say_tokens + (now - state.say_time) / SAY_REFILL)
    state.say_time = now
    text = clean_text(words)
    if not text or player.map is None or state.say_tokens < 1:
        return
    state.say_tokens -= 1
    log.info("say %s: %s", player.name, text)
    for p in server.on_map(player.map, room=player.room):
        p.send(f"SAY {player.id} {text}")
        for page in talk_of(p).pages:
            page.send(f"SAY {player.id} {player.name} {text}")


def voice(server, player, payload):
    try:
        frame = base64.b64decode(payload, validate=True)
    except (binascii.Error, ValueError):
        raise ValueError("bad voice frame") from None
    if not frame or len(frame) > VOICE_FRAME:
        raise ValueError("bad voice frame")
    state = talk_of(player)
    now = time.monotonic()
    state.voice_budget = min(VOICE_RATE, state.voice_budget + (now - state.voice_time) * VOICE_RATE)
    state.voice_time = now
    if state.voice_budget < len(frame) or player.map is None:
        return  # talking faster than real time: drop it
    state.voice_budget -= len(frame)
    for p in server.on_map(player.map, exclude=player, room=player.room):
        if not server.can_see(p, player):
            continue
        listener = talk_of(p)
        if not listener.hear and not listener.pages:
            continue
        mix = voice_mix(player, p)
        if mix is None:
            continue
        line = f"VOICE {player.id} {mix[0]} {mix[1]} {payload}"
        if listener.hear:
            p.send(line)
        for page in listener.pages:
            page.send(line)


def cmd_say(self, player, *words):
    say(self, player, words)


def cmd_voice(self, player, payload):
    voice(self, player, payload)


def cmd_hear(self, player, on):
    talk_of(player).hear = on == "1"


def cmd_talk(self, player):
    state = talk_of(player)
    if state.key is None:
        state.key = secrets.token_hex(6)
    player.send(f"TALKKEY {state.key} {getattr(self, 'http_port', 0)}")


def find_by_key(server, key):
    for p in server.players.values():
        state = getattr(p, "talk", None)
        if state is not None and state.key and secrets.compare_digest(state.key, key):
            return p
    return None


# --- WebSocket (RFC 6455), just what the talk page needs ------------------


class WsPage:
    """One talk page, joined to a player."""

    def __init__(self, writer):
        self.writer = writer

    def send(self, line):
        data = line.encode("utf-8")
        if len(data) < 126:
            header = bytes([0x81, len(data)])
        elif len(data) < 65536:
            header = bytes([0x81, 126]) + len(data).to_bytes(2, "big")
        else:
            header = bytes([0x81, 127]) + len(data).to_bytes(8, "big")
        self.writer.write(header + data)


async def read_ws_message(reader):
    """The next text message, or None when the page closed."""
    parts = []
    while True:
        b0, b1 = await reader.readexactly(2)
        opcode, fin = b0 & 0x0F, b0 & 0x80
        length = b1 & 0x7F
        if length == 126:
            length = int.from_bytes(await reader.readexactly(2), "big")
        elif length == 127:
            length = int.from_bytes(await reader.readexactly(8), "big")
        if length > MAX_WS_MESSAGE:
            return None
        mask = await reader.readexactly(4) if b1 & 0x80 else b"\0\0\0\0"
        data = bytes(c ^ mask[i % 4] for i, c in enumerate(await reader.readexactly(length)))
        if opcode == 0x8:
            return None
        if opcode in (0x9, 0xA):  # ping, pong: nothing to do
            continue
        parts.append(data)
        if fin:
            return b"".join(parts).decode("utf-8", "replace")


async def handle_ws(server, reader, writer, headers):
    key = headers.get("sec-websocket-key", "").strip()
    if headers.get("upgrade", "").strip().lower() != "websocket" or not key:
        writer.write(b"HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\nConnection: close\r\n\r\n")
        await writer.drain()
        writer.close()
        return
    accept = base64.b64encode(hashlib.sha1((key + WS_GUID).encode()).digest()).decode()
    writer.write(
        "HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
        f"Sec-WebSocket-Accept: {accept}\r\n\r\n".encode()
    )
    page = WsPage(writer)
    player = None
    try:
        while True:
            message = await read_ws_message(reader)
            if message is None:
                break
            args = message.split()
            if not args:
                continue
            if args[0] == "JOIN" and len(args) == 2 and player is None:
                player = find_by_key(server, args[1])
                if player is None:
                    page.send("NOKEY")
                    break
                talk_of(player).pages.add(page)
                page.send(f"JOINED {player.id} {player.name}")
            elif player is None or player.id not in server.players:
                page.send("NOKEY")
                break
            elif args[0] == "SAY":
                try:
                    say(server, player, args[1:])
                except ValueError:
                    pass
            elif args[0] == "VOICE" and len(args) == 2:
                try:
                    voice(server, player, args[1])
                except ValueError:
                    pass
            await writer.drain()
    except (ConnectionError, EOFError, ValueError, OSError):
        pass
    except Exception:  # noqa: BLE001  (an IncompleteReadError when the page goes)
        pass
    finally:
        if player is not None:
            talk_of(player).pages.discard(page)
        writer.close()


def install(server_cls):
    server_cls.cmd_say = cmd_say
    server_cls.cmd_voice = cmd_voice
    server_cls.cmd_hear = cmd_hear
    server_cls.cmd_talk = cmd_talk

    disconnect = server_cls.disconnect

    def disconnect_and_close_pages(self, player):
        state = getattr(player, "talk", None)
        if state is not None:
            for page in list(state.pages):
                page.send("NOKEY")
            state.pages.clear()
            state.key = None
        disconnect(self, player)

    server_cls.disconnect = disconnect_and_close_pages
