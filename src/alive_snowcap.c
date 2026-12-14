#include "global.h"
#include "alive.h"
#include "event_object_movement.h"
#include "field_player_avatar.h"
#include "field_weather.h"
#include "fieldmap.h"
#include "main.h"
#include "overworld.h"
#include "random.h"
#include "sprite.h"
#include "constants/event_objects.h"
#include "constants/weather.h"

// Snow on heads (docs/alive.md): while snow falls, the player and the
// Pokémon on the map (the follower and wild ones) that stand still collect
// a dusting, then a small pile, then a big one on their heads. Once they
// walk off, they shake it off in a burst of snow. When the snow stops, the
// piles melt away.

#define TAG_SNOW_CAP 0x534E // 'SN'

#define STAGE_NONE   0
#define STAGE_DUST   1
#define STAGE_SMALL  2
#define STAGE_BIG    3
#define FRAME_BIT    3 // the sheet's 4th frame: a bit of snow

// Frames standing still in falling snow until each stage.
static const u16 sStageFrames[] = {0, 150, 420, 780};
#define MELT_FRAMES  240 // a stage melts away every 4 seconds once it stops
#define BITS_LIFE    28

static const u32 sSnowCapGfx[] = INCGFX_U32("graphics/alive/snow_cap.png", ".4bpp");
static const u16 sSnowCapPal[] = INCGFX_U16("graphics/alive/snow_cap.png", ".gbapal");

static const struct SpriteSheet sSnowCapSheet = {sSnowCapGfx, sizeof(sSnowCapGfx), TAG_SNOW_CAP};
static const struct SpritePalette sSnowCapPalette = {sSnowCapPal, TAG_SNOW_CAP};

static const struct OamData sSnowCapOam =
{
    .size = SPRITE_SIZE(16x8),
    .shape = SPRITE_SHAPE(16x8),
    .priority = 2,
};

static void SpriteCB_Cap(struct Sprite *sprite);
static void SpriteCB_Bit(struct Sprite *sprite);

static const struct SpriteTemplate sCapTemplate =
{
    .tileTag = TAG_SNOW_CAP,
    .paletteTag = TAG_SNOW_CAP,
    .oam = &sSnowCapOam,
    .anims = gDummySpriteAnimTable,
    .images = NULL,
    .affineAnims = gDummySpriteAffineAnimTable,
    .callback = SpriteCB_Cap,
};

static const struct SpriteTemplate sBitTemplate =
{
    .tileTag = TAG_SNOW_CAP,
    .paletteTag = TAG_SNOW_CAP,
    .oam = &sSnowCapOam,
    .anims = gDummySpriteAnimTable,
    .images = NULL,
    .affineAnims = gDummySpriteAffineAnimTable,
    .callback = SpriteCB_Bit,
};

struct SnowCap
{
    u16 graphicsId; // whose cap it is: the object slot may be reused
    u8 localId;
    u8 spriteId;
    u8 stage;
    u8 topRow;      // the first row of the head in the object's sprite
    u16 timer;      // frames standing still in the snow
    u16 meltTimer;
    s16 x, y;       // the object's tile last frame
};

static EWRAM_DATA struct SnowCap sCaps[OBJECT_EVENTS_COUNT] = {0};
static EWRAM_DATA u8 sBitCount = 0;

// Cap sprites: which object they sit on.
#define sObj data[0]
// Snow bits: speed in 1/16 pixels, and life.
#define sVelX  data[1]
#define sVelY  data[2]
#define sSubX  data[3]
#define sSubY  data[4]
#define sLife  data[5]

static bool32 IsSnowing(void)
{
    return gWeatherPtr->nextWeather == WEATHER_SNOW && IsMapTypeOutdoors(gMapHeader.mapType);
}

static bool32 WearsSnow(struct ObjectEvent *obj)
{
    if (!obj->active || obj->invisible || obj->spriteId >= MAX_SPRITES)
        return FALSE;
    return obj->isPlayer || (obj->graphicsId & OBJ_EVENT_MON);
}

static bool32 LoadGfx(void)
{
    if (GetSpriteTileStartByTag(TAG_SNOW_CAP) == 0xFFFF && LoadSpriteSheet(&sSnowCapSheet) == 0)
        return FALSE;
    if (IndexOfSpritePaletteTag(TAG_SNOW_CAP) == 0xFF)
    {
        if (LoadSpritePalette(&sSnowCapPalette) == 0xFF)
            return FALSE;
        UpdateSpritePaletteWithWeather(IndexOfSpritePaletteTag(TAG_SNOW_CAP), FALSE);
    }
    return TRUE;
}

static bool32 CapSpriteValid(struct SnowCap *cap)
{
    return cap->spriteId < MAX_SPRITES && gSprites[cap->spriteId].inUse
        && gSprites[cap->spriteId].callback == SpriteCB_Cap;
}

static void SetCapFrame(struct Sprite *sprite, u32 frame)
{
    sprite->oam.tileNum = GetSpriteTileStartByTag(TAG_SNOW_CAP) + frame * 2;
}

// The first row with any of the head in it, looking at the middle half of
// the object's sprite as it is in VRAM now.
static u32 FindTopRow(struct ObjectEvent *obj)
{
    const struct ObjectEventGraphicsInfo *info = GetObjectEventGraphicsInfo(obj->graphicsId);
    struct Sprite *sprite = &gSprites[obj->spriteId];
    const u8 *tiles = (const u8 *)(OBJ_VRAM0 + sprite->oam.tileNum * TILE_SIZE_4BPP);
    u32 w = info->width, h = info->height, x, y;

    for (y = 0; y < h; y++)
    {
        for (x = w / 4; x < w * 3 / 4; x++)
        {
            u32 tile = (y / 8) * (w / 8) + x / 8;
            u8 pair = tiles[tile * TILE_SIZE_4BPP + (y % 8) * 4 + (x % 8) / 2];
            if ((x & 1) ? (pair >> 4) : (pair & 0xF))
                return y;
        }
    }
    return 0;
}

static void SpriteCB_Cap(struct Sprite *sprite)
{
    struct ObjectEvent *obj = &gObjectEvents[sprite->sObj];
    struct Sprite *body;

    if (!obj->active || obj->spriteId >= MAX_SPRITES)
    {
        sprite->invisible = TRUE;
        return;
    }
    body = &gSprites[obj->spriteId];
    sprite->invisible = body->invisible || obj->invisible;
    sprite->x = body->x + body->x2;
    // The pile's bottom rests 3 pixels into the head.
    sprite->y = body->y + body->y2 + body->centerToCornerVecY + sCaps[sprite->sObj].topRow - 1;
    sprite->x2 = 0;
    sprite->oam.priority = body->oam.priority;
    sprite->subpriority = body->subpriority > 0 ? body->subpriority - 1 : 0;
}

static void SpriteCB_Bit(struct Sprite *sprite)
{
    sprite->sSubX += sprite->sVelX;
    sprite->sSubY += sprite->sVelY;
    sprite->sVelY += 3; // falls
    sprite->x2 = sprite->sSubX >> 4;
    sprite->y2 = sprite->sSubY >> 4;
    if (sprite->sLife < 8)
        sprite->invisible = (sprite->sLife & 1);
    if (--sprite->sLife <= 0)
    {
        DestroySprite(sprite);
        if (sBitCount != 0)
            sBitCount--;
    }
}

// The object shook its head: the pile bursts into bits of snow.
static void Burst(struct SnowCap *cap)
{
    struct Sprite *capSprite = &gSprites[cap->spriteId];
    u32 i, count = cap->stage * 2 + 1;

    for (i = 0; i < count; i++)
    {
        u32 id = CreateSprite(&sBitTemplate, capSprite->x, capSprite->y, capSprite->subpriority);
        struct Sprite *bit;
        if (id >= MAX_SPRITES)
            break;
        bit = &gSprites[id];
        bit->coordOffsetEnabled = TRUE;
        bit->oam.priority = capSprite->oam.priority;
        SetCapFrame(bit, FRAME_BIT);
        bit->sVelX = (s32)(Random() % 41) - 20;
        bit->sVelY = -14 - (s32)(Random() % 16);
        bit->sLife = BITS_LIFE + Random() % 8;
        sBitCount++;
    }
}

static void RemoveCap(struct SnowCap *cap, bool32 burst)
{
    if (CapSpriteValid(cap))
    {
        if (burst)
            Burst(cap);
        DestroySprite(&gSprites[cap->spriteId]);
    }
    cap->spriteId = MAX_SPRITES;
    cap->stage = STAGE_NONE;
    cap->timer = 0;
}

static void ShowStage(struct SnowCap *cap, u32 objIndex)
{
    if (!CapSpriteValid(cap))
    {
        u32 id;
        if (!LoadGfx())
            return;
        id = CreateSprite(&sCapTemplate, 0, 0, 0);
        if (id >= MAX_SPRITES)
            return;
        gSprites[id].coordOffsetEnabled = TRUE;
        gSprites[id].sObj = objIndex;
        cap->spriteId = id;
    }
    SetCapFrame(&gSprites[cap->spriteId], cap->stage - 1);
    SpriteCB_Cap(&gSprites[cap->spriteId]);
}

void AliveSnowCap_Update(void)
{
    bool32 snowing = IsSnowing(), inUse = FALSE;
    u32 i;

    for (i = 0; i < OBJECT_EVENTS_COUNT; i++)
    {
        struct ObjectEvent *obj = &gObjectEvents[i];
        struct SnowCap *cap = &sCaps[i];
        bool32 moved;

        if (!WearsSnow(obj) || cap->graphicsId != obj->graphicsId || cap->localId != obj->localId)
        {
            // Gone, or another object in the slot.
            RemoveCap(cap, FALSE);
            cap->graphicsId = obj->graphicsId;
            cap->localId = obj->localId;
            cap->x = obj->currentCoords.x;
            cap->y = obj->currentCoords.y;
            continue;
        }
        moved = (obj->currentCoords.x != cap->x || obj->currentCoords.y != cap->y);
        cap->x = obj->currentCoords.x;
        cap->y = obj->currentCoords.y;
        if (moved)
        {
            RemoveCap(cap, cap->stage != STAGE_NONE);
            continue;
        }
        // Back from a menu or a battle: the sprites were made anew.
        if (cap->stage != STAGE_NONE && !CapSpriteValid(cap))
            ShowStage(cap, i);
        if (snowing)
        {
            if (cap->timer < 0xFFFF)
                cap->timer++;
            if (cap->stage < STAGE_BIG && cap->timer >= sStageFrames[cap->stage + 1])
            {
                cap->stage++;
                cap->topRow = FindTopRow(obj);
                ShowStage(cap, i);
            }
            else if (cap->stage != STAGE_NONE && (gMain.vblankCounter1 & 15) == i)
            {
                cap->topRow = FindTopRow(obj); // follows the walk and idle animations
            }
        }
        else if (cap->stage != STAGE_NONE && ++cap->meltTimer >= MELT_FRAMES)
        {
            // Melting: a stage at a time.
            cap->meltTimer = 0;
            if (--cap->stage == STAGE_NONE)
            {
                RemoveCap(cap, FALSE);
            }
            else
            {
                cap->timer = sStageFrames[cap->stage];
                ShowStage(cap, i);
            }
        }
        else if (cap->stage == STAGE_NONE)
        {
            cap->timer = 0;
        }
        if (snowing)
            cap->meltTimer = 0;
        if (cap->stage != STAGE_NONE)
            inUse = TRUE;
    }
    // Gives the sprite palette back once no snow is on anyone.
    if (!inUse && sBitCount == 0 && IndexOfSpritePaletteTag(TAG_SNOW_CAP) != 0xFF)
    {
        FreeSpriteTilesByTag(TAG_SNOW_CAP);
        FreeSpritePaletteByTag(TAG_SNOW_CAP);
    }
}

// The overworld's sprites are about to be made anew.
void AliveSnowCap_Reset(void)
{
    u32 i;
    for (i = 0; i < OBJECT_EVENTS_COUNT; i++)
    {
        sCaps[i].spriteId = MAX_SPRITES;
        sCaps[i].stage = STAGE_NONE;
        sCaps[i].timer = 0;
        sCaps[i].graphicsId = 0;
    }
    sBitCount = 0;
}
