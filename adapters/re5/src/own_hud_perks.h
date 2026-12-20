#pragma once

// The perks at work beside your health (the Custom UI workshop, 2026-12-20: "a perk's icon shows beside your health while it's
// doing something"): what each icon says, and the guest's on the wire (netprobe::ArenaPerks: its run is the host's). Pure.

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "online_arena_codec.h"
#include "own_hud.h"
#include "rm/content.h"
#include "rm/run_controller.h"

namespace rmre5::ownhud {

struct PerkIcon {
    std::string icon;       ///< configs/icons
    std::string label;      ///< "+40%", "SAVED"
    float left = -1.0f;     ///< 0..1 of its last kPerkFades seconds; under 0 no time to show
    bool saved = false;     ///< it just kept the player standing
};
constexpr double kPerkFades = 4.0;
constexpr const char* kPerkNoIcon = "second_wind";  // a perk without a picture of its own that saved its player

/// The icons of `active`, at most kPerkIcons.
inline std::vector<PerkIcon> PerkIcons(const rm::Content& content, const std::vector<rm::ActivePerk>& active) {
    std::vector<PerkIcon> out;
    for (const rm::ActivePerk& a : active) {
        if (static_cast<int>(out.size()) >= kPerkIcons) break;
        const rm::PerkDef* def = content.FindPerk(a.id);
        if (def == nullptr) continue;
        PerkIcon p;
        p.icon = def->icon.empty() ? (a.saved ? kPerkNoIcon : "star") : def->icon;
        p.saved = a.saved;
        const long percent = std::lround(a.bonus * 100.0);
        p.label = a.saved ? std::string("SAVED") : percent > 0 ? "+" + std::to_string(percent) + "%" : std::string();
        if (a.seconds_left >= 0.0) p.left = static_cast<float>(std::clamp(a.seconds_left / kPerkFades, 0.0, 1.0));
        out.push_back(std::move(p));
    }
    return out;
}

/// The guest's for the heartbeat: the ones that saved it are its own to show.
inline netprobe::ArenaPerks PerksToWire(const rm::Content& content, const std::vector<rm::ActivePerk>& active) {
    netprobe::ArenaPerks w;
    std::size_t n = 0;
    for (const rm::ActivePerk& a : active) {
        if (a.saved || n >= netprobe::ArenaPerks::kMax) continue;
        const auto& perks = content.perks();
        const auto it = std::find_if(perks.begin(), perks.end(), [&](const rm::PerkDef& p) { return p.id == a.id; });
        if (it == perks.end() || it - perks.begin() >= 255) continue;
        w.perk[n] = static_cast<std::uint8_t>(it - perks.begin() + 1);
        w.percent[n] = static_cast<std::uint8_t>(std::clamp<long>(std::lround(a.bonus * 100.0), 0L, 255L));
        ++n;
    }
    return w;
}
inline std::vector<rm::ActivePerk> PerksFromWire(const rm::Content& content, const netprobe::ArenaPerks& w) {
    std::vector<rm::ActivePerk> out;
    for (std::size_t i = 0; i < netprobe::ArenaPerks::kMax && w.perk[i] != 0; ++i) {
        const std::size_t at = static_cast<std::size_t>(w.perk[i]) - 1;
        if (at >= content.perks().size()) continue;
        out.push_back({content.perks()[at].id, w.percent[i] / 100.0});
    }
    return out;
}

}  // namespace rmre5::ownhud
