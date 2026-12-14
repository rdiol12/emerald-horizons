#include "global.h"
#include "battle.h"
#include "battle_setup.h"
#include "battle_util.h"
#include "caps.h"
#include "data.h"
#include "event_data.h"
#include "event_object_lock.h"
#include "event_object_movement.h"
#include "event_scripts.h"
#include "field_combat.h"
#include "field_control_avatar.h"
#include "field_camera.h"
#include "field_effect.h"
#include "field_message_box.h"
#include "field_player_avatar.h"
#include "fieldmap.h"
#include "item.h"
#include "main.h"
#include "menu.h"
#include "money.h"
#include "move.h"
#include "overworld.h"
#include "palette.h"
#include "party_menu.h"
#include "pokeball.h"
#include "pokedex.h"
#include "pokemon.h"
#include "random.h"
#include "roamer.h"
#include "script.h"
#include "script_pokemon_util.h"
#include "sound.h"
#include "string_util.h"
#include "task.h"
#include "text.h"
#include "wild_encounter_ow.h"
#include "window.h"
#include "constants/battle.h"
#include "constants/event_objects.h"
#include "constants/field_effects.h"
#include "constants/items.h"
#include "constants/moves.h"
#include "constants/songs.h"
#include "constants/sound.h"
#include "constants/trainer_types.h"
#include "constants/trainers.h"

// Real-time combat on the overworld (docs/field_combat.md).
//
// Pokémon fight Pokémon, on the map, while the game keeps running. When a
// fight starts the trainer stays where they are and their Pokémon steps out:
// the D-pad now moves the Pokémon, not the trainer. The opponent's Pokémon
// chases it and winds up its attacks, so they can be dodged; hits knock the
// target back. The original single-battle rules hold: one Pokémon out per
// side, up to six in a party, switching costs time, a fainted Pokémon can't
// come back, nobody runs from a trainer, and experience is split between the
// Pokémon that fought. Battles that a script started (trainers, legendaries,
// the starter) hand the script back when the fight is over, as the battle
// screen did.

#define LOCALID_FIELD_COMBAT_MON  230 // the opponent's Pokémon this file put on the map (241+ are taken)
#define LOCALID_FIELD_COMBAT_ALLY 231 // the player's Pokémon while it fights

#define RANGE_CONTACT    1  // tiles (Manhattan) for contact moves
#define RANGE_RANGED     4  // and for the rest
// How far the player's Pokémon may get ahead of its trainer (who follows
// it): it stays on screen, clear of the HUD in the bottom left.
#define LEASH_X          7
#define LEASH_UP         4
#define LEASH_DOWN       3
#define TRAINER_FOLLOW   5  // the trainer walks the path their Pokémon took, this many steps behind
#define TRAIL_SIZE       16
#define FLICKER_FRAMES   16
#define MESSAGE_FRAMES   90
#define END_FRAMES       60
#define HUD_REDRAW       4
#define WINDUP_FRAMES    22 // the opponent's attack lands this long after it rears up: time to dodge
#define STUN_FRAMES      12 // after a hit, before the target can act again
#define SHAKE_FRAMES     10
#define SWITCH_COOLDOWN  40

// Cooldowns in frames, before speed.
#define PLAYER_COOLDOWN_BASE 24
#define ENEMY_COOLDOWN_BASE  48
#define ENEMY_FIRST_ATTACK   45
#define STRUGGLE_POWER       40

struct FieldCombatPrivate
{
    struct ScriptContext script; // the script that started the fight, to give back
    u8 hasScript:1;
    u8 spawnedEnemy:1;  // remove the enemy object at the end
    u8 roamer:1;
    u8 firstBattle:1;
    u8 trainerHasB:1;   // two trainers: B's party after A's
    u8 hidFollower:1;   // the following Pokémon is hidden while the fight is on
    u8 picking:1;       // the switch menu is open
    u8 mustPick:1;      // ... because the Pokémon out fainted
    u8 enemySide;       // B_TRAINER_OPPONENT_A or _B
    u8 enemyLocalId;
    u8 enemyFlicker;
    u8 playerFlicker;
    u8 hudWindowId;
    u8 enemyTrainerType; // a wild Pokémon from the map: what it was before the fight
    u8 pickSlot;
    u8 participants;    // party slots that fought the current opponent
    u8 runAttempts;
    u8 enemyWindup;     // frames until the opponent's attack lands
    u8 enemyStun;
    u8 allyStun;
    u8 shakeTimer;
    u8 enemyKnock;      // DIR_* to push the opponent back, once it is free
    u8 allyKnock;
    u16 enemyMove;      // the move it is winding up
    u16 shownEnemyHp;   // the HP bars drain toward the real HP
    u16 shownPlayerHp;
    u16 playerCooldown;
    u16 enemyCooldown;
    u16 messageTimer;
    u16 endTimer;
    u16 hudTimer;
    u16 trainerObjectEventId;
    struct Coords16 trail[TRAIL_SIZE]; // where the player's Pokémon walked, newest at trailHead
    u8 trailHead;
    u8 trailLen;
    u8 message[48];
};

EWRAM_DATA struct FieldCombatInfo gFieldCombat = {0};
static EWRAM_DATA struct FieldCombatPrivate sCombat = {0};

static const struct WindowTemplate sHudWindowTemplate =
{
    .bg = 0,
    .tilemapLeft = 1,
    .tilemapTop = 14, // bottom left: the map name and season banners use the top
    .width = 16,
    .height = 5,
    .paletteNum = 15,
    .baseBlock = 0x2C0 - 16 * 5,
};

static void EndCombat(u8 outcome);
static void CloseHud(void);
static void PickEnemyMove(void);

// --- Pokémon -------------------------------------------------------------

static bool32 IsLiveMon(struct Pokemon *mon)
{
    return GetMonData(mon, MON_DATA_SPECIES) != SPECIES_NONE && !GetMonData(mon, MON_DATA_IS_EGG)
        && GetMonData(mon, MON_DATA_HP) != 0;
}

// The player's Pokémon that is out (or was, if it just fainted).
static struct Pokemon *CurMon(void)
{
    return &gParties[B_TRAINER_PLAYER][gFieldCombat.playerSlot];
}

// The Pokémon out, if it can fight.
static struct Pokemon *PlayerMon(void)
{
    struct Pokemon *mon = CurMon();
    return IsLiveMon(mon) ? mon : NULL;
}

static s32 FirstLiveSlot(void)
{
    u32 i;
    for (i = 0; i < PARTY_SIZE; i++)
    {
        if (IsLiveMon(&gParties[B_TRAINER_PLAYER][i]))
            return i;
    }
    return -1;
}


static struct Pokemon *EnemyMon(void)
{
    return &gParties[sCombat.enemySide][gFieldCombat.enemyPartyIndex];
}

static bool32 IsDamagingMove(enum Move move)
{
    return move != MOVE_NONE && move < MOVES_COUNT && GetMovePower(move) != 0
        && GetMoveCategory(move) != DAMAGE_CATEGORY_STATUS;
}

// The move in slot `slot`, or the next damaging one after it. MOVE_NONE:
// it knows none, and attacks with a typeless 40-power hit.
static enum Move GetUsableMove(struct Pokemon *mon, u32 slot)
{
    u32 i;
    for (i = 0; i < MAX_MON_MOVES; i++)
    {
        enum Move move = GetMonData(mon, MON_DATA_MOVE1 + (slot + i) % MAX_MON_MOVES);
        if (IsDamagingMove(move))
            return move;
    }
    return MOVE_NONE;
}

static u32 MoveSlotOf(struct Pokemon *mon, enum Move move)
{
    u32 i;
    for (i = 0; i < MAX_MON_MOVES; i++)
    {
        if (GetMonData(mon, MON_DATA_MOVE1 + i) == move)
            return i;
    }
    return 0;
}

static enum Move RandomEnemyMove(struct Pokemon *mon)
{
    return GetUsableMove(mon, Random() % MAX_MON_MOVES);
}

static u32 MoveRange(enum Move move)
{
    if (move == MOVE_NONE || MoveMakesContact(move))
        return RANGE_CONTACT;
    return RANGE_RANGED;
}

// Faster Pokémon attack more often: 0.65x the cooldown at speed 200+,
// 1.25x at speed 1.
static u32 Cooldown(u32 base, struct Pokemon *mon, enum Move move)
{
    u32 speed = min(GetMonData(mon, MON_DATA_SPEED), 200);
    u32 power = move == MOVE_NONE ? STRUGGLE_POWER : GetMovePower(move);
    u32 frames = base + min(power, 150) / 4;
    return frames * (125 - speed * 60 / 200) / 100;
}

// The usual damage formula with STAB, type effectiveness and the 85-100%
// roll. *effectiveness gets the type multiplier (UQ_4_12).
static u32 CalcDamage(struct Pokemon *attacker, struct Pokemon *defender, enum Move move, uq4_12_t *effectiveness)
{
    enum Species atkSpecies = GetMonData(attacker, MON_DATA_SPECIES);
    enum Species defSpecies = GetMonData(defender, MON_DATA_SPECIES);
    u32 level = GetMonData(attacker, MON_DATA_LEVEL);
    u32 power = STRUGGLE_POWER;
    enum Type type = TYPE_MYSTERY;
    bool32 special = FALSE;
    u32 atk, def, damage;
    uq4_12_t modifier = UQ_4_12(1.0);

    if (move != MOVE_NONE)
    {
        power = GetMovePower(move);
        type = GetMoveType(move);
        special = GetMoveCategory(move) == DAMAGE_CATEGORY_SPECIAL;
    }
    atk = GetMonData(attacker, special ? MON_DATA_SPATK : MON_DATA_ATK);
    def = GetMonData(defender, special ? MON_DATA_SPDEF : MON_DATA_DEF);
    if (def == 0)
        def = 1;

    damage = ((2 * level / 5 + 2) * power * atk / def) / 50 + 2;

    if (type != TYPE_MYSTERY)
    {
        enum Type defType1 = gSpeciesInfo[defSpecies].types[0];
        enum Type defType2 = gSpeciesInfo[defSpecies].types[1];
        if (type == gSpeciesInfo[atkSpecies].types[0] || type == gSpeciesInfo[atkSpecies].types[1])
            damage = damage * 3 / 2;
        modifier = GetTypeModifier(type, defType1);
        if (defType2 != defType1)
            modifier = uq4_12_multiply(modifier, GetTypeModifier(type, defType2));
    }
    *effectiveness = modifier;
    if (modifier == UQ_4_12(0.0))
        return 0;
    damage = (damage * modifier) >> 12;
    damage = damage * (85 + Random() % 16) / 100;
    return max(damage, 1);
}

static bool32 RollAccuracy(enum Move move)
{
    u32 accuracy = move == MOVE_NONE ? 100 : GetMoveAccuracy(move);
    return accuracy == 0 || Random() % 100 < accuracy;
}

// --- Messages and the HUD --------------------------------------------------

static void SetMessage(const u8 *text)
{
    StringCopyN(sCombat.message, text, sizeof(sCombat.message) - 1);
    sCombat.message[sizeof(sCombat.message) - 1] = EOS;
    sCombat.messageTimer = MESSAGE_FRAMES;
}

static void BufferMonName(u8 *dest, struct Pokemon *mon, bool32 enemy)
{
    if (enemy)
    {
        StringCopy(dest, GetSpeciesName(GetMonData(mon, MON_DATA_SPECIES)));
        return;
    }
    GetMonNickname(mon, dest);
}

// "NAME: MOVE" and how effective it was.
static void SetAttackMessage(struct Pokemon *attacker, bool32 enemy, enum Move move, bool32 hit, uq4_12_t effectiveness)
{
    u8 text[64];

    text[0] = EOS;
    if (enemy)
        StringCopy(text, COMPOUND_STRING("Foe "));
    BufferMonName(text + StringLength(text), attacker, enemy);
    StringAppend(text, COMPOUND_STRING(": "));
    StringAppend(text, move == MOVE_NONE ? COMPOUND_STRING("TACKLE") : GetMoveName(move));
    if (!hit)
        StringAppend(text, COMPOUND_STRING(" missed"));
    else if (effectiveness == UQ_4_12(0.0))
        StringAppend(text, COMPOUND_STRING(", no effect"));
    else if (effectiveness > UQ_4_12(1.0))
        StringAppend(text, COMPOUND_STRING(", super!"));
    else if (effectiveness < UQ_4_12(1.0))
        StringAppend(text, COMPOUND_STRING(", weak"));
    SetMessage(text);
}

static void DrawHpBar(u8 windowId, u32 x, u32 y, u32 hp, u32 maxHp)
{
    u32 width = 40;
    u32 filled = maxHp ? hp * width / maxHp : 0;
    u8 color;

    if (hp != 0 && filled == 0)
        filled = 1;
    if (filled * 2 > width)
        color = 6; // green
    else if (filled * 5 > width)
        color = 5; // orange
    else
        color = 4; // red
    FillWindowPixelRect(windowId, PIXEL_FILL(2), x, y, width + 2, 4);
    FillWindowPixelRect(windowId, PIXEL_FILL(3), x + 1, y + 1, width, 2);
    if (filled)
        FillWindowPixelRect(windowId, PIXEL_FILL(color), x + 1, y + 1, filled, 2);
}

// The party line the battle screen shows: one dot per Pokémon, green if it
// can fight, red if it fainted, gray for an empty slot.
static void DrawPartyDots(u8 windowId, u32 x, u32 y, u32 side)
{
    u32 i;
    for (i = 0; i < PARTY_SIZE; i++)
    {
        struct Pokemon *mon = &gParties[side][i];
        u8 color = 3;
        if (GetMonData(mon, MON_DATA_SPECIES) != SPECIES_NONE && !GetMonData(mon, MON_DATA_IS_EGG))
            color = GetMonData(mon, MON_DATA_HP) != 0 ? 6 : 4;
        FillWindowPixelRect(windowId, PIXEL_FILL(color), x + i * 7, y, 4, 3);
    }
}

static u8 *AppendLevel(u8 *dest, struct Pokemon *mon)
{
    dest = StringAppend(dest, COMPOUND_STRING(" Lv"));
    dest = ConvertIntToDecimalStringN(dest, GetMonData(mon, MON_DATA_LEVEL), STR_CONV_MODE_LEFT_ALIGN, 3);
    return dest;
}

// Moves a shown HP value toward the real one, about a second for a full bar.
// TRUE while it is still moving.
static bool32 DrainHp(u16 *shown, u32 hp, u32 maxHp)
{
    u32 step = max(maxHp / 48, 1);
    if (*shown == hp)
        return FALSE;
    if (*shown > hp)
        *shown = *shown - hp > step ? *shown - step : hp;
    else
        *shown = hp - *shown > step ? *shown + step : hp;
    return TRUE;
}

static void UpdateHpBars(void)
{
    bool32 moving = DrainHp(&sCombat.shownEnemyHp, GetMonData(EnemyMon(), MON_DATA_HP), GetMonData(EnemyMon(), MON_DATA_MAX_HP));
    moving |= DrainHp(&sCombat.shownPlayerHp, GetMonData(CurMon(), MON_DATA_HP), GetMonData(CurMon(), MON_DATA_MAX_HP));
    if (moving && (sCombat.hudTimer & 1))
        sCombat.hudTimer = HUD_REDRAW - 1; // redraw next frame
}

static void DrawHud(void)
{
    u8 windowId = sCombat.hudWindowId;
    u8 text[48];
    struct Pokemon *enemy = EnemyMon();
    struct Pokemon *mon = CurMon();

    if (windowId == WINDOW_NONE)
        return;
    FillWindowPixelBuffer(windowId, PIXEL_FILL(1));

    // Line 1: the opponent, its party and its HP.
    BufferMonName(text, enemy, TRUE);
    AppendLevel(text, enemy);
    AddTextPrinterParameterized(windowId, FONT_SMALL, text, 2, 1, TEXT_SKIP_DRAW, NULL);
    if (gFieldCombat.kind == FIELD_COMBAT_TRAINER)
        DrawPartyDots(windowId, 82, 1, sCombat.enemySide);
    DrawHpBar(windowId, 82, 6, min(sCombat.shownEnemyHp, GetMonData(enemy, MON_DATA_MAX_HP)), GetMonData(enemy, MON_DATA_MAX_HP));

    // Line 2: the player's Pokémon, the party and its HP.
    BufferMonName(text, mon, FALSE);
    AppendLevel(text, mon);
    AddTextPrinterParameterized(windowId, FONT_SMALL, text, 2, 13, TEXT_SKIP_DRAW, NULL);
    DrawPartyDots(windowId, 82, 13, B_TRAINER_PLAYER);
    DrawHpBar(windowId, 82, 18, min(sCombat.shownPlayerHp, GetMonData(mon, MON_DATA_MAX_HP)), GetMonData(mon, MON_DATA_MAX_HP));

    // Line 3: the switch menu, the last message, or the controls.
    if (sCombat.picking)
    {
        struct Pokemon *pick = &gParties[B_TRAINER_PLAYER][sCombat.pickSlot];
        StringCopy(text, COMPOUND_STRING("Go? {LEFT_ARROW}"));
        BufferMonName(text + StringLength(text), pick, FALSE);
        AppendLevel(text, pick);
        StringAppend(text, COMPOUND_STRING("{RIGHT_ARROW} A:Go"));
        AddTextPrinterParameterized(windowId, FONT_SMALL, text, 2, 25, TEXT_SKIP_DRAW, NULL);
    }
    else if (sCombat.messageTimer != 0)
    {
        AddTextPrinterParameterized(windowId, FONT_SMALL, sCombat.message, 2, 25, TEXT_SKIP_DRAW, NULL);
    }
    else if (PlayerMon() != NULL && gFieldCombat.state == FIELD_COMBAT_STATE_ACTIVE)
    {
        enum Move move = GetUsableMove(mon, gFieldCombat.moveSlot);
        StringCopy(text, COMPOUND_STRING("A:"));
        StringAppend(text, move == MOVE_NONE ? COMPOUND_STRING("TACKLE") : GetMoveName(move));
        StringAppend(text, COMPOUND_STRING("  R:Swap"));
        AddTextPrinterParameterized(windowId, FONT_SMALL, text, 2, 25, TEXT_SKIP_DRAW, NULL);
    }
    PutWindowTilemap(windowId);
    CopyWindowToVram(windowId, COPYWIN_FULL);
}

static void OpenHud(void)
{
    if (sCombat.hudWindowId != WINDOW_NONE)
        return;
    sCombat.hudWindowId = AddWindow(&sHudWindowTemplate);
    if (sCombat.hudWindowId == WINDOW_NONE)
        return;
    DrawStdWindowFrame(sCombat.hudWindowId, FALSE);
    DrawHud();
}

static void CloseHud(void)
{
    if (sCombat.hudWindowId == WINDOW_NONE)
        return;
    ClearStdWindowAndFrameToTransparent(sCombat.hudWindowId, FALSE);
    ClearWindowTilemap(sCombat.hudWindowId);
    RemoveWindow(sCombat.hudWindowId);
    ScheduleBgCopyTilemapToVram(0);
    sCombat.hudWindowId = WINDOW_NONE;
}

// --- The two Pokémon on the map --------------------------------------------

static struct ObjectEvent *EnemyObject(void)
{
    struct ObjectEvent *obj;
    if (gFieldCombat.enemyObjectEventId >= OBJECT_EVENTS_COUNT)
        return NULL;
    obj = &gObjectEvents[gFieldCombat.enemyObjectEventId];
    if (!obj->active || obj->localId != sCombat.enemyLocalId)
        return NULL;
    return obj;
}

static struct ObjectEvent *AllyObject(void)
{
    struct ObjectEvent *obj;
    if (gFieldCombat.allyObjectEventId >= OBJECT_EVENTS_COUNT)
        return NULL;
    obj = &gObjectEvents[gFieldCombat.allyObjectEventId];
    if (!obj->active || obj->localId != LOCALID_FIELD_COMBAT_ALLY)
        return NULL;
    return obj;
}

static s32 Distance(struct ObjectEvent *a, struct ObjectEvent *b)
{
    return abs(a->currentCoords.x - b->currentCoords.x) + abs(a->currentCoords.y - b->currentCoords.y);
}

static bool32 IsFreeTile(s16 x, s16 y, u8 elevation)
{
    struct ObjectEvent *player = &gObjectEvents[gPlayerAvatar.objectEventId];
    if (MapGridGetCollisionAt(x, y) != 0)
        return FALSE;
    if (x == player->currentCoords.x && y == player->currentCoords.y)
        return FALSE;
    if (GetObjectEventIdByPosition(x, y, elevation) != OBJECT_EVENTS_COUNT)
        return FALSE;
    return MapGridGetElevationAt(x, y) == elevation || MapGridGetElevationAt(x, y) == 0 || elevation == 0;
}

// A free tile near (x, y), closest to the player first. FALSE: none within
// 2 tiles.
static bool32 FindSpawnTile(s16 x, s16 y, u8 elevation, s16 *outX, s16 *outY)
{
    static const s8 sOffsets[][2] = {
        {0, 0},
        {0, 1}, {0, -1}, {1, 0}, {-1, 0},
        {1, 1}, {-1, 1}, {1, -1}, {-1, -1},
        {0, 2}, {0, -2}, {2, 0}, {-2, 0},
    };
    struct ObjectEvent *player = &gObjectEvents[gPlayerAvatar.objectEventId];
    s32 best = -1, bestDist = 0x7FFF;
    u32 i;

    for (i = 0; i < ARRAY_COUNT(sOffsets); i++)
    {
        s16 tx = x + sOffsets[i][0], ty = y + sOffsets[i][1];
        s32 dist;
        if (!IsFreeTile(tx, ty, elevation))
            continue;
        dist = abs(tx - player->currentCoords.x) + abs(ty - player->currentCoords.y);
        if (i == 0)
            dist = -1; // (x, y) itself, if it is free
        if (dist < bestDist)
        {
            bestDist = dist;
            best = i;
        }
    }
    if (best < 0)
        return FALSE;
    *outX = x + sOffsets[best][0];
    *outY = y + sOffsets[best][1];
    return TRUE;
}

static u16 MonGraphicsId(struct Pokemon *mon)
{
    return GetGraphicsIdForMon(GetMonData(mon, MON_DATA_SPECIES), IsMonShiny(mon), GetMonGender(mon) == MON_FEMALE);
}

static u8 SpawnMonObject(struct Pokemon *mon, u8 localId, s16 x, s16 y, u8 elevation)
{
    u8 objId = GetObjectEventIdByLocalId(localId);
    if (objId < OBJECT_EVENTS_COUNT)
        RemoveObjectEvent(&gObjectEvents[objId]);
    objId = SpawnSpecialObjectEventParameterized(MonGraphicsId(mon), MOVEMENT_TYPE_FACE_DOWN, localId, x, y, elevation);
    if (objId < OBJECT_EVENTS_COUNT)
        gObjectEvents[objId].disableCoveringGroundEffects = TRUE;
    return objId;
}

// Puts the current opponent Pokémon on the map near (x, y).
static bool32 SpawnEnemyNear(s16 x, s16 y, u8 elevation)
{
    struct Pokemon *mon = EnemyMon();
    s16 sx, sy;
    u8 objId;

    if (!FindSpawnTile(x, y, elevation, &sx, &sy))
    {
        sx = x;
        sy = y;
    }
    objId = SpawnMonObject(mon, LOCALID_FIELD_COMBAT_MON, sx, sy, elevation);
    if (objId >= OBJECT_EVENTS_COUNT)
        return FALSE;
    gFieldCombat.enemyObjectEventId = objId;
    sCombat.enemyLocalId = LOCALID_FIELD_COMBAT_MON;
    sCombat.spawnedEnemy = TRUE;
    sCombat.participants = 0;
    sCombat.enemyWindup = 0;
    sCombat.enemyKnock = DIR_NONE;
    sCombat.shownEnemyHp = GetMonData(mon, MON_DATA_HP);
    PlayCry_Normal(GetMonData(mon, MON_DATA_SPECIES), 0);
    return TRUE;
}

// Sends the Pokémon in party slot `slot` out at (x, y).
static bool32 SendOutAt(u32 slot, s16 x, s16 y, u8 elevation, enum Direction facing)
{
    struct Pokemon *mon = &gParties[B_TRAINER_PLAYER][slot];
    u8 objId = SpawnMonObject(mon, LOCALID_FIELD_COMBAT_ALLY, x, y, elevation);
    if (objId >= OBJECT_EVENTS_COUNT)
        return FALSE;
    gFieldCombat.allyObjectEventId = objId;
    gFieldCombat.playerSlot = slot;
    gFieldCombat.moveSlot = 0;
    sCombat.participants |= 1 << slot;
    sCombat.allyStun = 0;
    sCombat.allyKnock = DIR_NONE;
    sCombat.shownPlayerHp = GetMonData(mon, MON_DATA_HP);
    if (facing != DIR_NONE)
        ObjectEventSetHeldMovement(&gObjectEvents[objId], GetFaceDirectionMovementAction(facing));
    PlaySE(SE_BALL_OPEN);
    PlayCry_Normal(GetMonData(mon, MON_DATA_SPECIES), 0);
    return TRUE;
}

static void RemoveAlly(void)
{
    struct ObjectEvent *obj = AllyObject();
    if (obj != NULL)
        RemoveObjectEvent(obj);
    gFieldCombat.allyObjectEventId = OBJECT_EVENTS_COUNT;
}

static enum Direction DirectionToward(s16 fromX, s16 fromY, s16 toX, s16 toY, bool32 secondary)
{
    s16 dx = toX - fromX, dy = toY - fromY;
    bool32 horizontal = abs(dx) >= abs(dy);
    if (secondary)
        horizontal = !horizontal;
    if (horizontal)
        return dx < 0 ? DIR_WEST : (dx > 0 ? DIR_EAST : DIR_NONE);
    return dy < 0 ? DIR_NORTH : (dy > 0 ? DIR_SOUTH : DIR_NONE);
}

static bool32 IsObjectFree(struct ObjectEvent *obj)
{
    if (ObjectEventIsHeldMovementActive(obj) && !ObjectEventClearHeldMovementIfFinished(obj))
        return FALSE;
    return TRUE;
}

static void FaceToward(struct ObjectEvent *obj, struct ObjectEvent *target)
{
    enum Direction dir = DirectionToward(obj->currentCoords.x, obj->currentCoords.y,
                                         target->currentCoords.x, target->currentCoords.y, FALSE);
    if (dir != DIR_NONE && obj->facingDirection != dir && IsObjectFree(obj))
        ObjectEventSetHeldMovement(obj, GetFaceDirectionMovementAction(dir));
}

static bool32 WithinLeash(s16 x, s16 y)
{
    struct ObjectEvent *player = &gObjectEvents[gPlayerAvatar.objectEventId];
    s16 dx = x - player->currentCoords.x, dy = y - player->currentCoords.y;
    return abs(dx) <= LEASH_X && dy >= -LEASH_UP && dy <= LEASH_DOWN;
}

static bool32 IsWalkable(s16 x, s16 y, u8 elevation);

// The hidden following Pokémon (it trails the player during a fight) is
// walked through.
static bool32 IsHiddenFollowerAt(s16 x, s16 y)
{
    struct ObjectEvent *follower = GetFollowerObject();
    if (follower == NULL || !sCombat.hidFollower)
        return FALSE;
    return (follower->currentCoords.x == x && follower->currentCoords.y == y)
        || (follower->previousCoords.x == x && follower->previousCoords.y == y);
}

static bool32 CanWalk(struct ObjectEvent *obj, enum Direction dir)
{
    u32 collision = GetCollisionInDirection(obj, dir);
    s16 x = obj->currentCoords.x, y = obj->currentCoords.y;
    u32 i;

    if (collision == COLLISION_NONE)
        return TRUE;
    if (collision != COLLISION_OBJECT_EVENT)
        return FALSE;
    MoveCoords(dir, &x, &y);
    if (!IsHiddenFollowerAt(x, y))
        return FALSE;
    // Only if nothing else is there.
    for (i = 0; i < OBJECT_EVENTS_COUNT; i++)
    {
        struct ObjectEvent *other = &gObjectEvents[i];
        if (other->active && other != obj && other->localId != OBJ_EVENT_ID_FOLLOWER
         && ((other->currentCoords.x == x && other->currentCoords.y == y) || (other->previousCoords.x == x && other->previousCoords.y == y)))
            return FALSE;
    }
    return TRUE;
}

// Pokémon hop down ledges the way the player does.
static bool32 CanHopLedge(struct ObjectEvent *obj, enum Direction dir, s16 *landX, s16 *landY)
{
    s16 x = obj->currentCoords.x, y = obj->currentCoords.y;
    if (dir == DIR_NONE)
        return FALSE;
    MoveCoords(dir, &x, &y);
    if (GetLedgeJumpDirection(x, y, dir) == DIR_NONE)
        return FALSE;
    MoveCoords(dir, &x, &y);
    *landX = x;
    *landY = y;
    return IsWalkable(x, y, obj->currentElevation) && GetObjectEventIdByPosition(x, y, obj->currentElevation) == OBJECT_EVENTS_COUNT;
}

static bool32 TryStep(struct ObjectEvent *obj, enum Direction dir, bool32 fast)
{
    s16 x, y;
    if (dir == DIR_NONE)
        return FALSE;
    if (CanWalk(obj, dir))
    {
        ObjectEventSetHeldMovement(obj, fast ? GetWalkFastMovementAction(dir) : GetWalkNormalMovementAction(dir));
        return TRUE;
    }
    if (CanHopLedge(obj, dir, &x, &y))
    {
        ObjectEventSetHeldMovement(obj, GetJump2MovementAction(dir));
        return TRUE;
    }
    return FALSE;
}

// Pathfinding: a breadth-first search over the tiles around the player, so a
// Pokémon walks around trees, ledges and the trainer instead of getting
// stuck. Only the map and the player block it; other Pokémon step aside.
#define PATH_HALF_W 9
#define PATH_HALF_H 7
#define PATH_W      (PATH_HALF_W * 2 + 1)
#define PATH_H      (PATH_HALF_H * 2 + 1)

static EWRAM_DATA u8 sPathFirstDir[PATH_W * PATH_H] = {0}; // DIR_* of the first step there; 0: not reached
static EWRAM_DATA u16 sPathQueue[PATH_W * PATH_H] = {0};

static bool32 IsWalkable(s16 x, s16 y, u8 elevation)
{
    struct ObjectEvent *player = &gObjectEvents[gPlayerAvatar.objectEventId];
    if (MapGridGetCollisionAt(x, y) != 0)
        return FALSE;
    if (x == player->currentCoords.x && y == player->currentCoords.y)
        return FALSE;
    return !IsElevationMismatchAt(elevation, x, y);
}

// Can `obj` step from (x, y) to the next tile in `dir`, as the map goes (one-
// way tiles included)? Other objects aren't checked.
static bool32 CanStepFrom(struct ObjectEvent *obj, s16 x, s16 y, enum Direction dir)
{
    u8 saved = obj->currentMetatileBehavior;
    bool32 blocked;
    s16 nx = x, ny = y;
    MoveCoords(dir, &nx, &ny);
    if (!IsWalkable(nx, ny, obj->currentElevation))
        return FALSE;
    obj->currentMetatileBehavior = MapGridGetMetatileBehaviorAt(x, y);
    blocked = IsMetatileDirectionallyImpassable(obj, nx, ny, dir);
    obj->currentMetatileBehavior = saved;
    return !blocked;
}

// The first step from `obj` on a shortest path to `target`. DIR_NONE: no path.
static enum Direction FindPathStepTo(struct ObjectEvent *obj, s16 goalX, s16 goalY, struct ObjectEvent *target)
{
    static const s8 sDirs[4][2] = {{0, 1}, {0, -1}, {-1, 0}, {1, 0}}; // DIR_SOUTH, NORTH, WEST, EAST
    struct ObjectEvent *player = &gObjectEvents[gPlayerAvatar.objectEventId];
    s16 left = player->currentCoords.x - PATH_HALF_W, top = player->currentCoords.y - PATH_HALF_H;
    s32 sx = obj->currentCoords.x - left, sy = obj->currentCoords.y - top;
    s32 tx = goalX - left, ty = goalY - top;
    u32 head = 0, tail = 0;

    if (sx < 0 || sx >= PATH_W || sy < 0 || sy >= PATH_H || tx < 0 || tx >= PATH_W || ty < 0 || ty >= PATH_H)
        return DIR_NONE;
    memset(sPathFirstDir, 0, sizeof(sPathFirstDir));
    // Other objects (people, signs) block; they're marked as already seen.
    for (head = 0; head < OBJECT_EVENTS_COUNT; head++)
    {
        struct ObjectEvent *other = &gObjectEvents[head];
        s32 ox = other->currentCoords.x - left, oy = other->currentCoords.y - top;
        if (!other->active || other == obj || other == target || (other->localId == OBJ_EVENT_ID_FOLLOWER && sCombat.hidFollower) || ox < 0 || ox >= PATH_W || oy < 0 || oy >= PATH_H)
            continue;
        sPathFirstDir[oy * PATH_W + ox] = 0xFE;
    }
    head = 0;
    sPathFirstDir[sy * PATH_W + sx] = 0xFF;
    sPathQueue[tail++] = sy * PATH_W + sx;
    while (head < tail)
    {
        u32 cell = sPathQueue[head++], d;
        s32 cx = cell % PATH_W, cy = cell / PATH_W;
        for (d = 0; d < 4; d++)
        {
            s32 nx = cx + sDirs[d][0], ny = cy + sDirs[d][1];
            u32 next;
            u8 first;
            if (nx < 0 || nx >= PATH_W || ny < 0 || ny >= PATH_H)
                continue;
            next = ny * PATH_W + nx;
            if (sPathFirstDir[next] != 0)
                continue;
            first = cell == (u32)(sy * PATH_W + sx) ? DIR_SOUTH + d : sPathFirstDir[cell];
            if (nx == tx && ny == ty)
                return first;
            if (GetLedgeJumpDirection(left + nx, top + ny, DIR_SOUTH + d) != DIR_NONE)
            {
                // A ledge: it lands on the far side.
                nx += sDirs[d][0];
                ny += sDirs[d][1];
                if (nx < 0 || nx >= PATH_W || ny < 0 || ny >= PATH_H)
                    continue;
                next = ny * PATH_W + nx;
                if (sPathFirstDir[next] != 0)
                    continue;
                if (nx == tx && ny == ty)
                    return first;
            }
            if (nx - sDirs[d][0] == cx && ny - sDirs[d][1] == cy
             && !CanStepFrom(obj, left + cx, top + cy, DIR_SOUTH + d))
                continue;
            if (!IsWalkable(left + nx, top + ny, obj->currentElevation))
                continue;
            sPathFirstDir[next] = first;
            sPathQueue[tail++] = next;
        }
    }
    return DIR_NONE;
}

static enum Direction FindPathStep(struct ObjectEvent *obj, struct ObjectEvent *target)
{
    return FindPathStepTo(obj, target->currentCoords.x, target->currentCoords.y, target);
}

// In a one-tile path the trainer stands in the way: a Pokémon leaps over
// them.
static bool32 TryLeapOverPlayer(struct ObjectEvent *obj, struct ObjectEvent *target)
{
    struct ObjectEvent *player = &gObjectEvents[gPlayerAvatar.objectEventId];
    enum Direction dir = DirectionToward(obj->currentCoords.x, obj->currentCoords.y,
                                         target->currentCoords.x, target->currentCoords.y, FALSE);
    s16 x = obj->currentCoords.x, y = obj->currentCoords.y;

    if (dir == DIR_NONE)
        return FALSE;
    MoveCoords(dir, &x, &y);
    if (x != player->currentCoords.x || y != player->currentCoords.y)
        return FALSE;
    MoveCoords(dir, &x, &y);
    if (!IsWalkable(x, y, obj->currentElevation) || GetObjectEventIdByPosition(x, y, obj->currentElevation) != OBJECT_EVENTS_COUNT)
        return FALSE;
    ObjectEventSetHeldMovement(obj, GetJump2MovementAction(dir));
    return TRUE;
}

// Toward the target along the map, around what's in the way.
static void StepToward(struct ObjectEvent *obj, struct ObjectEvent *target, bool32 fast)
{
    enum Direction dir = FindPathStep(obj, target);

    if (TryStep(obj, dir, fast))
        return;
    if (TryLeapOverPlayer(obj, target))
        return;
    // No path (or another Pokémon in the way): the straight line.
    if (TryStep(obj, DirectionToward(obj->currentCoords.x, obj->currentCoords.y,
                                     target->currentCoords.x, target->currentCoords.y, FALSE), fast))
        return;
    if (TryStep(obj, DirectionToward(obj->currentCoords.x, obj->currentCoords.y,
                                     target->currentCoords.x, target->currentCoords.y, TRUE), fast))
        return;
    FaceToward(obj, target);
}

// A hit pushes the target one tile back, facing the attacker; it can't act
// until it lands. Done once the target is between steps.
static bool32 TryKnockback(struct ObjectEvent *obj, u8 *knock, bool32 leashed)
{
    enum Direction dir = *knock;
    s16 x, y;

    if (dir == DIR_NONE || !IsObjectFree(obj))
        return FALSE;
    *knock = DIR_NONE;
    x = obj->currentCoords.x;
    y = obj->currentCoords.y;
    MoveCoords(dir, &x, &y);
    if (!CanWalk(obj, dir) || (leashed && !WithinLeash(x, y)))
        return FALSE; // against a wall: it just takes the hit
    obj->facingDirectionLocked = TRUE;
    ObjectEventSetHeldMovement(obj, GetWalkFasterMovementAction(dir));
    return TRUE;
}

static void UnlockFacingWhenLanded(struct ObjectEvent *obj)
{
    if (obj != NULL && obj->facingDirectionLocked && IsObjectFree(obj))
        obj->facingDirectionLocked = FALSE;
}

// What a hit looks like on the map: a splash for Water moves, a puff of
// dust for the rest, and sparkles when it is super effective.
static void ShowHitEffect(struct ObjectEvent *target, enum Move move, uq4_12_t effectiveness)
{
    u8 priority = gSprites[target->spriteId].oam.priority;

    gFieldEffectArguments[0] = target->currentCoords.x;
    gFieldEffectArguments[1] = target->currentCoords.y;
    gFieldEffectArguments[2] = target->currentElevation;
    gFieldEffectArguments[3] = priority;
    FieldEffectStart(move != MOVE_NONE && GetMoveType(move) == TYPE_WATER ? FLDEFF_JUMP_BIG_SPLASH : FLDEFF_DUST);
    if (effectiveness > UQ_4_12(1.0))
    {
        gFieldEffectArguments[0] = target->currentCoords.x - MAP_OFFSET;
        gFieldEffectArguments[1] = target->currentCoords.y - MAP_OFFSET;
        gFieldEffectArguments[2] = priority;
        FieldEffectStart(FLDEFF_SPARKLE);
    }
}

// The "!" a trainer shows on spotting you: here, the opponent is about to hit.
static void ShowWindupIcon(struct ObjectEvent *obj)
{
    ObjectEventGetLocalIdAndMap(obj, &gFieldEffectArguments[0], &gFieldEffectArguments[1], &gFieldEffectArguments[2]);
    FieldEffectStart(FLDEFF_EXCLAMATION_MARK_ICON);
}

static void StartShake(void)
{
    if (sCombat.shakeTimer == 0)
        SetCameraPanningCallback(NULL);
    sCombat.shakeTimer = SHAKE_FRAMES;
}

static void UpdateShake(void)
{
    if (sCombat.shakeTimer == 0)
        return;
    if (--sCombat.shakeTimer == 0)
    {
        SetCameraPanning(0, 0);
        InstallCameraPanAheadCallback();
        return;
    }
    SetCameraPanning((sCombat.shakeTimer & 2) ? 2 : -2, 0);
}

static void UpdateFlicker(void)
{
    struct ObjectEvent *enemy = EnemyObject();
    struct ObjectEvent *ally = AllyObject();

    if (sCombat.enemyFlicker != 0)
    {
        sCombat.enemyFlicker--;
        if (enemy != NULL)
            enemy->invisible = (sCombat.enemyFlicker != 0 && (sCombat.enemyFlicker & 2));
    }
    if (sCombat.playerFlicker != 0)
    {
        sCombat.playerFlicker--;
        if (ally != NULL)
            ally->invisible = (sCombat.playerFlicker != 0 && (sCombat.playerFlicker & 2));
    }
}

// --- Fighting --------------------------------------------------------------

// Experience for beating `enemy` (Gen 5 style flat formula), split between
// the Pokémon that fought it, as the battle screen did; level ups and the
// moves learned on the way. TRUE if any of them leveled up.
static bool32 GiveExperience(struct Pokemon *enemy, bool32 trainer)
{
    enum Species species = GetMonData(enemy, MON_DATA_SPECIES);
    u32 exp = gSpeciesInfo[species].expYield * GetMonData(enemy, MON_DATA_LEVEL) / 7;
    u32 i, count = 0;
    bool32 leveled = FALSE;

    if (trainer)
        exp = exp * 3 / 2;
    for (i = 0; i < PARTY_SIZE; i++)
    {
        if ((sCombat.participants & (1 << i)) && IsLiveMon(&gParties[B_TRAINER_PLAYER][i]))
            count++;
    }
    if (count == 0)
        return FALSE;
    exp = max(exp / count, 1);

    for (i = 0; i < PARTY_SIZE; i++)
    {
        struct Pokemon *mon = &gParties[B_TRAINER_PLAYER][i];
        u32 total;
        if (!(sCombat.participants & (1 << i)) || !IsLiveMon(mon) || GetMonData(mon, MON_DATA_LEVEL) >= MAX_LEVEL)
            continue;
        total = GetMonData(mon, MON_DATA_EXP) + exp;
        SetMonData(mon, MON_DATA_EXP, &total);
        while (TryIncrementMonLevel(mon))
        {
            bool32 first = TRUE;
            leveled = TRUE;
            while (MonTryLearningNewMove(mon, first) != MOVE_NONE)
                first = FALSE;
        }
        CalculateMonStats(mon);
    }
    return leveled;
}

static void OnEnemyFainted(void)
{
    struct Pokemon *enemy = EnemyMon();
    struct ObjectEvent *obj = EnemyObject();
    u8 text[48];
    bool32 leveled;

    PlayCry_ByMode(GetMonData(enemy, MON_DATA_SPECIES), 0, CRY_MODE_FAINT);
    leveled = GiveExperience(enemy, gFieldCombat.kind == FIELD_COMBAT_TRAINER);
    if (obj != NULL)
        RemoveObjectEvent(obj);
    gFieldCombat.enemyObjectEventId = OBJECT_EVENTS_COUNT;

    if (gFieldCombat.kind == FIELD_COMBAT_TRAINER)
    {
        // The trainer's next Pokémon, or the next trainer's.
        u32 i;
        for (i = gFieldCombat.enemyPartyIndex + 1; i < PARTY_SIZE; i++)
        {
            if (IsLiveMon(&gParties[sCombat.enemySide][i]))
                break;
        }
        if (i >= PARTY_SIZE && sCombat.trainerHasB && sCombat.enemySide == B_TRAINER_OPPONENT_A)
        {
            sCombat.enemySide = B_TRAINER_OPPONENT_B;
            for (i = 0; i < PARTY_SIZE; i++)
            {
                if (IsLiveMon(&gParties[sCombat.enemySide][i]))
                    break;
            }
        }
        if (i < PARTY_SIZE)
        {
            struct ObjectEvent *trainer = sCombat.trainerObjectEventId < OBJECT_EVENTS_COUNT
                                        ? &gObjectEvents[sCombat.trainerObjectEventId] : &gObjectEvents[gPlayerAvatar.objectEventId];
            gFieldCombat.enemyPartyIndex = i;
            SpawnEnemyNear(trainer->currentCoords.x, trainer->currentCoords.y, trainer->currentElevation);
            sCombat.enemyCooldown = ENEMY_FIRST_ATTACK;
            if (PlayerMon() != NULL)
                sCombat.participants = 1 << gFieldCombat.playerSlot;
            StringCopy(text, COMPOUND_STRING("Sent out "));
            StringAppend(text, GetSpeciesName(GetMonData(EnemyMon(), MON_DATA_SPECIES)));
            StringAppend(text, leveled ? COMPOUND_STRING("! Lv up!") : COMPOUND_STRING("!"));
            SetMessage(text);
            return;
        }
    }

    StringCopy(text, GetSpeciesName(GetMonData(enemy, MON_DATA_SPECIES)));
    StringAppend(text, leveled ? COMPOUND_STRING(" fainted! Lv up!") : COMPOUND_STRING(" fainted!"));
    SetMessage(text);
    EndCombat(B_OUTCOME_WON);
}

// Opens the switch menu on the next healthy Pokémon after the one out.
static bool32 OpenPicker(bool32 forced)
{
    u32 i;
    for (i = 1; i <= PARTY_SIZE; i++)
    {
        u32 slot = (gFieldCombat.playerSlot + i) % PARTY_SIZE;
        if (slot != gFieldCombat.playerSlot && IsLiveMon(&gParties[B_TRAINER_PLAYER][slot]))
        {
            sCombat.picking = TRUE;
            sCombat.mustPick = forced;
            sCombat.pickSlot = slot;
            PlaySE(SE_SELECT);
            return TRUE;
        }
    }
    if (!forced)
        SetMessage(COMPOUND_STRING("No one else can fight!"));
    return FALSE;
}

static void MovePicker(s32 delta)
{
    u32 i, slot = sCombat.pickSlot;
    for (i = 0; i < PARTY_SIZE; i++)
    {
        slot = (slot + PARTY_SIZE + delta) % PARTY_SIZE;
        if (slot != gFieldCombat.playerSlot && IsLiveMon(&gParties[B_TRAINER_PLAYER][slot]))
        {
            sCombat.pickSlot = slot;
            PlaySE(SE_SELECT);
            return;
        }
    }
}

// "Come back! Go, NAME!": the new Pokémon takes the old one's place.
static void SwitchTo(u32 slot)
{
    struct ObjectEvent *old = AllyObject();
    struct ObjectEvent *player = &gObjectEvents[gPlayerAvatar.objectEventId];
    s16 x, y;
    u8 elevation = player->currentElevation;
    enum Direction facing = player->facingDirection;
    u8 text[48];

    if (old != NULL)
    {
        x = old->currentCoords.x;
        y = old->currentCoords.y;
        elevation = old->currentElevation;
        facing = old->facingDirection;
    }
    else
    {
        x = player->currentCoords.x;
        y = player->currentCoords.y;
        MoveCoords(player->facingDirection, &x, &y);
        if (!IsFreeTile(x, y, elevation) && !FindSpawnTile(x, y, elevation, &x, &y))
        {
            x = player->currentCoords.x;
            y = player->currentCoords.y;
        }
    }
    RemoveAlly();
    sCombat.picking = FALSE;
    sCombat.mustPick = FALSE;
    if (!SendOutAt(slot, x, y, elevation, facing))
        return;
    sCombat.playerCooldown = SWITCH_COOLDOWN;
    StringCopy(text, COMPOUND_STRING("Go, "));
    BufferMonName(text + StringLength(text), CurMon(), FALSE);
    StringAppend(text, COMPOUND_STRING("!"));
    SetMessage(text);
}

static void OnPlayerMonFainted(struct Pokemon *mon)
{
    u8 text[48];
    PlayCry_ByMode(GetMonData(mon, MON_DATA_SPECIES), 0, CRY_MODE_FAINT);
    RemoveAlly();
    sCombat.participants &= ~(1 << gFieldCombat.playerSlot);
    GetMonNickname(mon, text);
    if (FirstLiveSlot() < 0)
    {
        StringAppend(text, COMPOUND_STRING(" fainted..."));
        SetMessage(text);
        EndCombat(B_OUTCOME_LOST);
        return;
    }
    StringAppend(text, COMPOUND_STRING(" fainted!"));
    SetMessage(text);
    OpenPicker(TRUE); // the player picks who goes next, as on the battle screen
}

static void PlayHitSound(uq4_12_t effectiveness)
{
    if (effectiveness > UQ_4_12(1.0))
        PlaySE(SE_SUPER_EFFECTIVE);
    else if (effectiveness < UQ_4_12(1.0))
        PlaySE(SE_NOT_EFFECTIVE);
    else
        PlaySE(SE_EFFECTIVE);
}

// Damage, knockback, sounds. TRUE if the defender fainted.
static bool32 ApplyHit(struct Pokemon *attacker, struct Pokemon *defender, struct ObjectEvent *atkObj, struct ObjectEvent *defObj,
                       enum Move move, bool32 enemy)
{
    uq4_12_t effectiveness = UQ_4_12(1.0);
    bool32 hit = RollAccuracy(move);

    if (hit)
    {
        u32 damage = CalcDamage(attacker, defender, move, &effectiveness);
        u32 hp = GetMonData(defender, MON_DATA_HP);
        hp = damage >= hp ? 0 : hp - damage;
        SetMonData(defender, MON_DATA_HP, &hp);
        if (damage != 0)
        {
            enum Direction away = DirectionToward(atkObj->currentCoords.x, atkObj->currentCoords.y,
                                                  defObj->currentCoords.x, defObj->currentCoords.y, FALSE);
            if (away == DIR_NONE)
                away = atkObj->facingDirection;
            if (enemy)
            {
                sCombat.playerFlicker = FLICKER_FRAMES;
                sCombat.allyStun = STUN_FRAMES;
                sCombat.allyKnock = away;
                gFieldCombat.hitsTaken++;
            }
            else
            {
                sCombat.enemyFlicker = FLICKER_FRAMES;
                sCombat.enemyStun = STUN_FRAMES;
                sCombat.enemyKnock = away;
                sCombat.enemyWindup = 0; // a hit interrupts its wind-up
                gFieldCombat.hitsLanded++;
            }
            if (effectiveness > UQ_4_12(1.0) || damage * 4 >= GetMonData(defender, MON_DATA_MAX_HP))
                StartShake();
            ShowHitEffect(defObj, move, effectiveness);
        }
        PlayHitSound(effectiveness);
    }
    SetAttackMessage(attacker, enemy, move, hit, effectiveness);
    return GetMonData(defender, MON_DATA_HP) == 0;
}

static void PlayerAttack(void)
{
    struct Pokemon *mon = PlayerMon();
    struct ObjectEvent *ally = AllyObject();
    struct ObjectEvent *obj = EnemyObject();
    enum Move move;

    if (mon == NULL || ally == NULL || obj == NULL || sCombat.playerCooldown != 0 || sCombat.allyStun != 0)
        return;
    move = GetUsableMove(mon, gFieldCombat.moveSlot);
    if (Distance(ally, obj) > (s32)MoveRange(move))
    {
        SetMessage(MoveRange(move) == RANGE_CONTACT ? COMPOUND_STRING("Too far! Get next to it.")
                                                    : COMPOUND_STRING("Too far!"));
        return;
    }
    sCombat.playerCooldown = Cooldown(PLAYER_COOLDOWN_BASE, mon, move);
    if (IsObjectFree(ally))
    {
        enum Direction dir = DirectionToward(ally->currentCoords.x, ally->currentCoords.y,
                                             obj->currentCoords.x, obj->currentCoords.y, FALSE);
        if (dir == DIR_NONE)
            dir = ally->facingDirection;
        ObjectEventSetHeldMovement(ally, GetFaceDirectionMovementAction(dir));
    }
    if (ApplyHit(mon, EnemyMon(), ally, obj, move, FALSE))
        OnEnemyFainted();
}

// The opponent's wind-up is over: it lands if the player's Pokémon is still
// in range.
static void ResolveEnemyAttack(struct ObjectEvent *obj)
{
    struct Pokemon *mon = PlayerMon();
    struct ObjectEvent *ally = AllyObject();
    enum Move move = sCombat.enemyMove;

    sCombat.enemyCooldown = Cooldown(ENEMY_COOLDOWN_BASE, EnemyMon(), move) + Random() % 24;
    PickEnemyMove();
    if (mon == NULL || ally == NULL)
        return;
    if (Distance(obj, ally) > (s32)MoveRange(move))
    {
        u8 text[48];
        BufferMonName(text, mon, FALSE);
        StringAppend(text, COMPOUND_STRING(" dodged!"));
        SetMessage(text);
        PlaySE(SE_M_TAIL_WHIP);
        return;
    }
    if (ApplyHit(EnemyMon(), mon, obj, ally, move, TRUE))
        OnPlayerMonFainted(mon);
}

static void UpdateEnemy(void)
{
    struct ObjectEvent *obj = EnemyObject();
    struct ObjectEvent *ally = AllyObject();
    struct Pokemon *enemy = EnemyMon();
    s32 dist;

    if (obj == NULL)
    {
        // It despawned or was left behind with the map.
        EndCombat(B_OUTCOME_RAN);
        return;
    }
    if (sCombat.enemyStun != 0)
    {
        sCombat.enemyStun--;
        TryKnockback(obj, &sCombat.enemyKnock, FALSE);
        return;
    }
    UnlockFacingWhenLanded(obj);
    if (sCombat.enemyWindup != 0)
    {
        if (--sCombat.enemyWindup == 0)
            ResolveEnemyAttack(obj);
        return;
    }
    if (ally == NULL || !IsObjectFree(obj))
        return; // nobody to fight while the player picks a Pokémon

    dist = Distance(obj, ally);
    if (dist > (s32)MoveRange(sCombat.enemyMove))
    {
        // Faster Pokémon close in at a run.
        bool32 fast = GetMonData(enemy, MON_DATA_SPEED) > GetMonData(CurMon(), MON_DATA_SPEED);
        StepToward(obj, ally, fast);
        return;
    }
    FaceToward(obj, ally);
    if (sCombat.enemyCooldown == 0 && IsObjectFree(obj))
    {
        // It rears up: the hit lands WINDUP_FRAMES later.
        ObjectEventSetHeldMovement(obj, GetJumpInPlaceMovementAction(obj->facingDirection));
        ShowWindupIcon(obj);
        sCombat.enemyWindup = WINDUP_FRAMES;
    }
}

// Picks the move the opponent goes for next (after each attack).
static void PickEnemyMove(void)
{
    sCombat.enemyMove = RandomEnemyMove(EnemyMon());
}

static bool32 IsPlayerAt(s16 x, s16 y)
{
    struct ObjectEvent *player = &gObjectEvents[gPlayerAvatar.objectEventId];
    return x == player->currentCoords.x && y == player->currentCoords.y;
}

// The tile after (*x, *y) in `dir` is free to land on: *x, *y get it.
static bool32 CanLandAfter(struct ObjectEvent *obj, enum Direction dir, s16 *x, s16 *y)
{
    MoveCoords(dir, x, y);
    return IsWalkable(*x, *y, obj->currentElevation) && GetObjectEventIdByPosition(*x, *y, obj->currentElevation) == OBJECT_EVENTS_COUNT;
}

// The D-pad moves the player's Pokémon, never past the leash.
static void UpdateAlly(void)
{
    struct ObjectEvent *ally = AllyObject();
    enum Direction dir = DIR_NONE;
    u16 held = gMain.heldKeys;
    s16 x, y;

    if (ally == NULL)
        return;
    if (sCombat.allyStun != 0)
    {
        sCombat.allyStun--;
        TryKnockback(ally, &sCombat.allyKnock, TRUE);
        return;
    }
    UnlockFacingWhenLanded(ally);
    if (sCombat.picking || !IsObjectFree(ally))
        return;

    if (held & DPAD_UP)
        dir = DIR_NORTH;
    else if (held & DPAD_DOWN)
        dir = DIR_SOUTH;
    else if (held & DPAD_LEFT)
        dir = DIR_WEST;
    else if (held & DPAD_RIGHT)
        dir = DIR_EAST;
    if (dir == DIR_NONE)
        return;

    x = ally->currentCoords.x;
    y = ally->currentCoords.y;
    MoveCoords(dir, &x, &y);
    if (WithinLeash(x, y) && CanWalk(ally, dir))
        ObjectEventSetHeldMovement(ally, GetWalkFastMovementAction(dir));
    else if (CanHopLedge(ally, dir, &x, &y) && WithinLeash(x, y))
        ObjectEventSetHeldMovement(ally, GetJump2MovementAction(dir));
    else if (IsPlayerAt(x, y) && CanLandAfter(ally, dir, &x, &y) && WithinLeash(x, y))
        ObjectEventSetHeldMovement(ally, GetJump2MovementAction(dir)); // over the trainer
    else if (ally->facingDirection != dir)
        ObjectEventSetHeldMovement(ally, GetFaceDirectionMovementAction(dir));
}

// --- Catching and running ----------------------------------------------------

static const u16 sBallsByPreference[] = {ITEM_POKE_BALL, ITEM_GREAT_BALL, ITEM_ULTRA_BALL};

static enum Item FindBall(void)
{
    u32 i;
    for (i = 0; i < ARRAY_COUNT(sBallsByPreference); i++)
    {
        if (CheckBagHasItem(sBallsByPreference[i], 1))
            return sBallsByPreference[i];
    }
    return ITEM_NONE;
}

static void TryCatch(void)
{
    struct Pokemon *enemy = EnemyMon();
    struct ObjectEvent *obj = EnemyObject();
    struct ObjectEvent *player = &gObjectEvents[gPlayerAvatar.objectEventId];
    enum Item ball = FindBall();
    u32 maxHp, hp, odds, multiplier;
    enum PokeBall ballId;

    if (obj == NULL || sCombat.playerCooldown != 0)
        return;
    if (gFieldCombat.kind != FIELD_COMBAT_WILD && gFieldCombat.kind != FIELD_COMBAT_WILD_SCRIPTED)
    {
        SetMessage(COMPOUND_STRING("Don't be a thief!"));
        return;
    }
    if (sCombat.firstBattle || (WE_FLAG_NO_CATCHING != 0 && FlagGet(WE_FLAG_NO_CATCHING)))
    {
        SetMessage(COMPOUND_STRING("It can't be caught!"));
        return;
    }
    if (ball == ITEM_NONE)
    {
        SetMessage(COMPOUND_STRING("No POKé BALLS left!"));
        return;
    }
    if (Distance(obj, player) > LEASH_X + 2)
    {
        SetMessage(COMPOUND_STRING("Too far to throw!"));
        return;
    }

    RemoveBagItem(ball, 1);
    PlaySE(SE_BALL_THROW);
    sCombat.playerCooldown = PLAYER_COOLDOWN_BASE * 2;
    multiplier = ball == ITEM_ULTRA_BALL ? 20 : (ball == ITEM_GREAT_BALL ? 15 : 10);
    maxHp = GetMonData(enemy, MON_DATA_MAX_HP);
    hp = GetMonData(enemy, MON_DATA_HP);
    // Gen 3's catch rate, without status: 0-255 out of 255.
    odds = (3 * maxHp - 2 * hp) * gSpeciesInfo[GetMonData(enemy, MON_DATA_SPECIES)].catchRate * multiplier / (3 * maxHp * 10);
    if (Random() % 255 >= odds)
    {
        SetMessage(COMPOUND_STRING("It broke free!"));
        return;
    }

    ballId = ItemIdToBallId(ball);
    SetMonData(enemy, MON_DATA_POKEBALL, &ballId);
    HandleSetPokedexFlagFromMon(enemy, FLAG_SET_SEEN);
    HandleSetPokedexFlagFromMon(enemy, FLAG_SET_CAUGHT);
    if (GiveCapturedMonToPlayer(enemy) == MON_CANT_GIVE)
    {
        SetMessage(COMPOUND_STRING("No room for it!"));
        return;
    }
    PlaySE(SE_RG_BALL_CLICK);
    RemoveObjectEvent(obj);
    gFieldCombat.enemyObjectEventId = OBJECT_EVENTS_COUNT;
    {
        u8 text[48];
        StringCopy(text, COMPOUND_STRING("Caught "));
        StringAppend(text, GetSpeciesName(GetMonData(enemy, MON_DATA_SPECIES)));
        StringAppend(text, COMPOUND_STRING("!"));
        SetMessage(text);
    }
    EndCombat(B_OUTCOME_CAUGHT);
}

// B: run, with the battle screen's odds (Gen 3): always if faster, otherwise
// better with each try. Never from a trainer.
static void TryRun(void)
{
    struct Pokemon *mon = PlayerMon();
    u32 speed, enemySpeed;

    if (sCombat.playerCooldown != 0)
        return;
    if (gFieldCombat.kind == FIELD_COMBAT_TRAINER || sCombat.firstBattle)
    {
        SetMessage(COMPOUND_STRING("No running from a trainer!"));
        return;
    }
    if (gFieldCombat.kind == FIELD_COMBAT_WILD_SCRIPTED && !sCombat.roamer)
    {
        SetMessage(COMPOUND_STRING("Can't escape!"));
        return;
    }
    speed = mon ? GetMonData(mon, MON_DATA_SPEED) : 0;
    enemySpeed = max(GetMonData(EnemyMon(), MON_DATA_SPEED), 1);
    sCombat.runAttempts++;
    if (speed < enemySpeed && (speed * 128 / enemySpeed + 30 * sCombat.runAttempts) % 256 <= Random() % 256)
    {
        sCombat.playerCooldown = PLAYER_COOLDOWN_BASE;
        SetMessage(COMPOUND_STRING("Can't escape!"));
        return;
    }
    PlaySE(SE_FLEE);
    SetMessage(COMPOUND_STRING("Got away safely!"));
    EndCombat(B_OUTCOME_RAN);
}

// --- Starting and ending ---------------------------------------------------

// Takes the running script (stopped at the command that started the fight)
// so the map is free while fighting; EndCombat gives it back.
static void DetachScript(void)
{
    ScriptContext_Detach(&sCombat.script);
    sCombat.hasScript = TRUE;
}

static void BeginCommon(enum FieldCombatKind kind)
{
    CloseHud();
    memset(&gFieldCombat, 0, sizeof(gFieldCombat));
    memset(&sCombat, 0, sizeof(sCombat));
    sCombat.hudWindowId = WINDOW_NONE;
    sCombat.trainerObjectEventId = OBJECT_EVENTS_COUNT;
    sCombat.enemySide = B_TRAINER_OPPONENT_A;
    sCombat.enemyKnock = DIR_NONE;
    sCombat.allyKnock = DIR_NONE;
    gFieldCombat.state = FIELD_COMBAT_STATE_PENDING;
    gFieldCombat.kind = kind;
    gFieldCombat.enemyObjectEventId = OBJECT_EVENTS_COUNT;
    gFieldCombat.allyObjectEventId = OBJECT_EVENTS_COUNT;
    gBattleOutcome = 0;
}

void FieldCombat_StartWild(struct ObjectEvent *wildObject, bool32 roamer)
{
    bool32 fromScript = ScriptContext_IsEnabled();

    BeginCommon(FIELD_COMBAT_WILD);
    sCombat.roamer = roamer;
    if (fromScript)
        DetachScript();
    if (wildObject != NULL)
    {
        gFieldCombat.enemyObjectEventId = wildObject - gObjectEvents;
        sCombat.enemyLocalId = wildObject->localId;
        SetTrainerMovementType(wildObject, MOVEMENT_TYPE_FACE_DOWN);
        wildObject->range.rangeX = 0; // it may chase anywhere while fighting
        wildObject->range.rangeY = 0;
        // Not a wandering wild Pokémon while it fights: those vanish when
        // another Pokémon bumps into them.
        sCombat.enemyTrainerType = wildObject->trainerType;
        wildObject->trainerType = TRAINER_TYPE_NONE;
    }
}

void FieldCombat_StartScriptedWild(void)
{
    BeginCommon(FIELD_COMBAT_WILD_SCRIPTED);
    DetachScript();
}

void FieldCombat_StartFirstBattle(void)
{
    BeginCommon(FIELD_COMBAT_WILD_SCRIPTED);
    sCombat.firstBattle = TRUE;
    DetachScript();
}

void FieldCombat_StartTrainer(void)
{
    u8 trainerId = GetObjectEventIdByLocalId(gSpecialVar_LastTalked);

    BeginCommon(FIELD_COMBAT_TRAINER);
    sCombat.trainerHasB = TRAINER_BATTLE_PARAM.opponentB != 0 && TRAINER_BATTLE_PARAM.opponentB != 0xFFFF;
    if (trainerId < OBJECT_EVENTS_COUNT && gObjectEvents[trainerId].active)
        sCombat.trainerObjectEventId = trainerId;
    DetachScript();
}

// The following Pokémon waits, hidden, behind the player while its
// teammate fights (it is not removed: respawning it would redraw its sheet).
static void HideFollower(bool32 hide)
{
    struct ObjectEvent *follower = GetFollowerObject();
    if (follower == NULL)
        return;
    if (hide)
        sCombat.hidFollower = TRUE;
    else if (!sCombat.hidFollower)
        return;
    else
        sCombat.hidFollower = FALSE;
    follower->invisible = hide;
}

// The player's first healthy Pokémon steps out in front of them (the
// following Pokémon goes back in until the fight is over).
static bool32 SendOutLead(void)
{
    struct ObjectEvent *player = &gObjectEvents[gPlayerAvatar.objectEventId];
    s32 slot = FirstLiveSlot();
    s16 x = player->currentCoords.x, y = player->currentCoords.y;
    u8 elevation = player->currentElevation;

    if (slot < 0)
        return FALSE;
    HideFollower(TRUE);
    sCombat.trailHead = 0;
    sCombat.trailLen = 1;
    sCombat.trail[0] = player->currentCoords; // the trail starts at the trainer
    MoveCoords(player->facingDirection, &x, &y);
    if (!IsFreeTile(x, y, elevation) && !FindSpawnTile(player->currentCoords.x, player->currentCoords.y, elevation, &x, &y))
        return FALSE;
    return SendOutAt(slot, x, y, elevation, player->facingDirection);
}

static void RestoreFollower(void)
{
    RemoveAlly();
    HideFollower(FALSE);
    UpdateFollowingPokemon(); // the lead may have changed (a faint)
}

// The field is free once no script runs and no menu is open.
static void TryActivate(void)
{
    struct ObjectEvent *player = &gObjectEvents[gPlayerAvatar.objectEventId];

    if (ScriptContext_IsEnabled() || gPaletteFade.active)
        return;

    if (!SendOutLead())
    {
        EndCombat(FirstLiveSlot() < 0 ? B_OUTCOME_LOST : B_OUTCOME_RAN);
        return;
    }
    if (gFieldCombat.enemyObjectEventId >= OBJECT_EVENTS_COUNT)
    {
        // Wild battles from tall grass, scripts and trainers have no Pokémon on
        // the map yet: it appears a few steps ahead (or next to the trainer).
        s16 x = player->currentCoords.x, y = player->currentCoords.y;
        u8 elevation = player->currentElevation;
        if (sCombat.trainerObjectEventId < OBJECT_EVENTS_COUNT)
        {
            struct ObjectEvent *trainer = &gObjectEvents[sCombat.trainerObjectEventId];
            x = trainer->currentCoords.x;
            y = trainer->currentCoords.y;
            elevation = trainer->currentElevation;
        }
        else
        {
            MoveCoords(player->facingDirection, &x, &y);
            MoveCoords(player->facingDirection, &x, &y);
            MoveCoords(player->facingDirection, &x, &y);
        }
        if (!SpawnEnemyNear(x, y, elevation))
        {
            EndCombat(B_OUTCOME_RAN);
            return;
        }
    }
    sCombat.participants = 1 << gFieldCombat.playerSlot;
    sCombat.shownEnemyHp = GetMonData(EnemyMon(), MON_DATA_HP);
    HandleSetPokedexFlagFromMon(EnemyMon(), FLAG_SET_SEEN);
    UnfreezeObjectEvents();
    UnlockPlayerFieldControls();
    gFieldCombat.state = FIELD_COMBAT_STATE_ACTIVE;
    gFieldCombat.enemyMaxHp = GetMonData(EnemyMon(), MON_DATA_MAX_HP);
    sCombat.enemyCooldown = ENEMY_FIRST_ATTACK;
    sCombat.playerCooldown = 0;
    PickEnemyMove();
    if (gFieldCombat.kind == FIELD_COMBAT_TRAINER)
        PlayNewMapMusic(MUS_VS_TRAINER);
    else if (sCombat.firstBattle || gFieldCombat.kind == FIELD_COMBAT_WILD)
        PlayNewMapMusic(MUS_VS_WILD);
    OpenHud();
}

static void EndCombat(u8 outcome)
{
    struct ObjectEvent *obj = EnemyObject();
    struct ObjectEvent *ally = AllyObject();

    gFieldCombat.outcome = outcome;
    gBattleOutcome = outcome;
    gFieldCombat.state = FIELD_COMBAT_STATE_ENDING;
    sCombat.endTimer = END_FRAMES;
    sCombat.picking = FALSE;
    if (obj != NULL)
    {
        obj->invisible = FALSE;
        obj->facingDirectionLocked = FALSE;
        if (sCombat.spawnedEnemy)
        {
            RemoveObjectEvent(obj);
        }
        else
        {
            obj->trainerType = sCombat.enemyTrainerType;
            SetTrainerMovementType(obj, OWE_GetMovementTypeFromSpecies(OW_SPECIES(obj)));
        }
    }
    gFieldCombat.enemyObjectEventId = OBJECT_EVENTS_COUNT;
    if (ally != NULL)
    {
        ally->invisible = FALSE;
        ally->facingDirectionLocked = FALSE;
    }
    if (sCombat.shakeTimer != 0)
    {
        sCombat.shakeTimer = 1;
        UpdateShake();
    }

    if (sCombat.roamer)
    {
        UpdateRoamerHPStatus(&gParties[B_TRAINER_OPPONENT_A][0]);
        if (outcome == B_OUTCOME_WON || outcome == B_OUTCOME_CAUGHT)
            SetRoamerInactive(gEncounteredRoamerIndex);
    }
    if (gFieldCombat.kind == FIELD_COMBAT_TRAINER && outcome == B_OUTCOME_WON)
    {
        u32 money = BattleSetup_GetFieldTrainerPrizeMoney();
        u8 text[48];
        AddMoney(&gSaveBlock1Ptr->money, money);
        StringCopy(text, COMPOUND_STRING("You won! Got ¥"));
        ConvertIntToDecimalStringN(text + StringLength(text), money, STR_CONV_MODE_LEFT_ALIGN, 7);
        SetMessage(text);
        PlayNewMapMusic(MUS_VICTORY_TRAINER);
    }
    else if (outcome == B_OUTCOME_WON || outcome == B_OUTCOME_CAUGHT)
    {
        if (gFieldCombat.kind != FIELD_COMBAT_TRAINER)
            PlayNewMapMusic(MUS_VICTORY_WILD);
    }
    LockPlayerFieldControls();
    FreezeObjectEvents();
}

// Waits out the result, then gives the script back (or whites out).
static void FinishCombat(void)
{
    u8 outcome = gFieldCombat.outcome;
    bool32 lost = outcome == B_OUTCOME_LOST;
    u8 kind = gFieldCombat.kind;

    CloseHud();
    UnfreezeObjectEvents();
    RestoreFollower();
    UnlockPlayerFieldControls();
    Overworld_PlaySpecialMapMusic();
    gFieldCombat.state = FIELD_COMBAT_STATE_OFF;

    if (kind == FIELD_COMBAT_TRAINER)
        lost = BattleSetup_OnFieldTrainerCombatEnd(outcome);
    if (sCombat.firstBattle && lost)
    {
        lost = FALSE; // Birch's battle can't be lost: the starter is healed.
        HealPlayerParty();
    }

    if (lost)
    {
        ScriptContext_SetupScript(EventScript_FieldWhiteOut);
        return;
    }

    if (!sCombat.hasScript)
        return;

    if (outcome == B_OUTCOME_RAN && kind == FIELD_COMBAT_TRAINER)
    {
        // The fight couldn't start: they will spot the player again later.
        UnfreezeObjectEvents();
        return;
    }
    gSpecialVar_Result = outcome;
    if (kind == FIELD_COMBAT_TRAINER && outcome == B_OUTCOME_WON && TRAINER_BATTLE_PARAM.defeatTextA != NULL)
    {
        // The trainer's defeated line first, as the battle screen showed it.
        ScriptContext_SetupScript(FieldCombat_EventScript_TrainerDefeated);
        return;
    }
    ScriptContext_Resume(&sCombat.script);
}

// FieldCombat_EventScript_TrainerDefeated: the line the beaten trainer says.
void FieldCombat_BufferDefeatText(struct ScriptContext *ctx)
{
    StringExpandPlaceholders(gStringVar4, TRAINER_BATTLE_PARAM.defeatTextA);
}

// Swaps in the script the fight took; it runs on from here, in the same
// context.
void FieldCombat_ResumeScript(struct ScriptContext *ctx)
{
    if (sCombat.hasScript)
    {
        sCombat.hasScript = FALSE;
        ScriptContext_Resume(&sCombat.script);
    }
}

// --- Every frame -----------------------------------------------------------

bool32 FieldCombat_IsActive(void)
{
    return gFieldCombat.state != FIELD_COMBAT_STATE_OFF;
}

bool32 FieldCombat_ControlsPokemon(void)
{
    return gFieldCombat.state == FIELD_COMBAT_STATE_ACTIVE;
}

void FieldCombat_Update(void)
{
    struct Pokemon *mon;

    switch (gFieldCombat.state)
    {
    case FIELD_COMBAT_STATE_OFF:
        return;
    case FIELD_COMBAT_STATE_PENDING:
        TryActivate();
        return;
    case FIELD_COMBAT_STATE_ENDING:
        UpdateFlicker();
        UpdateHpBars();
        if (sCombat.messageTimer != 0)
            sCombat.messageTimer--;
        if (++sCombat.hudTimer % HUD_REDRAW == 0)
            DrawHud();
        if (sCombat.endTimer != 0 && --sCombat.endTimer != 0)
            return;
        FinishCombat();
        return;
    }

    // A menu, a message or another script took over: the fight waits.
    if (gMain.callback2 != CB2_Overworld || ArePlayerFieldControlsLocked())
        return;

    if (sCombat.playerCooldown != 0)
        sCombat.playerCooldown--;
    if (sCombat.enemyCooldown != 0)
        sCombat.enemyCooldown--;
    if (sCombat.messageTimer != 0)
        sCombat.messageTimer--;

    if (sCombat.hidFollower && GetFollowerObject() != NULL)
        GetFollowerObject()->invisible = TRUE;
    UpdateAlly();
    UpdateEnemy();
    if (gFieldCombat.state != FIELD_COMBAT_STATE_ACTIVE)
        return;
    UpdateFlicker();
    UpdateShake();
    UpdateHpBars();

    mon = PlayerMon();
    gFieldCombat.enemyHp = GetMonData(EnemyMon(), MON_DATA_HP);
    gFieldCombat.playerHp = mon ? GetMonData(mon, MON_DATA_HP) : 0;
    if (++sCombat.hudTimer % HUD_REDRAW == 0)
        DrawHud();
}

// Remembers each tile the player's Pokémon steps onto.
static void UpdateTrail(void)
{
    struct ObjectEvent *ally = AllyObject();
    struct Coords16 *last = &sCombat.trail[sCombat.trailHead];

    if (ally == NULL)
        return;
    if (sCombat.trailLen != 0 && last->x == ally->currentCoords.x && last->y == ally->currentCoords.y)
        return;
    sCombat.trailHead = (sCombat.trailHead + 1) % TRAIL_SIZE;
    sCombat.trail[sCombat.trailHead] = ally->currentCoords;
    if (sCombat.trailLen < TRAIL_SIZE)
        sCombat.trailLen++;
}

// The trainer walks behind their Pokémon, along the path it took,
// TRAINER_FOLLOW steps back, running when it gets away; the camera goes
// with them. The direction to walk this frame (DIR_NONE: stay), and the keys
// held for it.
enum Direction FieldCombat_GetTrainerStep(u16 *heldKeys)
{
    struct ObjectEvent *player = &gObjectEvents[gPlayerAvatar.objectEventId];
    struct ObjectEvent *ally = AllyObject();
    struct Coords16 goal;
    enum Direction dir;
    s32 dist;

    *heldKeys = 0;
    if (gFieldCombat.state != FIELD_COMBAT_STATE_ACTIVE || ally == NULL)
        return DIR_NONE;
    UpdateTrail();
    // It came back toward the trainer: they wait.
    if (Distance(player, ally) <= TRAINER_FOLLOW || sCombat.trailLen <= TRAINER_FOLLOW)
        return DIR_NONE;
    goal = sCombat.trail[(sCombat.trailHead + TRAIL_SIZE - TRAINER_FOLLOW) % TRAIL_SIZE];
    dist = abs(goal.x - player->currentCoords.x) + abs(goal.y - player->currentCoords.y);
    if (dist == 0)
        return DIR_NONE;
    if (dist > 1)
        *heldKeys = B_BUTTON; // run to catch up
    dir = FindPathStepTo(player, goal.x, goal.y, NULL);
    if (dir == DIR_NONE)
        dir = DirectionToward(player->currentCoords.x, player->currentCoords.y, goal.x, goal.y, FALSE);
    return dir;
}

bool32 FieldCombat_ProcessInput(struct FieldInput *input)
{
    struct Pokemon *mon;

    if (gFieldCombat.state != FIELD_COMBAT_STATE_ACTIVE)
        return FALSE;
    mon = PlayerMon();

    if (sCombat.picking)
    {
        // The switch menu: LEFT/RIGHT pick, A sends out, B or R closes it
        // (not after a faint: someone has to go out).
        if (gMain.newKeys & (DPAD_LEFT | DPAD_UP))
            MovePicker(-1);
        else if (gMain.newKeys & (DPAD_RIGHT | DPAD_DOWN))
            MovePicker(1);
        else if (input->pressedAButton)
            SwitchTo(sCombat.pickSlot);
        else if ((input->pressedBButton || input->pressedRButton) && !sCombat.mustPick)
            sCombat.picking = FALSE;
        else if (input->pressedBButton && sCombat.mustPick)
            TryRun();
        return FALSE;
    }

    if (input->pressedAButton)
    {
        PlayerAttack();
    }
    else if (input->pressedLButton && mon != NULL)
    {
        // The next damaging move.
        enum Move current = GetUsableMove(mon, gFieldCombat.moveSlot);
        enum Move next = GetUsableMove(mon, MoveSlotOf(mon, current) + 1);
        gFieldCombat.moveSlot = MoveSlotOf(mon, next);
        PlaySE(SE_SELECT);
    }
    else if (input->pressedSelectButton)
    {
        TryCatch();
    }
    else if (input->pressedBButton)
    {
        TryRun();
    }
    else if (input->pressedRButton && mon != NULL)
    {
        OpenPicker(FALSE);
    }
    return FALSE;
}
