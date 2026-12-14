// Chat text and proximity voice for the talk page (talk.html, next to this
// file) and the phone app (mobile/www/chat.js). A plain script, not a
// module, so talk.html also works opened straight from disk. Defines the
// global TalkVoice. Protocol: server/talk.py.
(function () {
    'use strict';

    // Wire code -> emoji. Same codes, in the same order, as server/talk.py and
    // tools/netplay_bridge/netplay_chat.lua; the game draws its own glyphs.
    const EMOJI = [
        ['happy', '😊'], ['grin', '😁'], ['wink', '😜'], ['meh', '😐'], ['annoyed', '😒'],
        ['tired', '😩'], ['shock', '😮'], ['scared', '😱'], ['angry', '😠'], ['rage', '😡'],
        ['evil', '😈'], ['heart', '❤️'], ['star', '⭐'], ['note', '🎵'], ['fire', '🔥'],
        ['water', '💧'], ['bolt', '⚡'], ['leaf', '🍃'], ['moon', '🌙'], ['ball', '🔴'],
        ['fist', '👊'],
    ];
    const MAX_CHARS = 40;
    const EXTRA = { '♥': 'heart', '❤': 'heart', '♪': 'note', '☺': 'happy', '🙂': 'happy', '😀': 'grin',
                    '😃': 'grin', '😄': 'grin', '😉': 'wink', '😂': 'grin', '😢': 'tired', '😭': 'tired' };

    // What the player typed -> a SAY line's text: emoji become :codes:,
    // anything else the game can't show is dropped, 40 characters at most.
    function toWire(text) {
        let out = '';
        let count = 0;
        const chars = Array.from(String(text).normalize('NFC').replace(/️/g, ''));
        for (const ch of chars) {
            if (count >= MAX_CHARS) break;
            const found = EMOJI.find(([, e]) => e.replace(/️/g, '') === ch);
            const code = found ? found[0] : EXTRA[ch];
            if (code) {
                out += `:${code}:`;
            } else if (/^[\x20-\x7e]$/.test(ch)) {
                out += ch;
            } else {
                continue;
            }
            count++;
        }
        return out.replace(/\s+/g, ' ').trim();
    }

    // A SAY line's text -> what to show.
    function fromWire(text) {
        return String(text).replace(/:([a-z]+):/g, (m, code) => {
            const found = EMOJI.find(([c]) => c === code);
            return found ? found[1] : m;
        });
    }

    // --- Voice: 8 kHz 8-bit mu-law, 20 ms (160 sample) frames ---------------

    const RATE = 8000;
    const FRAME = 160;

    function muEncode(s) {
        const BIAS = 0x84;
        let x = Math.max(-1, Math.min(1, s)) * 32635;
        const sign = x < 0 ? 0x80 : 0;
        if (sign) x = -x;
        x = Math.min(x + BIAS, 32635 + BIAS);
        let exp = 7;
        for (let mask = 0x4000; (x & mask) === 0 && exp > 0; mask >>= 1) exp--;
        const mant = (x >> (exp + 3)) & 0x0F;
        return ~(sign | (exp << 4) | mant) & 0xFF;
    }

    const MU_TABLE = new Float32Array(256);
    for (let i = 0; i < 256; i++) {
        const u = ~i & 0xFF;
        const sign = u & 0x80;
        const exp = (u >> 4) & 7;
        const mant = u & 0x0F;
        const mag = (((mant << 3) + 0x84) << exp) - 0x84;
        MU_TABLE[i] = (sign ? -mag : mag) / 32768;
    }

    function b64(bytes) {
        let s = '';
        for (let i = 0; i < bytes.length; i++) s += String.fromCharCode(bytes[i]);
        return btoa(s);
    }

    function unb64(text) {
        const s = atob(text);
        const out = new Uint8Array(s.length);
        for (let i = 0; i < s.length; i++) out[i] = s.charCodeAt(i);
        return out;
    }

    // The microphone: calls onFrame(base64) every 20 ms while the player
    // talks (quiet stretches aren't sent), and onLevel(0-1) for a meter.
    const WORKLET = `
        class Capture extends AudioWorkletProcessor {
            process(inputs) {
                const ch = inputs[0] && inputs[0][0];
                if (ch) this.port.postMessage(ch.slice(0));
                return true;
            }
        }
        registerProcessor('talk-capture', Capture);
    `;

    function createVoice({ send, onLevel = () => {}, onSpeaking = () => {} } = {}) {
        let ctx = null;
        let mic = null;
        let micNode = null;
        let sending = false;
        let hold = 0; // frames left to send after the voice drops
        let carry = 0;
        let acc = 0;
        let accN = 0;
        let frame = new Uint8Array(FRAME);
        let fill = 0;
        let peak = 0;
        const speakers = new Map(); // player id -> {gain, pan, next, last}
        let muted = false;

        async function context() {
            if (!ctx) ctx = new (globalThis.AudioContext || globalThis.webkitAudioContext)();
            if (ctx.state === 'suspended') await ctx.resume();
            return ctx;
        }

        function pushSample(s) {
            // A gate: only send while there's voice (and a moment after).
            peak = Math.max(peak * 0.999, Math.abs(s));
            frame[fill++] = muEncode(s);
            if (fill === FRAME) {
                fill = 0;
                let sum = 0;
                for (let i = 0; i < FRAME; i++) { const v = MU_TABLE[frame[i]]; sum += v * v; }
                const rms = Math.sqrt(sum / FRAME);
                onLevel(Math.min(1, rms * 4));
                if (rms > 0.012) hold = 15;
                if (hold > 0 && sending) {
                    hold--;
                    send('VOICE ' + b64(frame));
                }
                frame = new Uint8Array(FRAME);
            }
        }

        function onInput(samples) {
            // Average down to 8 kHz.
            const step = ctx.sampleRate / RATE;
            for (let i = 0; i < samples.length; i++) {
                acc += samples[i];
                accN++;
                carry += 1;
                if (carry >= step) {
                    carry -= step;
                    pushSample(acc / accN);
                    acc = 0;
                    accN = 0;
                }
            }
        }

        async function startMic() {
            const c = await context();
            if (!mic) {
                mic = await navigator.mediaDevices.getUserMedia({
                    audio: { echoCancellation: true, noiseSuppression: true, autoGainControl: true },
                });
                const url = URL.createObjectURL(new Blob([WORKLET], { type: 'application/javascript' }));
                await c.audioWorklet.addModule(url);
                URL.revokeObjectURL(url);
                micNode = new AudioWorkletNode(c, 'talk-capture');
                micNode.port.onmessage = (e) => onInput(e.data);
                c.createMediaStreamSource(mic).connect(micNode);
            }
            sending = true;
        }

        function stopMic() {
            sending = false;
            hold = 0;
            onLevel(0);
        }

        // A VOICE line from the server: VOICE <id> <volume> <pan> <base64>.
        function play(line) {
            if (!ctx || muted) return;
            const [, idText, volText, panText, data] = line.split(' ');
            const id = Number(idText);
            const volume = Math.max(0, Math.min(100, Number(volText))) / 100;
            const pan = Math.max(-100, Math.min(100, Number(panText))) / 100;
            const bytes = unb64(data || '');
            if (!bytes.length) return;
            let sp = speakers.get(id);
            if (!sp) {
                const gain = ctx.createGain();
                const panner = ctx.createStereoPanner ? ctx.createStereoPanner() : null;
                if (panner) { gain.connect(panner); panner.connect(ctx.destination); } else gain.connect(ctx.destination);
                sp = { gain, panner, next: 0, last: 0 };
                gain.gain.value = volume;
                speakers.set(id, sp);
            }
            // Glide to the new volume and side as the speaker moves.
            sp.gain.gain.setTargetAtTime(volume, ctx.currentTime, 0.05);
            if (sp.panner) sp.panner.pan.setTargetAtTime(pan, ctx.currentTime, 0.05);
            const buffer = ctx.createBuffer(1, bytes.length, RATE);
            const out = buffer.getChannelData(0);
            for (let i = 0; i < bytes.length; i++) out[i] = MU_TABLE[bytes[i]];
            const src = ctx.createBufferSource();
            src.buffer = buffer;
            src.connect(sp.gain);
            // A small jitter buffer: start 100 ms behind, then back to back.
            const now = ctx.currentTime;
            if (sp.next < now + 0.02 || sp.next > now + 0.5) sp.next = now + 0.1;
            src.start(sp.next);
            sp.next += buffer.duration;
            sp.last = Date.now();
            onSpeaking(id, volume);
        }

        return {
            context,
            startMic,
            stopMic,
            play,
            get micOn() { return sending; },
            set muted(v) { muted = !!v; },
            get muted() { return muted; },
            speaking: () => [...speakers.entries()].filter(([, s]) => Date.now() - s.last < 400).map(([id]) => id),
        };
    }

    globalThis.TalkVoice = { EMOJI, MAX_CHARS, toWire, fromWire, createVoice, muEncode, MU_TABLE };
})();
