#include "global.h"
#include "alive.h"
#include "event_object_movement.h"
#include "field_effect.h"
#include "field_player_avatar.h"
#include "field_weather.h"
#include "fieldmap.h"
#include "main.h"
#include "metatile_behavior.h"
#include "overworld.h"
#include "random.h"
#include "sprite.h"
#include "constants/event_objects.h"
#include "constants/field_effects.h"
#include "constants/rgb.h"
#include "constants/weather.h"

// Weather on people and Pokémon (docs/alive.md): the player and the Pokémon
// on the map (the follower and wild ones) that stand still in the weather
// get covered, a stage at a time:
//  - falling snow piles up on their heads: a dusting, a small pile, a big
//    one;
//  - a sandstorm piles up dust the same way;
//  - rain soaks them, and the wetter they are, the more often water drips
//    off them.
// Once they walk off, they shake it off: the pile bursts into bits, or the
// water flies off in drops. Walking in the rain splashes underfoot. When
// the weather stops, piles melt or blow away and the wet dries, a stage at
// a time.

#define TAG_SNOW_CAP 0x534E // 'SN'
#define TAG_SAND_CAP 0x5344 // 'SD': the same frames in sand colours

enum { COAT_NONE, COAT_SNOW, COAT_SAND, COAT_WET };

#define STAGE_NONE   0
#define STAGE_DUST   1
#define STAGE_SMALL  2
#define STAGE_BIG    3
#define FRAME_BIT    3 // the sheet's 4th frame: a bit of snow or sand
#define FRAME_DROP   4 // and the 5th, a raindrop

// Frames standing still in the weather until each stage.
static const u16 sStageFrames[] = {0, 150, 420, 780};
static const u16 sSandStageFrames[] = {0, 90, 240, 480}; // dust blows in fast
#define MELT_FRAMES  240 // a stage goes every 4 seconds once the weather stops
#define BITS_LIFE    28

static const u32 sSnowCapGfx[] = INCGFX_U32("graphics/alive/snow_cap.png", ".4bpp");
static const u16 sSnowCapPal[] = INCGFX_U16("graphics/alive/snow_cap.png", ".gbapal");
static const u16 sSandCapPal[16] =
{
    RGB(0, 24, 0),
    RGB2GBA(98, 74, 41), RGB2GBA(172, 139, 90), RGB2GBA(213, 189, 139), RGB2GBA(238, 222, 180),
};

static const struct SpriteSheet sSnowCapSheet = {sSnowCapGfx, sizeof(sSnowCapGfx), TAG_SNOW_CAP};
static const struct SpritePalette sSnowCapPalette = {sSnowCapPal, TAG_SNOW_CAP};
static const struct SpritePalette sSandCapPalette = {sSandCapPal, TAG_SAND_CAP};

static const struct OamData sSnowCapOam =
{
    .size = SPRITE_SIZE(16x8),
    .shape = SPRITE_SHAPE(16x8),
    .priority = 2,
};

static void SpriteCB_Cap(struct Sprite *sprite);
static void SpriteCB_Bit(struct Sprite *sprite);

#define TEMPLATE(pal, cb) {.tileTag = TAG_SNOW_CAP, .paletteTag = pal, .oam = &sSnowCapOam, .anims = gDummySpriteAnimTable, \
                           .images = NULL, .affineAnims = gDummySpriteAffineAnimTable, .callback = cb}

static const struct SpriteTemplate sCapTemplates[] =
{
    [COAT_SNOW] = TEMPLATE(TAG_SNOW_CAP, SpriteCB_Cap),
    [COAT_SAND] = TEMPLATE(TAG_SAND_CAP, SpriteCB_Cap),
};
static const struct SpriteTemplate sBitTemplates[] =
{
    [COAT_SNOW] = TEMPLATE(TAG_SNOW_CAP, SpriteCB_Bit),
    [COAT_SAND] = TEMPLATE(TAG_SAND_CAP, SpriteCB_Bit),
    [COAT_WET]  = TEMPLATE(TAG_SNOW_CAP, SpriteCB_Bit),
};

struct SnowCap
{
    u16 graphicsId; // whose cap it is: the object slot may be reused
    u8 localId;
    u8 spriteId;    // the pile (none when wet)
    u8 coat;        // COAT_*
    u8 stage;
    u8 topRow;      // the first row of the head in the object's sprite
    u8 dripTimer;
    u16 timer;      // frames standing still in the weather
    u16 meltTimer;
    s16 x, y;       // the object's tile last frame
};

static EWRAM_DATA struct SnowCap sCaps[OBJECT_EVENTS_COUNT] = {0};
static EWRAM_DATA u8 sBitCount = 0;

// Cap sprites: which object they sit on.
#define sObj data[0]
// Bits and drops: speed in 1/16 pixels, gravity and life.
#define sVelX    data[1]
#define sVelY    data[2]
#define sSubX    data[3]
#define sSubY    data[4]
#define sLife    data[5]
#define sGravity data[6]

static u32 WeatherCoat(void)
{
    if (!IsMapTypeOutdoors(gMapHeader.mapType))
        return COAT_NONE;
    switch (gWeatherPtr->nextWeather)
    {
    case WEATHER_SNOW:
        return COAT_SNOW;
    case WEATHER_SANDSTORM:
        return COAT_SAND;
    case WEATHER_RAIN:
    case WEATHER_RAIN_THUNDERSTORM:
    case WEATHER_DOWNPOUR:
        return COAT_WET;
    }
    return COAT_NONE;
}

static bool32 WearsWeather(struct ObjectEvent *obj)
{
    if (!obj->active || obj->invisible || obj->spriteId >= MAX_SPRITES)
        return FALSE;
    return obj->isPlayer || (obj->graphicsId & OBJ_EVENT_MON);
}

static bool32 LoadGfx(u32 coat)
{
    const struct SpritePalette *pal = (coat == COAT_SAND) ? &sSandCapPalette : &sSnowCapPalette;

    if (GetSpriteTileStartByTag(TAG_SNOW_CAP) == 0xFFFF && LoadSpriteSheet(&sSnowCapSheet) == 0)
        return FALSE;
    if (IndexOfSpritePaletteTag(pal->tag) == 0xFF)
    {
        if (LoadSpritePalette(pal) == 0xFF)
            return FALSE;
        UpdateSpritePaletteWithWeather(IndexOfSpritePaletteTag(pal->tag), FALSE);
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

// Where the top of the head is on screen (before the camera offset).
static void HeadPos(struct ObjectEvent *obj, u32 topRow, s16 *x, s16 *y)
{
    struct Sprite *body = &gSprites[obj->spriteId];
    *x = body->x + body->x2;
    *y = body->y + body->y2 + body->centerToCornerVecY + topRow;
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
    // The pile's bottom rests 3 pixels into the head.
    HeadPos(obj, sCaps[sprite->sObj].topRow, &sprite->x, &sprite->y);
    sprite->y -= 1;
    sprite->oam.priority = body->oam.priority;
    sprite->subpriority = body->subpriority > 0 ? body->subpriority - 1 : 0;
}

static void SpriteCB_Bit(struct Sprite *sprite)
{
    sprite->sSubX += sprite->sVelX;
    sprite->sSubY += sprite->sVelY;
    sprite->sVelY += sprite->sGravity;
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

static void SpawnBit(u32 coat, s16 x, s16 y, u32 priority, u32 subpriority, s32 velX, s32 velY, s32 gravity, s32 life)
{
    u32 id;
    struct Sprite *bit;

    if (!LoadGfx(coat))
        return;
    id = CreateSprite(&sBitTemplates[coat], x, y, subpriority);
    if (id >= MAX_SPRITES)
        return;
    bit = &gSprites[id];
    bit->coordOffsetEnabled = TRUE;
    bit->oam.priority = priority;
    SetCapFrame(bit, coat == COAT_WET ? FRAME_DROP : FRAME_BIT);
    bit->sVelX = velX;
    bit->sVelY = velY;
    bit->sGravity = gravity;
    bit->sLife = life;
    sBitCount++;
}

static u32 InFront(struct Sprite *body)
{
    return body->subpriority > 0 ? body->subpriority - 1 : 0;
}

// The object shook itself: the pile bursts into bits, or the water flies
// off in drops to both sides.
static void ShakeOff(struct SnowCap *cap, struct ObjectEvent *obj)
{
    struct Sprite *body = &gSprites[obj->spriteId];
    u32 i, count = cap->stage * 2 + 1;
    s16 x, y;

    HeadPos(obj, cap->topRow, &x, &y);
    if (cap->coat == COAT_WET)
        y += 6;
    for (i = 0; i < count; i++)
    {
        s32 velX = (s32)(Random() % 41) - 20;
        if (cap->coat == COAT_WET)
            velX = (i & 1) ? 18 + (s32)(Random() % 14) : -18 - (s32)(Random() % 14);
        SpawnBit(cap->coat, x, y - 1, body->oam.priority, InFront(body),
                 velX, -14 - (s32)(Random() % 16), 3, BITS_LIFE + Random() % 8);
    }
}

static void Drip(struct SnowCap *cap, struct ObjectEvent *obj)
{
    struct Sprite *body = &gSprites[obj->spriteId];
    s16 x, y;

    HeadPos(obj, cap->topRow, &x, &y);
    x += (s32)(Random() % 11) - 5;
    SpawnBit(COAT_WET, x, y + 4, body->oam.priority, InFront(body), 0, 4, 2, 14 + Random() % 6);
}

static void RemoveCap(struct SnowCap *cap)
{
    if (CapSpriteValid(cap))
        DestroySprite(&gSprites[cap->spriteId]);
    cap->spriteId = MAX_SPRITES;
    cap->stage = STAGE_NONE;
    cap->timer = 0;
    cap->meltTimer = 0;
}

static void ShowStage(struct SnowCap *cap, u32 objIndex)
{
    if (cap->coat == COAT_WET)
        return; // no pile: wet shows as dripping
    if (!CapSpriteValid(cap))
    {
        u32 id;
        if (!LoadGfx(cap->coat))
            return;
        id = CreateSprite(&sCapTemplates[cap->coat], 0, 0, 0);
        if (id >= MAX_SPRITES)
            return;
        gSprites[id].coordOffsetEnabled = TRUE;
        gSprites[id].sObj = objIndex;
        cap->spriteId = id;
    }
    SetCapFrame(&gSprites[cap->spriteId], cap->stage - 1);
    SpriteCB_Cap(&gSprites[cap->spriteId]);
}

// Walking in the rain splashes on the ground (puddles splash anyway).
static void SplashUnderfoot(struct ObjectEvent *obj)
{
    struct Sprite *body = &gSprites[obj->spriteId];
    if (obj->offScreen || MetatileBehavior_IsPuddle(obj->currentMetatileBehavior)
        || MetatileBehavior_IsSurfableWaterOrUnderwater(obj->currentMetatileBehavior))
        return;
    gFieldEffectArguments[0] = obj->currentCoords.x;
    gFieldEffectArguments[1] = obj->currentCoords.y;
    gFieldEffectArguments[2] = obj->currentElevation;
    gFieldEffectArguments[3] = body->oam.priority;
    FieldEffectStart(FLDEFF_JUMP_SMALL_SPLASH);
}

static const u16 *StageFrames(u32 coat)
{
    return coat == COAT_SAND ? sSandStageFrames : sStageFrames;
}

void AliveSnowCap_Update(void)
{
    u32 weatherCoat = WeatherCoat(), i;
    bool32 inUse = FALSE;

    if (GetSpriteTileStartByTag(TAG_SNOW_CAP) == 0xFFFF)
        sBitCount = 0; // the sprites were made anew (a menu, a battle)

    for (i = 0; i < OBJECT_EVENTS_COUNT; i++)
    {
        struct ObjectEvent *obj = &gObjectEvents[i];
        struct SnowCap *cap = &sCaps[i];
        bool32 moved;

        if (!WearsWeather(obj) || cap->graphicsId != obj->graphicsId || cap->localId != obj->localId)
        {
            // Gone, or another object in the slot.
            RemoveCap(cap);
            cap->coat = COAT_NONE;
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
            if (weatherCoat == COAT_WET)
                SplashUnderfoot(obj);
            if (cap->stage != STAGE_NONE)
                ShakeOff(cap, obj);
            RemoveCap(cap);
            continue;
        }
        // Another weather: what is on them goes, and the new one starts.
        if (weatherCoat != COAT_NONE && cap->coat != weatherCoat)
        {
            RemoveCap(cap);
            cap->coat = weatherCoat;
        }
        // Back from a menu or a battle: the sprites were made anew.
        if (cap->stage != STAGE_NONE && cap->coat != COAT_WET && !CapSpriteValid(cap))
            ShowStage(cap, i);
        if (weatherCoat != COAT_NONE)
        {
            cap->meltTimer = 0;
            if (cap->timer < 0xFFFF)
                cap->timer++;
            if (cap->stage < STAGE_BIG && cap->timer >= StageFrames(cap->coat)[cap->stage + 1])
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
            // Melting, blowing away or drying: a stage at a time.
            cap->meltTimer = 0;
            if (--cap->stage == STAGE_NONE)
            {
                RemoveCap(cap);
            }
            else
            {
                cap->timer = StageFrames(cap->coat)[cap->stage];
                ShowStage(cap, i);
            }
        }
        else if (cap->stage == STAGE_NONE)
        {
            cap->timer = 0;
        }
        // Wet through: drips, more often the wetter.
        if (cap->coat == COAT_WET && cap->stage != STAGE_NONE && !obj->offScreen
            && ++cap->dripTimer >= 100 / cap->stage)
        {
            cap->dripTimer = Random() % 16;
            Drip(cap, obj);
        }
        if (cap->stage != STAGE_NONE)
            inUse = TRUE;
    }
    // Gives the sprite palettes back once nobody has anything on them.
    if (!inUse && sBitCount == 0)
    {
        if (GetSpriteTileStartByTag(TAG_SNOW_CAP) != 0xFFFF)
            FreeSpriteTilesByTag(TAG_SNOW_CAP);
        if (IndexOfSpritePaletteTag(TAG_SNOW_CAP) != 0xFF)
            FreeSpritePaletteByTag(TAG_SNOW_CAP);
        if (IndexOfSpritePaletteTag(TAG_SAND_CAP) != 0xFF)
            FreeSpritePaletteByTag(TAG_SAND_CAP);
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
        sCaps[i].meltTimer = 0;
        sCaps[i].coat = COAT_NONE;
        sCaps[i].graphicsId = 0;
    }
    sBitCount = 0;
}
