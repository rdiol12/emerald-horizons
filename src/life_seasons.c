#include "global.h"
#include "habitat.h"
#include "event_data.h"
#include "field_weather.h"
#include "fieldmap.h"
#include "life.h"
#include "constants/field_weather.h"
#include "main.h"
#include "overworld.h"
#include "palette.h"
#include "pokemon.h"
#include "random.h"
#include "rtc.h"
#include "tilesets.h"
#include "world.h"
#include "constants/region_map_sections.h"
#include "constants/rgb.h"
#include "constants/weather.h"

// Seasons (docs/life.md): the real-world month picks the season. Trees and
// grass on outdoor Hoenn maps are recoloured (cherry blossom in spring,
// red and gold leaves in autumn, snow in winter), winter brings light snow,
// some wild Pokémon only come out in their season, and Deerling and
// Sawsbuck change form with it, as in the main series.

#define SEASON_SWAP_PERCENT 15

struct SeasonMon
{
    u16 species[2];
    u8 level; // evolves into species[1] at this level (0: never)
};

// The last two of each list are rare (1 in 10 of the season's Pokémon).
static const struct SeasonMon sSpringMons[] =
{
    {{SPECIES_DEERLING_SPRING, SPECIES_SAWSBUCK_SPRING}, 34},
    {{SPECIES_CHERUBI, SPECIES_CHERRIM}, 25},
    {{SPECIES_FLABEBE, SPECIES_FLOETTE}, 19},
    {{SPECIES_COMBEE, SPECIES_NONE}, 0},
    {{SPECIES_BUDEW, SPECIES_NONE}, 0},
    {{SPECIES_CUTIEFLY, SPECIES_RIBOMBEE}, 25},
    {{SPECIES_COMFEY, SPECIES_NONE}, 0},
};

static const struct SeasonMon sSummerMons[] =
{
    {{SPECIES_DEERLING_SUMMER, SPECIES_SAWSBUCK_SUMMER}, 34},
    {{SPECIES_SUNKERN, SPECIES_NONE}, 0},
    {{SPECIES_VOLBEAT, SPECIES_NONE}, 0},
    {{SPECIES_ILLUMISE, SPECIES_NONE}, 0},
    {{SPECIES_DEWPIDER, SPECIES_ARAQUANID}, 22},
    {{SPECIES_HERACROSS, SPECIES_NONE}, 0},
    {{SPECIES_YANMA, SPECIES_NONE}, 0},
};

static const struct SeasonMon sAutumnMons[] =
{
    {{SPECIES_DEERLING_AUTUMN, SPECIES_SAWSBUCK_AUTUMN}, 34},
    {{SPECIES_SEWADDLE, SPECIES_SWADLOON}, 20},
    {{SPECIES_PUMPKABOO, SPECIES_NONE}, 0},
    {{SPECIES_PHANTUMP, SPECIES_NONE}, 0},
    {{SPECIES_FOONGUS, SPECIES_AMOONGUSS}, 39},
    {{SPECIES_APPLIN, SPECIES_NONE}, 0},
    {{SPECIES_ZORUA, SPECIES_ZOROARK}, 30},
};

static const struct SeasonMon sWinterMons[] =
{
    {{SPECIES_DEERLING_WINTER, SPECIES_SAWSBUCK_WINTER}, 34},
    {{SPECIES_SNOVER, SPECIES_ABOMASNOW}, 40},
    {{SPECIES_CUBCHOO, SPECIES_BEARTIC}, 37},
    {{SPECIES_BERGMITE, SPECIES_AVALUGG}, 37},
    {{SPECIES_SNOM, SPECIES_NONE}, 0},
    {{SPECIES_DELIBIRD, SPECIES_NONE}, 0},
    {{SPECIES_FRIGIBAX, SPECIES_ARCTIBAX}, 35},
};

static const struct
{
    const struct SeasonMon *mons;
    u8 count;
    const u8 *name;
    const u8 *toast;
} sSeasons[SEASON_COUNT] =
{
    [SEASON_SPRING] = {sSpringMons, ARRAY_COUNT(sSpringMons), COMPOUND_STRING("Spring"), COMPOUND_STRING("Blossoms on the trees!")},
    [SEASON_SUMMER] = {sSummerMons, ARRAY_COUNT(sSummerMons), COMPOUND_STRING("Summer"), COMPOUND_STRING("Bug Pokémon are buzzing.")},
    [SEASON_AUTUMN] = {sAutumnMons, ARRAY_COUNT(sAutumnMons), COMPOUND_STRING("Autumn"), COMPOUND_STRING("The leaves are turning.")},
    [SEASON_WINTER] = {sWinterMons, ARRAY_COUNT(sWinterMons), COMPOUND_STRING("Winter"), COMPOUND_STRING("Snow is falling in Hoenn!")},
};

// The general tileset's palette 2 holds the tree greens (colours 1-4) and
// the grass teals (12-15). The season picks their base colours (summer keeps
// Emerald's own), then the weather on the map changes them: snow covers the
// trees and grass only while it is snowing, rain soaks them darker, a
// sandstorm dusts them and a drought dries the grass out. When the weather
// changes on the map, the colours blend over to the new look.
#define TREE_PAL     2
#define LOOK_COLORS  8 // 0-3: tree colours 1-4, 4-7: grass colours 12-15
#define BLEND_STEPS  32
// Frames per step: snow settles on the leaves over ~11 seconds and melts
// off over ~9 (as on the ground, alive_weather.c); rain soaks them and a
// sandstorm dusts them over ~3.
#define DELAY_SNOW   22
#define DELAY_THAW   17
#define DELAY_OTHER  6

enum
{
    LOOK_PLAIN,
    LOOK_SNOW,
    LOOK_WET,
    LOOK_DUSTY,
    LOOK_PARCHED,
};

static const u16 sSeasonColors[SEASON_COUNT][LOOK_COLORS] =
{
    [SEASON_SPRING] = {
        RGB2GBA(255, 222, 238), RGB2GBA(246, 172, 205), RGB2GBA(213, 115, 164), RGB2GBA(115, 57, 82),
        RGB2GBA(172, 222, 189), RGB2GBA(123, 205, 156), RGB2GBA(74, 189, 123), RGB2GBA(32, 164, 98),
    },
    [SEASON_AUTUMN] = {
        RGB2GBA(255, 213, 106), RGB2GBA(238, 148, 57), RGB2GBA(197, 82, 41), RGB2GBA(98, 41, 24),
        RGB2GBA(213, 213, 156), RGB2GBA(189, 189, 115), RGB2GBA(164, 164, 82), RGB2GBA(123, 131, 57),
    },
    // Winter without snow on the ground: dark, cold evergreens and pale,
    // frost-bitten grass.
    [SEASON_WINTER] = {
        RGB2GBA(156, 189, 172), RGB2GBA(106, 148, 131), RGB2GBA(65, 106, 98), RGB2GBA(32, 65, 57),
        RGB2GBA(205, 213, 189), RGB2GBA(172, 189, 164), RGB2GBA(139, 164, 139), RGB2GBA(106, 131, 115),
    },
};

static const u16 sSnowColors[LOOK_COLORS] =
{
    RGB2GBA(255, 255, 255), RGB2GBA(213, 230, 238), RGB2GBA(98, 139, 123), RGB2GBA(49, 74, 57),
    RGB2GBA(246, 246, 255), RGB2GBA(222, 230, 246), RGB2GBA(189, 205, 230), RGB2GBA(148, 172, 205),
};

static EWRAM_DATA struct
{
    u16 shown[LOOK_COLORS];  // in the palette now
    u16 from[LOOK_COLORS];   // blending from
    u16 target[LOOK_COLORS]; // blending to
    u16 map;                 // MAP_GROUP << 8 | MAP_NUM the colours are for
    u8 step;                 // BLEND_STEPS: done
    u8 timer;
    u8 delay;                // frames per step
    u8 look;                 // LOOK_* blending to
    bool8 valid;
    bool8 fadedStale;        // the faded palette still needs the new colours
} sLook = {0};
static EWRAM_DATA u16 sToastDelay = 0;

u32 Seasons_Get(void)
{
    enum Month month;

    if (gLifeShowcase.season != 0)
        return gLifeShowcase.season - 1;
    month = GetMonth();
    if (month >= MONTH_MAR && month <= MONTH_MAY)
        return SEASON_SPRING;
    if (month >= MONTH_JUN && month <= MONTH_AUG)
        return SEASON_SUMMER;
    if (month >= MONTH_SEP && month <= MONTH_NOV)
        return SEASON_AUTUMN;
    return SEASON_WINTER;
}

const u8 *Seasons_GetName(void)
{
    return sSeasons[Seasons_Get()].name;
}

static bool32 IsSeasonalMap(void)
{
    return IsMapTypeOutdoors(gMapHeader.mapType)
        && gMapHeader.mapLayout != NULL
        && gMapHeader.mapLayout->primaryTileset == &gTileset_General;
}

// Mountain maps that stay snowy all year (tools/areas/frostcrown.py).
static bool32 IsSnowboundMap(void)
{
    return gMapHeader.regionMapSectionId == MAPSEC_MT_FROSTCROWN
        || gMapHeader.regionMapSectionId == MAPSEC_SNOWDRIFT_VILLAGE;
}

static u32 WeatherLook(u32 weather)
{
    if (IsSnowboundMap())
        return LOOK_SNOW;
    switch (weather)
    {
    case WEATHER_SNOW:
        return LOOK_SNOW;
    case WEATHER_RAIN:
    case WEATHER_RAIN_THUNDERSTORM:
    case WEATHER_DOWNPOUR:
    case WEATHER_ABNORMAL:
        return LOOK_WET;
    case WEATHER_SANDSTORM:
        return LOOK_DUSTY;
    case WEATHER_DROUGHT:
        return LOOK_PARCHED;
    }
    return LOOK_PLAIN;
}

static u32 Mix(u32 a, u32 b, u32 num, u32 den)
{
    u32 r = (GET_R(a) * (den - num) + GET_R(b) * num) / den;
    u32 g = (GET_G(a) * (den - num) + GET_G(b) * num) / den;
    u32 bl = (GET_B(a) * (den - num) + GET_B(b) * num) / den;
    return RGB(r, g, bl);
}

// Wet leaves: richer colour, a little darker.
static u32 Soak(u32 color)
{
    s32 r = GET_R(color), g = GET_G(color), b = GET_B(color);
    s32 luma = (r * 77 + g * 150 + b * 29) >> 8;
    r = luma + (r - luma) * 3 / 2;
    g = luma + (g - luma) * 3 / 2;
    b = luma + (b - luma) * 3 / 2;
    r = r * 13 / 16;
    g = g * 14 / 16;
    b = b * 14 / 16;
    return RGB(min(max(r, 0), 31), min(max(g, 0), 31), min(max(b, 0), 31));
}

static void GetLookColors(u32 look, u16 *out)
{
    u32 i, season = Seasons_Get();

    if (look == LOOK_SNOW)
    {
        CpuCopy16(sSnowColors, out, sizeof(sSnowColors));
        return;
    }
    if (season == SEASON_SUMMER)
    {
        const u16 *pal = gTileset_General.palettes[TREE_PAL];
        for (i = 0; i < 4; i++)
        {
            out[i] = pal[1 + i];
            out[4 + i] = pal[12 + i];
        }
    }
    else
    {
        CpuCopy16(sSeasonColors[season], out, sizeof(sSeasonColors[season]));
    }
    for (i = 0; i < LOOK_COLORS; i++)
    {
        switch (look)
        {
        case LOOK_WET:
            out[i] = Soak(out[i]);
            break;
        case LOOK_DUSTY:
            out[i] = Mix(out[i], RGB2GBA(222, 197, 140), 3, 8);
            break;
        case LOOK_PARCHED:
            out[i] = Mix(out[i], RGB2GBA(230, 205, 115), i < 4 ? 1 : 3, i < 4 ? 4 : 5);
            break;
        }
    }
}

static u32 CurrentMapId(void)
{
    return (gSaveBlock1Ptr->location.mapGroup << 8) | gSaveBlock1Ptr->location.mapNum;
}

static void WriteShown(bool32 faded)
{
    u32 i, offset = BG_PLTT_ID(TREE_PAL);

    for (i = 0; i < 4; i++)
    {
        gPlttBufferUnfaded[offset + 1 + i] = sLook.shown[i];
        gPlttBufferUnfaded[offset + 12 + i] = sLook.shown[4 + i];
        if (faded)
        {
            gPlttBufferFaded[offset + 1 + i] = sLook.shown[i];
            gPlttBufferFaded[offset + 12 + i] = sLook.shown[4 + i];
        }
    }
}

// After the primary tileset's palettes are loaded (fieldmap.c). On a new map
// the look follows the map's weather at once; coming back from a menu keeps
// the colours as they were.
void Seasons_TintPrimaryPalettes(bool32 skipFaded)
{
    if (!IsSeasonalMap())
    {
        sLook.valid = FALSE;
        return;
    }
    if (!sLook.valid || sLook.map != CurrentMapId())
    {
        sLook.look = WeatherLook(GetSavedWeather());
        GetLookColors(sLook.look, sLook.target);
        CpuCopy16(sLook.target, sLook.shown, sizeof(sLook.shown));
        sLook.step = BLEND_STEPS;
        sLook.map = CurrentMapId();
        sLook.valid = TRUE;
    }
    WriteShown(!skipFaded);
}

// Brings the faded palette up to date once the screen isn't fading and the
// weather isn't changing the palettes itself (it reads the unfaded ones).
static void RefreshFaded(void)
{
    switch (GetCurrentWeather())
    {
    case WEATHER_FOG_HORIZONTAL:
    case WEATHER_FOG_DIAGONAL:
        sLook.fadedStale = FALSE; // the fog blend redoes them
        return;
    }
    if (gPaletteFade.active || gWeatherPtr->palProcessingState != WEATHER_PAL_STATE_IDLE)
        return;
    ApplyWeatherColorMapToPals(TREE_PAL, 1);
    sLook.fadedStale = FALSE;
}

// Each frame: when the weather on the map changes, blend to its look.
static void UpdateLook(void)
{
    u16 target[LOOK_COLORS];
    u32 i, look;

    if (!sLook.valid || sLook.map != CurrentMapId() || !IsSeasonalMap())
        return;
    // The weather the map is turning to (the old one may take a while to
    // die down: the last snowflakes fall for up to a minute).
    look = WeatherLook(gWeatherPtr->nextWeather);
    GetLookColors(look, target);
    for (i = 0; i < LOOK_COLORS; i++)
    {
        if (target[i] != sLook.target[i])
            break;
    }
    if (i != LOOK_COLORS)
    {
        CpuCopy16(sLook.shown, sLook.from, sizeof(sLook.from));
        CpuCopy16(target, sLook.target, sizeof(sLook.target));
        sLook.step = 0;
        sLook.timer = 0;
        if (look == LOOK_SNOW)
            sLook.delay = DELAY_SNOW;
        else if (sLook.look == LOOK_SNOW)
            sLook.delay = DELAY_THAW;
        else
            sLook.delay = DELAY_OTHER;
        sLook.look = look;
    }
    if (sLook.step < BLEND_STEPS && ++sLook.timer >= sLook.delay)
    {
        sLook.timer = 0;
        sLook.step++;
        for (i = 0; i < LOOK_COLORS; i++)
            sLook.shown[i] = Mix(sLook.from[i], sLook.target[i], sLook.step, BLEND_STEPS);
        WriteShown(FALSE);
        sLook.fadedStale = TRUE;
    }
    if (sLook.fadedStale)
        RefreshFaded();
}

// Maps with clear skies get light snow in winter; story and special
// weather (ash, sand, fog, rain fronts) stays.
static bool32 ShouldSnow(void)
{
    if (Seasons_Get() != SEASON_WINTER || !IsMapTypeOutdoors(gMapHeader.mapType))
        return FALSE;
    switch (GetSavedWeather())
    {
    case WEATHER_NONE:
    case WEATHER_SUNNY:
    case WEATHER_SUNNY_CLOUDS:
        return TRUE;
    }
    return FALSE;
}

// Deerling and Sawsbuck in the party take the season's form.
static void UpdateSeasonForms(void)
{
    static const u16 sDeerling[SEASON_COUNT] = {SPECIES_DEERLING_SPRING, SPECIES_DEERLING_SUMMER, SPECIES_DEERLING_AUTUMN, SPECIES_DEERLING_WINTER};
    static const u16 sSawsbuck[SEASON_COUNT] = {SPECIES_SAWSBUCK_SPRING, SPECIES_SAWSBUCK_SUMMER, SPECIES_SAWSBUCK_AUTUMN, SPECIES_SAWSBUCK_WINTER};
    u32 season = Seasons_Get();
    u32 i, j;

    for (i = 0; i < PARTY_SIZE; i++)
    {
        struct Pokemon *mon = &gParties[B_TRAINER_PLAYER][i];
        u16 species = GetMonData(mon, MON_DATA_SPECIES);
        for (j = 0; j < SEASON_COUNT; j++)
        {
            u16 target = SPECIES_NONE;
            if (species == sDeerling[j])
                target = sDeerling[season];
            else if (species == sSawsbuck[j])
                target = sSawsbuck[season];
            if (target != SPECIES_NONE && target != species)
            {
                SetMonData(mon, MON_DATA_SPECIES, &target);
                CalculateMonStats(mon);
            }
        }
    }
}

void Seasons_OnMapTransition(void)
{
    u32 season = Seasons_Get();

    sLook.valid = FALSE; // a new map (even the same one again) starts in its weather

    if (ShouldSnow())
        SetSavedWeather(WEATHER_SNOW);
    if (!IsMapTypeOutdoors(gMapHeader.mapType))
        return;
    // The first time the player steps outside in a new season.
    if (gSaveBlock3Ptr->life.season != season + 1)
    {
        if (gSaveBlock3Ptr->life.season != 0)
            sToastDelay = 150; // after the map name pop-up
        gSaveBlock3Ptr->life.season = season + 1;
        UpdateSeasonForms();
    }
}

// Keeps the winter snow when the hourly weather update clears the sky, and
// shows the new season's notice.
void Seasons_Update(void)
{
    UpdateLook();
    if (sToastDelay != 0 && --sToastDelay == 0)
        World_ShowToast(sSeasons[Seasons_Get()].name, sSeasons[Seasons_Get()].toast);
    if (gMain.vblankCounter1 % 64 == 32 && ShouldSnow())
    {
        SetSavedWeather(WEATHER_SNOW);
        SetNextWeather(WEATHER_SNOW);
    }
}

enum Species Seasons_ModifyWildSpecies(enum Species species, u8 level)
{
    const struct SeasonMon *mons, *mon;
    u32 count, roll;
    enum Species visitor;

    if (!IsMapTypeOutdoors(gMapHeader.mapType) || Random() % 100 >= SEASON_SWAP_PERCENT)
        return species;
    mons = sSeasons[Seasons_Get()].mons;
    count = sSeasons[Seasons_Get()].count;
    roll = Random() % 10;
    if (roll == 0)
        mon = &mons[count - 2 + (Random() & 1)];
    else
        mon = &mons[Random() % (count - 2)];
    visitor = (mon->level != 0 && level >= mon->level) ? mon->species[1] : mon->species[0];
    // Only where it has a home (src/habitat.c).
    if (!Habitat_VisitorFits(visitor))
        return species;
    return visitor;
}
