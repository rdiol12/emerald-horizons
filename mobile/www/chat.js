// Chat and proximity voice in the app (docs/talk.md): 💬 types a line, with
// an emoji bar, that shows in a balloon above the player for everyone on the
// map; 🎤 turns the microphone on for players standing near. Both go
// straight to the server over the game's own connection (SAY and VOICE
// lines, server/talk.py); the text and voice code is shared with the desktop
// talk page (tools/netplay_bridge/talk_voice.js, the global TalkVoice).

export function setupChat({ net, isOnline, onOpen = () => {}, toast = () => {} }) {
    const T = globalThis.TalkVoice;
    if (!T) return;
    const $ = (s) => document.querySelector(s);
    const dialog = $('#chat');
    const input = $('#chat-text');
    const chatButton = $('#chat-open');
    const micButton = $('#mic');
    const voice = T.createVoice({
        send: (line) => net.send(line),
        onSpeaking: () => {},
    });
    net.onVoice = (line) => voice.play(line);

    for (const [code, emoji] of T.EMOJI) {
        const b = document.createElement('button');
        b.type = 'button';
        b.textContent = emoji;
        b.title = `:${code}:`;
        b.addEventListener('click', () => { input.value += emoji; input.focus(); });
        $('#chat-emoji').appendChild(b);
    }
    // Keys typed here are for the message, not the game.
    for (const type of ['keydown', 'keyup']) {
        dialog.addEventListener(type, (e) => e.stopPropagation());
    }

    chatButton.addEventListener('click', () => {
        onOpen();
        input.value = '';
        dialog.showModal();
        input.focus();
    });
    dialog.addEventListener('click', (e) => {
        if (e.target.dataset?.action === 'close') dialog.close();
    });
    $('#chat-form').addEventListener('submit', () => {
        const text = T.toWire(input.value);
        if (text && isOnline()) net.send('SAY ' + text);
    });

    micButton.addEventListener('click', async () => {
        try {
            if (voice.micOn) voice.stopMic();
            else await voice.startMic();
        } catch (e) {
            toast('No microphone: ' + (e.message || e), 4000);
        }
        micButton.setAttribute('aria-pressed', String(voice.micOn));
    });
    // Sound needs a tap before it may start.
    document.addEventListener('pointerdown', () => voice.context(), { capture: true, passive: true });

    // Online: show the buttons, and ask the server for voice once per connection.
    let online = false;
    setInterval(() => {
        const now = isOnline();
        if (now === online) {
            if (now) micButton.classList.toggle('talking', voice.speaking().length > 0);
            return;
        }
        online = now;
        chatButton.hidden = micButton.hidden = !now;
        if (now) net.send('HEAR 1');
        else if (voice.micOn) {
            voice.stopMic();
            micButton.setAttribute('aria-pressed', 'false');
        }
    }, 250);
}
