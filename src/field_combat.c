#include "global.h"
#include "battle.h"
#include "battle_setup.h"
#include "battle_util.h"
#include "battle_pike.h"
#include "battle_pyramid.h"
#include "caps.h"
#include "data.h"
#include "event_data.h"
#include "event_object_lock.h"
#include "event_object_movement.h"
#include "event_scripts.h"
#include "evolution_scene.h"
#include "field_combat.h"
#include "field_control_avatar.h"
#include "field_camera.h"
#include "field_effect.h"
#include "field_message_box.h"
#include "field_player_avatar.h"
#include "follower_helper.h"
#include "field_weather.h"
#include "fieldmap.h"
#include "item.h"
#include "main.h"
#include "map_name_popup.h"
#include "menu.h"
#include "money.h"
#include "netplay.h"
#include "move.h"
#include "overworld.h"
#include "palette.h"
#include "party_menu.h"
#include "pokeball.h"
#include "pokedex.h"
#include "pokemon.h"
#include "random.h"
#include "roamer.h"
#include "safari_zone.h"
#include "script.h"
#include "script_pokemon_util.h"
#include "sound.h"
#include "string_util.h"
#include "task.h"
#include "text.h"
#include "wild_encounter_ow.h"
#include "window.h"
#include "constants/battle.h"
#include "constants/battle_move_effects.h"
#include "constants/battle_set_effect.h"
#include "constants/event_objects.h"
#include "constants/field_effects.h"
#include "constants/items.h"
#include "constants/moves.h"
#include "constants/netplay.h"
#include "constants/rgb.h"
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
#define TURN_FRAMES          120 // a "turn" for sleep, poison, burn and confusion: 2 seconds

enum { SIDE_ALLY, SIDE_FOE, SIDE_COUNT };
enum { STAGE_ATK, STAGE_DEF, STAGE_SPATK, STAGE_SPDEF, STAGE_SPEED, STAGE_ACC, STAGE_EVA, STAGE_COUNT };

// What lasts while a Pokémon is out (switching out clears it, as in the
// games). Sleep, poison, burn, paralysis and freezing are the Pokémon's own
// status and last after the fight.
struct Fighter
{
    s8 stages[STAGE_COUNT];
    u8 confusion;   // turns left
    u8 toxic;       // turns badly poisoned
    u8 statusUses;  // the opponent's status moves this Pokémon (AI)
};

struct FieldCombatPrivate
{
    struct ScriptContext script; // the script that started the fight, to give back
    u8 hasScript:1;
    u8 spawnedEnemy:1;  // remove the enemy object at the end
    u8 roamer:1;
    u8 firstBattle:1;
    u8 trainerHasB:1;   // two trainers: B's party after A's
    u8 hidFollower:1;   // the following Pokémon is hidden while the fight is on
    u8 facility:1;      // Battle Frontier, Pyramid, Trainer Hill...: no experience, money or whiting out
    u8 safari:1;        // SAFARI BALLS instead of the bag's
    u8 legacy:1;        // started the battle screen's way: legacyEnd says what happens after
    u8 legacyContinue:1; // ... and it asked for the script to go on (maybe one it set up)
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
    struct Fighter fighter[SIDE_COUNT];
    u16 turnTimer;
    u8 leveledMask;     // party slots that leveled up: they may evolve after
    u8 tintedPal[SIDE_COUNT]; // 1 + the sprite palette tinted for a status, 0 if none
    u8 pausedSprite[SIDE_COUNT]; // 1 + the sprite whose animation sleep or freezing stopped
    u16 looksTimer;
    u8 stumbleEmote[SIDE_COUNT]; // frames before a stumble shows "?" again
    void (*onEnd)(void); // a mode's own bookkeeping when it is over (FieldCombat_SetFacility)
    MainCallback legacyEnd; // the battle screen's end callback (FieldCombat_StartLegacy)
    u8 lastHit;         // the last move used: it landed (or a status move went off)
    u16 lastEffectiveness; // and its type effectiveness (UQ_4_12)
    u8 nextMessage[48]; // shown when the current one is done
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
static void GiveScriptBack(void);
static bool32 StartEvolutions(void);
static void PickEnemyMove(void);
static bool32 IsLedgeTile(s16 x, s16 y);
static bool32 IsPvp(void);
static void PvpAttack(enum Move move);
static void UpdatePvpFoe(void);
static void TryForfeit(void);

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

// The status moves that work in a real-time fight.
static bool32 IsSupportedStatusMove(enum Move move)
{
    if (move == MOVE_NONE || move >= MOVES_COUNT || GetMoveCategory(move) != DAMAGE_CATEGORY_STATUS)
        return FALSE;
    switch (GetMoveEffect(move))
    {
    case EFFECT_NON_VOLATILE_STATUS:
        return GetMoveNonVolatileStatus(move) != MOVE_EFFECT_NONE;
    case EFFECT_CONFUSE:
    case EFFECT_STAT_CHANGE:
    case EFFECT_RESTORE_HP:
    case EFFECT_SOFTBOILED:
    case EFFECT_REST:
        return TRUE;
    default:
        return FALSE;
    }
}

static bool32 IsUsableSlot(struct Pokemon *mon, u32 slot)
{
    enum Move move = GetMonData(mon, MON_DATA_MOVE1 + slot);
    if (!IsDamagingMove(move) && !IsSupportedStatusMove(move))
        return FALSE;
    return GetMonData(mon, MON_DATA_PP1 + slot) != 0;
}

// The move in slot `slot`, or the next usable one after it (it works here
// and has PP left). MOVE_NONE: none: it struggles.
static enum Move GetUsableMove(struct Pokemon *mon, u32 slot)
{
    u32 i;
    for (i = 0; i < MAX_MON_MOVES; i++)
    {
        u32 s = (slot + i) % MAX_MON_MOVES;
        if (IsUsableSlot(mon, s))
            return GetMonData(mon, MON_DATA_MOVE1 + s);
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

static void SpendPP(struct Pokemon *mon, enum Move move)
{
    u32 slot, pp;
    if (move == MOVE_NONE)
        return;
    slot = MoveSlotOf(mon, move);
    pp = GetMonData(mon, MON_DATA_PP1 + slot);
    if (pp != 0)
    {
        pp--;
        SetMonData(mon, MON_DATA_PP1 + slot, &pp);
    }
}

static bool32 TargetsUser(enum Move move)
{
    return move != MOVE_NONE && GetMoveTarget(move) == TARGET_USER;
}

static u32 MoveRange(enum Move move)
{
    if (move == MOVE_NONE || (IsDamagingMove(move) && MoveMakesContact(move)))
        return RANGE_CONTACT;
    if (TargetsUser(move))
        return 0xFF; // on itself: anywhere
    return RANGE_RANGED;
}

static struct Pokemon *SideMon(u32 side)
{
    return side == SIDE_ALLY ? CurMon() : EnemyMon();
}

static u32 SideStatus(u32 side)
{
    return GetMonData(SideMon(side), MON_DATA_STATUS);
}

static bool32 MonHasType(struct Pokemon *mon, enum Type type)
{
    enum Species species = GetMonData(mon, MON_DATA_SPECIES);
    return gSpeciesInfo[species].types[0] == type || gSpeciesInfo[species].types[1] == type;
}

// A stat at a stage from -6 to +6: x2/8 to x8/2.
static u32 Staged(u32 value, s32 stage)
{
    if (stage >= 0)
        return value * (2 + stage) / 2;
    return value * 2 / (2 - stage);
}

static u32 EffectiveSpeed(u32 side)
{
    u32 speed = Staged(GetMonData(SideMon(side), MON_DATA_SPEED), sCombat.fighter[side].stages[STAGE_SPEED]);
    if (SideStatus(side) & STATUS1_PARALYSIS)
        speed /= 2;
    return max(speed, 1);
}

// Faster Pokémon attack more often: 0.65x the cooldown at speed 200+,
// 1.25x at speed 1.
static u32 Cooldown(u32 base, u32 side, enum Move move)
{
    u32 speed = min(EffectiveSpeed(side), 200);
    u32 power = move == MOVE_NONE ? STRUGGLE_POWER : GetMovePower(move);
    u32 frames = base + min(power, 150) / 4;
    return frames * (125 - speed * 60 / 200) / 100;
}

// The usual damage formula with stat stages, burn, STAB, type
// effectiveness and the 85-100% roll. *effectiveness gets the type
// multiplier (UQ_4_12).
static u32 CalcDamage(u32 atkSide, u32 defSide, enum Move move, uq4_12_t *effectiveness)
{
    struct Pokemon *attacker = SideMon(atkSide), *defender = SideMon(defSide);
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
    atk = Staged(GetMonData(attacker, special ? MON_DATA_SPATK : MON_DATA_ATK),
                 sCombat.fighter[atkSide].stages[special ? STAGE_SPATK : STAGE_ATK]);
    def = Staged(GetMonData(defender, special ? MON_DATA_SPDEF : MON_DATA_DEF),
                 sCombat.fighter[defSide].stages[special ? STAGE_SPDEF : STAGE_DEF]);
    if (def == 0)
        def = 1;

    damage = ((2 * level / 5 + 2) * power * atk / def) / 50 + 2;
    if ((!special && (SideStatus(atkSide) & STATUS1_BURN)) || (special && (SideStatus(atkSide) & STATUS1_FROSTBITE)))
        damage /= 2;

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

// Accuracy with the attacker's accuracy and the target's evasion stages.
static bool32 RollAccuracy(enum Move move, u32 atkSide, u32 defSide)
{
    u32 accuracy = move == MOVE_NONE ? 0 : GetMoveAccuracy(move);
    s32 stage;

    if (accuracy == 0 || TargetsUser(move))
        return TRUE;
    stage = sCombat.fighter[atkSide].stages[STAGE_ACC] - sCombat.fighter[defSide].stages[STAGE_EVA];
    stage = max(-6, min(6, stage));
    accuracy = stage >= 0 ? accuracy * (3 + stage) / 3 : accuracy * 3 / (3 - stage);
    return Random() % 100 < accuracy;
}

// --- Messages and the HUD --------------------------------------------------

static void SetMessage(const u8 *text)
{
    StringCopyN(sCombat.message, text, sizeof(sCombat.message) - 1);
    sCombat.message[sizeof(sCombat.message) - 1] = EOS;
    sCombat.messageTimer = MESSAGE_FRAMES;
    sCombat.nextMessage[0] = EOS;
}

// After the message showing now: "used X", then what it did.
static void QueueMessage(const u8 *text)
{
    if (sCombat.messageTimer == 0)
    {
        SetMessage(text);
        return;
    }
    StringCopyN(sCombat.nextMessage, text, sizeof(sCombat.nextMessage) - 1);
    sCombat.nextMessage[sizeof(sCombat.nextMessage) - 1] = EOS;
    sCombat.messageTimer = min(sCombat.messageTimer, MESSAGE_FRAMES / 2);
}

static void UpdateMessages(void)
{
    if (sCombat.messageTimer != 0 && --sCombat.messageTimer == 0 && sCombat.nextMessage[0] != EOS)
    {
        StringCopy(sCombat.message, sCombat.nextMessage);
        sCombat.nextMessage[0] = EOS;
        sCombat.messageTimer = MESSAGE_FRAMES;
    }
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

// "Foe NAME" or the player's Pokémon's nickname, then `what`.
static void SideMessage(u32 side, const u8 *what, bool32 queue)
{
    u8 text[64];
    text[0] = EOS;
    if (side == SIDE_FOE)
        StringCopy(text, COMPOUND_STRING("Foe "));
    BufferMonName(text + StringLength(text), SideMon(side), side == SIDE_FOE);
    StringAppend(text, what);
    if (queue)
        QueueMessage(text);
    else
        SetMessage(text);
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
    StringAppend(text, move == MOVE_NONE ? COMPOUND_STRING("STRUGGLE") : GetMoveName(move));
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

// " Lv30", or the status ("Linoone PSN") as the battle screen shows it.
static u8 *AppendLevelOrStatus(u8 *dest, struct Pokemon *mon)
{
    u32 status = GetMonData(mon, MON_DATA_STATUS);
    if (status & STATUS1_SLEEP)
        return StringAppend(dest, COMPOUND_STRING(" SLP"));
    if (status & STATUS1_PSN_ANY)
        return StringAppend(dest, COMPOUND_STRING(" PSN"));
    if (status & STATUS1_BURN)
        return StringAppend(dest, COMPOUND_STRING(" BRN"));
    if (status & STATUS1_PARALYSIS)
        return StringAppend(dest, COMPOUND_STRING(" PAR"));
    if (status & (STATUS1_FREEZE | STATUS1_FROSTBITE))
        return StringAppend(dest, COMPOUND_STRING(" FRZ"));
    dest = StringAppend(dest, COMPOUND_STRING(" Lv"));
    return ConvertIntToDecimalStringN(dest, GetMonData(mon, MON_DATA_LEVEL), STR_CONV_MODE_LEFT_ALIGN, 3);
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

#define HUD_TEXT_WIDTH (16 * 8 - 4) // the window, less the margins

// Prints a line of the box, never past its edge: in the small font if it
// fits, else a narrower one, else cut short with "…".
static void PrintHudLine(u8 windowId, const u8 *str, u8 y)
{
    static const u8 sFonts[] = {FONT_SMALL, FONT_SMALL_NARROW, FONT_SMALL_NARROWER};
    u8 cut[48];
    u32 i, len;

    for (i = 0; i < ARRAY_COUNT(sFonts); i++)
    {
        if (GetStringWidth(sFonts[i], str, 0) <= HUD_TEXT_WIDTH)
        {
            AddTextPrinterParameterized(windowId, sFonts[i], str, 2, y, TEXT_SKIP_DRAW, NULL);
            return;
        }
    }
    StringCopyN(cut, str, sizeof(cut) - 2);
    cut[sizeof(cut) - 2] = EOS;
    for (len = StringLength(cut); len > 1; len--)
    {
        cut[len - 1] = CHAR_ELLIPSIS;
        cut[len] = EOS;
        if (GetStringWidth(FONT_SMALL_NARROWER, cut, 0) <= HUD_TEXT_WIDTH)
            break;
    }
    AddTextPrinterParameterized(windowId, FONT_SMALL_NARROWER, cut, 2, y, TEXT_SKIP_DRAW, NULL);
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
    AppendLevelOrStatus(text, enemy);
    AddTextPrinterParameterized(windowId, FONT_SMALL, text, 2, 1, TEXT_SKIP_DRAW, NULL);
    if (gFieldCombat.kind == FIELD_COMBAT_TRAINER)
        DrawPartyDots(windowId, 82, 1, sCombat.enemySide);
    DrawHpBar(windowId, 82, 6, min(sCombat.shownEnemyHp, GetMonData(enemy, MON_DATA_MAX_HP)), GetMonData(enemy, MON_DATA_MAX_HP));

    // Line 2: the player's Pokémon, the party and its HP.
    BufferMonName(text, mon, FALSE);
    AppendLevelOrStatus(text, mon);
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
        PrintHudLine(windowId, text, 25);
    }
    else if (sCombat.messageTimer != 0)
    {
        PrintHudLine(windowId, sCombat.message, 25);
    }
    else if (PlayerMon() != NULL && gFieldCombat.state == FIELD_COMBAT_STATE_ACTIVE)
    {
        enum Move move = GetUsableMove(mon, gFieldCombat.moveSlot);
        StringCopy(text, COMPOUND_STRING("A:"));
        StringAppend(text, move == MOVE_NONE ? COMPOUND_STRING("STRUGGLE") : GetMoveName(move));
        if (move != MOVE_NONE)
        {
            u32 slot = MoveSlotOf(mon, move);
            u8 *end = StringAppend(text, COMPOUND_STRING(" "));
            end = ConvertIntToDecimalStringN(end, GetMonData(mon, MON_DATA_PP1 + slot), STR_CONV_MODE_LEFT_ALIGN, 2);
            end = StringAppend(end, COMPOUND_STRING("/"));
            ConvertIntToDecimalStringN(end, CalculatePPWithBonus(move, GetMonData(mon, MON_DATA_PP_BONUSES), slot), STR_CONV_MODE_LEFT_ALIGN, 2);
        }
        // The swap hint only when there is room for it next to a long move name.
        if (GetStringWidth(FONT_SMALL, text, 0) + GetStringWidth(FONT_SMALL, COMPOUND_STRING(" R:Swap"), 0) <= HUD_TEXT_WIDTH)
            StringAppend(text, COMPOUND_STRING(" R:Swap"));
        PrintHudLine(windowId, text, 25);
    }
    PutWindowTilemap(windowId);
    CopyWindowToVram(windowId, COPYWIN_FULL);
}

static void OpenHud(void)
{
    if (sCombat.hudWindowId != WINDOW_NONE)
        return;
    // The map name sign slides by scrolling the whole text layer, which
    // would drag the box (and any banner) up and off the screen with it.
    HideMapNamePopUpWindow();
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
    if (MapGridGetCollisionAt(x, y) != 0 || IsLedgeTile(x, y))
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
    memset(&sCombat.fighter[SIDE_FOE], 0, sizeof(sCombat.fighter[SIDE_FOE]));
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
    memset(&sCombat.fighter[SIDE_ALLY], 0, sizeof(sCombat.fighter[SIDE_ALLY]));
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

// A ledge isn't a tile to stand on: it is jumped down (CanHopLedge), never
// walked onto or up.
static bool32 IsLedgeTile(s16 x, s16 y)
{
    enum Direction dir;
    for (dir = DIR_SOUTH; dir <= DIR_EAST; dir++)
    {
        if (GetLedgeJumpDirection(x, y, dir) != DIR_NONE)
            return TRUE;
    }
    return FALSE;
}

static bool32 CanWalk(struct ObjectEvent *obj, enum Direction dir)
{
    u32 collision = GetCollisionInDirection(obj, dir);
    s16 x = obj->currentCoords.x, y = obj->currentCoords.y;
    u32 i;

    MoveCoords(dir, &x, &y);
    if (IsLedgeTile(x, y))
        return FALSE;
    x = obj->currentCoords.x;
    y = obj->currentCoords.y;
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
    if (MapGridGetCollisionAt(x, y) != 0 || IsLedgeTile(x, y))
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

static void StartEffectOn(struct ObjectEvent *target, u32 effect);

// A hit pushes the target one tile back, facing the attacker; it can't act
// until it lands. Done once the target is between steps. The map decides
// where it goes: trees, rocks, water, people and the edge of the trainer's
// reach stop it (it bumps into them with a puff of dust), and pushed off a
// ledge it falls down it, the way the player jumps one.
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
    obj->facingDirectionLocked = TRUE;
    if (CanHopLedge(obj, dir, &x, &y))
    {
        if (!leashed || WithinLeash(x, y))
        {
            ObjectEventSetHeldMovement(obj, GetJump2MovementAction(dir));
            PlaySE(SE_LEDGE);
            return TRUE;
        }
    }
    else if (CanWalk(obj, dir) && (!leashed || WithinLeash(x, y)))
    {
        // A short hop back, not a slide: it reads as being knocked off its feet.
        ObjectEventSetHeldMovement(obj, GetJumpMovementAction(dir));
        return TRUE;
    }
    // Against something solid: it stays put and bumps into it.
    obj->facingDirectionLocked = FALSE;
    StartEffectOn(obj, FLDEFF_DUST);
    PlaySE(SE_WALL_HIT);
    return FALSE;
}

static void UnlockFacingWhenLanded(struct ObjectEvent *obj)
{
    if (obj != NULL && obj->facingDirectionLocked && IsObjectFree(obj))
        obj->facingDirectionLocked = FALSE;
}

// One of the map's field effects (splash, dust, smoke...) on a Pokémon.
static void StartEffectOn(struct ObjectEvent *target, u32 effect)
{
    u8 priority = gSprites[target->spriteId].oam.priority;
    s16 x = target->currentCoords.x, y = target->currentCoords.y;

    gFieldEffectArguments[0] = x;
    gFieldEffectArguments[1] = y;
    gFieldEffectArguments[2] = target->currentElevation;
    gFieldEffectArguments[3] = priority;
    if (effect == FLDEFF_ASH_PUFF)
        gFieldEffectArguments[2] = 0x52; // subpriority: over the Pokémon
    if (effect == FLDEFF_SPARKLE)
    {
        gFieldEffectArguments[0] = x - MAP_OFFSET;
        gFieldEffectArguments[1] = y - MAP_OFFSET;
        gFieldEffectArguments[2] = priority;
    }
    FieldEffectStart(effect);
}

// What a hit looks like on the map: a splash for Water moves, a puff of
// dust for the rest, and sparkles when it is super effective.
static void ShowHitEffect(struct ObjectEvent *target, enum Move move, uq4_12_t effectiveness)
{
    u8 priority = gSprites[target->spriteId].oam.priority;
    s16 x = target->currentCoords.x, y = target->currentCoords.y;
    enum Type type = move == MOVE_NONE ? TYPE_NORMAL : GetMoveType(move);
    u32 effect;

    switch (type)
    {
    case TYPE_WATER:
        effect = FLDEFF_JUMP_BIG_SPLASH;
        break;
    case TYPE_GRASS:
    case TYPE_BUG:
        effect = FLDEFF_JUMP_TALL_GRASS; // flying leaves
        break;
    case TYPE_GROUND:
    case TYPE_ROCK:
    case TYPE_STEEL:
        effect = FLDEFF_ROCK_CLIMB_DUST; // a big burst of dust
        break;
    case TYPE_FIRE:
        effect = FLDEFF_ASH_PUFF; // smoke
        break;
    case TYPE_POISON:
    case TYPE_GHOST:
    case TYPE_PSYCHIC:
    case TYPE_DARK:
        effect = FLDEFF_BUBBLES;
        break;
    case TYPE_ELECTRIC:
    case TYPE_ICE:
    case TYPE_FAIRY:
    case TYPE_DRAGON:
        effect = FLDEFF_SPARKLE;
        break;
    default:
        effect = FLDEFF_DUST;
        break;
    }
    StartEffectOn(target, effect);
    if (effectiveness > UQ_4_12(1.0) && effect != FLDEFF_SPARKLE)
    {
        gFieldEffectArguments[0] = x - MAP_OFFSET;
        gFieldEffectArguments[1] = y - MAP_OFFSET;
        gFieldEffectArguments[2] = priority;
        FieldEffectStart(FLDEFF_SPARKLE);
    }
}

static void Emote(u32 side, u8 emotion);
static enum Direction ConfusedStep(u32 side, enum Direction dir);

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

    if (sCombat.facility)
        return FALSE; // as on the battle screen: no experience in the Frontier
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
            sCombat.leveledMask |= 1 << i;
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

static struct ObjectEvent *SideObject(u32 side)
{
    return side == SIDE_ALLY ? AllyObject() : EnemyObject();
}

static void Emote(u32 side, u8 emotion)
{
    struct ObjectEvent *obj = SideObject(side);
    if (obj != NULL)
        ObjectEventEmote(obj, emotion);
}

static void Flicker(u32 side)
{
    if (side == SIDE_ALLY)
        sCombat.playerFlicker = FLICKER_FRAMES;
    else
        sCombat.enemyFlicker = FLICKER_FRAMES;
}

// --- How a status looks on the map ----------------------------------------
//
// A Pokémon with a status keeps showing it while the fight is on: its
// colors are tinted (purple poison, red burn, yellow sparks of paralysis,
// icy blue, a dark sleepy shade), a matching effect pops up on it every
// second or so, a sleeping or frozen one stops moving, and a confused one
// sways with a "?" now and then.

#define LOOKS_EVERY 64

static u32 StatusTint(u32 status, u32 timer, u8 *coeff)
{
    u32 wave = (timer / 2) % 16;
    wave = wave < 8 ? wave : 15 - wave; // 0..7..0, about once a second

    if (status & STATUS1_PSN_ANY)
    {
        *coeff = 3 + wave / 2 + ((status & STATUS1_TOXIC_POISON) ? 2 : 0);
        return RGB(20, 4, 26);
    }
    if (status & STATUS1_BURN)
    {
        *coeff = 3 + wave / 2;
        return RGB(31, 6, 2);
    }
    if (status & STATUS1_PARALYSIS)
    {
        *coeff = (timer % 40) < 4 ? 12 : 3; // a flash of sparks
        return RGB(31, 28, 0);
    }
    if (status & STATUS1_FREEZE)
    {
        *coeff = 9;
        return RGB(18, 27, 31);
    }
    if (status & STATUS1_FROSTBITE)
    {
        *coeff = 3 + wave / 2;
        return RGB(18, 27, 31);
    }
    if (status & STATUS1_SLEEP)
    {
        *coeff = 6;
        return RGB(4, 4, 12);
    }
    *coeff = 0;
    return 0;
}

// The palette back the way the map shows it (time of day, weather).
static void UntintPalette(u32 paletteNum)
{
    CpuFastCopy(&gPlttBufferUnfaded[OBJ_PLTT_ID(paletteNum)], &gPlttBufferFaded[OBJ_PLTT_ID(paletteNum)], PLTT_SIZE_4BPP);
    UpdateSpritePaletteWithWeather(paletteNum, FALSE);
}

static void ClearLooks(u32 side)
{
    if (sCombat.tintedPal[side] != 0)
    {
        if (!gPaletteFade.active)
            UntintPalette(sCombat.tintedPal[side] - 1);
        sCombat.tintedPal[side] = 0;
    }
    if (sCombat.pausedSprite[side] != 0)
    {
        struct Sprite *sprite = &gSprites[sCombat.pausedSprite[side] - 1];
        sprite->animPaused = FALSE;
        sprite->x2 = 0;
        sCombat.pausedSprite[side] = 0;
    }
}

static void ClearStatusLooks(void)
{
    ClearLooks(SIDE_ALLY);
    ClearLooks(SIDE_FOE);
}

static void UpdateLooks(u32 side)
{
    struct ObjectEvent *obj = SideObject(side);
    struct Sprite *sprite;
    u32 status, color, timer = sCombat.looksTimer + side * (LOOKS_EVERY / 2);
    u8 coeff, paletteNum;
    bool32 confused;

    if (obj == NULL || GetMonData(SideMon(side), MON_DATA_HP) == 0)
    {
        ClearLooks(side);
        return;
    }
    sprite = &gSprites[obj->spriteId];
    status = SideStatus(side);
    confused = sCombat.fighter[side].confusion != 0;
    paletteNum = sprite->oam.paletteNum;

    // The tint, put on again each frame over the map's own colors.
    if (sCombat.tintedPal[side] != 0 && sCombat.tintedPal[side] - 1 != paletteNum)
        ClearLooks(side);
    color = StatusTint(status, timer, &coeff);
    if (coeff == 0)
    {
        if (sCombat.tintedPal[side] != 0)
            ClearLooks(side);
    }
    else if (!gPaletteFade.active)
    {
        UntintPalette(paletteNum);
        BlendPalettesFine(1, &gPlttBufferFaded[OBJ_PLTT_ID(paletteNum)], &gPlttBufferFaded[OBJ_PLTT_ID(paletteNum)], coeff, color);
        sCombat.tintedPal[side] = paletteNum + 1;
    }

    // Asleep or frozen: it stands still. Paralyzed: it twitches. Confused: it sways.
    if (status & (STATUS1_SLEEP | STATUS1_FREEZE))
        sprite->animPaused = TRUE;
    else if (sCombat.pausedSprite[side] != 0 && !obj->frozen)
        sprite->animPaused = FALSE;
    if (confused)
        sprite->x2 = ((timer / 8) % 4 == 1) ? 1 : ((timer / 8) % 4 == 3) ? -1 : 0;
    else if (status & STATUS1_PARALYSIS)
        sprite->x2 = ((timer % 40) < 4) ? ((timer & 1) ? 1 : -1) : 0;
    else if (sCombat.pausedSprite[side] != 0)
        sprite->x2 = 0;
    if (status != 0 || confused)
        sCombat.pausedSprite[side] = obj->spriteId + 1;
    else if (sCombat.pausedSprite[side] != 0)
        sCombat.pausedSprite[side] = 0;

    // Now and then, an effect on it.
    if (timer % LOOKS_EVERY != 0 || !IsObjectFree(obj))
        return;
    if (status & STATUS1_PSN_ANY)
        StartEffectOn(obj, FLDEFF_BUBBLES);
    else if (status & STATUS1_BURN)
        StartEffectOn(obj, FLDEFF_ASH_PUFF);
    else if (status & (STATUS1_PARALYSIS | STATUS1_FREEZE | STATUS1_FROSTBITE))
        StartEffectOn(obj, FLDEFF_SPARKLE);
    else if ((status & STATUS1_SLEEP) && timer % (LOOKS_EVERY * 2) == 0)
        Emote(side, FOLLOWER_EMOTION_PENSIVE);
    if (confused && timer % (LOOKS_EVERY * 2) == LOOKS_EVERY)
        Emote(side, FOLLOWER_EMOTION_CURIOUS);
}

static void UpdateStatusLooks(void)
{
    sCombat.looksTimer++;
    if (sCombat.stumbleEmote[SIDE_ALLY] != 0)
        sCombat.stumbleEmote[SIDE_ALLY]--;
    if (sCombat.stumbleEmote[SIDE_FOE] != 0)
        sCombat.stumbleEmote[SIDE_FOE]--;
    UpdateLooks(SIDE_ALLY);
    UpdateLooks(SIDE_FOE);
}

static void LoseHp(u32 side, u32 damage)
{
    struct Pokemon *mon = SideMon(side);
    u32 hp = GetMonData(mon, MON_DATA_HP);
    hp = damage >= hp ? 0 : hp - damage;
    SetMonData(mon, MON_DATA_HP, &hp);
    if (damage != 0)
        Flicker(side);
}

// Either Pokémon out at 0 HP faints.
static void CheckFaints(void)
{
    if (gFieldCombat.state != FIELD_COMBAT_STATE_ACTIVE)
        return;
    if (AllyObject() != NULL && GetMonData(CurMon(), MON_DATA_HP) == 0)
        OnPlayerMonFainted(CurMon());
    // Against another player, their game says when its Pokémon faints (UpdatePvpFoe).
    if (gFieldCombat.state == FIELD_COMBAT_STATE_ACTIVE && !IsPvp() && EnemyObject() != NULL && GetMonData(EnemyMon(), MON_DATA_HP) == 0)
        OnEnemyFainted();
}

// --- Status ----------------------------------------------------------------

// Sleep, poison, burn, freezing, frostbite or paralysis, unless it already
// has one or its type keeps it off. TRUE if it took.
static bool32 TryInflictStatus(u32 side, enum MoveEffect effect, bool32 queue)
{
    struct Pokemon *mon = SideMon(side);
    u32 status;
    const u8 *what;
    u8 emotion;

    if (SideObject(side) == NULL || GetMonData(mon, MON_DATA_HP) == 0 || (SideStatus(side) & STATUS1_ANY))
        return FALSE;
    switch (effect)
    {
    case MOVE_EFFECT_SLEEP:
        status = STATUS1_SLEEP_TURN(1 + Random() % 3);
        what = COMPOUND_STRING(" fell asleep!");
        emotion = FOLLOWER_EMOTION_PENSIVE;
        break;
    case MOVE_EFFECT_POISON:
    case MOVE_EFFECT_TOXIC:
        if (MonHasType(mon, TYPE_POISON) || MonHasType(mon, TYPE_STEEL))
            return FALSE;
        status = effect == MOVE_EFFECT_TOXIC ? STATUS1_TOXIC_POISON : STATUS1_POISON;
        what = effect == MOVE_EFFECT_TOXIC ? COMPOUND_STRING(" was badly poisoned!") : COMPOUND_STRING(" was poisoned!");
        emotion = FOLLOWER_EMOTION_POISONED;
        break;
    case MOVE_EFFECT_BURN:
        if (MonHasType(mon, TYPE_FIRE))
            return FALSE;
        status = STATUS1_BURN;
        what = COMPOUND_STRING(" was burned!");
        emotion = FOLLOWER_EMOTION_ANGRY;
        break;
    case MOVE_EFFECT_FREEZE:
    case MOVE_EFFECT_FROSTBITE:
        if (MonHasType(mon, TYPE_ICE))
            return FALSE;
        status = effect == MOVE_EFFECT_FREEZE ? STATUS1_FREEZE : STATUS1_FROSTBITE;
        what = effect == MOVE_EFFECT_FREEZE ? COMPOUND_STRING(" was frozen solid!") : COMPOUND_STRING(" got frostbite!");
        emotion = FOLLOWER_EMOTION_SAD;
        break;
    case MOVE_EFFECT_PARALYSIS:
        if (MonHasType(mon, TYPE_ELECTRIC))
            return FALSE;
        status = STATUS1_PARALYSIS;
        what = COMPOUND_STRING(" is paralyzed!");
        emotion = FOLLOWER_EMOTION_SURPRISE;
        break;
    default:
        return FALSE;
    }
    SetMonData(mon, MON_DATA_STATUS, &status);
    sCombat.fighter[side].toxic = 0;
    SideMessage(side, what, queue);
    Emote(side, emotion);
    return TRUE;
}

static bool32 TryConfuse(u32 side, bool32 queue)
{
    if (SideObject(side) == NULL || sCombat.fighter[side].confusion != 0)
        return FALSE;
    sCombat.fighter[side].confusion = 2 + Random() % 4;
    SideMessage(side, COMPOUND_STRING(" is confused!"), queue);
    Emote(side, FOLLOWER_EMOTION_CURIOUS);
    return TRUE;
}

// Raises or lowers the stats an effect names. TRUE if any changed.
static bool32 ChangeStages(u32 side, const struct AdditionalEffect *effect, bool32 up, bool32 queue)
{
    static const u8 *const sStatNames[STAGE_COUNT] = {
        COMPOUND_STRING("ATTACK"), COMPOUND_STRING("DEFENSE"), COMPOUND_STRING("SP. ATK"), COMPOUND_STRING("SP. DEF"),
        COMPOUND_STRING("SPEED"), COMPOUND_STRING("accuracy"), COMPOUND_STRING("evasion"),
    };
    u8 amounts[STAGE_COUNT];
    s32 i, first = -1, count = 0;
    u8 text[40];

    if (SideObject(side) == NULL)
        return FALSE;
    amounts[STAGE_ATK] = effect->attack;
    amounts[STAGE_DEF] = effect->defense;
    amounts[STAGE_SPATK] = effect->spAtk;
    amounts[STAGE_SPDEF] = effect->spDef;
    amounts[STAGE_SPEED] = effect->speed;
    amounts[STAGE_ACC] = effect->accuracy;
    amounts[STAGE_EVA] = effect->evasion;
    for (i = 0; i < STAGE_COUNT; i++)
    {
        s32 stage = sCombat.fighter[side].stages[i];
        s32 next;
        if (amounts[i] == 0)
            continue;
        next = up ? min(stage + amounts[i], 6) : max(stage - amounts[i], -6);
        if (next == stage)
            continue;
        sCombat.fighter[side].stages[i] = next;
        if (first < 0)
            first = i;
        count++;
    }
    if (first < 0)
    {
        SideMessage(side, up ? COMPOUND_STRING("'s stats won't go up!") : COMPOUND_STRING("'s stats won't go down!"), queue);
        return FALSE;
    }
    StringCopy(text, COMPOUND_STRING("'s "));
    StringAppend(text, count > 1 ? COMPOUND_STRING("stats") : sStatNames[first]);
    StringAppend(text, up ? COMPOUND_STRING(" rose!") : COMPOUND_STRING(" fell!"));
    SideMessage(side, text, queue);
    Emote(side, up ? FOLLOWER_EMOTION_HAPPY : FOLLOWER_EMOTION_UPSET);
    PlaySE(up ? SE_M_STAT_INCREASE : SE_M_STAT_DECREASE);
    return TRUE;
}

// What a damaging move does on top of its damage: Ember's burn, Bite's
// flinch, Crunch's lowered Defense, Close Combat's own drops.
static void ApplySecondaryEffects(u32 atkSide, u32 defSide, enum Move move)
{
    u32 i, count = GetMoveAdditionalEffectCount(move);

    for (i = 0; i < count; i++)
    {
        const struct AdditionalEffect *effect = GetMoveAdditionalEffectById(move, i);
        u32 side = effect->self ? atkSide : defSide;
        if (effect->chance != 0 && Random() % 100 >= effect->chance)
            continue;
        switch (effect->moveEffect)
        {
        case MOVE_EFFECT_SLEEP:
        case MOVE_EFFECT_POISON:
        case MOVE_EFFECT_BURN:
        case MOVE_EFFECT_FREEZE:
        case MOVE_EFFECT_PARALYSIS:
        case MOVE_EFFECT_TOXIC:
        case MOVE_EFFECT_FROSTBITE:
            TryInflictStatus(side, effect->moveEffect, TRUE);
            break;
        case MOVE_EFFECT_CONFUSION:
            TryConfuse(side, TRUE);
            break;
        case MOVE_EFFECT_FLINCH:
            // It is knocked off balance for a moment longer.
            if (side == SIDE_FOE)
                sCombat.enemyStun = STUN_FRAMES * 3;
            else
                sCombat.allyStun = STUN_FRAMES * 3;
            break;
        case MOVE_EFFECT_STAT_PLUS:
        case MOVE_EFFECT_STAT_MINUS:
            ChangeStages(side, effect, effect->moveEffect == MOVE_EFFECT_STAT_PLUS, TRUE);
            break;
        default:
            break;
        }
    }
}

// A status move: sleep and paralysis powders, Growl, Swords Dance, Recover...
static void UseStatusMove(u32 atkSide, enum Move move)
{
    u32 defSide = atkSide == SIDE_ALLY ? SIDE_FOE : SIDE_ALLY;
    struct Pokemon *mon = SideMon(atkSide);
    u32 i, count, maxHp = GetMonData(mon, MON_DATA_MAX_HP), hp = GetMonData(mon, MON_DATA_HP);
    bool32 worked = FALSE;

    SetAttackMessage(mon, atkSide == SIDE_FOE, move, TRUE, UQ_4_12(1.0));
    sCombat.lastHit = TRUE;
    sCombat.lastEffectiveness = UQ_4_12(1.0);
    if (!TargetsUser(move) && !RollAccuracy(move, atkSide, defSide))
    {
        sCombat.lastHit = FALSE;
        SideMessage(defSide, COMPOUND_STRING(" avoided it!"), TRUE);
        return;
    }
    switch (GetMoveEffect(move))
    {
    case EFFECT_NON_VOLATILE_STATUS:
        worked = TryInflictStatus(defSide, GetMoveNonVolatileStatus(move), TRUE);
        break;
    case EFFECT_CONFUSE:
        worked = TryConfuse(defSide, TRUE);
        break;
    case EFFECT_STAT_CHANGE:
        count = GetMoveAdditionalEffectCount(move);
        for (i = 0; i < count; i++)
        {
            const struct AdditionalEffect *effect = GetMoveAdditionalEffectById(move, i);
            u32 side = (effect->self || TargetsUser(move)) ? atkSide : defSide;
            if (effect->moveEffect == STAT_CHANGE_EFFECT_PLUS || effect->moveEffect == MOVE_EFFECT_STAT_PLUS)
                worked |= ChangeStages(side, effect, TRUE, TRUE);
            else if (effect->moveEffect == STAT_CHANGE_EFFECT_MINUS || effect->moveEffect == MOVE_EFFECT_STAT_MINUS)
                worked |= ChangeStages(side, effect, FALSE, TRUE);
        }
        return; // ChangeStages said what happened
    case EFFECT_RESTORE_HP:
    case EFFECT_SOFTBOILED:
        if (hp < maxHp)
        {
            hp = min(hp + max(maxHp / 2, 1), maxHp);
            SetMonData(mon, MON_DATA_HP, &hp);
            SideMessage(atkSide, COMPOUND_STRING(" regained health!"), TRUE);
            Emote(atkSide, FOLLOWER_EMOTION_HAPPY);
            PlaySE(SE_USE_ITEM);
            worked = TRUE;
        }
        break;
    case EFFECT_REST:
        if (hp < maxHp || (SideStatus(atkSide) & STATUS1_ANY))
        {
            u32 status = STATUS1_SLEEP_TURN(2);
            SetMonData(mon, MON_DATA_HP, &maxHp);
            SetMonData(mon, MON_DATA_STATUS, &status);
            SideMessage(atkSide, COMPOUND_STRING(" slept and got healthy!"), TRUE);
            Emote(atkSide, FOLLOWER_EMOTION_PENSIVE);
            worked = TRUE;
        }
        break;
    default:
        break;
    }
    if (!worked)
        QueueMessage(COMPOUND_STRING("But it failed!"));
}

// Damage, knockback, effects, sounds.
// Absorb, Mega Drain, Giga Drain, Drain Punch, Dream Eater...: the share of
// the damage dealt that goes back to the user, in percent (0: none).
static u32 DrainPercent(enum Move move)
{
    u32 i, count;

    if (move == MOVE_NONE)
        return 0;
    count = GetMoveAdditionalEffectCount(move);
    for (i = 0; i < count; i++)
    {
        const struct AdditionalEffect *effect = GetMoveAdditionalEffectById(move, i);
        if (effect->moveEffect == MOVE_EFFECT_ABSORB)
            return effect->argument.absorbPercentage != 0 ? effect->argument.absorbPercentage : 50;
    }
    return 0;
}

// The user drinks in part of the damage, with a sparkle on it.
static void Drain(u32 atkSide, enum Move move, u32 damage)
{
    struct Pokemon *mon = SideMon(atkSide);
    struct ObjectEvent *obj = SideObject(atkSide);
    u32 hp = GetMonData(mon, MON_DATA_HP), maxHp = GetMonData(mon, MON_DATA_MAX_HP);
    u32 percent = DrainPercent(move);

    if (percent == 0 || damage == 0 || hp == 0 || hp >= maxHp)
        return;
    hp = min(hp + max(damage * percent / 100, 1), maxHp);
    SetMonData(mon, MON_DATA_HP, &hp);
    SideMessage(atkSide, COMPOUND_STRING(" drained the foe's energy!"), TRUE);
    if (obj != NULL)
        StartEffectOn(obj, FLDEFF_SPARKLE);
    PlaySE(SE_M_GIGA_DRAIN);
}

static void UseDamagingMove(u32 atkSide, enum Move move)
{
    u32 defSide = atkSide == SIDE_ALLY ? SIDE_FOE : SIDE_ALLY;
    struct Pokemon *attacker = SideMon(atkSide), *defender = SideMon(defSide);
    struct ObjectEvent *atkObj = SideObject(atkSide), *defObj = SideObject(defSide);
    uq4_12_t effectiveness = UQ_4_12(1.0);
    bool32 hit = RollAccuracy(move, atkSide, defSide);
    u32 damage = 0;

    // Dream Eater only works on a sleeping target.
    if (move != MOVE_NONE && GetMoveEffect(move) == EFFECT_DREAM_EATER && !(SideStatus(defSide) & STATUS1_SLEEP))
        hit = FALSE;
    if (hit)
    {
        damage = CalcDamage(atkSide, defSide, move, &effectiveness);
        damage = min(damage, GetMonData(defender, MON_DATA_HP)); // what it really took, for draining
        LoseHp(defSide, damage);
        if (damage != 0)
        {
            enum Direction away = DirectionToward(atkObj->currentCoords.x, atkObj->currentCoords.y,
                                                  defObj->currentCoords.x, defObj->currentCoords.y, FALSE);
            if (away == DIR_NONE)
                away = atkObj->facingDirection;
            if (defSide == SIDE_ALLY)
            {
                sCombat.allyStun = STUN_FRAMES;
                sCombat.allyKnock = away;
                gFieldCombat.hitsTaken++;
            }
            else
            {
                sCombat.enemyStun = STUN_FRAMES;
                sCombat.enemyKnock = away;
                sCombat.enemyWindup = 0; // a hit interrupts its wind-up
                gFieldCombat.hitsLanded++;
            }
            if (effectiveness > UQ_4_12(1.0) || damage * 4 >= GetMonData(defender, MON_DATA_MAX_HP))
                StartShake();
            ShowHitEffect(defObj, move, effectiveness);
            // Fire thaws a frozen Pokémon.
            if (move != MOVE_NONE && GetMoveType(move) == TYPE_FIRE && (SideStatus(defSide) & STATUS1_FREEZE))
            {
                u32 status = 0;
                SetMonData(defender, MON_DATA_STATUS, &status);
            }
        }
        PlayHitSound(effectiveness);
    }
    SetAttackMessage(attacker, atkSide == SIDE_FOE, move, hit, effectiveness);
    sCombat.lastHit = hit;
    sCombat.lastEffectiveness = effectiveness;
    if (hit)
        Drain(atkSide, move, damage);
    if (hit && damage != 0 && move != MOVE_NONE && GetMonData(defender, MON_DATA_HP) != 0)
        ApplySecondaryEffects(atkSide, defSide, move);
    if (move == MOVE_NONE && hit)
    {
        // Struggle: a quarter of its own HP.
        LoseHp(atkSide, max(GetMonData(attacker, MON_DATA_MAX_HP) / 4, 1));
        SideMessage(atkSide, COMPOUND_STRING(" is hit with recoil!"), TRUE);
    }
}

// The move goes off: the attacker is in range and able to act.
static void UseMove(u32 atkSide, enum Move move)
{
    SpendPP(SideMon(atkSide), move);
    if (move != MOVE_NONE && GetMoveCategory(move) == DAMAGE_CATEGORY_STATUS)
        UseStatusMove(atkSide, move);
    else
        UseDamagingMove(atkSide, move);
    CheckFaints();
}

// Sleep, freezing, paralysis and confusion, when it goes to attack. FALSE:
// it doesn't (the cooldown still runs).
static bool32 CanAct(u32 side)
{
    u32 status = SideStatus(side);

    if (status & STATUS1_SLEEP)
    {
        SideMessage(side, COMPOUND_STRING(" is fast asleep."), FALSE);
        Emote(side, FOLLOWER_EMOTION_PENSIVE);
        return FALSE;
    }
    if (status & STATUS1_FREEZE)
    {
        SideMessage(side, COMPOUND_STRING(" is frozen solid!"), FALSE);
        return FALSE;
    }
    if ((status & STATUS1_PARALYSIS) && Random() % 4 == 0)
    {
        SideMessage(side, COMPOUND_STRING(" can't move!"), FALSE);
        Emote(side, FOLLOWER_EMOTION_SURPRISE);
        return FALSE;
    }
    if (sCombat.fighter[side].confusion != 0 && Random() % 3 == 0)
    {
        // A typeless 40-power hit on itself.
        struct Pokemon *mon = SideMon(side);
        u32 atk = Staged(GetMonData(mon, MON_DATA_ATK), sCombat.fighter[side].stages[STAGE_ATK]);
        u32 def = max(Staged(GetMonData(mon, MON_DATA_DEF), sCombat.fighter[side].stages[STAGE_DEF]), 1);
        u32 damage = ((2 * GetMonData(mon, MON_DATA_LEVEL) / 5 + 2) * 40 * atk / def) / 50 + 2;
        LoseHp(side, damage);
        SideMessage(side, COMPOUND_STRING(" hurt itself!"), FALSE);
        Emote(side, FOLLOWER_EMOTION_CURIOUS);
        PlaySE(SE_EFFECTIVE);
        CheckFaints();
        return FALSE;
    }
    return TRUE;
}

// Every TURN_FRAMES: sleep and confusion wear off, poison and burns hurt,
// a frozen Pokémon may thaw.
static void TickStatus(u32 side)
{
    struct Pokemon *mon = SideMon(side);
    u32 status = SideStatus(side), maxHp = GetMonData(mon, MON_DATA_MAX_HP), damage = 0;
    struct Fighter *fighter = &sCombat.fighter[side];

    if (SideObject(side) == NULL || GetMonData(mon, MON_DATA_HP) == 0)
        return;
    if (status & STATUS1_SLEEP)
    {
        status--;
        SetMonData(mon, MON_DATA_STATUS, &status);
        if (!(status & STATUS1_SLEEP))
            SideMessage(side, COMPOUND_STRING(" woke up!"), TRUE);
    }
    else if (status & STATUS1_FREEZE)
    {
        if (Random() % 5 == 0)
        {
            status &= ~STATUS1_FREEZE;
            SetMonData(mon, MON_DATA_STATUS, &status);
            SideMessage(side, COMPOUND_STRING(" thawed out!"), TRUE);
        }
    }
    else if (status & STATUS1_TOXIC_POISON)
    {
        fighter->toxic = min(fighter->toxic + 1, 15);
        damage = max(maxHp * fighter->toxic / 16, 1);
    }
    else if (status & STATUS1_POISON)
    {
        damage = max(maxHp / 8, 1);
    }
    else if (status & (STATUS1_BURN | STATUS1_FROSTBITE))
    {
        damage = max(maxHp / 16, 1);
    }
    if (damage != 0)
    {
        LoseHp(side, damage);
        SideMessage(side, (status & STATUS1_PSN_ANY) ? COMPOUND_STRING(" is hurt by poison!")
                                                     : COMPOUND_STRING(" is hurt by its burn!"), TRUE);
        Emote(side, (status & STATUS1_PSN_ANY) ? FOLLOWER_EMOTION_POISONED : FOLLOWER_EMOTION_SAD);
    }
    if (fighter->confusion != 0 && --fighter->confusion == 0)
        SideMessage(side, COMPOUND_STRING(" snapped out of it!"), TRUE);
}

// Asleep or frozen: it can't move at all.
static bool32 IsImmobile(u32 side)
{
    return (SideStatus(side) & (STATUS1_SLEEP | STATUS1_FREEZE)) != 0;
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
    sCombat.playerCooldown = Cooldown(PLAYER_COOLDOWN_BASE, SIDE_ALLY, move);
    if (!CanAct(SIDE_ALLY))
        return;
    if (IsObjectFree(ally))
    {
        enum Direction dir = DirectionToward(ally->currentCoords.x, ally->currentCoords.y,
                                             obj->currentCoords.x, obj->currentCoords.y, FALSE);
        if (dir == DIR_NONE)
            dir = ally->facingDirection;
        ObjectEventSetHeldMovement(ally, GetFaceDirectionMovementAction(dir));
    }
    if (IsPvp())
        PvpAttack(move);
    else
        UseMove(SIDE_ALLY, move);
}

// The opponent's wind-up is over: it lands if the player's Pokémon is still
// in range.
static void ResolveEnemyAttack(struct ObjectEvent *obj)
{
    struct Pokemon *mon = PlayerMon();
    struct ObjectEvent *ally = AllyObject();
    enum Move move = sCombat.enemyMove;

    sCombat.enemyCooldown = Cooldown(ENEMY_COOLDOWN_BASE, SIDE_FOE, move) + Random() % 24;
    PickEnemyMove();
    if (mon == NULL || ally == NULL)
        return;
    if (Distance(obj, ally) > (s32)MoveRange(move))
    {
        SpendPP(EnemyMon(), move);
        SideMessage(SIDE_ALLY, COMPOUND_STRING(" dodged!"), FALSE);
        PlaySE(SE_M_TAIL_WHIP);
        return;
    }
    if (move != MOVE_NONE && GetMoveCategory(move) == DAMAGE_CATEGORY_STATUS)
        sCombat.fighter[SIDE_FOE].statusUses++;
    UseMove(SIDE_FOE, move);
}

static void UpdateEnemy(void)
{
    struct ObjectEvent *obj = EnemyObject();
    struct ObjectEvent *ally = AllyObject();
    s32 dist;

    if (IsPvp())
    {
        UpdatePvpFoe(); // the other player moves it
        return;
    }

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
    if (IsImmobile(SIDE_FOE))
    {
        if (sCombat.enemyCooldown == 0)
        {
            sCombat.enemyCooldown = ENEMY_COOLDOWN_BASE;
            CanAct(SIDE_FOE); // "fast asleep" / "frozen solid"
        }
        return;
    }

    dist = Distance(obj, ally);
    if (dist > (s32)MoveRange(sCombat.enemyMove))
    {
        // Faster Pokémon close in at a run; a confused one stumbles about.
        if (sCombat.fighter[SIDE_FOE].confusion != 0 && Random() % 3 == 0)
        {
            TryStep(obj, ConfusedStep(SIDE_FOE, DIR_SOUTH + Random() % 4), FALSE);
            return;
        }
        StepToward(obj, ally, EffectiveSpeed(SIDE_FOE) > EffectiveSpeed(SIDE_ALLY));
        return;
    }
    if (!TargetsUser(sCombat.enemyMove))
        FaceToward(obj, ally);
    if (sCombat.enemyCooldown == 0 && IsObjectFree(obj))
    {
        if (!CanAct(SIDE_FOE))
        {
            sCombat.enemyCooldown = Cooldown(ENEMY_COOLDOWN_BASE, SIDE_FOE, sCombat.enemyMove);
            return;
        }
        // It rears up: the hit lands WINDUP_FRAMES later.
        ObjectEventSetHeldMovement(obj, GetJumpInPlaceMovementAction(obj->facingDirection));
        ShowWindupIcon(obj);
        sCombat.enemyWindup = WINDUP_FRAMES;
    }
}

// A status move that would do nothing now: the target already has a status
// or is confused, or it has used enough of them on this Pokémon.
static bool32 IsPointlessStatusMove(enum Move move)
{
    if (move == MOVE_NONE || GetMoveCategory(move) != DAMAGE_CATEGORY_STATUS)
        return FALSE;
    if (sCombat.fighter[SIDE_FOE].statusUses >= 2)
        return TRUE;
    switch (GetMoveEffect(move))
    {
    case EFFECT_NON_VOLATILE_STATUS:
        return (SideStatus(SIDE_ALLY) & STATUS1_ANY) != 0;
    case EFFECT_CONFUSE:
        return sCombat.fighter[SIDE_ALLY].confusion != 0;
    case EFFECT_RESTORE_HP:
    case EFFECT_SOFTBOILED:
    case EFFECT_REST:
        return GetMonData(EnemyMon(), MON_DATA_HP) * 2 > GetMonData(EnemyMon(), MON_DATA_MAX_HP);
    default:
        return FALSE;
    }
}

// Picks the move the opponent goes for next (after each attack): a random
// one it has PP for, not a pointless status move.
static void PickEnemyMove(void)
{
    struct Pokemon *mon = EnemyMon();
    u32 i;

    for (i = 0; i < 6; i++)
    {
        enum Move move = GetUsableMove(mon, Random() % MAX_MON_MOVES);
        if (!IsPointlessStatusMove(move))
        {
            sCombat.enemyMove = move;
            return;
        }
    }
    for (i = 0; i < MAX_MON_MOVES; i++)
    {
        enum Move move = GetMonData(mon, MON_DATA_MOVE1 + i);
        if (IsDamagingMove(move) && IsUsableSlot(mon, i))
        {
            sCombat.enemyMove = move;
            return;
        }
    }
    sCombat.enemyMove = GetUsableMove(mon, 0);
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
// Confused, it stumbles: now and then it lurches a step in a random
// direction instead of where it meant to go, with a "?" over its head.
static enum Direction ConfusedStep(u32 side, enum Direction dir)
{
    if (sCombat.fighter[side].confusion == 0 || dir == DIR_NONE || Random() % 3 != 0)
        return dir;
    if (sCombat.stumbleEmote[side] == 0)
    {
        Emote(side, FOLLOWER_EMOTION_CURIOUS);
        sCombat.stumbleEmote[side] = 50;
    }
    return DIR_SOUTH + Random() % 4;
}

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
    if (sCombat.picking || !IsObjectFree(ally) || IsImmobile(SIDE_ALLY))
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
    dir = ConfusedStep(SIDE_ALLY, dir);

    x = ally->currentCoords.x;
    y = ally->currentCoords.y;
    MoveCoords(dir, &x, &y);
    if (WithinLeash(x, y) && CanWalk(ally, dir))
    {
        // Paralysis slows it to a walk.
        ObjectEventSetHeldMovement(ally, (SideStatus(SIDE_ALLY) & STATUS1_PARALYSIS) ? GetWalkNormalMovementAction(dir)
                                                                                     : GetWalkFastMovementAction(dir));
    }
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
    if (sCombat.safari)
        return gNumSafariBalls != 0 ? ITEM_SAFARI_BALL : ITEM_NONE;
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
    if (sCombat.firstBattle || sCombat.facility || (WE_FLAG_NO_CATCHING != 0 && FlagGet(WE_FLAG_NO_CATCHING)))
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

    if (ball == ITEM_SAFARI_BALL)
        gNumSafariBalls--;
    else
        RemoveBagItem(ball, 1);
    PlaySE(SE_BALL_THROW);
    sCombat.playerCooldown = PLAYER_COOLDOWN_BASE * 2;
    multiplier = ball == ITEM_ULTRA_BALL ? 20 : ((ball == ITEM_GREAT_BALL || ball == ITEM_SAFARI_BALL) ? 15 : 10);
    maxHp = GetMonData(enemy, MON_DATA_MAX_HP);
    hp = GetMonData(enemy, MON_DATA_HP);
    // Gen 3's catch rate, without status: 0-255 out of 255.
    odds = (3 * maxHp - 2 * hp) * gSpeciesInfo[GetMonData(enemy, MON_DATA_SPECIES)].catchRate * multiplier / (3 * maxHp * 10);
    if (Random() % 255 >= odds)
    {
        SetMessage(COMPOUND_STRING("It broke free!"));
        if (sCombat.safari && gNumSafariBalls == 0)
        {
            QueueMessage(COMPOUND_STRING("Out of SAFARI BALLS!"));
            EndCombat(B_OUTCOME_NO_SAFARI_BALLS);
        }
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

    if (IsPvp())
    {
        TryForfeit();
        return;
    }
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
    speed = mon ? EffectiveSpeed(SIDE_ALLY) : 0;
    enemySpeed = EffectiveSpeed(SIDE_FOE);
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

// --- Fights between players --------------------------------------------------

static bool32 SendOutLead(void);
static void BeginCommon(enum FieldCombatKind kind);
static void DetachScript(void);
//
// Two players online fight on the map where they stand (the talk menu's
// Battle, data/scripts/netplay.inc). Each game moves its own Pokémon and
// owns its HP and status; the other one shows it where that game says it is
// (PVP_STATE, a few times a second and on every change). The attacker rolls
// its own attacks, as against the computer, and tells the target's game what
// happened (PVP_HIT): the damage, a status, confusion, stat changes, which
// way it is knocked back. Both parties are sent at the start; the players'
// own parties are as they were afterwards, as after a link battle.

#define PVP_SYNC_FRAMES     20       // a state packet at least this often
#define PVP_START_TIMEOUT   (20 * 60)
#define PVP_SILENCE_TIMEOUT (10 * 60) // nothing from the other game for this long: it left
#define PVP_FORFEIT_FRAMES  120      // press B again within this to give up
#define PVP_OUTBOX_SIZE     8
#define PVP_PARTY_PACKETS   (PARTY_SIZE * 2)

// PVP_HIT cmd[3]
#define PVP_HIT_LANDED      (1 << 0)
#define PVP_HIT_STATUS      (1 << 1) // cmd[2] is the target's status now
#define PVP_HIT_CONFUSION   (1 << 2) // cmd[6] is its confusion now
#define PVP_HIT_FLINCH      (1 << 3)
#define PVP_HIT_KNOCK_SHIFT 4        // 3 bits: DIR_*
#define PVP_HIT_EFF_SHIFT   8        // 5 bits: effectiveness >> 10
#define PVP_HIT_SLOT_SHIFT  13       // 3 bits: the party slot it was aimed at

// PVP_STATE cmd[2]
#define PVP_STATE_OUT       (1 << 8) // its Pokémon is out on the map

// PVP_END cmd[0]
#define PVP_END_FAINTED     1
#define PVP_END_GAVE_UP     2

struct PvpPacket
{
    u8 kind;
    u16 cmd[CMD_LENGTH];
};

struct PvpPeer
{
    s16 x, y;
    u8 facing;
    u8 elevation;
    u8 slot;
    bool8 out;
};

struct PvpState
{
    u8 sent;            // party packets sent, then READY
    bool8 peerReady;
    bool8 gotState;
    bool8 started;      // both Pokémon went out: the result counts
    u8 hitsSent;
    u8 hitsTaken;
    u8 peerEnd;         // PVP_END_* from the other game
    u8 forfeitTimer;
    bool8 gaveUp;
    u16 timer;
    u16 silence;
    u16 syncTimer;
    u16 lastState[CMD_LENGTH];
    struct PvpPeer peer;
    u8 outHead;
    u8 outCount;
    struct PvpPacket outbox[PVP_OUTBOX_SIZE];
};

static EWRAM_DATA struct PvpState sPvp = {0};
static EWRAM_DATA struct Pokemon sPvpSavedParty[PARTY_SIZE] = {0};

static bool32 IsPvp(void)
{
    return gFieldCombat.kind == FIELD_COMBAT_PVP;
}

static void BufferPvpMessage(u8 *text, const u8 *what)
{
    Netplay_BufferSessionPeerName(text);
    StringAppend(text, what);
}

// Hits and the end must arrive: they wait here while the ring is full.
static void PvpQueue(u8 kind, const u16 *cmd)
{
    struct PvpPacket *packet;

    if (sPvp.outCount >= PVP_OUTBOX_SIZE)
        return;
    packet = &sPvp.outbox[(sPvp.outHead + sPvp.outCount) % PVP_OUTBOX_SIZE];
    packet->kind = kind;
    memcpy(packet->cmd, cmd, sizeof(packet->cmd));
    sPvp.outCount++;
}

static void PvpFlush(void)
{
    while (sPvp.outCount != 0)
    {
        struct PvpPacket *packet = &sPvp.outbox[sPvp.outHead];
        if (!Netplay_SendSessionPacket(packet->kind, 0, packet->cmd))
            return;
        sPvp.outHead = (sPvp.outHead + 1) % PVP_OUTBOX_SIZE;
        sPvp.outCount--;
    }
}

static u16 PackNibbles(const s8 *values, u32 count)
{
    u32 i;
    u16 packed = 0;
    for (i = 0; i < count; i++)
        packed |= (values[i] & 0xF) << (4 * i);
    return packed;
}

static s8 Nibble(u16 packed, u32 i)
{
    s32 value = (packed >> (4 * i)) & 0xF;
    return value >= 8 ? value - 16 : value;
}

// Half of the Pokémon in our party slot `slot`, for the other game.
static void PackPartyMon(u32 slot, u32 part, u16 *cmd)
{
    struct Pokemon *mon = &gParties[B_TRAINER_PLAYER][slot];
    u32 i;

    memset(cmd, 0, CMD_LENGTH * sizeof(u16));
    if (GetMonData(mon, MON_DATA_SPECIES) == SPECIES_NONE || GetMonData(mon, MON_DATA_IS_EGG))
        return;
    if (part == 0)
    {
        cmd[0] = GetMonData(mon, MON_DATA_SPECIES);
        cmd[1] = GetMonData(mon, MON_DATA_LEVEL) | (IsMonShiny(mon) << 7) | ((GetMonData(mon, MON_DATA_PERSONALITY) & 0xFF) << 8);
        cmd[2] = GetMonData(mon, MON_DATA_HP);
        cmd[3] = GetMonData(mon, MON_DATA_MAX_HP);
        cmd[4] = GetMonData(mon, MON_DATA_STATUS);
        cmd[5] = GetMonData(mon, MON_DATA_ATK);
        cmd[6] = GetMonData(mon, MON_DATA_DEF);
        cmd[7] = GetMonData(mon, MON_DATA_SPATK);
        return;
    }
    cmd[0] = GetMonData(mon, MON_DATA_SPDEF);
    cmd[1] = GetMonData(mon, MON_DATA_SPEED);
    for (i = 0; i < MAX_MON_MOVES; i++)
    {
        cmd[2 + i] = GetMonData(mon, MON_DATA_MOVE1 + i);
        cmd[6 + i / 2] |= GetMonData(mon, MON_DATA_PP1 + i) << (8 * (i % 2));
    }
}

// The other player's Pokémon, as their game sent it.
static void ReadPartyMon(u32 slot, u32 part, const u16 *cmd)
{
    struct Pokemon *mon = &gParties[B_TRAINER_OPPONENT_A][slot];
    u32 i;

    if (part == 0)
    {
        u8 shiny = (cmd[1] >> 7) & 1;
        u32 status = cmd[4];
        ZeroMonData(mon);
        if (cmd[0] == SPECIES_NONE || cmd[0] >= NUM_SPECIES)
            return;
        CreateMon(mon, cmd[0], cmd[1] & 0x7F, cmd[1] >> 8, OTID_STRUCT_PRESET(0));
        SetMonData(mon, MON_DATA_IS_SHINY, &shiny);
        SetMonData(mon, MON_DATA_MAX_HP, &cmd[3]);
        SetMonData(mon, MON_DATA_HP, &cmd[2]);
        SetMonData(mon, MON_DATA_STATUS, &status);
        SetMonData(mon, MON_DATA_ATK, &cmd[5]);
        SetMonData(mon, MON_DATA_DEF, &cmd[6]);
        SetMonData(mon, MON_DATA_SPATK, &cmd[7]);
        return;
    }
    if (GetMonData(mon, MON_DATA_SPECIES) == SPECIES_NONE)
        return;
    SetMonData(mon, MON_DATA_SPDEF, &cmd[0]);
    SetMonData(mon, MON_DATA_SPEED, &cmd[1]);
    for (i = 0; i < MAX_MON_MOVES; i++)
    {
        u8 pp = cmd[6 + i / 2] >> (8 * (i % 2));
        SetMonData(mon, MON_DATA_MOVE1 + i, &cmd[2 + i]);
        SetMonData(mon, MON_DATA_PP1 + i, &pp);
    }
}

// Where our Pokémon is and how it is doing.
static void PvpSendState(void)
{
    struct ObjectEvent *ally = AllyObject();
    struct ObjectEvent *player = &gObjectEvents[gPlayerAvatar.objectEventId];
    struct ObjectEvent *at = ally != NULL ? ally : player;
    struct Pokemon *mon = CurMon();
    const struct Fighter *fighter = &sCombat.fighter[SIDE_ALLY];
    u16 cmd[CMD_LENGTH];

    cmd[0] = at->currentCoords.x;
    cmd[1] = at->currentCoords.y;
    cmd[2] = at->facingDirection | (at->currentElevation << 4) | (ally != NULL ? PVP_STATE_OUT : 0);
    cmd[3] = gFieldCombat.playerSlot | (sPvp.hitsTaken << 8);
    cmd[4] = GetMonData(mon, MON_DATA_HP);
    cmd[5] = GetMonData(mon, MON_DATA_STATUS);
    cmd[6] = PackNibbles(&fighter->stages[0], 4);
    cmd[7] = PackNibbles(&fighter->stages[4], 3) | (min(fighter->confusion, 15) << 12);
    if (sPvp.syncTimer < PVP_SYNC_FRAMES && memcmp(cmd, sPvp.lastState, sizeof(cmd)) == 0)
        return;
    if (sPvp.outCount != 0 || !Netplay_SendSessionPacket(NETPLAY_PACKET_PVP_STATE, 0, cmd))
        return;
    memcpy(sPvp.lastState, cmd, sizeof(cmd));
    sPvp.syncTimer = 0;
}

static void PvpReadState(const u16 *cmd)
{
    struct Pokemon *mon;
    u32 slot = cmd[3] & 0xFF;
    u32 i;

    if (slot >= PARTY_SIZE)
        return;
    sPvp.peer.x = cmd[0];
    sPvp.peer.y = cmd[1];
    sPvp.peer.facing = cmd[2] & 0xF;
    sPvp.peer.elevation = (cmd[2] >> 4) & 0xF;
    sPvp.peer.out = (cmd[2] & PVP_STATE_OUT) != 0;
    sPvp.peer.slot = slot;
    sPvp.gotState = TRUE;
    // Until it has seen all our hits, its HP is from before one of them.
    if ((cmd[3] >> 8) != sPvp.hitsSent)
        return;
    mon = &gParties[B_TRAINER_OPPONENT_A][slot];
    if (GetMonData(mon, MON_DATA_SPECIES) != SPECIES_NONE)
    {
        u32 hp = min(cmd[4], GetMonData(mon, MON_DATA_MAX_HP)), status = cmd[5];
        SetMonData(mon, MON_DATA_HP, &hp);
        SetMonData(mon, MON_DATA_STATUS, &status);
    }
    if (slot == gFieldCombat.enemyPartyIndex)
    {
        for (i = 0; i < STAGE_COUNT; i++)
            sCombat.fighter[SIDE_FOE].stages[i] = Nibble(i < 4 ? cmd[6] : cmd[7], i % 4);
        sCombat.fighter[SIDE_FOE].confusion = cmd[7] >> 12;
    }
}

// What a status the other player's attack gave ours is called.
static const u8 *StatusText(u32 status, u8 *emotion)
{
    *emotion = FOLLOWER_EMOTION_SAD;
    if (status & STATUS1_SLEEP)
    {
        *emotion = FOLLOWER_EMOTION_PENSIVE;
        return COMPOUND_STRING(" fell asleep!");
    }
    if (status & STATUS1_TOXIC_POISON)
    {
        *emotion = FOLLOWER_EMOTION_POISONED;
        return COMPOUND_STRING(" was badly poisoned!");
    }
    if (status & STATUS1_POISON)
    {
        *emotion = FOLLOWER_EMOTION_POISONED;
        return COMPOUND_STRING(" was poisoned!");
    }
    if (status & STATUS1_BURN)
    {
        *emotion = FOLLOWER_EMOTION_ANGRY;
        return COMPOUND_STRING(" was burned!");
    }
    if (status & STATUS1_FREEZE)
        return COMPOUND_STRING(" was frozen solid!");
    if (status & STATUS1_FROSTBITE)
        return COMPOUND_STRING(" got frostbite!");
    *emotion = FOLLOWER_EMOTION_SURPRISE;
    return COMPOUND_STRING(" is paralyzed!");
}

// Our attack went off on our copy of their Pokémon: their game hears what
// it did. Their Pokémon is theirs to move, so no knockback here.
static void PvpAttack(enum Move move)
{
    struct Pokemon *foe = EnemyMon();
    struct Fighter before = sCombat.fighter[SIDE_FOE];
    u32 hp = GetMonData(foe, MON_DATA_HP), status = GetMonData(foe, MON_DATA_STATUS);
    u32 i, newHp, newStatus, flags = 0;
    s8 deltas[STAGE_COUNT + 1] = {0};
    u16 cmd[CMD_LENGTH];

    sCombat.enemyStun = 0;
    sCombat.enemyKnock = DIR_NONE;
    sCombat.lastHit = FALSE;
    sCombat.lastEffectiveness = UQ_4_12(1.0);
    UseMove(SIDE_ALLY, move);

    newHp = GetMonData(foe, MON_DATA_HP);
    newStatus = GetMonData(foe, MON_DATA_STATUS);
    if (sCombat.lastHit)
        flags |= PVP_HIT_LANDED;
    if (newStatus != status)
        flags |= PVP_HIT_STATUS;
    if (sCombat.fighter[SIDE_FOE].confusion != before.confusion)
        flags |= PVP_HIT_CONFUSION;
    if (sCombat.enemyStun >= STUN_FRAMES * 3)
        flags |= PVP_HIT_FLINCH;
    flags |= (sCombat.enemyKnock & 7) << PVP_HIT_KNOCK_SHIFT;
    flags |= min(sCombat.lastEffectiveness >> 10, 31) << PVP_HIT_EFF_SHIFT;
    flags |= gFieldCombat.enemyPartyIndex << PVP_HIT_SLOT_SHIFT;
    for (i = 0; i < STAGE_COUNT; i++)
        deltas[i] = sCombat.fighter[SIDE_FOE].stages[i] - before.stages[i];

    cmd[0] = move;
    cmd[1] = newHp < hp ? hp - newHp : 0;
    cmd[2] = newStatus;
    cmd[3] = flags;
    cmd[4] = PackNibbles(&deltas[0], 4);
    cmd[5] = PackNibbles(&deltas[4], 4);
    cmd[6] = sCombat.fighter[SIDE_FOE].confusion;
    cmd[7] = ++sPvp.hitsSent;
    PvpQueue(NETPLAY_PACKET_PVP_HIT, cmd);
    sCombat.enemyStun = 0;
    sCombat.enemyKnock = DIR_NONE;
}

// The other player's attack, as their game rolled it.
static void PvpTakeHit(const u16 *cmd)
{
    struct Pokemon *mon = CurMon();
    struct ObjectEvent *ally = AllyObject(), *foe = EnemyObject();
    enum Move move = cmd[0];
    u32 damage = cmd[1], flags = cmd[3], i;
    uq4_12_t effectiveness = ((flags >> PVP_HIT_EFF_SHIFT) & 31) << 10;
    bool32 landed = (flags & PVP_HIT_LANDED) != 0;
    s32 raised = 0;

    sPvp.hitsTaken = cmd[7];
    if (gFieldCombat.state != FIELD_COMBAT_STATE_ACTIVE)
        return;
    if (move >= MOVES_COUNT)
        move = MOVE_NONE;
    if (foe != NULL && ally != NULL && IsObjectFree(foe) && !TargetsUser(move))
        FaceToward(foe, ally);
    SetAttackMessage(EnemyMon(), TRUE, move, landed, effectiveness);
    // It was aimed at a Pokémon that has gone back in since.
    if (ally == NULL || ((flags >> PVP_HIT_SLOT_SHIFT) & 7) != gFieldCombat.playerSlot || GetMonData(mon, MON_DATA_HP) == 0)
        return;

    if (landed && damage != 0)
    {
        LoseHp(SIDE_ALLY, damage);
        sCombat.allyStun = STUN_FRAMES;
        sCombat.allyKnock = (flags >> PVP_HIT_KNOCK_SHIFT) & 7;
        if (sCombat.allyKnock == DIR_NONE && foe != NULL)
            sCombat.allyKnock = DirectionToward(foe->currentCoords.x, foe->currentCoords.y,
                                                ally->currentCoords.x, ally->currentCoords.y, FALSE);
        gFieldCombat.hitsTaken++;
        if (effectiveness > UQ_4_12(1.0) || damage * 4 >= GetMonData(mon, MON_DATA_MAX_HP))
            StartShake();
        ShowHitEffect(ally, move, effectiveness);
    }
    if (landed && (move == MOVE_NONE || GetMoveCategory(move) != DAMAGE_CATEGORY_STATUS))
        PlayHitSound(effectiveness);
    if (flags & PVP_HIT_STATUS)
    {
        u32 old = GetMonData(mon, MON_DATA_STATUS), status = cmd[2];
        SetMonData(mon, MON_DATA_STATUS, &status);
        if ((status & STATUS1_ANY) && !(old & STATUS1_ANY))
        {
            u8 emotion;
            SideMessage(SIDE_ALLY, StatusText(status, &emotion), TRUE);
            Emote(SIDE_ALLY, emotion);
            sCombat.fighter[SIDE_ALLY].toxic = 0;
        }
    }
    if (flags & PVP_HIT_CONFUSION)
    {
        if (cmd[6] != 0 && sCombat.fighter[SIDE_ALLY].confusion == 0)
        {
            SideMessage(SIDE_ALLY, COMPOUND_STRING(" is confused!"), TRUE);
            Emote(SIDE_ALLY, FOLLOWER_EMOTION_CURIOUS);
        }
        sCombat.fighter[SIDE_ALLY].confusion = cmd[6];
    }
    if (flags & PVP_HIT_FLINCH)
        sCombat.allyStun = STUN_FRAMES * 3;
    for (i = 0; i < STAGE_COUNT; i++)
    {
        s32 delta = Nibble(cmd[4 + i / 4], i % 4);
        s32 stage = sCombat.fighter[SIDE_ALLY].stages[i] + delta;
        sCombat.fighter[SIDE_ALLY].stages[i] = max(-6, min(6, stage));
        raised += delta;
    }
    if (raised > 0)
        SideMessage(SIDE_ALLY, COMPOUND_STRING("'s stats rose!"), TRUE);
    else if (raised < 0)
        SideMessage(SIDE_ALLY, COMPOUND_STRING("'s stats fell!"), TRUE);
    CheckFaints();
}

static void PvpReceive(void)
{
    const struct NetplayPacket *packet;

    while ((packet = Netplay_PeekSessionPacket()) != NULL)
    {
        u32 slot = packet->filler2 & 0xFF, part = packet->filler2 >> 8;
        switch (packet->kind)
        {
        case NETPLAY_PACKET_PVP_MON:
            if (slot < PARTY_SIZE && part < 2 && !sPvp.peerReady)
                ReadPartyMon(slot, part, packet->cmd);
            break;
        case NETPLAY_PACKET_PVP_READY:
            sPvp.peerReady = TRUE;
            break;
        case NETPLAY_PACKET_PVP_STATE:
            if (sPvp.peerReady)
                PvpReadState(packet->cmd);
            break;
        case NETPLAY_PACKET_PVP_HIT:
            PvpTakeHit(packet->cmd);
            break;
        case NETPLAY_PACKET_PVP_END:
            sPvp.peerEnd = packet->cmd[0] != 0 ? packet->cmd[0] : PVP_END_FAINTED;
            break;
        }
        sPvp.silence = 0;
        Netplay_PopSessionPacket();
    }
}

// Their Pokémon follows what their game says: a step at a time when it is
// one away, a hop down a ledge, otherwise straight there. A different
// Pokémon (a switch, or after a faint) takes its place.
static void UpdatePvpFoe(void)
{
    struct ObjectEvent *obj = EnemyObject();
    struct Pokemon *mon = &gParties[B_TRAINER_OPPONENT_A][sPvp.peer.slot];
    u8 text[48];
    s16 dx, dy;

    if (!sPvp.gotState)
        return;
    if (obj != NULL && (!sPvp.peer.out || sPvp.peer.slot != gFieldCombat.enemyPartyIndex || GetMonData(EnemyMon(), MON_DATA_HP) == 0))
    {
        if (GetMonData(EnemyMon(), MON_DATA_HP) == 0)
        {
            PlayCry_ByMode(GetMonData(EnemyMon(), MON_DATA_SPECIES), 0, CRY_MODE_FAINT);
            StringCopy(text, COMPOUND_STRING("Foe "));
            StringAppend(text, GetSpeciesName(GetMonData(EnemyMon(), MON_DATA_SPECIES)));
            StringAppend(text, COMPOUND_STRING(" fainted!"));
            SetMessage(text);
        }
        ClearLooks(SIDE_FOE);
        RemoveObjectEvent(obj);
        gFieldCombat.enemyObjectEventId = OBJECT_EVENTS_COUNT;
        return;
    }
    if (obj == NULL)
    {
        u8 objId;
        if (!sPvp.peer.out || !IsLiveMon(mon))
            return;
        gFieldCombat.enemyPartyIndex = sPvp.peer.slot;
        objId = SpawnMonObject(mon, LOCALID_FIELD_COMBAT_MON, sPvp.peer.x, sPvp.peer.y, sPvp.peer.elevation);
        if (objId >= OBJECT_EVENTS_COUNT)
            return;
        gFieldCombat.enemyObjectEventId = objId;
        gFieldCombat.enemyMaxHp = GetMonData(mon, MON_DATA_MAX_HP);
        sCombat.enemyLocalId = LOCALID_FIELD_COMBAT_MON;
        sCombat.spawnedEnemy = TRUE;
        sCombat.shownEnemyHp = GetMonData(mon, MON_DATA_HP);
        ObjectEventTurn(&gObjectEvents[objId], sPvp.peer.facing);
        PlaySE(SE_BALL_OPEN);
        PlayCry_Normal(GetMonData(mon, MON_DATA_SPECIES), 0);
        HandleSetPokedexFlagFromMon(mon, FLAG_SET_SEEN);
        BufferPvpMessage(text, COMPOUND_STRING(" sent out "));
        StringAppend(text, GetSpeciesName(GetMonData(mon, MON_DATA_SPECIES)));
        StringAppend(text, COMPOUND_STRING("!"));
        SetMessage(text);
        return;
    }
    if (!IsObjectFree(obj))
        return;
    UnlockFacingWhenLanded(obj);
    dx = sPvp.peer.x - obj->currentCoords.x;
    dy = sPvp.peer.y - obj->currentCoords.y;
    if (dx == 0 && dy == 0)
    {
        if (obj->facingDirection != sPvp.peer.facing && sPvp.peer.facing >= DIR_SOUTH && sPvp.peer.facing <= DIR_EAST)
            ObjectEventSetHeldMovement(obj, GetFaceDirectionMovementAction(sPvp.peer.facing));
        return;
    }
    obj->currentElevation = sPvp.peer.elevation;
    if (abs(dx) + abs(dy) == 1)
    {
        ObjectEventSetHeldMovement(obj, GetWalkFastMovementAction(DirectionToward(0, 0, dx, dy, FALSE)));
        return;
    }
    if ((abs(dx) == 2 && dy == 0) || (dx == 0 && abs(dy) == 2))
    {
        enum Direction dir = DirectionToward(0, 0, dx, dy, FALSE);
        s16 x = obj->currentCoords.x, y = obj->currentCoords.y;
        MoveCoords(dir, &x, &y);
        if (IsLedgeTile(x, y))
        {
            ObjectEventSetHeldMovement(obj, GetJump2MovementAction(dir));
            return;
        }
    }
    MoveObjectEventToMapCoords(obj, sPvp.peer.x, sPvp.peer.y);
    ObjectEventTurn(obj, sPvp.peer.facing);
}

// Every frame of a fight with another player, whatever else is going on:
// packets in and out, and whether they are still there.
static void UpdatePvpLink(void)
{
    u8 text[48];

    PvpReceive();
    PvpFlush();
    if (sPvp.forfeitTimer != 0)
        sPvp.forfeitTimer--;
    sPvp.syncTimer++;
    if (gFieldCombat.state != FIELD_COMBAT_STATE_ACTIVE)
        return;
    PvpSendState();
    if (sPvp.peerEnd != 0)
    {
        BufferPvpMessage(text, sPvp.peerEnd == PVP_END_GAVE_UP ? COMPOUND_STRING(" gave up!")
                                                                : COMPOUND_STRING(" is out of POKéMON!"));
        SetMessage(text);
        EndCombat(B_OUTCOME_WON);
    }
    else if (!Netplay_InFieldBattle() || ++sPvp.silence > PVP_SILENCE_TIMEOUT)
    {
        BufferPvpMessage(text, COMPOUND_STRING(" left the battle."));
        SetMessage(text);
        EndCombat(B_OUTCOME_WON);
    }
}

// Both games send their party, then send their first Pokémon out.
static void TryActivatePvp(void)
{
    u16 cmd[CMD_LENGTH];

    if (ScriptContext_IsEnabled() || gPaletteFade.active)
        return;
    PvpReceive();
    if (!Netplay_InFieldBattle() || ++sPvp.timer > PVP_START_TIMEOUT)
    {
        SetMessage(COMPOUND_STRING("The other player didn't answer."));
        EndCombat(B_OUTCOME_DREW);
        return;
    }
    while (sPvp.sent <= PVP_PARTY_PACKETS)
    {
        bool32 sent;
        if (sPvp.sent < PVP_PARTY_PACKETS)
        {
            u32 slot = sPvp.sent / 2, part = sPvp.sent % 2;
            PackPartyMon(slot, part, cmd);
            sent = Netplay_SendSessionPacket(NETPLAY_PACKET_PVP_MON, slot | (part << 8), cmd);
        }
        else
        {
            memset(cmd, 0, sizeof(cmd));
            cmd[0] = PARTY_SIZE;
            sent = Netplay_SendSessionPacket(NETPLAY_PACKET_PVP_READY, 0, cmd);
        }
        if (!sent)
            return; // the ring is full: the rest next frame
        sPvp.sent++;
    }
    if (!sPvp.peerReady)
        return;

    if (!SendOutLead())
    {
        SetMessage(COMPOUND_STRING("No POKéMON can fight!"));
        EndCombat(B_OUTCOME_DREW);
        return;
    }
    sPvp.started = TRUE;
    sPvp.syncTimer = PVP_SYNC_FRAMES; // where it is, right away
    gFieldCombat.enemyPartyIndex = 0;
    gFieldCombat.enemyMaxHp = GetMonData(EnemyMon(), MON_DATA_MAX_HP);
    sCombat.participants = 1 << gFieldCombat.playerSlot;
    UnfreezeObjectEvents();
    UnlockPlayerFieldControls();
    gFieldCombat.state = FIELD_COMBAT_STATE_ACTIVE;
    sCombat.playerCooldown = ENEMY_FIRST_ATTACK;
    PlayNewMapMusic(MUS_VS_TRAINER);
    OpenHud();
    PvpSendState();
}

// B against another player: press it twice to give up.
static void TryForfeit(void)
{
    if (sPvp.forfeitTimer == 0)
    {
        sPvp.forfeitTimer = PVP_FORFEIT_FRAMES;
        SetMessage(COMPOUND_STRING("Press B again to give up."));
        return;
    }
    sPvp.gaveUp = TRUE;
    SetMessage(COMPOUND_STRING("You gave up..."));
    EndCombat(B_OUTCOME_LOST);
}

// The fight is over: tell the other game if we lost, and the ladder.
static void PvpOnEnd(u8 outcome)
{
    u16 cmd[CMD_LENGTH] = {0};

    if (!sPvp.started)
        return;
    if (outcome == B_OUTCOME_LOST)
    {
        cmd[0] = sPvp.gaveUp ? PVP_END_GAVE_UP : PVP_END_FAINTED;
        PvpQueue(NETPLAY_PACKET_PVP_END, cmd);
        PvpFlush();
    }
    Netplay_ReportResult(outcome == B_OUTCOME_WON ? NETPLAY_RESULT_WON
                       : outcome == B_OUTCOME_LOST ? NETPLAY_RESULT_LOST : NETPLAY_RESULT_DRAW);
    if (outcome == B_OUTCOME_WON)
        PlayNewMapMusic(MUS_VICTORY_TRAINER);
}

// Back to the party the player had, and the session is over.
static void PvpFinish(void)
{
    PvpFlush();
    while (Netplay_PeekSessionPacket() != NULL)
        Netplay_PopSessionPacket();
    memcpy(gParties[B_TRAINER_PLAYER], sPvpSavedParty, sizeof(sPvpSavedParty));
    Netplay_EndSession();
}

void FieldCombat_StartPvp(void)
{
    u32 i;

    BeginCommon(FIELD_COMBAT_PVP);
    memset(&sPvp, 0, sizeof(sPvp));
    // A friendly match, as at the cable club: everyone at full health, and
    // the party as it was afterwards.
    memcpy(sPvpSavedParty, gParties[B_TRAINER_PLAYER], sizeof(sPvpSavedParty));
    HealPlayerParty();
    for (i = 0; i < PARTY_SIZE; i++)
        ZeroMonData(&gParties[B_TRAINER_OPPONENT_A][i]);
    DetachScript();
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
    if (GetSafariZoneFlag())
    {
        sCombat.safari = TRUE;
        sCombat.onEnd = SafariZone_OnFieldCombatEnd;
    }
    if (InBattlePike() || CurrentBattlePyramidLocation() != PYRAMID_LOCATION_NONE)
        sCombat.facility = TRUE;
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

// Battle Frontier rules for the fight just set up: no experience, prize
// money, catching or whiting out (the facility's script handles a loss).
// onEnd, if any, runs when it is over, before the script goes on.
void FieldCombat_SetFacility(void (*onEnd)(void))
{
    sCombat.facility = TRUE;
    sCombat.onEnd = onEnd;
}

// A battle set up for the battle screen (gBattleTypeFlags, the parties in
// gParties, gMain.savedCallback for afterwards) fought on the map instead:
// a trainer if gBattleTypeFlags has BATTLE_TYPE_TRAINER, otherwise a wild
// Pokémon. endCallback runs at the end as it did after the battle screen.
void FieldCombat_StartLegacy(void (*endCallback)(void))
{
    bool32 trainer = (gBattleTypeFlags & BATTLE_TYPE_TRAINER) != 0;
    bool32 fromScript = ScriptContext_IsEnabled();

    BeginCommon(!trainer ? (fromScript ? FIELD_COMBAT_WILD_SCRIPTED : FIELD_COMBAT_WILD) : FIELD_COMBAT_TRAINER);
    sCombat.legacy = TRUE;
    sCombat.legacyEnd = endCallback;
    // No experience where the battle screen gave none (BattleTypeAllowsExp).
    sCombat.facility = (gBattleTypeFlags & (BATTLE_TYPE_TRAINER_HILL | BATTLE_TYPE_FRONTIER | BATTLE_TYPE_EREADER_TRAINER)) != 0;
    sCombat.safari = (gBattleTypeFlags & BATTLE_TYPE_SAFARI) != 0;
    if (trainer)
        sCombat.trainerHasB = (gBattleTypeFlags & BATTLE_TYPE_TWO_OPPONENTS)
                           && GetMonData(&gParties[B_TRAINER_OPPONENT_B][0], MON_DATA_SPECIES) != SPECIES_NONE;
    if (fromScript)
        DetachScript();
}

// A trainer whose party (and a second one's, for two) is already in
// gParties, from a script: the Battle Frontier facilities, secret bases and
// the like. The Pokémon come out next to the player.
void FieldCombat_StartFacilityTrainer(void (*onEnd)(void))
{
    BeginCommon(FIELD_COMBAT_TRAINER);
    sCombat.trainerHasB = (gBattleTypeFlags & BATTLE_TYPE_TWO_OPPONENTS)
                       && GetMonData(&gParties[B_TRAINER_OPPONENT_B][0], MON_DATA_SPECIES) != SPECIES_NONE;
    DetachScript();
    FieldCombat_SetFacility(onEnd);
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

// Where the opponent's Pokémon appears when nobody on the map sends it out:
// up to three steps from the player in a straight, open line (ahead if it
// can), so the player's Pokémon can get to it; not behind a counter.
static void FindOpenSpawn(struct ObjectEvent *player, s16 *outX, s16 *outY)
{
    struct ObjectEvent *ally = AllyObject();
    enum Direction facing = player->facingDirection;
    bool32 vertical = (facing == DIR_NORTH || facing == DIR_SOUTH);
    enum Direction dirs[4]; // ahead, the sides, behind
    u32 i, steps, best = 0;

    dirs[0] = facing;
    dirs[1] = vertical ? DIR_WEST : DIR_NORTH;
    dirs[2] = vertical ? DIR_EAST : DIR_SOUTH;
    dirs[3] = GetOppositeDirection(facing);

    *outX = player->currentCoords.x;
    *outY = player->currentCoords.y;
    MoveCoords(player->facingDirection, outX, outY);
    MoveCoords(player->facingDirection, outX, outY);
    for (i = 0; i < ARRAY_COUNT(dirs); i++)
    {
        enum Direction dir = dirs[i];
        s16 x = player->currentCoords.x, y = player->currentCoords.y;
        for (steps = 0; steps < 3; steps++)
        {
            MoveCoords(dir, &x, &y);
            if (ally != NULL && ally->currentCoords.x == x && ally->currentCoords.y == y)
                continue; // its own Pokémon stands there
            if (!IsFreeTile(x, y, player->currentElevation))
                break;
            if (steps + 1 > best)
            {
                best = steps + 1;
                *outX = x;
                *outY = y;
            }
        }
        if (best >= 3)
            return;
    }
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
            FindOpenSpawn(player, &x, &y);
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

    if (IsPvp())
        PvpOnEnd(outcome);
    if (sCombat.roamer)
    {
        UpdateRoamerHPStatus(&gParties[B_TRAINER_OPPONENT_A][0]);
        if (outcome == B_OUTCOME_WON || outcome == B_OUTCOME_CAUGHT)
            SetRoamerInactive(gEncounteredRoamerIndex);
    }
    if (gFieldCombat.kind == FIELD_COMBAT_TRAINER && outcome == B_OUTCOME_WON && sCombat.facility)
    {
        PlayNewMapMusic(MUS_VICTORY_TRAINER);
    }
    else if (gFieldCombat.kind == FIELD_COMBAT_TRAINER && outcome == B_OUTCOME_WON)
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
        if (gFieldCombat.kind != FIELD_COMBAT_TRAINER && !IsPvp())
            PlayNewMapMusic(MUS_VICTORY_WILD);
    }
    LockPlayerFieldControls();
    FreezeObjectEvents();
}

// --- Evolution after a fight ----------------------------------------------

static enum Species EvolutionFor(u32 slot, bool32 *canStop)
{
    struct Pokemon *mon = &gParties[B_TRAINER_PLAYER][slot];
    *canStop = TRUE;
    if (!(sCombat.leveledMask & (1u << slot)) || !IsLiveMon(mon))
        return SPECIES_NONE; // fainted Pokémon don't evolve, as on the battle screen
    return GetEvolutionTargetSpecies(mon, EVO_MODE_NORMAL, ITEM_NONE, NULL, canStop, CHECK_EVO);
}

// One evolution scene after another for the Pokémon that leveled up in the
// fight, then back to the map.
static void CB2_FieldCombatEvolutions(void)
{
    u32 i;

    for (i = 0; i < PARTY_SIZE; i++)
    {
        bool32 canStop;
        enum Species species = EvolutionFor(i, &canStop);
        sCombat.leveledMask &= ~(1u << i);
        if (species == SPECIES_NONE)
            continue;
        GetEvolutionTargetSpecies(&gParties[B_TRAINER_PLAYER][i], EVO_MODE_NORMAL, ITEM_NONE, NULL, &canStop, DO_EVO);
        gCB2_AfterEvolution = CB2_FieldCombatEvolutions;
        if (gMain.callback2 == CB2_FieldCombatEvolutions)
            EvolutionScene(&gParties[B_TRAINER_PLAYER][i], species, canStop, i);
        else
            BeginEvolutionScene(&gParties[B_TRAINER_PLAYER][i], species, canStop, i);
        return;
    }
    SetMainCallback2(CB2_ReturnToField);
}

// TRUE if a Pokémon evolves now (the map fades out for it).
static bool32 StartEvolutions(void)
{
    u32 i;
    for (i = 0; i < PARTY_SIZE; i++)
    {
        bool32 canStop;
        if (EvolutionFor(i, &canStop) != SPECIES_NONE)
        {
            LockPlayerFieldControls();
            CB2_FieldCombatEvolutions();
            return TRUE;
        }
    }
    sCombat.leveledMask = 0;
    return FALSE;
}

// Waits out the result, then gives the script back (or whites out).
// The battle screen's end callback, run as if the battle screen had just
// closed: it does its bookkeeping and picks where to go next. Going back to
// the field (and the script) is what this file does anyway; anywhere else
// (a warp) is left to it. TRUE if it went somewhere else.
static bool32 RunLegacyEnd(u8 outcome, bool32 *lost)
{
    MainCallback callback = gMain.callback2;
    u8 state = gMain.state;
    MainCallback next;

    gBattleOutcome = outcome;
    gSpecialVar_Result = outcome;
    sCombat.legacyEnd();
    next = gMain.callback2;
    *lost = (next == CB2_WhiteOut);
    if (next == callback || next == CB2_WhiteOut || next == CB2_ReturnToField
     || next == CB2_ReturnToFieldContinueScript || next == CB2_ReturnToFieldContinueScriptPlayMapMusic)
    {
        if (next == CB2_ReturnToField)
            sCombat.hasScript = FALSE;
        sCombat.legacyContinue = (next == CB2_ReturnToFieldContinueScript || next == CB2_ReturnToFieldContinueScriptPlayMapMusic);
        gMain.callback2 = callback;
        gMain.state = state;
        return FALSE;
    }
    sCombat.hasScript = FALSE;
    return TRUE;
}

static void FinishCombat(void)
{
    u8 outcome = gFieldCombat.outcome;
    bool32 lost = outcome == B_OUTCOME_LOST;
    u8 kind = gFieldCombat.kind;
    bool32 away;

    // The party as it was before a fight with another player, before the
    // following Pokémon comes back: it stays the one it was.
    if (kind == FIELD_COMBAT_PVP)
        PvpFinish();
    away = sCombat.legacy && RunLegacyEnd(outcome, &lost);
    ClearStatusLooks();
    CloseHud();
    UnfreezeObjectEvents();
    RestoreFollower();
    UnlockPlayerFieldControls();
    Overworld_PlaySpecialMapMusic();
    gFieldCombat.state = FIELD_COMBAT_STATE_OFF;
    if (away)
        return; // the end callback went somewhere else (a warp)

    if (sCombat.legacy)
        ; // RunLegacyEnd said
    else if (sCombat.facility)
        lost = FALSE; // the facility's own script says what a loss means
    else if (kind == FIELD_COMBAT_TRAINER)
        lost = BattleSetup_OnFieldTrainerCombatEnd(outcome);
    if (kind == FIELD_COMBAT_PVP)
        lost = FALSE; // a friendly match: nobody blacks out
    if (sCombat.onEnd != NULL)
        sCombat.onEnd();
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
    // What the map does on coming back from a battle (the Battle Pyramid and
    // Trainer Hill check the outcome here, a legendary's map removes it...).
    RunOnResumeMapScript();
    if (StartEvolutions())
    {
        // Back on the map afterwards, FieldCombat_Update goes on below.
        gFieldCombat.state = FIELD_COMBAT_STATE_EVOLVING;
        return;
    }
    GiveScriptBack();
}

// The script that started the fight goes on, with the result.
static void GiveScriptBack(void)
{
    u8 outcome = gFieldCombat.outcome;
    u8 kind = gFieldCombat.kind;

    if (!sCombat.hasScript)
    {
        // The end callback set up a script of its own to run now (the
        // Safari Zone's "out of balls"...).
        if (sCombat.legacyContinue && !ScriptContext_IsEnabled())
            ScriptContext_Enable();
        return;
    }

    if (outcome == B_OUTCOME_RAN && kind == FIELD_COMBAT_TRAINER)
    {
        // The fight couldn't start: they will spot the player again later.
        UnfreezeObjectEvents();
        return;
    }
    if (!sCombat.legacy) // the end callback set it, if the script wants it
        gSpecialVar_Result = outcome;
    if (kind == FIELD_COMBAT_TRAINER && outcome == B_OUTCOME_WON && !sCombat.facility && TRAINER_BATTLE_PARAM.defeatTextA != NULL)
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
        if (IsPvp())
            TryActivatePvp();
        else
            TryActivate();
        return;
    case FIELD_COMBAT_STATE_EVOLVING:
        // Back on the map from the evolution scenes.
        if (gMain.callback2 != CB2_Overworld || gPaletteFade.active || ScriptContext_IsEnabled())
            return;
        gFieldCombat.state = FIELD_COMBAT_STATE_OFF;
        UnlockPlayerFieldControls();
        GiveScriptBack();
        return;
    case FIELD_COMBAT_STATE_ENDING:
        if (IsPvp())
            PvpFlush(); // the last word gets out
        ClearStatusLooks();
        UpdateFlicker();
        UpdateHpBars();
        UpdateMessages();
        if (++sCombat.hudTimer % HUD_REDRAW == 0)
            DrawHud();
        if (sCombat.endTimer != 0 && --sCombat.endTimer != 0)
            return;
        FinishCombat();
        return;
    }

    // The other player's game doesn't wait for anything.
    if (IsPvp())
    {
        UpdatePvpLink();
        if (gFieldCombat.state != FIELD_COMBAT_STATE_ACTIVE)
            return;
    }
    // A menu, a message or another script took over: the fight waits.
    if (gMain.callback2 != CB2_Overworld || ArePlayerFieldControlsLocked())
        return;

    if (sCombat.playerCooldown != 0)
        sCombat.playerCooldown--;
    if (sCombat.enemyCooldown != 0)
        sCombat.enemyCooldown--;
    UpdateMessages();
    if (++sCombat.turnTimer >= TURN_FRAMES)
    {
        sCombat.turnTimer = 0;
        TickStatus(SIDE_ALLY);
        if (!IsPvp()) // their game ticks theirs
            TickStatus(SIDE_FOE);
        CheckFaints();
        if (gFieldCombat.state != FIELD_COMBAT_STATE_ACTIVE)
            return;
    }

    if (sCombat.hidFollower && GetFollowerObject() != NULL)
        GetFollowerObject()->invisible = TRUE;
    UpdateAlly();
    UpdateEnemy();
    if (gFieldCombat.state != FIELD_COMBAT_STATE_ACTIVE)
        return;
    UpdateFlicker();
    UpdateShake();
    UpdateStatusLooks();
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
