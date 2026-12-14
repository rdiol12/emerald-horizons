#include "global.h"
#include "battle.h"
#include "battle_scripts.h"
#include "battle_util.h"
#include "battle_stat_change.h"
#include "battle_ai_record.h"
#include "battle_anim.h"
#include "battle_controllers.h"
#include "battle_ai_util.h"
#include "item.h"
#include "move.h"

// Stat change
static enum StatChangeResult DecreaseStat(struct BattleCalcValues *cv, struct StatChange *st);
static enum StatChangeResult IncreaseStat(struct BattleCalcValues *cv, struct StatChange *st);
static void StatChanged(struct BattleCalcValues *cv, struct StatChange *st, bool32 isMaxStage);

// Failure handling
static bool32 IsMistProtected(struct BattleCalcValues *cv, struct StatChange *st);
static bool32 IsFlowerVeilBlocked(struct BattleCalcValues *cv, struct StatChange *st);
static bool32 IsClearAmuletBlocked(struct BattleCalcValues *cv, struct StatChange *st);
static bool32 IsIntimidateBlocked(struct BattleCalcValues *cv, struct StatChange *st);
static bool32 IsAbilityBlocked(struct BattleCalcValues *cv, struct StatChange *st);
static bool32 IsMirrorArmorReflected(struct BattleCalcValues *cv, struct StatChange *st);

// Utitily
static bool32 CanAbilityPreventStatLoss(enum Ability ability);
static bool32 AbilityPreventsSpecificStatDrop(enum Ability ability, enum Stat stat);
static u32 GetNumPositiveStats(struct StatChange *st);
static u32 GetNumNegativeStats(struct StatChange *st);
static void SetAdditionalEffectsOnStatChange(struct BattleCalcValues *cv, struct StatChange *st);
static void MarkStatsAsDone(struct StatChange *st, enum Stat stat);

enum Stat const sAccurateStatOrder[NUM_BATTLE_STATS] =
{
    STAT_HP,
    STAT_ATK,
    STAT_DEF,
    STAT_SPATK,
    STAT_SPDEF,
    STAT_SPEED,
    STAT_ACC,
    STAT_EVASION,
};

static void SetStrengthSapHealing(enum BattlerId battlerAtk, enum BattlerId battlerDef, enum Stat stat)
{
    u32 healAmount = 0;
    switch (stat)
    {
    case STAT_ATK:
        healAmount = gBattleMons[battlerDef].attack;
        break;
    case STAT_DEF:
        healAmount = gBattleMons[battlerDef].defense;
        break;
    case STAT_SPATK:
        healAmount = gBattleMons[battlerDef].spAttack;
        break;
    case STAT_SPDEF:
        healAmount = gBattleMons[battlerDef].spDefense;
        break;
    case STAT_SPEED:
        healAmount = gBattleMons[battlerDef].speed;
        break;
    default:
        errorf("Illegal stat requested");
        return;
    }

    healAmount *= gStatStageRatios[gBattleMons[battlerDef].statStages[stat]][0];
    healAmount /= gStatStageRatios[gBattleMons[battlerDef].statStages[stat]][1];
    gBattleStruct->passiveHpUpdate[battlerAtk] = healAmount;
}

static void StatChanged(struct BattleCalcValues *cv, struct StatChange *st, bool32 isMaxStage)
{
    gBattleStruct->moveResultFlags[cv->battlerDef] |= MOVE_RESULT_STAT_CHANGED;
    gBattleScripting.battler = cv->battlerDef;
    gBattleMons[cv->battlerDef].statStages[st->stat] += st->stage;

    if (st->stage > 0)
    {
        if (gBattleMons[cv->battlerDef].statStages[st->stat] > MAX_STAT_STAGE)
            gBattleMons[cv->battlerDef].statStages[st->stat] = MAX_STAT_STAGE;
    }
    else
    {
        if (gBattleMons[cv->battlerDef].statStages[st->stat] < MIN_STAT_STAGE)
            gBattleMons[cv->battlerDef].statStages[st->stat] = MIN_STAT_STAGE;
    }

    if (cv->moveEffect == EFFECT_STOCKPILE && st->stage > 0)
    {
        switch (st->stat)
        {
        case STAT_DEF:
            gBattleMons[cv->battlerDef].volatiles.stockpileDef++;
            break;
        case STAT_SPDEF:
            gBattleMons[cv->battlerDef].volatiles.stockpileSpDef++;
            break;
        default:
            break;
        }
    }

    if (cv->moveEffect == EFFECT_BELLY_DRUM)
    {
        gBattleCommunication[MULTISTRING_CHOOSER] = B_MSG_STAT_CHANGED_BELLY_DRUM;
    }
    else if (isMaxStage)
    {
        gBattleCommunication[MULTISTRING_CHOOSER] = B_MSG_STAT_MAXED;
    }
    else if (st->itemMessage)
    {
        gBattleCommunication[MULTISTRING_CHOOSER] = B_MSG_STAT_CHANGED_ITEM;
    }
    else
    {
        gBattleCommunication[MULTISTRING_CHOOSER] = B_MSG_STAT_CHANGED;
    }
}

static bool32 IsMistProtected(struct BattleCalcValues *cv, struct StatChange *st)
{
    if (gSideTimers[GetBattlerSide(cv->battlerDef)].mistTimer == 0)
        return FALSE;

    if (st->certain)
        return FALSE;

    if (!IsBattlerAlly(cv->battlerDef, cv->battlerAtk) && cv->abilities[cv->battlerAtk] == ABILITY_INFILTRATOR)
        return FALSE;

    if (!st->onlyChecking)
    {
        MarkStatsAsDone(st, NUM_BATTLE_STATS);
        gBattleScripting.battler = cv->battlerDef;
        st->script = BattleScript_MistProtected;
    }

    return TRUE;
}

static enum BattlerId StatChange_IsFlowerVeilProtected(struct BattleCalcValues *cv)
{
    if (!IS_BATTLER_OF_TYPE(cv->battlerDef, TYPE_GRASS))
        return MAX_BATTLERS_COUNT;

    for (enum BattlerId battler = B_BATTLER_0; battler < gBattlersCount; battler++)
    {
        if (!IsBattlerAlly(cv->battlerDef, battler))
            continue;
        if (cv->abilities[battler] == ABILITY_FLOWER_VEIL)
            return battler;
    }

    return MAX_BATTLERS_COUNT;
}

static bool32 IsFlowerVeilBlocked(struct BattleCalcValues *cv, struct StatChange *st)
{
    if (st->certain)
        return FALSE;

    enum BattlerId flowerVeilBattler = StatChange_IsFlowerVeilProtected(cv);

    if (flowerVeilBattler == MAX_BATTLERS_COUNT)
        return FALSE;

    if (!st->onlyChecking)
    {
        st->script = BattleScript_FlowerVeilProtectsRet;
        gBattleScripting.battler = cv->battlerDef;
        gBattlerAbility = flowerVeilBattler;
        gLastUsedAbility = ABILITY_FLOWER_VEIL;
        MarkStatsAsDone(st, NUM_BATTLE_STATS);
        RecordAbilityBattle(gBattlerAbility, ABILITY_FLOWER_VEIL);
    }

    return TRUE;
}

static bool32 IsClearAmuletBlocked(struct BattleCalcValues *cv, struct StatChange *st)
{
    if (st->certain)
        return FALSE;

    if (cv->holdEffects[cv->battlerDef] != HOLD_EFFECT_CLEAR_AMULET)
        return FALSE;

    if (!st->onlyChecking)
    {
        st->script = BattleScript_ItemNoStatLoss;
        gBattleScripting.battler = cv->battlerDef;
        gLastUsedItem = gBattleMons[cv->battlerDef].item;
        MarkStatsAsDone(st, NUM_BATTLE_STATS);
        RecordItemEffectBattle(cv->battlerDef, HOLD_EFFECT_CLEAR_AMULET);
    }

    return TRUE;
}

static bool32 IsIntimidateBlocked(struct BattleCalcValues *cv, struct StatChange *st)
{
    if (!st->intimidate)
        return FALSE;

    switch (cv->abilities[cv->battlerDef])
    {
    case ABILITY_INNER_FOCUS:
    case ABILITY_SCRAPPY:
    case ABILITY_OWN_TEMPO:
    case ABILITY_OBLIVIOUS:
        if (GetConfig(B_UPDATED_INTIMIDATE) < GEN_8)
            return FALSE;
        PREPARE_STAT_BUFFER(gBattleTextBuff1, st->stat);
        st->script = BattleScript_AbilityNoSpecificStatLoss;
        break;
    case ABILITY_GUARD_DOG:
    {
        enum BattlerId flowerVeilBattler = StatChange_IsFlowerVeilProtected(cv);

        if (flowerVeilBattler != MAX_BATTLERS_COUNT
         && GetBattlerRawSpeedOrder(flowerVeilBattler) < GetBattlerRawSpeedOrder(cv->battlerDef))
            return FALSE;

        if (!CompareStat(cv->battlerDef, STAT_ATK, MIN_STAT_STAGE, CMP_GREATER_THAN, cv->abilities[cv->battlerDef]))
            return FALSE;

        SetStatChange2(cv->battlerDef, st->stat, -1 * st->stage);
        st->script = BattleScript_DefiantActivates;
        gEffectBattler = cv->battlerDef;
        break;
    }
    default:
        return FALSE;
    }

    gLastUsedAbility = cv->abilities[cv->battlerDef];
    gBattlerAbility = cv->battlerDef;
    gBattleScripting.battler = cv->battlerDef;
    MarkStatsAsDone(st, st->stat);
    RecordAbilityBattle(cv->battlerDef, cv->abilities[cv->battlerDef]);
    return TRUE;
}

static bool32 IsAbilityBlocked(struct BattleCalcValues *cv, struct StatChange *st)
{
    if (st->certain)
        return FALSE;

    if (CanAbilityPreventStatLoss(cv->abilities[cv->battlerDef]))
    {
        if (!st->onlyChecking)
        {
            MarkStatsAsDone(st, NUM_BATTLE_STATS);
            st->script = BattleScript_AbilityNoStatLoss;
        }
    }
    else if (AbilityPreventsSpecificStatDrop(cv->abilities[cv->battlerDef], st->stat))
    {
        if (!st->onlyChecking)
        {
            MarkStatsAsDone(st, st->stat);
            PREPARE_STAT_BUFFER(gBattleTextBuff1, st->stat);
            st->script = BattleScript_AbilityNoSpecificStatLoss;
        }
    }
    else
    {
        return FALSE;
    }

    if (!st->onlyChecking)
    {
        gBattleScripting.battler = cv->battlerDef;
        gBattlerAbility = cv->battlerDef;
        gLastUsedAbility = cv->abilities[cv->battlerDef];
        RecordAbilityBattle(cv->battlerDef, gLastUsedAbility);
    }

    return TRUE;
}

static bool32 IsMirrorArmorReflected(struct BattleCalcValues *cv, struct StatChange *st)
{
    if (cv->abilities[cv->battlerDef] != ABILITY_MIRROR_ARMOR
     || st->ignoreMirrorArmored
     || st->certain)
        return FALSE;

    if (st->onlyChecking && !st->ignoreCertainFailure)
        return TRUE;

    if (gBattleStruct->moveResultFlags[cv->battlerDef] & MOVE_RESULT_MIRROR_ARMOR_PENDING || !st->ignoreCertainFailure)
    {
        st->silentFailure = FALSE; // Mirror Armor still deflects damaging move stat drops
        st->script = BattleScript_MirrorArmorReflect;
        gBattlerAbility = cv->battlerDef;
        RecordAbilityBattle(cv->battlerDef, cv->abilities[cv->battlerDef]);

        if (st->stickyWeb)
        {
            if (GetConfig(B_MIRROR_ARMOR_STICKY_WEB) >= GEN_9)
            {
                st->script = BattleScript_AbilityPopUp;
                return TRUE;
            }
            else if (gSideTimers[GetBattlerSide(cv->battlerDef)].stickyWebBattlerId != 0xFF)
            {
                gBattleScripting.battler = gSideTimers[GetBattlerSide(cv->battlerDef)].stickyWebBattlerId;
            }
        }
        else
        {
            gBattleScripting.battler = cv->battlerAtk;

            if (IsBattlerAlly(cv->battlerAtk, cv->battlerDef))
                gBattleStruct->ignoreDefiant = TRUE;

            gBattleStruct->allowPartingShot = TRUE;
        }

        for (u32 i = 0; i < st->statStageAmount; i++)
        {
            enum Stat stat = st->statStageQueue[i].stat;
            s32 stage = st->statStageQueue[i].stage;
            if (stage < 0)
            {
                st->statStageQueue[i].done = TRUE;
                SetStatChange2(gBattleScripting.battler, stat, stage);
            }
        }

        return TRUE;
    }

    return FALSE;
}

static bool32 CanAbilityPreventStatLoss(enum Ability ability)
{
    switch (ability)
    {
    case ABILITY_CLEAR_BODY:
    case ABILITY_FULL_METAL_BODY:
    case ABILITY_WHITE_SMOKE:
        return TRUE;
    default:
        return FALSE;
    }
}

static bool32 AbilityPreventsSpecificStatDrop(enum Ability ability, enum Stat stat)
{
    switch (ability)
    {
    case ABILITY_ILLUMINATE:
        if (B_ILLUMINATE_EFFECT < GEN_9)
            return FALSE;
    case ABILITY_KEEN_EYE:
    case ABILITY_MINDS_EYE:
        return stat == STAT_ACC;
    case ABILITY_HYPER_CUTTER:
        return stat == STAT_ATK;
    case ABILITY_BIG_PECKS:
        return stat == STAT_DEF;
    default:
        return FALSE;
    }
}

bool32 ShouldDefiantCompetitiveActivate(enum BattlerId battler, enum Ability ability)
{
    enum BattleSide side = GetBattlerSide(battler);

    if (gBattleStruct->ignoreDefiant)
        return FALSE;

    switch (ability)
    {
    case ABILITY_DEFIANT:
        if (CompareStat(battler, STAT_ATK, MAX_STAT_STAGE, CMP_EQUAL, ability))
            return FALSE;
        break;
    case ABILITY_COMPETITIVE:
        if (CompareStat(battler, STAT_SPATK, MAX_STAT_STAGE, CMP_EQUAL, ability))
            return FALSE;
        break;
    default:
        return FALSE;
    }

    if (GetConfig(B_DEFIANT_STICKY_WEB) >= GEN_9 || !gBattleScripting.stickyWebStatDrop)
        return TRUE;

    // only activate Defiant/Competitive if Web was setup by foe
    return gSideTimers[side].stickyWebBattlerSide != side;
}

u32 GetStatStage(enum Stat stat, const struct AdditionalEffect *additionalEffect)
{
    switch (stat)
    {
    case STAT_ATK:     return additionalEffect->attack;
    case STAT_DEF:     return additionalEffect->defense;
    case STAT_SPEED:   return additionalEffect->speed;
    case STAT_SPATK:   return additionalEffect->spAtk;
    case STAT_SPDEF:   return additionalEffect->spDef;
    case STAT_ACC:     return additionalEffect->accuracy;
    case STAT_EVASION: return additionalEffect->evasion;
    default:           return 0;
    }
}

static u32 GetNumPositiveStats(struct StatChange *st)
{
    u32 num = 0;
    for (u32 i = 0; i < st->statStageAmount; i++)
    {
        if (st->statStageQueue[i].stage > 0)
            num++;
    }
    return num;
}

static u32 GetNumNegativeStats(struct StatChange *st)
{
    u32 num = 0;
    for (u32 i = 0; i < st->statStageAmount; i++)
    {
        if (st->statStageQueue[i].stage < 0)
            num++;
    }
    return num;
}

void SetStatChange(enum BattlerId battler, enum Stat stat, s32 stage)
{
    gSpecialStatuses[battler].statStageQueue[gSpecialStatuses[battler].statStageAmount].stat = stat;
    gSpecialStatuses[battler].statStageQueue[gSpecialStatuses[battler].statStageAmount].stage = stage;
    gSpecialStatuses[battler].statStageAmount++;
}

// Used for stat change responses like Defiant and Mirror Armor
void SetStatChange2(enum BattlerId battler, enum Stat stat, s32 stage)
{
    gSpecialStatuses[battler].statStageQueue2[gSpecialStatuses[battler].statStageAmount2].stat = stat;
    gSpecialStatuses[battler].statStageQueue2[gSpecialStatuses[battler].statStageAmount2].stage = stage;
    gSpecialStatuses[battler].statStageAmount2++;
}

void ClearStatChangeValues(void)
{
    for (enum BattlerId battler = 0; battler < gBattlersCount; battler++)
    {
        memset(gSpecialStatuses[battler].statStageQueue, 0, sizeof(gSpecialStatuses[battler].statStageQueue));
        gSpecialStatuses[battler].statStageAmount = 0;
    }
    gBattleStruct->negativeAnimPlayed = 0;
    gBattleStruct->positiveAnimPlayed = 0;
    gBattleStruct->statChangeBattler  = 0;
}

void ClearOtherStatChangeValues(enum BattlerId battler)
{
    memset(gSpecialStatuses[battler].statStageQueue2, 0, sizeof(gSpecialStatuses[battler].statStageQueue2));
    gSpecialStatuses[battler].statStageAmount2 = 0;
    gBattleStruct->negativeAnimPlayed = 0;
    gBattleStruct->positiveAnimPlayed = 0;
}

void ClearBothStatChangeQueues(void)
{
    for (enum BattlerId battler = 0; battler < gBattlersCount; battler++)
    {
        memset(gSpecialStatuses[battler].statStageQueue2, 0, sizeof(gSpecialStatuses[battler].statStageQueue2));
        gSpecialStatuses[battler].statStageAmount2 = 0;
        memset(gSpecialStatuses[battler].statStageQueue, 0, sizeof(gSpecialStatuses[battler].statStageQueue));
        gSpecialStatuses[battler].statStageAmount = 0;
    }
    gBattleStruct->negativeAnimPlayed = 0;
    gBattleStruct->positiveAnimPlayed = 0;
    gBattleStruct->statChangeBattler  = 0;
}

bool32 CompareStat(enum BattlerId battler, enum Stat statId, u32 cmpTo, u32 cmpKind, enum Ability ability)
{
    bool32 ret = FALSE;
    u32 statValue = gBattleMons[battler].statStages[statId];

    // Because this command is used as a way of checking if a stat can be lowered/raised,
    // we need to do some modification at run-time.
    if (ability == ABILITY_CONTRARY)
    {
        if (cmpKind == CMP_GREATER_THAN)
            cmpKind = CMP_LESS_THAN;
        else if (cmpKind == CMP_LESS_THAN)
            cmpKind = CMP_GREATER_THAN;

        if (cmpTo == MIN_STAT_STAGE)
            cmpTo = MAX_STAT_STAGE;
        else if (cmpTo == MAX_STAT_STAGE)
            cmpTo = MIN_STAT_STAGE;
    }

    switch (cmpKind)
    {
    case CMP_EQUAL:
        if (statValue == cmpTo)
            ret = TRUE;
        break;
    case CMP_NOT_EQUAL:
        if (statValue != cmpTo)
            ret = TRUE;
        break;
    case CMP_GREATER_THAN:
        if (statValue > cmpTo)
            ret = TRUE;
        break;
    case CMP_LESS_THAN:
        if (statValue < cmpTo)
            ret = TRUE;
        break;
    case CMP_COMMON_BITS:
        if (statValue & cmpTo)
            ret = TRUE;
        break;
    case CMP_NO_COMMON_BITS:
        if (!(statValue & cmpTo))
            ret = TRUE;
        break;
    }

    return ret;
}

static void SetAdditionalEffectsOnStatChange(struct BattleCalcValues *cv, struct StatChange *st)
{
    switch (cv->moveEffect)
    {
    case EFFECT_DEFENSE_CURL:
        gBattleMons[cv->battlerDef].volatiles.defenseCurl = TRUE;
        break;
    case EFFECT_MINIMIZE: // Write a tests that fails on max stat
        if (gBattleStruct->moveResultFlags[cv->battlerDef] & MOVE_RESULT_STAT_CHANGED)
            gBattleMons[cv->battlerDef].volatiles.minimize = TRUE;
        break;
    case EFFECT_NO_RETREAT:
        if (!gBattleMons[cv->battlerDef].volatiles.escapePrevention)
        {
            gBattleMons[cv->battlerDef].volatiles.noRetreat = TRUE;
            gBattleMons[cv->battlerDef].volatiles.escapePrevention = TRUE;
            st->moveScript = BattleScript_NoRetreatMessage;
        }
        break;
    case EFFECT_AUTOTOMIZE:
        if (gBattleStruct->moveResultFlags[cv->battlerDef] & MOVE_RESULT_STAT_CHANGED
         && GetBattlerWeight(cv->battlerDef, cv->abilities[cv->battlerDef], cv->holdEffects[cv->battlerDef]) > 1)
        {
            gBattleMons[cv->battlerDef].volatiles.autotomizeCount++;
            st->moveScript = BattleScript_AutotomizeMessage;
        }
        break;
    default:
        break;
    }
}

/*
  There might be a better solution without this function
  The problems this fixes:
  1. Multiply failure pop ups
  2. Since we don't mark battlers as doesn't affect foe, they still get a stat drop
*/
static void MarkStatsAsDone(struct StatChange *st, enum Stat stat)
{
    for (u32 i = 0; i < st->statStageAmount; i++)
    {
        if (st->statStageQueue[i].stat != stat && stat != NUM_BATTLE_STATS)
            continue;

        if (st->statStageQueue[i].stage < 0)
            st->statStageQueue[i].done = TRUE;
    }
}

bool32 IsStatChangeStatusMove(enum Move move, bool32 (*isStatChange)(const struct AdditionalEffect *effect))
{
    u32 numAdditionalEffects = GetMoveAdditionalEffectCount(move);
    for (u32 i = 0; i < numAdditionalEffects; i++)
    {
        const struct AdditionalEffect *effect = GetMoveAdditionalEffectById(move, i);
        if (isStatChange(effect))
            return TRUE;
    }
    return FALSE;
}

bool32 IsAtkStatUpMove(const struct AdditionalEffect *effect)
{
    if (effect->moveEffect != STAT_CHANGE_EFFECT_PLUS)
        return FALSE;

    return effect->attack;
}

bool32 IsAtkSpAtkStatUpMove(const struct AdditionalEffect *effect)
{
    if (effect->moveEffect != STAT_CHANGE_EFFECT_PLUS)
        return FALSE;

    return effect->attack || effect->spAtk;
}

bool32 IsDefSpDefStatUpMove(const struct AdditionalEffect *effect)
{
    if (effect->moveEffect != STAT_CHANGE_EFFECT_PLUS)
        return FALSE;

    return effect->defense || effect->spDef;
}

bool32 IsAccDownEvasionUpStatChangeMove(const struct AdditionalEffect *effect)
{
    switch (effect->moveEffect)
    {
    case STAT_CHANGE_EFFECT_PLUS:
        return effect->evasion;
    case STAT_CHANGE_EFFECT_MINUS:
        return effect->accuracy;
    default:
        break;
    }

    return FALSE;
}
