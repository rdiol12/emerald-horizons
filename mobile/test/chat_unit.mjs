// Unit checks for the app's chat pieces (docs/talk.md), no game needed:
// TalkVoice's text and mu-law round trips, and host.lua loading
// netplay_chat.lua in wasmoon with the app's _voice API (chat.js).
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
let asked = 0;
g.set('_voice', { available: () => { asked++; return 1; }, start() {}, stop() {}, state: () => 0, read: () => '', play() {}, stats: () => '0 0' });
await lua.doString(readFileSync(join(mobile, 'www/host.lua'), 'utf8'));
for (let i = 0; i < 5; i++) g.get('PokimonFrame')();
assert.equal(g.get('NetplayChatLoaded'), true);
assert.equal(asked, 1, 'the bridge took the app voice');
assert.ok(lua.doStringSync('return NetplayChat.voice ~= nil'), 'voice kept');
lua.global.close();
console.log('chat unit: all passed');
