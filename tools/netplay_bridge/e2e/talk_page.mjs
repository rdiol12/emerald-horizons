// The two players' talk pages for run_chat_e2e.py, in headless Chromium with
// a fake microphone (a beeping tone). Player 2's page sends a long line once
// player 1's typed line has come in, then turns its mic on; player 1's page
// records the volume of every voice frame it hears while player 2 walks away
// (scenario_chat.lua).
//
//   node talk_page.mjs <http port> <key> <key> <out dir>
import { createRequire } from 'node:module';
import { writeFileSync } from 'node:fs';
import { join, dirname } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const require = createRequire(import.meta.url);
const { chromium } = require('playwright');
const [port, keyA, keyB, out] = process.argv.slice(2);
const here = dirname(fileURLToPath(import.meta.url));
const pageUrl = pathToFileURL(join(here, '..', 'talk.html')).href;

const browser = await chromium.launch({
    args: ['--use-fake-ui-for-media-stream', '--use-fake-device-for-media-stream',
           '--autoplay-policy=no-user-gesture-required', '--allow-file-access-from-files'],
});
const done = (text) => { writeFileSync(join(out, 'talk_page.result'), text + '\n'); console.log(text); };
try {
    const context = await browser.newContext({ viewport: { width: 560, height: 820 }, deviceScaleFactor: 2 });
    await context.grantPermissions(['microphone']);
    const pages = {};
    for (const key of [keyA, keyB]) {
        const page = await context.newPage();
        page.on('console', (m) => console.log(`[page ${key}] ${m.text()}`));
        await page.goto(`${pageUrl}#127.0.0.1:${port}:${key}`);
        await page.waitForFunction(() => document.getElementById('status').textContent.startsWith('Connected as'));
        const name = (await page.textContent('#status b')).trim();
        pages[name] = page;
        console.log(`${name} joined`);
    }
    const p1 = pages.TEST1;
    const p2 = pages.TEST2;
    // Player 1 typed "Hi :)" in game.
    await p2.waitForFunction(() => document.getElementById('log').textContent.includes('TEST1: Hi 😊'), null, { timeout: 120000 });
    console.log('TEST1 line seen on the page');
    await p2.waitForTimeout(2500);
    await p2.fill('#text', 'Nice to meet you! Trade later? ');
    for (const emoji of ['❤️', '🔥', '⭐']) await p2.click(`#emoji button:text("${emoji}")`);
    await p2.click('#say button[type=submit]');
    await p1.waitForFunction(() => document.getElementById('log').textContent.includes('TEST2: Nice'), null, { timeout: 10000 });

    // Voice: record what player 1 hears.
    await p1.click('body');
    await p1.evaluate(() => {
        window.heard = [];
        const play = voice.play;
        voice.play = (line) => { const [, id, vol, pan] = line.split(' '); window.heard.push([Date.now(), +id, +vol, +pan]); play(line); };
    });
    await p2.click('#mic');
    await p2.waitForFunction(() => document.getElementById('mic').textContent.includes('on'));
    console.log('mic on');
    let shot = false;
    const start = Date.now();
    while (Date.now() - start < 32000) {
        await p1.waitForTimeout(500);
        const n = await p1.evaluate(() => window.heard.length);
        if (!shot && n > 20) {
            await p1.waitForTimeout(300);
            await p1.screenshot({ path: join(out, 'talk-page-hearing.png') });
            await p2.screenshot({ path: join(out, 'talk-page-talking.png') });
            shot = true;
        }
    }
    const heard = await p1.evaluate(() => window.heard);
    writeFileSync(join(out, 'voice.json'), JSON.stringify(heard));
    const vols = heard.map((h) => h[2]);
    const max = Math.max(0, ...vols);
    const min = Math.min(100, ...vols);
    // Seconds with nothing heard while player 2 was far away.
    let gap = 0;
    for (let i = 1; i < heard.length; i++) gap = Math.max(gap, heard[i][0] - heard[i - 1][0]);
    const summary = `frames=${heard.length} max=${max} min=${min} longest-silence=${(gap / 1000).toFixed(1)}s`;
    // Next to each other it's loud; walking away it fades.
    if (heard.length > 50 && max >= 80 && min <= 30) done('ok ' + summary);
    else done('fail ' + summary);
} catch (e) {
    done('fail ' + e.message);
} finally {
    await browser.close();
}
