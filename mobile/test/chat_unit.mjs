// Unit checks for the app's chat pieces (docs/talk.md), no game needed:
// net.js passes VOICE lines to the voice player and the rest to the bridge,
// host.lua loads netplay_chat.lua in wasmoon, and TalkVoice's text and
// mu-law round trips.
//   node test/chat_unit.mjs
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { createRequire } from 'node:module';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import vm from 'node:vm';

const require = createRequire(import.meta.url);
const mobile = join(dirname(fileURLToPath(import.meta.url)), '..');
const repo = join(mobile, '..');

// net.js: VOICE lines are taken off the connection.
globalThis.location = { protocol: 'http:', host: 'x' };
const sent = [];
globalThis.WebSocket = class { constructor() { setTimeout(() => this.onopen?.(), 0); } send(t) { sent.push(t); } close() {} };
const { net } = await import(join(mobile, 'www/net.js'));
net.connect('h', 1);
await new Promise((r) => setTimeout(r, 5));
const voices = [];
net.onVoice = (line) => voices.push(line);
globalThis.PokimonNet.data(1, Buffer.from('PLAYER 2 A 0 9 1 1 1 0 1\nVOICE 2 80 -20 AAAA\nSAY 2 hi\nVOICE 2 70 0 BB').toString('base64'));
assert.equal(net.receive(), 'PLAYER 2 A 0 9 1 1 1 0 1\nSAY 2 hi\n');
assert.deepEqual(voices, ['VOICE 2 80 -20 AAAA']);
globalThis.PokimonNet.data(1, Buffer.from('BB\nWELCOME 3\n').toString('base64'));
assert.equal(net.receive(), 'WELCOME 3\n');
assert.deepEqual(voices, ['VOICE 2 80 -20 AAAA', 'VOICE 2 70 0 BBBB']);
globalThis.PokimonNet.data(1, Buffer.from('VOICE 2 1 0 CC\n').toString('base64'));
assert.equal(net.receive(), null, 'only voice: nothing for the bridge');

// TalkVoice: text and mu-law.
vm.runInThisContext(readFileSync(join(repo, 'tools/netplay_bridge/talk_voice.js'), 'utf8'));
const T = globalThis.TalkVoice;
assert.equal(T.toWire('Hi ❤️ 🔥 ☺ ok ✓'), 'Hi :heart: :fire: :happy: ok');
assert.equal(T.toWire('x'.repeat(50)).length, 40);
assert.equal(T.fromWire('a :star: :nope:'), 'a ⭐ :nope:');
for (const s of [0, 0.5, -0.5, 0.01, -0.9]) {
    assert.ok(Math.abs(T.MU_TABLE[T.muEncode(s)] - s) < 0.02 + Math.abs(s) * 0.07, `mu-law ${s}`);
}

// host.lua runs netplay_chat.lua next to the bridge.
delete globalThis.location; // wasmoon takes it for a browser
const { LuaFactory } = require(join(mobile, 'node_modules/wasmoon/dist/index.js'));
const lua = await new LuaFactory().createEngine();
const g = lua.global;
const src = (name) => readFileSync(join(repo, 'tools/netplay_bridge', name), 'utf8');
g.set('SOURCES', { world: src('netplay_world.lua'), bridge: src('netplay_bridge.lua'), ext: src('netplay_ext.lua'), chat: src('netplay_chat.lua') });
for (const f of ['js_read8', 'js_read16', 'js_read32']) g.set(f, () => 0);
for (const f of ['js_write8', 'js_write16', 'js_log', 'js_send', 'js_close', 'js_screenshot']) g.set(f, () => {});
g.set('js_find_word', () => '');
g.set('js_connect', () => false);
g.set('js_receive', () => undefined);
await lua.doString(readFileSync(join(mobile, 'www/host.lua'), 'utf8'));
for (let i = 0; i < 5; i++) g.get('PokimonFrame')();
assert.equal(g.get('NetplayChatLoaded'), true);
lua.global.close();
console.log('chat unit: all passed');
