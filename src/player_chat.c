// Chat balloons (docs/talk.md). A line someone on the map says shows in a
// speech balloon above their head for a few seconds. Lines come from the
// server through the bridge (tools/netplay_bridge/netplay_chat.lua), which
// writes them into gPlayerChatMailbox's ring; the player's own lines go out
// through outText and come back from the server like everyone else's.
//
// Typing: SELECT on the emote wheel opens a typing strip at the bottom of
// the screen, over the map (32 characters, emoji included). The phone app
// types with the phone's own keyboard, straight to the server.
#include "global.h"
#include "player_chat.h"
#include "event_data.h"
#include "event_object_movement.h"
#include "field_player_avatar.h"
#include "task.h"
#include "main.h"
#include "malloc.h"
#include "palette.h"
#include "menu.h"
#include "constants/rgb.h"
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
#define C_RED     5
#define C_GREEN   6

static const u16 sBalloonPal[16] =
{
    RGB(31, 0, 31), RGB(31, 31, 31), RGB(5, 5, 6), RGB(20, 20, 21), RGB(6, 7, 10),
    RGB(28, 6, 5), RGB(6, 24, 10),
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

// Mic and talking icons -------------------------------------------------------
//
// With the mic on, a mic shows in the top right corner: plain while
// listening for your voice, with green waves while you talk, crossed out in
// red when there's no microphone. A speaker with waves shows by the head of
// everyone the voice code says is talking (the player too).

#define TAG_MIC_SHEET  0x5E99
#define TAG_TALK_SHEET 0x5E9A
#define MAX_TALK_ICONS 4

// '.' clear, '#' outline, 'w' white, 'r' red, 'g' green.
static const char sMicArt[3][16][17] =
{
    {
        "................", "......####......", ".....#wwww#.....", ".....#w##w#.....",
        ".....#wwww#.....", ".....#w##w#.....", ".....#wwww#.....", "...#.#wwww#.#...",
        "...#..#ww#..#...", "....#..##..#....", ".....######.....", ".......##.......",
        ".......##.......", ".....######.....", "................", "................",
    },
    {
        "................", "......####......", ".....#wwww#.....", ".g...#w##w#...g.",
        "g..g.#wwww#.g..g", "g.g..#w##w#..g.g", "g.g..#wwww#..g.g", "g.g#.#wwww#.#g.g",
        "g..g..#ww#..g..g", ".g..#..##..#..g.", ".....######.....", ".......##.......",
        ".......##.......", ".....######.....", "................", "................",
    },
    {
        "rr............rr", "rrr...####...rrr", ".rrr.#wwww#.rrr.", "..rrr#w##wrrrr..",
        "...rrrwwwrrr....", "....rrr##rr#....", ".....#rrrr#.....", "...#.#rrrr#.#...",
        "...#.rrwwrr.#...", "....rrr##rrr....", "...rrr####rrr...", "..rrr..##..rrr..",
        ".rrr...##...rrr.", "rrr..######..rrr", "rr............rr", "................",
    },
};

static const char sTalkArt[16][17] =
{
    "................", "................", "...........#....", "....##......#...",
    "...#w#...#...#..", "..#ww#....#..#..", "##www#.#...#..#.", "#wwww#..#..#..#.",
    "#wwww#..#..#..#.", "##www#.#...#..#.", "..#ww#....#..#..", "...#w#...#...#..",
    "....##......#...", "...........#....", "................", "................",
};

static void ArtToTiles(const char art[16][17], u8 *tiles)
{
    u32 x, y;

    memset(tiles, 0, 4 * TILE_SIZE_4BPP);
    for (y = 0; y < 16; y++)
    {
        for (x = 0; x < 16; x++)
        {
            u32 color, tile = (y / 8) * 2 + x / 8;
            u8 *p = tiles + tile * TILE_SIZE_4BPP + (y % 8) * 4 + (x % 8) / 2;

            switch (art[y][x])
            {
            case '#': color = C_OUTLINE; break;
            case 'w': color = C_FILL; break;
            case 'r': color = C_RED; break;
            case 'g': color = C_GREEN; break;
            default:  color = C_CLEAR; break;
            }
            *p |= (x & 1) ? color << 4 : color;
        }
    }
}

static const struct OamData sOam16x16 =
{
    .shape = SPRITE_SHAPE(16x16),
    .size = SPRITE_SIZE(16x16),
    .priority = 0,
};

static const union AnimCmd sAnimMicIdle[] = {ANIMCMD_FRAME(0, 1), ANIMCMD_END};
static const union AnimCmd sAnimMicTalking[] = {ANIMCMD_FRAME(4, 1), ANIMCMD_END};
static const union AnimCmd sAnimMicNone[] = {ANIMCMD_FRAME(8, 1), ANIMCMD_END};
static const union AnimCmd *const sMicAnims[] = {sAnimMicIdle, sAnimMicTalking, sAnimMicNone};

static void SpriteCB_TalkIcon(struct Sprite *sprite);

static const struct SpriteTemplate sMicTemplate =
{
    .tileTag = TAG_MIC_SHEET, .paletteTag = TAG_CHAT_PAL, .oam = &sOam16x16, .anims = sMicAnims,
    .images = NULL, .affineAnims = gDummySpriteAffineAnimTable, .callback = SpriteCallbackDummy,
};

static const struct SpriteTemplate sTalkTemplate =
{
    .tileTag = TAG_TALK_SHEET, .paletteTag = TAG_CHAT_PAL, .oam = &sOam16x16, .anims = sAnimsLeft,
    .images = NULL, .affineAnims = gDummySpriteAffineAnimTable, .callback = SpriteCB_TalkIcon,
};

static s32 FindSprite(const struct SpriteTemplate *template, s32 localId)
{
    u32 i;

    for (i = 0; i < MAX_SPRITES; i++)
    {
        if (gSprites[i].inUse && gSprites[i].template == template && (localId < 0 || gSprites[i].data[0] == localId))
            return i;
    }
    return -1;
}

static bool32 LoadIconSheets(void)
{
    u8 tiles[3 * 4 * TILE_SIZE_4BPP];
    struct SpriteSheet sheet;
    u32 i;

    if (GetSpriteTileStartByTag(TAG_MIC_SHEET) == TAG_NONE)
    {
        for (i = 0; i < 3; i++)
            ArtToTiles(sMicArt[i], tiles + i * 4 * TILE_SIZE_4BPP);
        sheet = (struct SpriteSheet){tiles, sizeof(tiles), TAG_MIC_SHEET};
        LoadSpriteSheet(&sheet);
    }
    if (GetSpriteTileStartByTag(TAG_TALK_SHEET) == TAG_NONE)
    {
        ArtToTiles(sTalkArt, tiles);
        sheet = (struct SpriteSheet){tiles, 4 * TILE_SIZE_4BPP, TAG_TALK_SHEET};
        LoadSpriteSheet(&sheet);
    }
    LoadSpritePalette(&sBalloonSpritePalette);
    return GetSpriteTileStartByTag(TAG_MIC_SHEET) != TAG_NONE && GetSpriteTileStartByTag(TAG_TALK_SHEET) != TAG_NONE;
}

static bool32 IsTalking(u16 playerId)
{
    u32 i;

    if (playerId == 0)
        return FALSE;
    for (i = 0; i < PLAYER_CHAT_TALKERS; i++)
    {
        if (gPlayerChatMailbox.talking[i] == playerId)
            return TRUE;
    }
    return FALSE;
}

static u16 PlayerIdOfLocalId(u8 localId)
{
    u32 i;

    if (localId == LOCALID_PLAYER)
        return gNetplayMailbox.localId;
    for (i = 0; i < PLAYER_CHAT_TALKERS; i++)
    {
        u8 found;

        if (gPlayerChatMailbox.talking[i] != 0 && Netplay_GetAvatarLocalId(gPlayerChatMailbox.talking[i], &found)
         && found == localId)
            return gPlayerChatMailbox.talking[i];
    }
    return 0;
}

#define sLocalId  data[0]
#define sMapNum   data[1]
#define sMapGroup data[2]
#define sTimer    data[3]

static void SpriteCB_TalkIcon(struct Sprite *sprite)
{
    u8 objEventId;
    struct Sprite *obj;

    if (TryGetObjectEventIdByLocalIdAndMap(sprite->sLocalId, sprite->sMapNum, sprite->sMapGroup, &objEventId)
     || !IsTalking(PlayerIdOfLocalId(sprite->sLocalId)) || !Netplay_IsOnline())
    {
        DestroySprite(sprite);
        return;
    }
    obj = &gSprites[gObjectEvents[objEventId].spriteId];
    sprite->x = obj->x + 12;
    sprite->y = obj->y - 18;
    sprite->x2 = obj->x2;
    sprite->y2 = obj->y2 + ((++sprite->sTimer & 16) ? -1 : 0);
}

static void UpdateVoiceIcons(void)
{
    bool32 online = Netplay_IsOnline();
    bool32 wantMic = online && gPlayerChatMailbox.micOn;
    s32 mic = FindSprite(&sMicTemplate, -1);
    u32 i, anim;

    if (!wantMic && mic >= 0)
        DestroySprite(&gSprites[mic]);
    if (!online)
        return;
    if (!wantMic && !gPlayerChatMailbox.talking[0] && FindSprite(&sTalkTemplate, -1) < 0)
        return;
    if (!LoadIconSheets())
        return;
    if (wantMic)
    {
        if (mic < 0)
        {
            mic = CreateSprite(&sMicTemplate, DISPLAY_WIDTH - 12, 12, 0);
            if (mic == MAX_SPRITES)
                mic = -1;
            else
                gSprites[mic].coordOffsetEnabled = FALSE;
        }
        if (mic >= 0)
        {
            if (gPlayerChatMailbox.micState == MIC_UNAVAILABLE)
                anim = 2;
            else if (IsTalking(gNetplayMailbox.localId))
                anim = 1;
            else
                anim = 0;
            if (gSprites[mic].animNum != anim)
                StartSpriteAnim(&gSprites[mic], anim);
        }
    }
    for (i = 0; i < PLAYER_CHAT_TALKERS; i++)
    {
        u16 id = gPlayerChatMailbox.talking[i];
        u8 localId;
        u8 spriteId;

        if (id == 0)
            continue;
        if (id == gNetplayMailbox.localId)
            localId = LOCALID_PLAYER;
        else if (!Netplay_GetAvatarLocalId(id, &localId))
            continue;
        if (FindSprite(&sTalkTemplate, localId) >= 0)
            continue;
        spriteId = CreateSprite(&sTalkTemplate, 0, 0, 0);
        if (spriteId == MAX_SPRITES)
            break;
        gSprites[spriteId].coordOffsetEnabled = TRUE;
        gSprites[spriteId].oam.priority = 1;
        gSprites[spriteId].sLocalId = localId;
        gSprites[spriteId].sMapNum = gSaveBlock1Ptr->location.mapNum;
        gSprites[spriteId].sMapGroup = gSaveBlock1Ptr->location.mapGroup;
        SpriteCB_TalkIcon(&gSprites[spriteId]);
    }
}

#undef sLocalId
#undef sMapNum
#undef sMapGroup
#undef sTimer

void PlayerChat_ToggleMic(void)
{
    InitMailbox();
    gPlayerChatMailbox.micOn ^= 1;
    PlaySE(gPlayerChatMailbox.micOn ? SE_PC_ON : SE_PC_OFF);
}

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
    UpdateVoiceIcons();
}

// Typing in game ---------------------------------------------------------------
//
// A strip in the message box spot at the bottom of the screen, so the map
// stays in view: the line so far on top, and a row of keys under it. LEFT
// and RIGHT pick a key, UP and DOWN (or SELECT) change the row (ABC, abc,
// 123, emoji), A types, B deletes (or closes when empty), START sends.

#define TYPED_MAX_CHARS 32
#define KEY_ROWS        4
#define KEY_CELL        7
#define EMOJI_CELL      12
#define KEYS_LEFT       20
#define KEYS_WIDTH      (28 * 8 - KEYS_LEFT - 2)

static const u8 sKeysUpper[] = _("ABCDEFGHIJKLMNOPQRSTUVWXYZ ");
static const u8 sKeysLower[] = _("abcdefghijklmnopqrstuvwxyz ");
static const u8 sKeysSymbols[] = _("0123456789.,!?'-/:()&+= ");
// The emoji (second byte after CHAR_EXTRA_SYMBOL), as on the phone and the talk page.
static const u8 sKeysEmoji[] = {0xF6, 0xF9, 0xF5, 0xFC, 0xF4, 0xFB, 0xF8, 0xFD, 0xF7, 0xFE, 0xFA,
                                0xE7, 0x19, 0xE9, 0xED, 0xEE, 0xEB, 0xEC, 0xE8, 0xEA, 0xEF};
static const u8 *const sKeyRows[KEY_ROWS] = {sKeysUpper, sKeysLower, sKeysSymbols, sKeysEmoji};
static const u8 sKeyRowLengths[KEY_ROWS] = {
    sizeof(sKeysUpper) - 1, sizeof(sKeysLower) - 1, sizeof(sKeysSymbols) - 1, sizeof(sKeysEmoji),
};
static const u8 *const sKeyRowNames[KEY_ROWS] = {
    COMPOUND_STRING("ABC"), COMPOUND_STRING("abc"), COMPOUND_STRING("123"), COMPOUND_STRING("{EMOJI_HAPPY}"),
};

static const struct WindowTemplate sTypingWindow =
{
    .bg = 0,
    .tilemapLeft = 1,
    .tilemapTop = 15,
    .width = 28,
    .height = 4,
    .paletteNum = 15,
    .baseBlock = 0x139,
};

struct Typing
{
    u8 text[PLAYER_CHAT_TEXT_SIZE];
    u8 len;   // bytes
    u8 chars; // characters (an emoji is one)
    u8 row;
    u8 col;
    u8 windowId;
};

static EWRAM_DATA struct Typing sTyping = {0};

static u32 KeyCell(u32 row)
{
    return row == KEY_ROWS - 1 ? EMOJI_CELL : KEY_CELL;
}

static void DrawTyping(void)
{
    static const u8 textColors[3] = {TEXT_COLOR_WHITE, TEXT_COLOR_DARK_GRAY, TEXT_COLOR_LIGHT_GRAY};
    static const u8 hintColors[3] = {TEXT_COLOR_WHITE, TEXT_COLOR_LIGHT_GRAY, TEXT_COLOR_WHITE};
    static const u8 hint[] = _("{A_BUTTON}Type {B_BUTTON}Del {START_BUTTON}Send");
    u8 shown[PLAYER_CHAT_TEXT_SIZE + 2];
    u8 key[3];
    u32 i, start = 0, row = sTyping.row, cell = KeyCell(row);
    u32 visible = KEYS_WIDTH / cell, first = 0;
    u32 hintX = 28 * 8 - 2 - GetStringWidth(FONT_SMALL, hint, 0);
    u8 win = sTyping.windowId;

    FillWindowPixelBuffer(win, PIXEL_FILL(1));

    // The line so far, its end if it's too long to show, and a cursor.
    while (TRUE)
    {
        StringCopy(shown, sTyping.text + start);
        StringAppend(shown, COMPOUND_STRING("_"));
        if (GetStringWidth(FONT_NORMAL, shown, 0) <= hintX - 8 || sTyping.text[start] == EOS)
            break;
        start += (sTyping.text[start] == CHAR_EXTRA_SYMBOL) ? 2 : 1;
    }
    AddTextPrinterParameterized3(win, FONT_NORMAL, 2, 1, textColors, TEXT_SKIP_DRAW, shown);
    AddTextPrinterParameterized3(win, FONT_SMALL, hintX, 2, hintColors, TEXT_SKIP_DRAW, hint);

    // The keys: the row's name, then each key, the one picked on a box. A
    // row too long for the strip scrolls with the cursor.
    AddTextPrinterParameterized3(win, FONT_SMALL, 2, 17, hintColors, TEXT_SKIP_DRAW, sKeyRowNames[row]);
    if (sTyping.col >= visible)
        first = sTyping.col - visible + 1;
    for (i = first; i < sKeyRowLengths[row] && i < first + visible; i++)
    {
        u32 x = KEYS_LEFT + (i - first) * cell;

        if (row == KEY_ROWS - 1)
        {
            key[0] = CHAR_EXTRA_SYMBOL;
            key[1] = sKeyRows[row][i];
            key[2] = EOS;
        }
        else
        {
            key[0] = sKeyRows[row][i];
            key[1] = EOS;
        }
        if (i == sTyping.col)
            FillWindowPixelRect(win, PIXEL_FILL(TEXT_COLOR_LIGHT_GRAY), x - 1, 16, cell, 15);
        if (key[0] == CHAR_SPACE)
            AddTextPrinterParameterized3(win, FONT_SMALL, x, 17, textColors, TEXT_SKIP_DRAW, COMPOUND_STRING("_"));
        else
            AddTextPrinterParameterized3(win, FONT_SMALL, x + (row == KEY_ROWS - 1 ? 0 : 1), 17,
                                         i == sTyping.col ? hintColors : textColors, TEXT_SKIP_DRAW, key);
    }
    CopyWindowToVram(win, COPYWIN_GFX);
}

static void TypeKey(void)
{
    u32 row = sTyping.row;

    if (sTyping.chars >= TYPED_MAX_CHARS)
    {
        PlaySE(SE_FAILURE);
        return;
    }
    if (row == KEY_ROWS - 1)
    {
        if (sTyping.len + 2 >= PLAYER_CHAT_TEXT_SIZE)
            return;
        sTyping.text[sTyping.len++] = CHAR_EXTRA_SYMBOL;
        sTyping.text[sTyping.len++] = sKeyRows[row][sTyping.col];
    }
    else
    {
        if (sTyping.len + 1 >= PLAYER_CHAT_TEXT_SIZE)
            return;
        sTyping.text[sTyping.len++] = sKeyRows[row][sTyping.col];
    }
    sTyping.text[sTyping.len] = EOS;
    sTyping.chars++;
    PlaySE(SE_SELECT);
}

static void DeleteKey(void)
{
    if (sTyping.len == 0)
        return;
    sTyping.len--;
    if (sTyping.len > 0 && sTyping.text[sTyping.len - 1] == CHAR_EXTRA_SYMBOL)
        sTyping.len--;
    sTyping.text[sTyping.len] = EOS;
    sTyping.chars--;
}

static void CloseTyping(u8 taskId, bool32 send)
{
    ClearStdWindowAndFrameToTransparent(sTyping.windowId, FALSE);
    ClearWindowTilemap(sTyping.windowId);
    RemoveWindow(sTyping.windowId);
    ScheduleBgCopyTilemapToVram(0);
    DestroyTask(taskId);
    UnlockPlayerFieldControls();
    if (send && sTyping.len > 0 && Netplay_IsOnline())
        PlayerChat_Say(sTyping.text);
}

static void Task_Typing(u8 taskId)
{
    bool32 redraw = TRUE;

    if (JOY_NEW(START_BUTTON))
    {
        PlaySE(SE_SELECT);
        CloseTyping(taskId, TRUE);
        return;
    }
    if (JOY_NEW(B_BUTTON))
    {
        if (sTyping.len == 0)
        {
            PlaySE(SE_SELECT);
            CloseTyping(taskId, FALSE);
            return;
        }
        DeleteKey();
    }
    else if (JOY_NEW(A_BUTTON))
    {
        TypeKey();
    }
    else if (JOY_REPEAT(DPAD_LEFT) || JOY_REPEAT(DPAD_RIGHT))
    {
        u32 n = sKeyRowLengths[sTyping.row];

        sTyping.col = (sTyping.col + (JOY_REPEAT(DPAD_RIGHT) ? 1 : n - 1)) % n;
    }
    else if (JOY_NEW(DPAD_UP | DPAD_DOWN | SELECT_BUTTON))
    {
        sTyping.row = (sTyping.row + (JOY_NEW(DPAD_UP) ? KEY_ROWS - 1 : 1)) % KEY_ROWS;
        if (sTyping.col >= sKeyRowLengths[sTyping.row])
            sTyping.col = sKeyRowLengths[sTyping.row] - 1;
        PlaySE(SE_SELECT);
    }
    else
    {
        redraw = FALSE;
    }
    if (redraw)
        DrawTyping();
}

// From the emote wheel (SELECT): the player stands still, everything else
// on the map goes on.
void PlayerChat_StartTyping(void)
{
    sTyping.text[0] = EOS;
    sTyping.len = sTyping.chars = 0;
    sTyping.col = 0;
    if (sTyping.row >= KEY_ROWS)
        sTyping.row = 0;
    if (sTyping.col >= sKeyRowLengths[sTyping.row])
        sTyping.col = 0;
    LockPlayerFieldControls();
    PlayerFreeze();
    StopPlayerAvatar();
    sTyping.windowId = AddWindow(&sTypingWindow);
    if (sTyping.windowId == WINDOW_NONE)
    {
        UnlockPlayerFieldControls();
        return;
    }
    DrawStdWindowFrame(sTyping.windowId, FALSE);
    PutWindowTilemap(sTyping.windowId);
    DrawTyping();
    CopyWindowToVram(sTyping.windowId, COPYWIN_FULL);
    PlaySE(SE_WIN_OPEN);
    CreateTask(Task_Typing, 80);
}
