#include "global.h"
#include "battle.h"
#include "battle_setup.h"
#include "mechanics.h"

// The Fallarbor Battle Tent's style master. Battle styles (AGILE and STRONG
// moves picked with SELECT) belonged to the old battle screen; the master's
// practice battle is now an ordinary fight on the map.

static EWRAM_DATA bool8 sPractice = FALSE; // the master's practice battle

// Script: the practice battle. Follow with Mechanics_StartFacilityBattle;
// Mechanics_EndStylePractice afterwards.
void Mechanics_SetupStylePractice(void)
{
    u8 level = Mechanics_GetPartyBattleLevel();
    u16 trainerId = Mechanics_PickFacilityTrainer(level);

    TRAINER_BATTLE_PARAM.opponentA = trainerId;
    Mechanics_FillFacilityParty(trainerId, 2, level);
    sPractice = TRUE;
}

void Mechanics_EndStylePractice(void)
{
    sPractice = FALSE;
}
