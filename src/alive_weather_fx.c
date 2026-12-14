#include "global.h"
#include "alive.h"
#include "event_object_movement.h"
#include "field_camera.h"
#include "field_effect.h"
#include "field_player_avatar.h"
#include "field_weather.h"
#include "fieldmap.h"
#include "main.h"
#include "metatile_behavior.h"
#include "overworld.h"
#include "random.h"
#include "sprite.h"
#include "trig.h"
#include "constants/alive.h"
#include "constants/event_object_movement.h"
#include "constants/event_objects.h"
#include "constants/field_effects.h"
#include "constants/species.h"
#include "constants/weather.h"

// More of the weather on the map (docs/alive.md):
//  - wind: in snow and rain, gusts come every few seconds, blow the
//    snowflakes and the rain sideways and rustle the tall grass;
//  - raindrops make ripples on puddles and ponds;
//  - in the rain, water Pokémon come out to play in the puddles, hopping
//    and splashing, and leave when their puddle dries up.

#define GUST_MIN_WAIT   300
#define GUST_MAX_WAIT   660
#define GUST_FRAMES     150
#define MAX_PUDDLE_MONS 2

static EWRAM_DATA struct
{
    u16 gustWait;      // frames until the next gust
    u16 gustTimer;     // frames into the gust (0: none)
    s16 gustStrength;  // peak, in 1/16 px a frame (the sign is the side)
    u8 monTimer;
    u8 monPuddle[MAX_PUDDLE_MONS]; // the puddle each one plays in (0xFF: none)
} sFx = {0};

static bool32 IsRainy(u32 weather)
{
    return weather == WEATHER_RAIN || weather == WEATHER_RAIN_THUNDERSTORM || weather == WEATHER_DOWNPOUR;
}

static bool32 OnScreenTile(s16 *x, s16 *y)
{
    *x = gSaveBlock1Ptr->pos.x + MAP_OFFSET - 7 + Random() % 15;
    *y = gSaveBlock1Ptr->pos.y + MAP_OFFSET - 5 + Random() % 11;
    return TRUE;
}

// --- Wind ---------------------------------------------------------------------

static void Rustle(s16 x, s16 y)
{
    struct ObjectEvent *player = &gObjectEvents[gPlayerAvatar.objectEventId];

    // Tied to the player (who isn't there), the rustle plays once and ends.
    gFieldEffectArguments[0] = x;
    gFieldEffectArguments[1] = y;
    gFieldEffectArguments[2] = MapGridGetElevationAt(x, y);
    gFieldEffectArguments[3] = 2;
    gFieldEffectArguments[4] = player->localId << 8 | player->mapNum;
    gFieldEffectArguments[5] = player->mapGroup;
    gFieldEffectArguments[6] = (u8)gSaveBlock1Ptr->location.mapNum << 8 | (u8)gSaveBlock1Ptr->location.mapGroup;
    gFieldEffectArguments[7] = FALSE;
    FieldEffectStart(FLDEFF_TALL_GRASS);
}

static void UpdateWind(bool32 windy)
{
    s32 phase;

    if (!windy)
    {
        gWeatherWind = 0;
        sFx.gustTimer = 0;
        return;
    }
    if (sFx.gustTimer == 0)
    {
        gWeatherWind = 0;
        if (sFx.gustWait == 0)
            sFx.gustWait = GUST_MIN_WAIT + Random() % (GUST_MAX_WAIT - GUST_MIN_WAIT);
        if (--sFx.gustWait != 0)
            return;
        sFx.gustTimer = 1;
        sFx.gustStrength = 20 + Random() % 20;
        if (Random() % 3 == 0)
            sFx.gustStrength = -sFx.gustStrength;
    }
    // Up and down again, like a sine hump.
    phase = sFx.gustTimer * 128 / GUST_FRAMES;
    gWeatherWind = sFx.gustStrength * gSineTable[phase] / 256;
    // The tall grass bends as the gust passes.
    if ((sFx.gustTimer & 3) == 0 && sFx.gustTimer > GUST_FRAMES / 5 && sFx.gustTimer < GUST_FRAMES * 4 / 5)
    {
        s16 x, y;
        u32 tries;
        for (tries = 0; tries < 6; tries++)
        {
            OnScreenTile(&x, &y);
            if (MetatileBehavior_IsTallGrass(MapGridGetMetatileBehaviorAt(x, y)) && !MapGridGetCollisionAt(x, y)
                && GetObjectEventIdByXY(x, y) == OBJECT_EVENTS_COUNT)
            {
                Rustle(x, y);
                break;
            }
        }
    }
    if (++sFx.gustTimer >= GUST_FRAMES)
        sFx.gustTimer = 0;
}

// --- Raindrops on water ----------------------------------------------------------

static void UpdateRipples(u32 weather)
{
    s16 x, y;
    u32 tries, every = (weather == WEATHER_DOWNPOUR) ? 4 : 10;

    if (gMain.vblankCounter1 % every != 0)
        return;
    for (tries = 0; tries < 8; tries++)
    {
        OnScreenTile(&x, &y);
        if (MetatileBehavior_HasRipples(MapGridGetMetatileBehaviorAt(x, y)))
        {
            s16 sx, sy;
            SetSpritePosToMapCoords(x - MAP_OFFSET, y - MAP_OFFSET, &sx, &sy);
            gFieldEffectArguments[0] = sx + 8 + (s32)(Random() % 9) - 4;
            gFieldEffectArguments[1] = sy + 8 + (s32)(Random() % 9) - 4;
            gFieldEffectArguments[2] = 151;
            gFieldEffectArguments[3] = 3;
            FieldEffectStart(FLDEFF_RIPPLE);
            return;
        }
    }
}

// --- Water Pokémon in the puddles ------------------------------------------------

static const u16 sPuddleMons[] =
{
    SPECIES_LOTAD, SPECIES_PSYDUCK, SPECIES_WOOPER, SPECIES_MARILL, SPECIES_POLIWAG,
    SPECIES_SURSKIT, SPECIES_SQUIRTLE, SPECIES_TOTODILE, SPECIES_PIPLUP, SPECIES_FROAKIE,
};

static bool32 RoomForOne(void)
{
    u32 i, free = 0;
    for (i = 0; i < OBJECT_EVENTS_COUNT; i++)
    {
        if (!gObjectEvents[i].active)
            free++;
    }
    return free >= 3 && CountFreePaletteSlots() >= 1;
}

static struct ObjectEvent *PuddleMon(u32 n)
{
    u32 id = GetObjectEventIdByLocalId(LOCALID_ALIVE_PUDDLE_MON + n);
    return id < OBJECT_EVENTS_COUNT ? &gObjectEvents[id] : NULL;
}

static void UpdatePuddleMons(bool32 raining)
{
    u32 n, count = AliveWeather_PuddleCount();

    for (n = 0; n < MAX_PUDDLE_MONS; n++)
    {
        struct ObjectEvent *mon = PuddleMon(n);
        s16 px, py;

        if (mon == NULL)
        {
            sFx.monPuddle[n] = 0xFF;
            // Comes out a while after its puddle has formed.
            if (raining && n < count && Random() % 240 == 0 && RoomForOne())
            {
                AliveWeather_PuddlePos(n, &px, &py);
                if (GetObjectEventIdByXY(px + 1, py + 1) == OBJECT_EVENTS_COUNT && Alive_Spawn(LOCALID_ALIVE_PUDDLE_MON + n, Alive_MonGfx(sPuddleMons[Random() % ARRAY_COUNT(sPuddleMons)]),
                                px + 1, py + 1, Random() % 4 + 1) < OBJECT_EVENTS_COUNT)
                    sFx.monPuddle[n] = n;
            }
            continue;
        }
        // Its puddle dried up: off it goes.
        if (sFx.monPuddle[n] == 0xFF || n >= count)
        {
            Alive_Remove(LOCALID_ALIVE_PUDDLE_MON + n);
            continue;
        }
        // Plays: hops and splashes, looks around.
        if (!ObjectEventIsHeldMovementActive(mon) || ObjectEventClearHeldMovementIfFinished(mon))
        {
            if (Random() % 50 == 0)
                ObjectEventSetHeldMovement(mon, MOVEMENT_ACTION_JUMP_IN_PLACE_DOWN + Random() % 4);
            else if (Random() % 80 == 0)
                ObjectEventSetHeldMovement(mon, MOVEMENT_ACTION_FACE_DOWN + Random() % 4);
        }
    }
}

// --- Hooks ------------------------------------------------------------------------

void AliveWeatherFx_Update(void)
{
    u32 weather = gWeatherPtr->nextWeather;
    bool32 outdoors = IsMapTypeOutdoors(gMapHeader.mapType);

    UpdateWind(outdoors && (weather == WEATHER_SNOW || IsRainy(weather)));
    if (outdoors && IsRainy(weather))
        UpdateRipples(weather);
    UpdatePuddleMons(outdoors && IsRainy(weather));
}

void AliveWeatherFx_OnMapTransition(void)
{
    u32 n;
    gWeatherWind = 0;
    sFx.gustTimer = 0;
    sFx.gustWait = 0;
    for (n = 0; n < MAX_PUDDLE_MONS; n++)
        sFx.monPuddle[n] = 0xFF;
}
