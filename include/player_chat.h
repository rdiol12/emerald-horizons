#ifndef GUARD_PLAYER_CHAT_H
#define GUARD_PLAYER_CHAT_H

// Chat balloons (docs/talk.md): a line a player types shows in a speech
// balloon above their head for everyone on the map. The bridge
// (tools/netplay_bridge/netplay_chat.lua) finds this mailbox by its magic and
// carries lines to and from the server (server/talk.py).

#define PLAYER_CHAT_VERSION   1
#define PLAYER_CHAT_TEXT_SIZE 64 // game charset with EOS; emoji take 2 bytes
#define PLAYER_CHAT_RING_SIZE 8
#define PLAYER_CHAT_TYPED_LENGTH 15 // the in-game keyboard's longest line

struct PlayerChatLine
{
    /*0x00*/ u16 playerId; // netplay player id of who said it
    /*0x02*/ u8 pad[2];
    /*0x04*/ u8 text[PLAYER_CHAT_TEXT_SIZE];
};

struct PlayerChatMailbox
{
    /*0x000*/ u8 magic[8];  // "PKMNCHT1"
    /*0x008*/ u8 version;
    /*0x009*/ u8 outSeq;    // ROM: bumped once outText holds a new line
    /*0x00A*/ u8 inHead;    // bridge: next ring entry it writes
    /*0x00B*/ u8 inTail;    // ROM: next ring entry it reads
    /*0x00C*/ u8 outText[PLAYER_CHAT_TEXT_SIZE];
    /*0x04C*/ struct PlayerChatLine ring[PLAYER_CHAT_RING_SIZE];
};

extern struct PlayerChatMailbox gPlayerChatMailbox;

// Every overworld frame (src/netplay.c): shows lines that came in.
void PlayerChat_Update(void);
// Opens the keyboard from the overworld (the emote wheel's SELECT).
void PlayerChat_StartTyping(void);
// Sends a line (game charset) as the player's own. The balloon comes back
// from the server like everyone else's.
void PlayerChat_Say(const u8 *text);
// Shows a balloon above an object event on the current map (for tests and
// the netplay code).
void PlayerChat_ShowBalloon(u8 localId, const u8 *text);

#endif // GUARD_PLAYER_CHAT_H
