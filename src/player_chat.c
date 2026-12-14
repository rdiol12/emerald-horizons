// Chat balloons (docs/talk.md). A line someone on the map says shows in a
// speech balloon above their head for a few seconds. Lines come from the
// server through the bridge (tools/netplay_bridge/netplay_chat.lua), which
// writes them into gPlayerChatMailbox's ring; the player's own lines go out
// through outText and come back from the server like everyone else's.
//
// Typing: SELECT on the emote wheel opens the game's keyboard (15
// characters, ":)" and friends become emoji). The phone app and the talk
// page (tools/netplay_bridge/talk.html) type longer lines with a real
// keyboard and an emoji bar, straight to the server.
#include "global.h"
#include "player_chat.h"
#include "event_data.h"
#include "event_object_movement.h"
#include "field_player_avatar.h"
#include "main.h"
#include "malloc.h"
#include "palette.h"
#include "menu.h"
#include "constants/rgb.h"
#include "naming_screen.h"
#include "netplay.h"
#include "overworld.h"
#include "script.h"
#include "sound.h"
#include "sprite.h"
#include "string_util.h"
#include "text.h"
#include "window.h"
#include "constants/characters.h"
#include "constants/event_objects.h"
#include "constants/songs.h"

EWRAM_DATA struct PlayerChatMailbox gPlayerChatMailbox = {0};

extern const u8 PlayerChat_EventScript_Type[];

#define MAX_BALLOONS   4
#define BALLOON_W      128 // two 64x32 sprites side by side
#define BALLOON_H      32
#define BALLOON_TILES  (BALLOON_W / 8 * BALLOON_H / 8)
#define HALF_TILES     (BALLOON_TILES / 2)
#define TEXT_MAX_W     (BALLOON_W - 10)
#define LINE_HEIGHT    12
#define MAX_LINES      2
#define TAIL_X         (BALLOON_W / 2)

#define TAG_CHAT_PAL   0x5E98
#define TAG_CHAT_SHEET 0x5E90 // + balloon slot

// Pixel colours, palette index.
#define C_CLEAR   0
#define C_FILL    1
#define C_TEXT    2
#define C_SHADOW  3
#define C_OUTLINE 4

static const u16 sBalloonPal[16] =
{
    RGB(31, 0, 31), RGB(31, 31, 31), RGB(5, 5, 6), RGB(20, 20, 21), RGB(6, 7, 10),
};
static const struct SpritePalette sBalloonSpritePalette = {sBalloonPal, TAG_CHAT_PAL};

static const struct OamData sOam64x32 =
{
    .shape = SPRITE_SHAPE(64x32),
    .size = SPRITE_SIZE(64x32),
    .priority = 1,
};

static const union AnimCmd sAnimLeft[] = {ANIMCMD_FRAME(0, 1), ANIMCMD_END};
static const union AnimCmd sAnimRight[] = {ANIMCMD_FRAME(HALF_TILES, 1), ANIMCMD_END};
static const union AnimCmd *const sAnimsLeft[] = {sAnimLeft};
static const union AnimCmd *const sAnimsRight[] = {sAnimRight};

static void SpriteCB_Balloon(struct Sprite *sprite);

#define BALLOON_TEMPLATES(n)                                                                               \
    {.tileTag = TAG_CHAT_SHEET + (n), .paletteTag = TAG_CHAT_PAL, .oam = &sOam64x32, .anims = sAnimsLeft,  \
     .images = NULL, .affineAnims = gDummySpriteAffineAnimTable, .callback = SpriteCB_Balloon},            \
    {.tileTag = TAG_CHAT_SHEET + (n), .paletteTag = TAG_CHAT_PAL, .oam = &sOam64x32, .anims = sAnimsRight, \
     .images = NULL, .affineAnims = gDummySpriteAffineAnimTable, .callback = SpriteCallbackDummy}

// [slot][0] left half (moves both), [slot][1] right half.
static const struct SpriteTemplate sBalloonTemplates[MAX_BALLOONS][2] =
{
    {BALLOON_TEMPLATES(0)},
    {BALLOON_TEMPLATES(1)},
    {BALLOON_TEMPLATES(2)},
    {BALLOON_TEMPLATES(3)},
};

static const struct WindowTemplate sScratchWindow =
{
    .bg = 0,
    .tilemapLeft = 0,
    .tilemapTop = 0,
    .width = BALLOON_W / 8,
    .height = BALLOON_H / 8,
    .paletteNum = 15,
    .baseBlock = 1,
};

static EWRAM_DATA u8 sTyped[PLAYER_CHAT_TYPED_LENGTH + 1] = {0};

// Mailbox ----------------------------------------------------------------------

static void InitMailbox(void)
{
    static const char magic[8] = {'P', 'K', 'M', 'N', 'C', 'H', 'T', '1'};

    if (memcmp(gPlayerChatMailbox.magic, magic, sizeof(magic)) != 0)
    {
        memset(&gPlayerChatMailbox, 0, sizeof(gPlayerChatMailbox));
        gPlayerChatMailbox.version = PLAYER_CHAT_VERSION;
        memcpy(gPlayerChatMailbox.magic, magic, sizeof(magic));
    }
}

void PlayerChat_Say(const u8 *text)
{
    InitMailbox();
    if (text[0] == EOS)
        return;
    StringCopyN(gPlayerChatMailbox.outText, text, PLAYER_CHAT_TEXT_SIZE - 1);
    gPlayerChatMailbox.outText[PLAYER_CHAT_TEXT_SIZE - 1] = EOS;
    gPlayerChatMailbox.outSeq++; // last: the bridge sends it once it sees this
}

// Drawing ----------------------------------------------------------------------

static void SetPixel(u8 *tiles, u32 x, u32 y, u32 color)
{
    u8 *p = tiles + ((y / 8) * (BALLOON_W / 8) + x / 8) * TILE_SIZE_4BPP + (y % 8) * 4 + (x % 8) / 2;

    if (x & 1)
        *p = (*p & 0x0F) | (color << 4);
    else
        *p = (*p & 0xF0) | color;
}

#define LINE_SIZE (PLAYER_CHAT_TEXT_SIZE + 4)

static u32 CharLength(const u8 *c)
{
    return (c[0] == CHAR_EXTRA_SYMBOL && c[1] != EOS) ? 2 : 1;
}

// Appends n bytes to the line if the line still fits after.
static bool32 AppendIfFits(u8 *line, u32 *len, const u8 *c, u32 n, u32 maxWidth)
{
    if (*len + n >= LINE_SIZE - 2)
        return FALSE;
    memcpy(line + *len, c, n);
    line[*len + n] = EOS;
    if (GetStringWidth(FONT_SMALL, line, 0) > maxWidth)
    {
        line[*len] = EOS;
        return FALSE;
    }
    *len += n;
    return TRUE;
}

// Breaks text at spaces into at most MAX_LINES lines that fit (a word too
// long for a line is cut), ending with "…" if it doesn't all fit. Returns
// how many lines, and the widest one's width.
static u32 WrapText(const u8 *text, u8 lines[MAX_LINES][LINE_SIZE], u32 *widest)
{
    static const u8 space[] = {CHAR_SPACE};
    static const u8 ellipsis[] = {CHAR_ELLIPSIS};
    u32 cur = 0, len = 0, i = 0, j, count;
    bool32 truncated = FALSE;
    u8 *line = lines[0];

    line[0] = EOS;
    while (text[i] != EOS && !truncated)
    {
        if (text[i] == CHAR_SPACE)
        {
            i++;
            continue;
        }
        for (j = i; text[j] != EOS && text[j] != CHAR_SPACE; j += CharLength(text + j))
            ;
        if (len > 0)
        {
            u32 before = len;

            // " word" on this line?
            if (AppendIfFits(line, &len, space, 1, TEXT_MAX_W) && AppendIfFits(line, &len, text + i, j - i, TEXT_MAX_W))
            {
                i = j;
                continue;
            }
            len = before;
            line[len] = EOS;
            if (++cur == MAX_LINES)
            {
                truncated = TRUE;
                break;
            }
            line = lines[cur];
            len = 0;
            line[0] = EOS;
        }
        // The word starts a line; cut it where it doesn't fit.
        while (i < j)
        {
            u32 n = CharLength(text + i);

            if (!AppendIfFits(line, &len, text + i, n, TEXT_MAX_W))
            {
                if (++cur == MAX_LINES)
                {
                    truncated = TRUE;
                    break;
                }
                line = lines[cur];
                len = 0;
                line[0] = EOS;
                continue;
            }
            i += n;
        }
    }
    if (truncated)
    {
        cur = MAX_LINES - 1;
        line = lines[cur];
        len = StringLength(line);
        while (len > 0 && !AppendIfFits(line, &len, ellipsis, 1, TEXT_MAX_W))
        {
            len--;
            if (len > 0 && line[len - 1] == CHAR_EXTRA_SYMBOL)
                len--;
            line[len] = EOS;
        }
        count = MAX_LINES;
    }
    else
    {
        count = cur + (len > 0 ? 1 : 0);
    }
    *widest = 0;
    for (i = 0; i < count; i++)
    {
        u32 w = GetStringWidth(FONT_SMALL, lines[i], 0);
        if (w > *widest)
            *widest = w;
    }
    return count;
}

// Draws the balloon into a 128x32 4bpp sheet: box, outline, tail and text.
static void DrawBalloon(u8 *tiles, const u8 *text)
{
    u8 lines[MAX_LINES][LINE_SIZE];
    static const u8 colors[3] = {C_FILL, C_TEXT, C_SHADOW};
    u32 count, widest, boxW, boxH, left, top, x, y, i;
    u8 windowId;

    count = WrapText(text, lines, &widest);
    if (count == 0)
        return;
    boxW = widest + 9;
    if (boxW < 20)
        boxW = 20;
    if (boxW > BALLOON_W)
        boxW = BALLOON_W;
    boxH = count * LINE_HEIGHT + 4;
    left = (BALLOON_W - boxW) / 2;
    top = BALLOON_H - 4 - boxH;

    windowId = AddWindow(&sScratchWindow);
    if (windowId == WINDOW_NONE)
        return;
    FillWindowPixelBuffer(windowId, PIXEL_FILL(C_CLEAR));
    FillWindowPixelRect(windowId, PIXEL_FILL(C_FILL), left + 1, top + 1, boxW - 2, boxH - 2);
    for (i = 0; i < count; i++)
    {
        u32 w = GetStringWidth(FONT_SMALL, lines[i], 0);
        AddTextPrinterParameterized3(windowId, FONT_SMALL, left + (boxW - w) / 2, top + 1 + i * LINE_HEIGHT,
                                     colors, TEXT_SKIP_DRAW, lines[i]);
    }
    memcpy(tiles, (u8 *)GetWindowAttribute(windowId, WINDOW_TILE_DATA), BALLOON_TILES * TILE_SIZE_4BPP);
    RemoveWindow(windowId);

    // Outline with rounded corners.
    for (x = left + 2; x < left + boxW - 2; x++)
    {
        SetPixel(tiles, x, top, C_OUTLINE);
        SetPixel(tiles, x, top + boxH - 1, C_OUTLINE);
    }
    for (y = top + 2; y < top + boxH - 2; y++)
    {
        SetPixel(tiles, left, y, C_OUTLINE);
        SetPixel(tiles, left + boxW - 1, y, C_OUTLINE);
    }
    SetPixel(tiles, left + 1, top + 1, C_OUTLINE);
    SetPixel(tiles, left + boxW - 2, top + 1, C_OUTLINE);
    SetPixel(tiles, left + 1, top + boxH - 2, C_OUTLINE);
    SetPixel(tiles, left + boxW - 2, top + boxH - 2, C_OUTLINE);
    // The tail, pointing down at the speaker.
    y = top + boxH - 1;
    for (x = TAIL_X - 3; x <= TAIL_X + 2; x++)
        SetPixel(tiles, x, y, C_FILL);
    SetPixel(tiles, TAIL_X - 4, y + 1, C_OUTLINE);
    for (x = TAIL_X - 3; x <= TAIL_X + 2; x++)
        SetPixel(tiles, x, y + 1, C_FILL);
    SetPixel(tiles, TAIL_X + 3, y + 1, C_OUTLINE);
    SetPixel(tiles, TAIL_X - 3, y + 2, C_OUTLINE);
    for (x = TAIL_X - 2; x <= TAIL_X + 1; x++)
        SetPixel(tiles, x, y + 2, C_FILL);
    SetPixel(tiles, TAIL_X + 2, y + 2, C_OUTLINE);
    SetPixel(tiles, TAIL_X - 2, y + 3, C_OUTLINE);
    SetPixel(tiles, TAIL_X - 1, y + 3, C_FILL);
    SetPixel(tiles, TAIL_X, y + 3, C_FILL);
    SetPixel(tiles, TAIL_X + 1, y + 3, C_OUTLINE);
    SetPixel(tiles, TAIL_X - 1, y + 4, C_OUTLINE);
    SetPixel(tiles, TAIL_X, y + 4, C_OUTLINE);
}

// Balloons ---------------------------------------------------------------------

#define sLocalId  data[0]
#define sMapNum   data[1]
#define sMapGroup data[2]
#define sTimer    data[3]
#define sDuration data[4]
#define sRight    data[5]
#define sYOffset  data[6]
#define sSlot     data[7]

static bool32 IsBalloon(const struct Sprite *sprite, u32 slot)
{
    return sprite->inUse && sprite->template == &sBalloonTemplates[slot][0];
}

static s32 FindBalloon(u32 slot)
{
    u32 i;

    for (i = 0; i < MAX_SPRITES; i++)
    {
        if (IsBalloon(&gSprites[i], slot))
            return i;
    }
    return -1;
}

static bool32 AnyBalloon(void)
{
    u32 slot;

    for (slot = 0; slot < MAX_BALLOONS; slot++)
    {
        if (FindBalloon(slot) >= 0)
            return TRUE;
    }
    return FALSE;
}

static void DestroyBalloon(struct Sprite *sprite)
{
    u32 slot = sprite->sSlot;
    u32 right = sprite->sRight;

    if (right < MAX_SPRITES && gSprites[right].inUse && gSprites[right].template == &sBalloonTemplates[slot][1])
        DestroySprite(&gSprites[right]);
    DestroySprite(sprite);
    FreeSpriteTilesByTag(TAG_CHAT_SHEET + slot);
    if (!AnyBalloon())
        FreeSpritePaletteByTag(TAG_CHAT_PAL);
}

static void SpriteCB_Balloon(struct Sprite *sprite)
{
    u8 objEventId;
    struct Sprite *obj, *right;

    if (TryGetObjectEventIdByLocalIdAndMap(sprite->sLocalId, sprite->sMapNum, sprite->sMapGroup, &objEventId)
     || ++sprite->sTimer > sprite->sDuration)
    {
        DestroyBalloon(sprite);
        return;
    }
    obj = &gSprites[gObjectEvents[objEventId].spriteId];
    if (sprite->sYOffset < 0)
        sprite->sYOffset++; // a small hop up when it appears
    sprite->x = obj->x - BALLOON_W / 4;
    sprite->y = obj->y - 30;
    sprite->x2 = obj->x2;
    sprite->y2 = obj->y2 + sprite->sYOffset;
    sprite->invisible = sprite->sTimer > sprite->sDuration - 16 && (sprite->sTimer & 2);
    right = &gSprites[sprite->sRight];
    right->x = sprite->x + BALLOON_W / 2;
    right->y = sprite->y;
    right->x2 = sprite->x2;
    right->y2 = sprite->y2;
    right->invisible = sprite->invisible;
}

void PlayerChat_ShowBalloon(u8 localId, const u8 *text)
{
    u32 slot, oldest = 0, chars = 0, i;
    s32 found, oldestTimer = -1;
    u8 *tiles;
    u8 left, right;
    struct SpriteSheet sheet;

    // One balloon per person: a new line replaces the last one. Otherwise a
    // free slot, or the oldest balloon makes room.
    for (slot = 0; slot < MAX_BALLOONS; slot++)
    {
        found = FindBalloon(slot);
        if (found >= 0 && gSprites[found].sLocalId == localId)
            break;
    }
    if (slot == MAX_BALLOONS)
    {
        for (slot = 0; slot < MAX_BALLOONS; slot++)
        {
            found = FindBalloon(slot);
            if (found < 0)
                break;
            if (gSprites[found].sTimer > oldestTimer)
            {
                oldestTimer = gSprites[found].sTimer;
                oldest = slot;
            }
        }
        if (slot == MAX_BALLOONS)
            slot = oldest;
    }
    found = FindBalloon(slot);
    if (found >= 0)
        DestroyBalloon(&gSprites[found]);

    tiles = AllocZeroed(BALLOON_TILES * TILE_SIZE_4BPP * 2);
    if (tiles == NULL)
        return;
    DrawBalloon(tiles, text);
    // Window tiles are rows of 16; each half sprite wants rows of 8.
    for (i = 0; i < BALLOON_TILES; i++)
    {
        u32 row = i / (BALLOON_W / 8), col = i % (BALLOON_W / 8);
        u32 dest = (col < 8) ? row * 8 + col : HALF_TILES + row * 8 + (col - 8);
        memcpy(tiles + BALLOON_TILES * TILE_SIZE_4BPP + dest * TILE_SIZE_4BPP, tiles + i * TILE_SIZE_4BPP, TILE_SIZE_4BPP);
    }
    sheet.data = tiles + BALLOON_TILES * TILE_SIZE_4BPP;
    sheet.size = BALLOON_TILES * TILE_SIZE_4BPP;
    sheet.tag = TAG_CHAT_SHEET + slot;
    if (LoadSpriteSheet(&sheet) == 0 && GetSpriteTileStartByTag(sheet.tag) == TAG_NONE)
    {
        Free(tiles);
        return; // no room for the tiles
    }
    Free(tiles);
    LoadSpritePalette(&sBalloonSpritePalette);
    left = CreateSpriteAtEnd(&sBalloonTemplates[slot][0], 0, 0, 0);
    right = CreateSpriteAtEnd(&sBalloonTemplates[slot][1], 0, 0, 0);
    if (left == MAX_SPRITES || right == MAX_SPRITES)
    {
        if (left != MAX_SPRITES)
            DestroySprite(&gSprites[left]);
        if (right != MAX_SPRITES)
            DestroySprite(&gSprites[right]);
        FreeSpriteTilesByTag(sheet.tag);
        if (!AnyBalloon())
            FreeSpritePaletteByTag(TAG_CHAT_PAL);
        return;
    }
    for (i = 0; text[i] != EOS; i++)
        chars++;
    gSprites[left].coordOffsetEnabled = gSprites[right].coordOffsetEnabled = TRUE;
    gSprites[left].sLocalId = localId;
    gSprites[left].sMapNum = gSaveBlock1Ptr->location.mapNum;
    gSprites[left].sMapGroup = gSaveBlock1Ptr->location.mapGroup;
    gSprites[left].sRight = right;
    gSprites[left].sSlot = slot;
    gSprites[left].sYOffset = -4;
    // Long enough to read: 3 s, plus a little per character, up to 7 s.
    gSprites[left].sDuration = 180 + chars * 6;
    if (gSprites[left].sDuration > 420)
        gSprites[left].sDuration = 420;
    SpriteCB_Balloon(&gSprites[left]);
}

#undef sLocalId
#undef sMapNum
#undef sMapGroup
#undef sTimer
#undef sDuration
#undef sRight
#undef sYOffset
#undef sSlot

// Lines from the bridge --------------------------------------------------------

void PlayerChat_Update(void)
{
    InitMailbox();
    while (gPlayerChatMailbox.inTail != gPlayerChatMailbox.inHead)
    {
        struct PlayerChatLine *line = &gPlayerChatMailbox.ring[gPlayerChatMailbox.inTail % PLAYER_CHAT_RING_SIZE];
        u8 localId;

        line->text[PLAYER_CHAT_TEXT_SIZE - 1] = EOS;
        if (line->playerId == gNetplayMailbox.localId)
            localId = LOCALID_PLAYER;
        else if (!Netplay_GetAvatarLocalId(line->playerId, &localId))
            localId = 0;
        if (localId != 0)
        {
            PlaySE(SE_BALL_TRAY_EXIT);
            PlayerChat_ShowBalloon(localId, line->text);
        }
        gPlayerChatMailbox.inTail = (gPlayerChatMailbox.inTail + 1) % PLAYER_CHAT_RING_SIZE;
    }
}

// Typing in game ---------------------------------------------------------------

void PlayerChat_StartTyping(void)
{
    ScriptContext_SetupScript(PlayerChat_EventScript_Type);
}

// Script, waitstate: the keyboard. Fade out first.
void PlayerChat_OpenKeyboard(void)
{
    sTyped[0] = EOS;
    DoNamingScreen(NAMING_SCREEN_CHAT, sTyped, gSaveBlock2Ptr->playerGender, 0, 0, CB2_ReturnToFieldContinueScript);
}

// Script: sends what was typed, if anything.
void PlayerChat_SendTyped(void)
{
    if (Netplay_IsOnline())
        PlayerChat_Say(sTyped);
}
