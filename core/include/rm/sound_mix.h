#pragma once

// MOD SETTINGS' SOUND tab (desk add-options-for-sound-in-game-in-the-rog; the user's answers on the workshop, 2026-12-22,
// https://claude.ai/artifact/5KtvUaeGT1MtWtcUx1tLd7: "MASTER on top, then MUSIC, MUSIC VOLUME, EFFECTS, CHARACTER VOICES,
// AMBIENCE, MENU SOUNDS (each the game's own kind, on top of RE5's OPTIONS), MERCHANT VOICE, ANNOUNCER, STYLE VOICE", rows
// of OFF and 1 to 10, four cue sounds with one CUES row, the music dipping under the Merchant and the announcer, the mod's
// sounds quiet while the game is behind other windows).
//
// Every row only turns down from what the game gives: at 10 a sound is as loud as before, OFF is silent. The game's five
// kinds go by the row's share, straight (a step is ten of OPTIONS' slider steps, as the game's own slider scales them); the
// mod's voices and cues by rm::voices::VolumeGain's curve. MASTER is a share on top of every one of them.

#include <array>
#include <string_view>

namespace rm::soundmix {

inline constexpr int kLevelMax = 10;

/// The rows' levels, 0 (OFF) to kLevelMax. The Merchant's and the announcer's are rm::voices' (their rows came first).
struct Levels {
    int master = kLevelMax;
    int music = kLevelMax;     // MUSIC VOLUME: the game's music and the mod's songs (the shops, the menus, the MUSIC screen)
    int effects = kLevelMax;   // EFFECTS: shots, hits, steps, explosions
    int voices = kLevelMax;    // CHARACTER VOICES
    int ambience = kLevelMax;  // AMBIENCE
    int menu = kLevelMax;      // MENU SOUNDS
    int style = 8;             // STYLE VOICE: Wesker's calls in Style Run (8 is the 0.85 they always had)
    int cues = 7;              // CUES: the mod's four short sounds
    int drone = 7;             // DRONE: the drone's whine and horn online (the Drone flight modes workshop's note: "and a setting
                               // in audio to make it lower")
    bool operator==(const Levels&) const = default;
};

/// A level kept within 0..kLevelMax.
int Clamp(int level);
/// A row's straight share, 0..1.
float Share(int level);
/// One of the game's kinds (effects, voices, ambience, menu sounds): its row times MASTER.
float GameScale(int row, int master);
/// The game's music: MUSIC VOLUME times MASTER, times the shop songs' fade (0..1, the game's music out under them) and the
/// dip under a voice (StepDip).
float GameMusicScale(const Levels& l, float shopFade, float dip);
/// The mod's songs (its music player): MUSIC VOLUME times MASTER times the dip; 0 while the game is behind other windows.
float SongMix(const Levels& l, float dip, bool front);
/// The Merchant's or the announcer's line at its row's `level` (rm::voices::VolumeGain), times MASTER.
double VoiceGain(int level, int master);
/// Wesker's Style calls: STYLE VOICE on the same curve, times MASTER (8 is about the 0.85 they had).
double StyleGain(const Levels& l);
/// A cue: CUES on the same curve, times MASTER.
double CueGain(const Levels& l);
/// The drone's sounds (its whine, its horn, a crash): DRONE on the same curve, times MASTER.
double DroneGain(const Levels& l);

/// The music while the Merchant or the announcer speaks (the workshop's quick pick: "the music drops to half and comes back
/// after"), and how long it takes to go there and back.
inline constexpr float kDip = 0.5f;
inline constexpr double kDipSeconds = 0.3;
/// The dip `dt` seconds on: toward kDip while a voice speaks, back toward 1 after.
float StepDip(float dip, bool speaking, double dt);

/// The four cues (the workshop's s-cues answer "four"): sounds\cues\<id>.ogg or .wav, the player's own if swapped.
enum class Cue { SkillReady, LastEnemy, Hourglass, Curse };
inline constexpr int kCueCount = 4;
std::string_view CueId(Cue c);  // "skill_ready", "last_enemy", "hourglass", "curse"

/// The SOUND tab's rows as saved in menu_settings.json ("sound_master" ...), in the tab's order.
struct Field {
    std::string_view key;
    int Levels::*level;
};
inline constexpr std::array<Field, 9> kFields = {{
    {"sound_master", &Levels::master},
    {"sound_music", &Levels::music},
    {"sound_effects", &Levels::effects},
    {"sound_voices", &Levels::voices},
    {"sound_ambience", &Levels::ambience},
    {"sound_menu", &Levels::menu},
    {"sound_style", &Levels::style},
    {"sound_cues", &Levels::cues},
    {"sound_drone", &Levels::drone},
}};

}  // namespace rm::soundmix
