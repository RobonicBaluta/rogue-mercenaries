// The Merchant's and the announcer's voices in the game (rm/voices.h; the Merchant and announcer workshop, 2026-12-20).
// <game>\RogueMercenaries\configs\voices.json lists the packs; their sounds are RogueMercenaries\sounds\voices\<pack>\
// <moment>\<take>.wav (16-bit PCM). Each kind plays on a waveOut stream of its own, on a thread of its own: a new line
// cuts the one playing in the same voice (as Style Run's calls do), a line said "after" waits for it, and neither touches
// the game's sounds or Wesker's calls (winmm's PlaySound, style_voice.cpp). A missing file plays nothing (logged once).
#pragma once

#include <filesystem>
#include <string>

#include "rm/voices.h"
#include "style_call.h"

namespace rmre5::voiceout {

/// Who speaks and how loud, from the game's thread (MOD SETTINGS' VOICES, the SHOP's VOICES picks, Style Run).
struct Setup {
    std::string merchant;   // the pack heard (rm::voices::Active's), "" none
    std::string announcer;
    int merchantVolume = rm::voices::kVolumeDefault;
    int announcerVolume = rm::voices::kVolumeDefault;
    bool styleRun = false;  // the announcer stays out (Wesker's letters alone)
};

/// Reads configs\voices.json and starts the player (later calls do nothing).
void Init(const std::filesystem::path& modDir);
/// The packs (empty before Init or when voices.json is missing).
const rm::voices::Catalog& Packs();
void Configure(const Setup& s);

/// A moment's line: its pack's take (a numbered moment's by `number`, Rank's by `plus`), on its kind's stream. `after`:
/// once the line playing in that voice ends (the rank after the clear). `visit`: the shop visit a greeting is for (one a
/// visit). The Merchant keeps 1.5 s between lines. False when nothing was queued (off, Style Run's announcer, the gap).
bool Say(rm::voices::Moment m, int number = 0, bool plus = false, bool after = false, long long visit = -1);
/// The SHOP's closer look (Y): the pack's greeting (a Merchant) or its arena 1 (an announcer), even with its voice off (at
/// its kind's loudness, at least the default). `volume` 0..10: at that loudness (MOD SETTINGS' step).
void Preview(const std::string& pack, int volume = -1);

/// The announcer's words on the HUD: as its voice starts they land (the Stamp of Style's letters), hold to the line's
/// end and a moment more, then fade.
struct Stamp {
    bool active = false;
    std::string words;
    stylecall::Reveal reveal;  // landed, land (0..1), shake; fold here is the fade (0 shown .. 1 gone)
};
Stamp StampNow();

}  // namespace rmre5::voiceout
