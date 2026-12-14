#ifndef GUARD_FIELD_COMBAT_H
#define GUARD_FIELD_COMBAT_H

// Real-time combat on the overworld map (docs/field_combat.md). It replaces
// the turn-based battle screen for wild Pokémon and trainers: the fight
// happens where you are, the map keeps running, and nothing pauses.

struct FieldInput;
struct ObjectEvent;

enum FieldCombatKind
{
    FIELD_COMBAT_NONE,
    FIELD_COMBAT_WILD,       // a wild Pokémon; can be caught, no script
    FIELD_COMBAT_WILD_SCRIPTED, // setwildbattle/dowildbattle, legendaries, the starter: a script waits
    FIELD_COMBAT_TRAINER,    // a trainer's party, one Pokémon at a time; a script waits
    FIELD_COMBAT_PVP,        // another player online: each game moves its own Pokémon; a script waits
};

enum FieldCombatState
{
    FIELD_COMBAT_STATE_OFF,
    FIELD_COMBAT_STATE_PENDING, // set up, waiting for the field to be free
    FIELD_COMBAT_STATE_ACTIVE,
    FIELD_COMBAT_STATE_ENDING,  // showing the result, then giving the script back
    FIELD_COMBAT_STATE_EVOLVING, // evolution scenes after the fight, then the script
};

// Read by the headless shots (tools/field_combat_shots): keep the first
// fields where they are.
struct FieldCombatInfo
{
    /*0x00*/ u8 state;    // enum FieldCombatState
    /*0x01*/ u8 kind;     // enum FieldCombatKind
    /*0x02*/ u8 outcome;  // B_OUTCOME_* once over
    /*0x03*/ u8 enemyObjectEventId;
    /*0x04*/ u16 enemyHp;
    /*0x06*/ u16 enemyMaxHp;
    /*0x08*/ u16 playerHp;
    /*0x0A*/ u8 moveSlot;
    /*0x0B*/ u8 enemyPartyIndex;
    /*0x0C*/ u16 hitsLanded;
    /*0x0E*/ u16 hitsTaken;
    /*0x10*/ u8 allyObjectEventId; // the player's Pokémon on the map
    /*0x11*/ u8 playerSlot;        // its party slot
};

extern struct FieldCombatInfo gFieldCombat;

bool32 FieldCombat_IsActive(void);   // pending, active or ending
bool32 FieldCombat_ControlsPokemon(void); // the D-pad moves the player's Pokémon, not the player
enum Direction FieldCombat_GetTrainerStep(u16 *heldKeys); // the player follows their Pokémon
void FieldCombat_Update(void);       // every overworld frame
// Replaces ProcessPlayerFieldInput while a fight is on: the D-pad moves the
// player's Pokémon, A attacks, L picks the next move, R opens the switch
// menu, B runs, SELECT throws a Poké Ball. The player follows their
// Pokémon (FieldCombat_GetTrainerStep).
bool32 FieldCombat_ProcessInput(struct FieldInput *input);

// The wild Pokémon is gParties[B_TRAINER_OPPONENT_A][0].
void FieldCombat_StartWild(struct ObjectEvent *wildObject, bool32 roamer);
void FieldCombat_StartScriptedWild(void);
void FieldCombat_StartFirstBattle(void);
// The parties are gParties[B_TRAINER_OPPONENT_A] (and _B for two trainers).
void FieldCombat_StartTrainer(void);
// A fight with the player we're in a netplay battle session with
// (special, data/scripts/netplay.inc). The parties are exchanged first;
// the players' own parties are as before afterwards, as in a link battle.
void FieldCombat_StartPvp(void);
// A battle set up for the old battle screen (gBattleTypeFlags, the parties
// in gParties) fought on the map instead: a trainer if gBattleTypeFlags has
// BATTLE_TYPE_TRAINER, otherwise a wild Pokémon. endCallback (what was
// gMain.savedCallback) runs at the end as after the battle screen; where it
// sends the game back to the field, the fight just ends there.
void FieldCombat_StartLegacy(void (*endCallback)(void));
// A trainer whose parties are already in gParties[B_TRAINER_OPPONENT_A/_B]
// (two when gBattleTypeFlags has BATTLE_TYPE_TWO_OPPONENTS), from a script:
// Battle Frontier facilities, secret bases, e-Reader trainers... Battle
// Frontier rules (FieldCombat_SetFacility).
void FieldCombat_StartFacilityTrainer(void (*onEnd)(void));
// After any FieldCombat_Start*: no experience, prize money, catching or
// whiting out; onEnd (may be NULL) runs once it is over, before the script
// that started it goes on. In the Battle Pike and Pyramid, wild fights get
// these rules on their own.
void FieldCombat_SetFacility(void (*onEnd)(void));

extern const u8 FieldCombat_EventScript_TrainerDefeated[];

#endif // GUARD_FIELD_COMBAT_H
