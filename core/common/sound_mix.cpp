#include "rm/sound_mix.h"

#include <algorithm>

#include "rm/voices.h"

namespace rm::soundmix {

int Clamp(int level) { return std::clamp(level, 0, kLevelMax); }

float Share(int level) { return static_cast<float>(Clamp(level)) / static_cast<float>(kLevelMax); }

float GameScale(int row, int master) { return Share(row) * Share(master); }

float GameMusicScale(const Levels& l, float shopFade, float dip) {
    return GameScale(l.music, l.master) * std::clamp(shopFade, 0.0f, 1.0f) * std::clamp(dip, 0.0f, 1.0f);
}

float SongMix(const Levels& l, float dip, bool front) {
    if (!front) return 0.0f;
    return GameScale(l.music, l.master) * std::clamp(dip, 0.0f, 1.0f);
}

double VoiceGain(int level, int master) { return rm::voices::VolumeGain(Clamp(level)) * Share(master); }

double StyleGain(const Levels& l) { return VoiceGain(l.style, l.master); }

double CueGain(const Levels& l) { return VoiceGain(l.cues, l.master); }

double DroneGain(const Levels& l) { return VoiceGain(l.drone, l.master); }

float StepDip(float dip, bool speaking, double dt) {
    const float target = speaking ? kDip : 1.0f;
    const float step = static_cast<float>(std::max(0.0, dt) / kDipSeconds) * (1.0f - kDip);
    dip = std::clamp(dip, kDip, 1.0f);
    return dip > target ? std::max(target, dip - step) : std::min(target, dip + step);
}

std::string_view CueId(Cue c) {
    switch (c) {
        case Cue::SkillReady: return "skill_ready";
        case Cue::LastEnemy: return "last_enemy";
        case Cue::Hourglass: return "hourglass";
        case Cue::Curse: return "curse";
    }
    return "skill_ready";
}

}  // namespace rm::soundmix
