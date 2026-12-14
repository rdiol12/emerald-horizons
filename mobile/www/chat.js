// Chat and proximity voice in the app (docs/talk.md).
//
// Voice is part of the game: the player switches the mic on in game (emote
// wheel, START), and the bridge (netplay_chat.lua) drives the _voice API
// made here, as it drives our desktop mGBA's: start and stop the mic, read
// 20 ms frames to send, play the frames the server relays (already mixed for
// distance). The game draws the mic and who is talking.
//
// 💬 opens a slim typing bar under the game screen, with an emoji row, so
// the map stays in view; the line goes to the server as SAY and shows in a
// balloon above the player. The text and voice code is shared with the
// desktop talk page (tools/netplay_bridge/talk_voice.js, the global TalkVoice).

// The _voice API for the bridge: available, start, stop, state, read, play.
export function createPhoneVoice({ toast = () => {} } = {}) {
    const T = globalThis.TalkVoice;
    if (!T) return undefined;
    const frames = [];
    let state = 0; // -1 failed, 0 off, 1 starting, 2 live
    const voice = T.createVoice({
        send: (line) => {
            frames.push(line.slice(6)); // "VOICE <base64>"
            if (frames.length > 10) frames.shift();
        },
    });
    // Sound may only start after a tap.
    document.addEventListener('pointerdown', () => voice.context(), { capture: true, passive: true });
    return {
        voice,
        available: () => 1,
        start: () => {
            state = 1;
            voice.startMic().then(
                () => { if (state === 1) state = 2; },
                (e) => {
                    state = -1;
                    toast('No microphone: ' + (e.message || e), 4000);
                });
        },
        stop: () => {
            voice.stopMic();
            frames.length = 0;
            state = 0;
        },
        state: () => state,
        read: () => frames.shift() ?? '',
        play: (id, volume, pan, data) => {
            voice.play(`VOICE ${id} ${Math.round(volume * 100)} ${Math.round(pan * 100)} ${data}`);
        },
        stats: () => '0 0',
    };
}

export function setupChat({ net, isOnline, onOpen = () => {} }) {
    const T = globalThis.TalkVoice;
    if (!T) return;
    const $ = (s) => document.querySelector(s);
    const bar = $('#chat');
    const input = $('#chat-text');
    const emojiRow = $('#chat-emoji');
    const chatButton = $('#chat-open');

    for (const [code, emoji] of T.EMOJI) {
        const b = document.createElement('button');
        b.type = 'button';
        b.textContent = emoji;
        b.title = `:${code}:`;
        // Keep the keyboard up: don't take the focus from the text box.
        b.addEventListener('pointerdown', (e) => e.preventDefault());
        b.addEventListener('click', () => { input.value += emoji; input.focus(); });
        emojiRow.appendChild(b);
    }
    // Keys typed here are for the message, not the game.
    for (const type of ['keydown', 'keyup']) {
        bar.addEventListener(type, (e) => {
            e.stopPropagation();
            if (type === 'keydown' && e.key === 'Escape') close();
        });
    }

    function open() {
        onOpen();
        input.value = '';
        bar.hidden = false;
        chatButton.setAttribute('aria-pressed', 'true');
        input.focus();
    }
    function close() {
        bar.hidden = true;
        emojiRow.hidden = true;
        chatButton.setAttribute('aria-pressed', 'false');
        input.blur();
    }
    chatButton.addEventListener('click', () => (bar.hidden ? open() : close()));
    $('#chat-emoji-toggle').addEventListener('pointerdown', (e) => e.preventDefault());
    $('#chat-emoji-toggle').addEventListener('click', () => { emojiRow.hidden = !emojiRow.hidden; input.focus(); });
    bar.addEventListener('submit', (e) => {
        e.preventDefault();
        const text = T.toWire(input.value);
        if (text && isOnline()) net.send('SAY ' + text);
        close();
    });

    // Online: show the button.
    let online = false;
    setInterval(() => {
        const now = isOnline();
        if (now === online) return;
        online = now;
        chatButton.hidden = !now;
        if (!now) close();
    }, 250);
}
