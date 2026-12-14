#!/usr/bin/env python3
"""End-to-end test of chat balloons and proximity voice (docs/talk.md): the
server with its web port, two headless games (scenario_chat.lua), and each
player's talk page in headless Chromium (talk_page.mjs) with a fake
microphone. Needs what run_e2e.py needs, plus Node with Playwright.

    python3 tools/netplay_bridge/e2e/run_chat_e2e.py [--out DIR]
"""

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import run_e2e  # noqa: E402

ROOT = run_e2e.ROOT
KEY_RE = re.compile(r"talk\.html#([\d.]+):(\d+):([0-9a-f]+)")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--frames", type=int, default=12000)
    parser.add_argument("--out", default=None)
    args = parser.parse_args()

    out = args.out or tempfile.mkdtemp(prefix="chat-e2e-")
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    harness = os.path.join(out, "harness")
    subprocess.check_call(["gcc", "-O1", "-o", harness, os.path.join(HERE, "harness.c")] + run_e2e.mgba_flags())
    run_e2e.SYMBOLS.append("gPlayerChatMailbox")
    syms = run_e2e.read_symbols(os.path.join(ROOT, "pokeemerald.map"))
    with open(os.path.join(out, "symbols.lua"), "w") as f:
        f.write("return {\n" + "".join(f"    {k} = 0x{v:08X},\n" for k, v in syms.items()) + "}\n")
    shutil.copy(os.path.join(HERE, "driver_lib.lua"), out)
    dirs = []
    for n in (1, 2):
        d = os.path.join(out, f"p{n}")
        os.makedirs(d)
        shutil.copy(os.path.join(HERE, "scenario_chat.lua"), os.path.join(d, "driver.lua"))
        dirs.append(d)

    port, http_port = run_e2e.free_port(), run_e2e.free_port()
    server = subprocess.Popen(
        [sys.executable, os.path.join(ROOT, "server", "netplay_server.py"), "--host", "127.0.0.1",
         "--port", str(port), "--http-port", str(http_port), "--db", os.path.join(out, "league.sqlite3")],
        stdout=open(os.path.join(out, "server.log"), "w"), stderr=subprocess.STDOUT, env=run_e2e.server_env())
    page = None
    keys = []
    try:
        time.sleep(0.5)
        env = dict(os.environ, NETPLAY_PORT=str(port))
        bridge = os.path.join(ROOT, "tools", "netplay_bridge", "netplay_bridge.lua")
        with open(os.path.join(out, "harness.log"), "w") as log:
            proc = subprocess.Popen([harness, os.path.join(ROOT, "pokeemerald.gba"), bridge, str(args.frames), *dirs],
                                    env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            for line in proc.stdout:
                log.write(line)
                if not line.startswith("Starting DMA"):
                    print(line, end="")
                m = KEY_RE.search(line)
                if m and m.group(3) not in keys:
                    keys.append(m.group(3))
                    if len(keys) == 2:
                        page = subprocess.Popen(
                            ["node", os.path.join(HERE, "talk_page.mjs"), str(http_port), *keys, out],
                            stdout=open(os.path.join(out, "talk_page.log"), "w"), stderr=subprocess.STDOUT)
            proc.wait()
        if page:
            page.wait(timeout=60)
    finally:
        if page and page.poll() is None:
            page.terminate()
        server.terminate()
        server.wait()

    ok = True
    for n, d in enumerate(dirs, 1):
        path = os.path.join(d, "result.txt")
        result = open(path).read().strip() if os.path.exists(path) else "no result"
        print(f"player {n}: {result}")
        ok &= result == "ok"
    page_result = os.path.join(out, "talk_page.result")
    result = open(page_result).read().strip() if os.path.exists(page_result) else "no result"
    print(f"talk pages: {result}")
    ok &= result.startswith("ok")
    print(f"output in {out}")
    print("PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
