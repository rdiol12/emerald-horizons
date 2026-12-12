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
#include "constants/items.h"
#include "constants/moves.h"
#include "constants/songs.h"
#include "constants/sound.h"
#include "constants/trainers.h"

// Real-time combat on the overworld (docs/field_combat.md).
//
// A fight is one opponent Pokémon on the map against the player's lead
// Pokémon (the one following them). Nothing pauses: the player walks
// around, the opponent chases them, and both sides attack on a cooldown
// when they are in range. A trainer sends out their party one Pokémon at
// a time. Battles that a script started (trainers, legendaries, the starter)
// hand the script back when the fight is over, as the battle screen did.

#define LOCALID_FIELD_COMBAT_MON 230 // a Pokémon this file put on the map (free; 241+ are taken)

#define RANGE_CONTACT    1  // tiles (Manhattan) for contact moves
#define RANGE_RANGED     4  // and for the rest
#define FLEE_DISTANCE    10 // further than this from a wild Pokémon ends the fight
#define FLICKER_FRAMES   16
#define MESSAGE_FRAMES   90
#define END_FRAMES       60
#define HUD_REDRAW       4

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
    u8 enemySide;       // B_TRAINER_OPPONENT_A or _B
    u8 enemyLocalId;
    u8 enemyFlicker;
    u8 playerFlicker;
    u8 enemyWasInvisible:1;
    u8 hudWindowId;
    u16 playerCooldown;
    u16 enemyCooldown;
    u16 messageTimer;
    u16 endTimer;
    u16 hudTimer;
    u16 trainerObjectEventId;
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

// --- Pokémon -------------------------------------------------------------

static struct Pokemon *PlayerMon(void)
{
    u32 i;
    for (i = 0; i < PARTY_SIZE; i++)
    {
        struct Pokemon *mon = &gParties[B_TRAINER_PLAYER][i];
        if (GetMonData(mon, MON_DATA_SPECIES) != SPECIES_NONE && !GetMonData(mon, MON_DATA_IS_EGG)
         && GetMonData(mon, MON_DATA_HP) != 0)
            return mon;
    }
    return NULL;
}

static struct Pokemon *EnemyMon(void)
{
    return &gParties[sCombat.enemySide][gFieldCombat.enemyPartyIndex];
}

static bool32 IsLiveMon(struct Pokemon *mon)
{
    return GetMonData(mon, MON_DATA_SPECIES) != SPECIES_NONE && !GetMonData(mon, MON_DATA_IS_EGG)
        && GetMonData(mon, MON_DATA_HP) != 0;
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

// "NAME used MOVE!" and how effective it was.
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

static u8 *AppendLevelHp(u8 *dest, struct Pokemon *mon)
{
    dest = StringAppend(dest, COMPOUND_STRING(" Lv"));
    dest = ConvertIntToDecimalStringN(dest, GetMonData(mon, MON_DATA_LEVEL), STR_CONV_MODE_LEFT_ALIGN, 3);
    return dest;
}

static void DrawHud(void)
{
    u8 windowId = sCombat.hudWindowId;
    u8 text[48];
    struct Pokemon *enemy = EnemyMon();
    struct Pokemon *mon = PlayerMon();

    if (windowId == WINDOW_NONE)
        return;
    FillWindowPixelBuffer(windowId, PIXEL_FILL(1));

    // Line 1: the opponent.
    BufferMonName(text, enemy, TRUE);
    AppendLevelHp(text, enemy);
    AddTextPrinterParameterized(windowId, FONT_SMALL, text, 2, 1, TEXT_SKIP_DRAW, NULL);
    DrawHpBar(windowId, 82, 6, GetMonData(enemy, MON_DATA_HP), GetMonData(enemy, MON_DATA_MAX_HP));

    // Line 2: the player's Pokémon and its move, or the last message.
    if (mon != NULL)
    {
        BufferMonName(text, mon, FALSE);
        AppendLevelHp(text, mon);
        AddTextPrinterParameterized(windowId, FONT_SMALL, text, 2, 13, TEXT_SKIP_DRAW, NULL);
        DrawHpBar(windowId, 82, 18, GetMonData(mon, MON_DATA_HP), GetMonData(mon, MON_DATA_MAX_HP));
    }

    if (sCombat.messageTimer != 0)
    {
        AddTextPrinterParameterized(windowId, FONT_SMALL, sCombat.message, 2, 25, TEXT_SKIP_DRAW, NULL);
    }
    else if (mon != NULL && gFieldCombat.state == FIELD_COMBAT_STATE_ACTIVE)
    {
        enum Move move = GetUsableMove(mon, gFieldCombat.moveSlot);
        StringCopy(text, COMPOUND_STRING("A:"));
        StringAppend(text, move == MOVE_NONE ? COMPOUND_STRING("TACKLE") : GetMoveName(move));
        if (gFieldCombat.kind != FIELD_COMBAT_TRAINER && !sCombat.firstBattle)
            StringAppend(text, COMPOUND_STRING("  SEL:Ball"));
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

// --- The opponent on the map -----------------------------------------------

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

static s32 DistanceToPlayer(struct ObjectEvent *obj)
{
    struct ObjectEvent *player = &gObjectEvents[gPlayerAvatar.objectEventId];
    return abs(obj->currentCoords.x - player->currentCoords.x) + abs(obj->currentCoords.y - player->currentCoords.y);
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

// A free tile near (x, y), closest first, preferring the side toward the
// player. FALSE: none within 2 tiles.
static bool32 FindSpawnTile(s16 x, s16 y, u8 elevation, s16 *outX, s16 *outY)
{
    static const s8 sOffsets[][2] = {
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

// Puts the current opponent Pokémon on the map next to (x, y).
static bool32 SpawnEnemyNear(s16 x, s16 y, u8 elevation)
{
    struct Pokemon *mon = EnemyMon();
    u16 graphicsId = OBJ_EVENT_MON + GetMonData(mon, MON_DATA_SPECIES);
    s16 sx, sy;
    u8 objId;

    if (IsMonShiny(mon))
        graphicsId += OBJ_EVENT_MON_SHINY;
    if (!FindSpawnTile(x, y, elevation, &sx, &sy))
    {
        sx = x;
        sy = y;
    }
    objId = GetObjectEventIdByLocalId(LOCALID_FIELD_COMBAT_MON);
    if (objId < OBJECT_EVENTS_COUNT)
        RemoveObjectEvent(&gObjectEvents[objId]);
    objId = SpawnSpecialObjectEventParameterized(graphicsId, MOVEMENT_TYPE_FACE_DOWN, LOCALID_FIELD_COMBAT_MON, sx, sy, elevation);
    if (objId >= OBJECT_EVENTS_COUNT)
        return FALSE;
    gFieldCombat.enemyObjectEventId = objId;
    sCombat.enemyLocalId = LOCALID_FIELD_COMBAT_MON;
    sCombat.spawnedEnemy = TRUE;
    gObjectEvents[objId].disableCoveringGroundEffects = TRUE;
    PlayCry_Normal(GetMonData(mon, MON_DATA_SPECIES), 0);
    return TRUE;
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

static void StepEnemyToward(struct ObjectEvent *obj, s16 x, s16 y)
{
    u32 i;
    for (i = 0; i < 2; i++)
    {
        enum Direction dir = DirectionToward(obj->currentCoords.x, obj->currentCoords.y, x, y, i == 1);
        if (dir == DIR_NONE)
            continue;
        if (GetCollisionInDirection(obj, dir) == COLLISION_NONE)
        {
            ObjectEventSetHeldMovement(obj, GetWalkNormalMovementAction(dir));
            return;
        }
    }
}

static void FaceEnemyToPlayer(struct ObjectEvent *obj)
{
    struct ObjectEvent *player = &gObjectEvents[gPlayerAvatar.objectEventId];
    enum Direction dir = DirectionToward(obj->currentCoords.x, obj->currentCoords.y,
                                         player->currentCoords.x, player->currentCoords.y, FALSE);
    if (dir != DIR_NONE && obj->facingDirection != dir)
        ObjectEventSetHeldMovement(obj, GetFaceDirectionMovementAction(dir));
}

static void UpdateFlicker(void)
{
    struct ObjectEvent *enemy = EnemyObject();

    if (sCombat.enemyFlicker != 0)
    {
        sCombat.enemyFlicker--;
        if (enemy != NULL)
            enemy->invisible = (sCombat.enemyFlicker != 0 && (sCombat.enemyFlicker & 2));
    }
    if (sCombat.playerFlicker != 0)
    {
        u8 followerId = GetObjectEventIdByLocalId(OBJ_EVENT_ID_FOLLOWER);
        sCombat.playerFlicker--;
        if (followerId < OBJECT_EVENTS_COUNT)
            gSprites[gObjectEvents[followerId].spriteId].invisible = (sCombat.playerFlicker != 0 && (sCombat.playerFlicker & 2));
    }
}

// --- Fighting --------------------------------------------------------------

// Experience for beating `enemy` (Gen 5 style flat formula), with level ups
// and the moves learned on the way. TRUE if the lead leveled up.
static bool32 GiveExperience(struct Pokemon *mon, struct Pokemon *enemy, bool32 trainer)
{
    enum Species species = GetMonData(enemy, MON_DATA_SPECIES);
    u32 exp = gSpeciesInfo[species].expYield * GetMonData(enemy, MON_DATA_LEVEL) / 7;
    u32 total;
    bool32 leveled = FALSE;

    if (mon == NULL || GetMonData(mon, MON_DATA_LEVEL) >= MAX_LEVEL)
        return FALSE;
    if (trainer)
        exp = exp * 3 / 2;
    if (exp == 0)
        exp = 1;
    total = GetMonData(mon, MON_DATA_EXP) + exp;
    SetMonData(mon, MON_DATA_EXP, &total);
    while (TryIncrementMonLevel(mon))
    {
        enum Move learned;
        bool32 first = TRUE;
        leveled = TRUE;
        while ((learned = MonTryLearningNewMove(mon, first)) != MOVE_NONE)
            first = FALSE;
    }
    CalculateMonStats(mon);
    return leveled;
}

static void OnEnemyFainted(void)
{
    struct Pokemon *enemy = EnemyMon();
    struct Pokemon *mon = PlayerMon();
    struct ObjectEvent *obj = EnemyObject();
    u8 text[48];
    bool32 leveled;

    PlayCry_ByMode(GetMonData(enemy, MON_DATA_SPECIES), 0, CRY_MODE_FAINT);
    leveled = GiveExperience(mon, enemy, gFieldCombat.kind == FIELD_COMBAT_TRAINER);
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
            StringCopy(text, COMPOUND_STRING("Sent out "));
            StringAppend(text, GetSpeciesName(GetMonData(EnemyMon(), MON_DATA_SPECIES)));
            StringAppend(text, COMPOUND_STRING("!"));
            SetMessage(text);
            return;
        }
    }

    StringCopy(text, GetSpeciesName(GetMonData(enemy, MON_DATA_SPECIES)));
    StringAppend(text, leveled ? COMPOUND_STRING(" fainted! Lv up!") : COMPOUND_STRING(" fainted!"));
    SetMessage(text);
    EndCombat(B_OUTCOME_WON);
}

static void OnPlayerMonFainted(struct Pokemon *mon)
{
    u8 text[48];
    PlayCry_ByMode(GetMonData(mon, MON_DATA_SPECIES), 0, CRY_MODE_FAINT);
    GetMonNickname(mon, text);
    if (PlayerMon() == NULL)
    {
        StringAppend(text, COMPOUND_STRING(" fainted..."));
        SetMessage(text);
        EndCombat(B_OUTCOME_LOST);
        return;
    }
    StringAppend(text, COMPOUND_STRING(" fainted! Go!"));
    SetMessage(text);
    gFieldCombat.moveSlot = 0;
    UpdateFollowingPokemon(); // the next healthy Pokémon steps out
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

static void PlayerAttack(void)
{
    struct Pokemon *mon = PlayerMon();
    struct Pokemon *enemy = EnemyMon();
    struct ObjectEvent *obj = EnemyObject();
    enum Move move;
    uq4_12_t effectiveness = UQ_4_12(1.0);
    bool32 hit;

    if (mon == NULL || obj == NULL || sCombat.playerCooldown != 0)
        return;
    move = GetUsableMove(mon, gFieldCombat.moveSlot);
    if (DistanceToPlayer(obj) > (s32)MoveRange(move))
    {
        SetMessage(MoveRange(move) == RANGE_CONTACT ? COMPOUND_STRING("Too far! Get next to it.")
                                                    : COMPOUND_STRING("Too far!"));
        return;
    }

    sCombat.playerCooldown = Cooldown(PLAYER_COOLDOWN_BASE, mon, move);
    hit = RollAccuracy(move);
    if (hit)
    {
        u32 damage = CalcDamage(mon, enemy, move, &effectiveness);
        u32 hp = GetMonData(enemy, MON_DATA_HP);
        hp = damage >= hp ? 0 : hp - damage;
        SetMonData(enemy, MON_DATA_HP, &hp);
        if (damage != 0)
        {
            sCombat.enemyFlicker = FLICKER_FRAMES;
            gFieldCombat.hitsLanded++;
        }
        PlayHitSound(effectiveness);
    }
    SetAttackMessage(mon, FALSE, move, hit, effectiveness);
    if (GetMonData(enemy, MON_DATA_HP) == 0)
        OnEnemyFainted();
}

static void EnemyAttack(struct ObjectEvent *obj)
{
    struct Pokemon *enemy = EnemyMon();
    struct Pokemon *mon = PlayerMon();
    enum Move move = RandomEnemyMove(enemy);
    uq4_12_t effectiveness = UQ_4_12(1.0);
    bool32 hit;

    if (mon == NULL)
        return;
    sCombat.enemyCooldown = Cooldown(ENEMY_COOLDOWN_BASE, enemy, move) + Random() % 24;
    if (DistanceToPlayer(obj) > (s32)MoveRange(move))
        move = MOVE_NONE; // it closes in with a tackle instead
    ObjectEventSetHeldMovement(obj, GetJumpInPlaceMovementAction(obj->facingDirection));
    hit = RollAccuracy(move);
    if (hit)
    {
        u32 damage = CalcDamage(enemy, mon, move, &effectiveness);
        u32 hp = GetMonData(mon, MON_DATA_HP);
        hp = damage >= hp ? 0 : hp - damage;
        SetMonData(mon, MON_DATA_HP, &hp);
        if (damage != 0)
        {
            sCombat.playerFlicker = FLICKER_FRAMES;
            gFieldCombat.hitsTaken++;
        }
        PlayHitSound(effectiveness);
    }
    SetAttackMessage(enemy, TRUE, move, hit, effectiveness);
    if (GetMonData(mon, MON_DATA_HP) == 0)
        OnPlayerMonFainted(mon);
}

static void UpdateEnemy(void)
{
    struct ObjectEvent *obj = EnemyObject();
    struct ObjectEvent *player = &gObjectEvents[gPlayerAvatar.objectEventId];
    s32 dist;
    enum Move move;

    if (obj == NULL)
    {
        // It despawned or was left behind with the map.
        EndCombat(B_OUTCOME_RAN);
        return;
    }
    dist = DistanceToPlayer(obj);
    if (dist > FLEE_DISTANCE)
    {
        SetMessage(COMPOUND_STRING("Got away safely!"));
        EndCombat(B_OUTCOME_RAN);
        return;
    }
    if (!IsObjectFree(obj))
        return;

    move = RandomEnemyMove(EnemyMon());
    if (dist > (s32)RANGE_CONTACT && (dist > (s32)MoveRange(move) || (Random() & 3) == 0))
    {
        StepEnemyToward(obj, player->currentCoords.x, player->currentCoords.y);
        return;
    }
    FaceEnemyToPlayer(obj);
    if (sCombat.enemyCooldown == 0 && IsObjectFree(obj))
        EnemyAttack(obj);
}

// --- Catching --------------------------------------------------------------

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
    enum Item ball = FindBall();
    u32 maxHp, hp, odds, multiplier;
    enum PokeBall ballId;

    if (obj == NULL || sCombat.playerCooldown != 0)
        return;
    if (gFieldCombat.kind != FIELD_COMBAT_WILD && gFieldCombat.kind != FIELD_COMBAT_WILD_SCRIPTED)
        return;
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
    if (DistanceToPlayer(obj) > RANGE_RANGED)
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
    gFieldCombat.state = FIELD_COMBAT_STATE_PENDING;
    gFieldCombat.kind = kind;
    gFieldCombat.enemyObjectEventId = OBJECT_EVENTS_COUNT;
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

// The field is free once no script runs and no menu is open.
static void TryActivate(void)
{
    struct ObjectEvent *player = &gObjectEvents[gPlayerAvatar.objectEventId];
    struct ObjectEvent *anchor = player;

    if (ScriptContext_IsEnabled() || gPaletteFade.active)
        return;

    if (gFieldCombat.enemyObjectEventId >= OBJECT_EVENTS_COUNT)
    {
        // Wild battles from tall grass, scripts and trainers have no Pokémon on
        // the map yet: it appears next to the player (or the trainer).
        if (sCombat.trainerObjectEventId < OBJECT_EVENTS_COUNT)
            anchor = &gObjectEvents[sCombat.trainerObjectEventId];
        if (!SpawnEnemyNear(anchor->currentCoords.x, anchor->currentCoords.y, anchor->currentElevation))
        {
            EndCombat(B_OUTCOME_RAN);
            return;
        }
    }
    HandleSetPokedexFlagFromMon(EnemyMon(), FLAG_SET_SEEN);
    UnfreezeObjectEvents();
    UnlockPlayerFieldControls();
    gFieldCombat.state = FIELD_COMBAT_STATE_ACTIVE;
    gFieldCombat.enemyMaxHp = GetMonData(EnemyMon(), MON_DATA_MAX_HP);
    sCombat.enemyCooldown = ENEMY_FIRST_ATTACK;
    sCombat.playerCooldown = 0;
    if (gFieldCombat.kind == FIELD_COMBAT_TRAINER)
        PlayNewMapMusic(MUS_VS_TRAINER);
    else if (sCombat.firstBattle || gFieldCombat.kind == FIELD_COMBAT_WILD)
        PlayNewMapMusic(MUS_VS_WILD);
    OpenHud();
}

static void EndCombat(u8 outcome)
{
    struct ObjectEvent *obj = EnemyObject();

    gFieldCombat.outcome = outcome;
    gBattleOutcome = outcome;
    gFieldCombat.state = FIELD_COMBAT_STATE_ENDING;
    sCombat.endTimer = END_FRAMES;
    if (obj != NULL)
    {
        obj->invisible = FALSE;
        if (sCombat.spawnedEnemy)
            RemoveObjectEvent(obj);
        else
            SetTrainerMovementType(obj, OWE_GetMovementTypeFromSpecies(OW_SPECIES(obj)));
    }
    gFieldCombat.enemyObjectEventId = OBJECT_EVENTS_COUNT;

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
        // Ran from a trainer: they will spot the player again later.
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

    UpdateEnemy();
    if (gFieldCombat.state != FIELD_COMBAT_STATE_ACTIVE)
        return;
    UpdateFlicker();

    mon = PlayerMon();
    gFieldCombat.enemyHp = GetMonData(EnemyMon(), MON_DATA_HP);
    gFieldCombat.playerHp = mon ? GetMonData(mon, MON_DATA_HP) : 0;
    if (++sCombat.hudTimer % HUD_REDRAW == 0)
        DrawHud();
}

bool32 FieldCombat_ProcessInput(struct FieldInput *input)
{
    struct Pokemon *mon;

    if (gFieldCombat.state != FIELD_COMBAT_STATE_ACTIVE)
        return FALSE;
    mon = PlayerMon();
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
    else if (input->pressedRButton && mon != NULL && sCombat.playerCooldown == 0)
    {
        // Send out the next healthy Pokémon: it moves to the front.
        u32 lead = mon - gParties[B_TRAINER_PLAYER], i;
        for (i = 1; i < PARTY_SIZE; i++)
        {
            u32 slot = (lead + i) % PARTY_SIZE;
            if (IsLiveMon(&gParties[B_TRAINER_PLAYER][slot]))
            {
                struct Pokemon temp = gParties[B_TRAINER_PLAYER][lead];
                gParties[B_TRAINER_PLAYER][lead] = gParties[B_TRAINER_PLAYER][slot];
                gParties[B_TRAINER_PLAYER][slot] = temp;
                gFieldCombat.moveSlot = 0;
                sCombat.playerCooldown = PLAYER_COOLDOWN_BASE;
                UpdateFollowingPokemon();
                PlaySE(SE_BALL_THROW);
                break;
            }
        }
    }
    return FALSE;
}
