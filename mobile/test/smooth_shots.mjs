// Screenshots of the smooth filter in the phone app: the same moment with
// Smooth graphics on and off (menu > Smooth graphics), in a phone-sized
// Chromium, offline. It tries the netplay test boot (Oldale Town), and
// otherwise shoots the intro, which shows the filter just as well.
//
//   node mobile/test/smooth_shots.mjs GAME_ROM OUT_DIR
//
// Run `node scripts/assemble.mjs PATCH` first, with a patch whose target is
// GAME_ROM (the app then takes GAME_ROM as it is).

import { spawn } from 'node:child_process';
import { createRequire } from 'node:module';
import { mkdirSync, readFileSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const require = createRequire(import.meta.url);
const { chromium, devices } = require('playwright');
const mobile = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const repo = resolve(mobile, '..');
const [rom, out] = process.argv.slice(2);
mkdirSync(out, { recursive: true });
const MB = parseInt(readFileSync(join(repo, 'pokeemerald.map'), 'utf8')
    .match(/^\s+0x([0-9a-f]+)\s+gNetplayMailbox$/m)[1], 16);

const server = spawn('python3', [join(mobile, 'dev/serve.py'), '--port', '8091'], { stdio: 'ignore' });
process.on('exit', () => server.kill());
await new Promise((r) => setTimeout(r, 800));

// WebGL 2 in a headless browser runs on SwiftShader
const browser = await chromium.launch({ args: ['--use-angle=swiftshader', '--enable-unsafe-swiftshader'] });
const context = await browser.newContext({ ...devices['iPhone 13'] });
const page = await context.newPage();
page.on('pageerror', (e) => console.log('page error:', e.message));
page.on('console', (m) => { if (/smooth|error/i.test(m.text())) console.log('page:', m.text()); });
await page.goto('http://localhost:8091/');
await page.waitForSelector('#setup:not([hidden])');
await page.setInputFiles('#rom-file', rom);
await page.waitForSelector('#game:not([hidden])', { timeout: 120000 });

const tapKey = async (key) => {
    const box = await page.locator(`[data-key="${key}"]`).boundingBox();
    await page.touchscreen.tap(box.x + box.width / 2, box.y + box.height / 2);
};
// The netplay test boot (src/netplay.c) looks for its mark every frame early on.
await page.waitForFunction(() => globalThis.pokimon?.emu);
await page.evaluate((mb) => {
    const emu = globalThis.pokimon.emu;
    emu.frameHooks.unshift({
        onFrame(f) {
            if (f < 3000 && emu.ewram >= 0 && emu.read32(mb) === 0x4E4D4B50) emu.write8(mb + 0x0D1, 0xB1);
        },
    });
}, MB);
for (let i = 0; i < 40; i++) {
    await tapKey(i % 2 ? 'a' : 'start');
    await page.waitForTimeout(400);
}
await page.waitForTimeout(3000);
const smoothOn = await page.evaluate(() => document.querySelector('#screen').classList.contains('smooth'));
console.log('smooth filter running:', smoothOn);

// Freeze the game so both shots show the same picture.
const pause = () => page.evaluate(() => globalThis.pokimon.emu.stop());
const shot = async (name) => {
    await page.waitForTimeout(400);
    await page.locator('#screen').screenshot({ path: join(out, name) });
};
const toggle = async () => {
    await page.locator('#menu-open').tap();
    await page.waitForTimeout(300);
    await page.locator('[data-action="smooth"]').tap();
    await page.waitForTimeout(300);
    const state = await page.textContent('#smooth-state');
    await page.locator('#menu [data-action="close"]').tap();
    return state;
};
await page.screenshot({ path: join(out, 'phone-smooth-on.png') });
await pause().catch(() => {});
await shot('screen-on.png');
console.log('menu says', await toggle());
await page.evaluate(() => globalThis.pokimon.emu.render());
await shot('screen-off.png');
await page.screenshot({ path: join(out, 'phone-smooth-off.png') });
console.log('menu says', await toggle());
await page.evaluate(() => globalThis.pokimon.emu.render());
await shot('screen-on-again.png');
await browser.close();
process.exit(smoothOn ? 0 : 1);
