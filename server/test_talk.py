import asyncio
import base64
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(__file__))
import netplay_server as ns  # noqa: E402
import talk  # noqa: E402
from test_netplay_server import Client  # noqa: E402
from web import Web  # noqa: E402


def frame(n=160):
    return base64.b64encode(bytes(range(256))[:n] * 1).decode()


class WsClient:
    """A bare WebSocket client, like the talk page."""

    def __init__(self, reader, writer):
        self.reader, self.writer = reader, writer

    @classmethod
    async def open(cls, port):
        reader, writer = await asyncio.open_connection("127.0.0.1", port)
        writer.write(
            b"GET /talk/ws HTTP/1.1\r\nHost: x\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
            b"Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\nSec-WebSocket-Version: 13\r\n\r\n"
        )
        head = await reader.readuntil(b"\r\n\r\n")
        assert b"101" in head.split(b"\r\n")[0], head
        assert b"s3pPLMBiTxaQ9kYGzzhZRbK+xOo=" in head, head
        return cls(reader, writer)

    def send(self, text):
        data = text.encode()
        mask = b"\x01\x02\x03\x04"
        header = bytes([0x81, 0x80 | len(data)]) if len(data) < 126 else bytes([0x81, 0x80 | 126]) + len(data).to_bytes(2, "big")
        self.writer.write(header + mask + bytes(c ^ mask[i % 4] for i, c in enumerate(data)))

    async def recv(self):
        b0, b1 = await asyncio.wait_for(self.reader.readexactly(2), 2)
        n = b1 & 0x7F
        if n == 126:
            n = int.from_bytes(await self.reader.readexactly(2), "big")
        return (await self.reader.readexactly(n)).decode()


class TalkTest(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.league = ns.League(":memory:")
        self.server = ns.Server(self.league)
        self.server.http_port = 8080
        self.srv = await asyncio.start_server(self.server.handle, "127.0.0.1", 0)
        self.port = self.srv.sockets[0].getsockname()[1]
        self.web = await asyncio.start_server(Web(self.server, "", self.port).handle, "127.0.0.1", 0)
        self.web_port = self.web.sockets[0].getsockname()[1]
        self.clients = []

    async def asyncTearDown(self):
        for c in self.clients:
            c.writer.close()
        for s in (self.srv, self.web):
            s.close()
            await s.wait_closed()
        self.league.db.close()

    async def connect(self, name, x=5, y=5, group=0, num=9):
        c = Client(*await asyncio.open_connection("127.0.0.1", self.port))
        self.clients.append(c)
        await c.send(f"HELLO {name} 1")
        c.id = int((await c.recv()).split()[1])
        await c.send(f"POS {group} {num} {x} {y} 1 0 100")
        return c

    async def page(self):
        page = await WsClient.open(self.web_port)
        self.clients.append(page)
        return page

    async def recv_kind(self, c, kind):
        while True:
            line = await asyncio.wait_for(c.recv(), 2)
            if line.split()[0] == kind:
                return line

    async def nothing(self, c, kind, wait=0.2):
        try:
            while True:
                line = await asyncio.wait_for(c.recv(), wait)
                self.assertNotEqual(line.split()[0], kind, line)
        except asyncio.TimeoutError:
            pass

    async def test_say_reaches_the_map_and_the_sender(self):
        ash = await self.connect("Ash")
        misty = await self.connect("Misty")
        brock = await self.connect("Brock", group=1, num=2)
        await ash.send("SAY hi   there :heart: :nope:")
        self.assertEqual(await self.recv_kind(misty, "SAY"), f"SAY {ash.id} hi there :heart: nope")
        self.assertEqual(await self.recv_kind(ash, "SAY"), f"SAY {ash.id} hi there :heart: nope")
        await self.nothing(brock, "SAY")

    def test_clean_text(self):
        self.assertEqual(talk.clean_text(["a" * 50]), "a" * 40)
        self.assertEqual(talk.clean_text([":fire:" * 45]), ":fire:" * 40)
        self.assertEqual(talk.clean_text(["   "]), "")
        with self.assertRaises(ValueError):
            talk.clean_text(["\x01"])

    async def test_say_flood_is_dropped(self):
        ash = await self.connect("Ash")
        misty = await self.connect("Misty")
        for i in range(6):
            await ash.send(f"SAY {i}")
        got = []
        try:
            while True:
                got.append(await asyncio.wait_for(self.recv_kind(misty, "SAY"), 0.3))
        except asyncio.TimeoutError:
            pass
        self.assertEqual(len(got), talk.SAY_BURST)

    async def test_voice_volume_falls_with_distance(self):
        ash = await self.connect("Ash", 5, 5)
        near = await self.connect("Misty", 6, 5)
        far = await self.connect("Brock", 13, 5)
        away = await self.connect("Gary", 30, 5)
        deaf = await self.connect("Tracey", 5, 6)
        for c in (near, far, away):
            await c.send("HEAR 1")
        await ash.send(f"VOICE {frame()}")
        _, sid, vol_near, pan_near, data = (await self.recv_kind(near, "VOICE")).split()
        _, _, vol_far, pan_far, _ = (await self.recv_kind(far, "VOICE")).split()
        self.assertEqual(int(sid), ash.id)
        self.assertEqual(data, frame())
        self.assertEqual(int(vol_near), 100)
        self.assertLess(int(vol_far), 50)
        self.assertGreater(int(vol_far), 0)
        # Ash is to the west of both: they hear him on the left.
        self.assertLess(int(pan_near), 0)
        self.assertEqual(int(pan_far), -100)
        await self.nothing(away, "VOICE")
        await self.nothing(deaf, "VOICE")  # never asked for voice

    async def test_voice_rejects_big_or_bad_frames(self):
        ash = await self.connect("Ash")
        await ash.send("VOICE " + base64.b64encode(b"x" * (talk.VOICE_FRAME + 1)).decode())
        await self.recv_kind(ash, "ERR")
        await ash.send("VOICE !!!")
        await self.recv_kind(ash, "ERR")

    async def test_talk_page_joins_with_the_key(self):
        ash = await self.connect("Ash", 5, 5)
        misty = await self.connect("Misty", 7, 5)
        await ash.send("TALK")
        _, key, http_port = (await self.recv_kind(ash, "TALKKEY")).split()
        self.assertEqual(http_port, "8080")
        await misty.send("TALK")
        misty_key = (await self.recv_kind(misty, "TALKKEY")).split()[1]
        self.assertNotEqual(key, misty_key)

        bad = await self.page()
        bad.send("JOIN 000000")
        self.assertEqual(await bad.recv(), "NOKEY")

        page = await self.page()
        page.send(f"JOIN {key}")
        self.assertEqual(await page.recv(), f"JOINED {ash.id} Ash")
        misty_page = await self.page()
        misty_page.send(f"JOIN {misty_key}")
        await misty_page.recv()

        # Typed on the page: the game gets it as its own line, the pages with names.
        page.send("SAY hello :grin:")
        self.assertEqual(await self.recv_kind(ash, "SAY"), f"SAY {ash.id} hello :grin:")
        self.assertEqual(await self.recv_kind(misty, "SAY"), f"SAY {ash.id} hello :grin:")
        self.assertEqual(await misty_page.recv(), f"SAY {ash.id} Ash hello :grin:")

        # Voice from Ash's page reaches Misty's page, which hears without HEAR.
        page.send(f"VOICE {frame()}")
        line = await misty_page.recv()
        self.assertTrue(line.startswith(f"VOICE {ash.id} "), line)
        await self.nothing(misty, "VOICE")

        # The game going offline closes its pages.
        self.assertEqual(await page.recv(), f"SAY {ash.id} Ash hello :grin:")
        ash.writer.close()
        self.assertEqual(await page.recv(), "NOKEY")


if __name__ == "__main__":
    unittest.main()
