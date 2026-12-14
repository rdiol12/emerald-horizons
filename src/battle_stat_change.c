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

/*
  There might be a better solution without this function
  The problems this fixes:
  1. Multiply failure pop ups
  2. Since we don't mark battlers as doesn't affect foe, they still get a stat drop
*/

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
