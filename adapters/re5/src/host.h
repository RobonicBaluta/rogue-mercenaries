#pragma once

// Arena host (ROADMAP.md, milestone M5): which stage a match loads. The Mercenaries setup
// (FUN_00BF5050, run when the Solo flow starts the match) maps the stage choice 0..7 through
// the table at 0x010CB9B0 to the stage numbers 400..407 (the Mercenaries stages s400..s407)
// and stores the number in the save's progress (`[0x011B2158] + slot*0x5940 + 0x273D8`).
// The match's scene switch (FUN_0071D8B0 -> FUN_00716C80) then creates the scene class
// aS<stage> and the area load reads Image\Archive\s<stage>. Campaign stages are s1xx..s6xx.
namespace rmre5::host {

/// Queues the hook on the Mercenaries match setup.
bool Install();
bool Available();

/// The next Mercenaries matches load the campaign area with map key `stage` instead of the chosen Mercenaries stage (-1: no
/// override): the stage of that number, or the one a yard's key loads (online_maps::LoadedStage). StageOverride is the key.
void SetStageOverride(int stage);
int StageOverride();

/// The stage number the save holds for the current/next match (-1 unknown).
int SavedStage();

/// How many Mercenaries match setups ran since the game started (every match RE5 loads runs one first); -1 when the hook
/// is not in (online_maps::Replay::NoSetupSince).
int MatchSetups();

/// Current Rogue map key on either seat, or -1 if native setup and the
/// current save progress field do not agree on a supported map.
int OnlineStageKey();
/// Arm only for an explicit Rogue online host request, before match setup.
/// The next setup consumes the request and checks the selected map key.
/// Both the request and acquired gate have bounded lifetimes. The game-tick
/// director must include EarlyOnlineGateActive() in its native-gate decision.
void ArmEarlyOnlineGate(int stageKey);
bool EarlyOnlineGateActive();
/// Forget the short request or gate; the acquired match marker survives handoff.
void CancelEarlyOnlineGate();

/// True only for the native setup that consumed an explicit Rogue host request
/// and acquired the spawn gate for the requested map. A later setup replaces it.
/// This does not establish current connection, actor, or match identity: callers
/// must also validate the live host/session and reset it at match/session end.
bool RogueOnlineHostMatch();
/// Forget the match marker and any pending short request/gate at session end.
void ResetRogueOnlineHostMatch();

}  // namespace rmre5::host
