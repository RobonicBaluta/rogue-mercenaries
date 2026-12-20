#pragma once

// The curse card (the Curse HUD Notification workshop, 2026-12-20, https://claude.ai/artifact/FPvufxoM9eaqJ9kzLyyTmy; brody on
// Discord #suggestions, 2026-12-19: "Would be nice for Ascension runs if a small blurb appeared on the screen with the
// description of the curse you have at the start of the run"). The user's picks: c-when "The card, then a small tag all run"
// (the card at the start shrinks to a small CURSED · SHAKY HANDS tag that stays under your stats in every arena), c-look "A card
// under your stats" (the contract card's place: CURSED and the Ascension level in its head, the name big, its text, a rust top
// edge), c-which "Every curse, wherever it came from" (Ascension's when the run starts, a stop's when the next arena starts,
// FROM THE STOP), c-level "The curse only"; quick picks: online, the partner's curse under yours.
//
// What the run decides is rm::RunController::HeldCurses (each curse's source and the arena it is first fought in); this is
// what the card makes of it, and the wire online (the host's supply message carries both seats', online_supply.h: the guest's
// PC has no copy of the run). hud_modules.inc draws it. No engine or drawing here.

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "curse_wire.h"
#include "rm/content.h"
#include "rm/run_controller.h"

namespace rmre5::cursecard {

using Held = rm::RunController::HeldCurse;

inline std::string Upper(std::string s) {
    for (char& ch : s)
        if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
    return s;
}

/// The head's right side: where the curse came from ("ASCENSION 11", "FROM THE STOP"); "" when the save did not say.
inline std::string From(const Held& c, int ascension) {
    if (c.source == "ascension") return ascension > 0 ? "ASCENSION " + std::to_string(ascension) : std::string("ASCENSION");
    if (c.source == "stop") return "FROM THE STOP";
    if (c.source == "route") return "FROM THE ROUTE";
    if (c.source == "dev") return "TEST";
    return {};
}

/// Whether an arena opens with the card (else the tag at once): a curse of this player's, or of the partner's online, fought for
/// the first time in it, or the first arena this game session shows of the run (a run continued from a save shows it again).
inline bool CardHere(const std::vector<Held>& mine, const std::vector<Held>& partner, bool firstSeen) {
    const auto fresh = [](const std::vector<Held>& v) { return std::any_of(v.begin(), v.end(), [](const Held& c) { return c.fresh; }); };
    if (mine.empty() && partner.empty()) return false;
    return firstSeen || fresh(mine) || fresh(partner);
}

/// The card's moments: it slides in, stays `seconds` (a bar runs down), then shrinks into the tag, which stays for the arena.
inline constexpr double kCardSeconds = 10.0, kSlideIn = 0.3, kShrink = 0.35;
struct Look {
    float card = 0.0f;    // the card's opacity
    float shrink = 0.0f;  // 0 the card whole .. 1 gone into the tag
    float timer = 0.0f;   // the bar's share left
    float tag = 0.0f;     // the tag's opacity
};
inline Look At(double age, bool card, double seconds = kCardSeconds) {
    Look l;
    if (!(age >= 0.0)) return l;
    const auto clamp01 = [](double v) { return static_cast<float>(std::clamp(v, 0.0, 1.0)); };
    if (!card) {
        l.tag = clamp01(age / kSlideIn);
        return l;
    }
    if (age < seconds) {
        l.card = clamp01(age / kSlideIn);
        l.timer = clamp01(1.0 - age / seconds);
        return l;
    }
    const float t = clamp01((age - seconds) / kShrink);
    l.card = 1.0f - t;
    l.shrink = t;
    l.tag = t;
    return l;
}

/// A player's curses (the host's run) to the wire, by their place in the stops' list; one not in its first nine is left out.
inline Wire ToWire(const std::vector<Held>& curses, const std::vector<std::string>& list) {
    Wire w;
    for (const Held& c : curses) {
        const auto at = std::find(list.begin(), list.end(), c.id);
        const auto i = static_cast<std::size_t>(at - list.begin());
        if (at == list.end() || i >= kWireCurses) continue;
        w.held = static_cast<std::uint16_t>(w.held | (1u << i));
        if (c.fresh) w.fresh = static_cast<std::uint16_t>(w.fresh | (1u << i));
        if (c.source == "ascension" && w.ascension == 0) w.ascension = static_cast<std::uint8_t>(i + 1);
        else if (c.source == "stop") w.stop = static_cast<std::uint16_t>(w.stop | (1u << i));
    }
    return w;
}

/// The wire back to curses with their names and text (this PC's content), Ascension's first; a stop's FROM THE STOP; any other
/// with no source (its head CURSED alone, as offline: a save from before the card, a tester's).
inline std::vector<Held> FromWire(const Wire& w, const std::vector<std::string>& list, const rm::Content& content) {
    std::vector<Held> out;
    if (!Valid(w)) return out;
    for (std::size_t i = 0; i < std::min(list.size(), kWireCurses); ++i) {
        if (((w.held >> i) & 1u) == 0) continue;
        const rm::PerkDef* def = content.FindPerk(list[i]);
        if (def == nullptr) continue;
        Held c;
        c.id = def->id;
        c.name = def->name;
        c.text = rm::RunController::CurseText(*def);
        c.source = w.ascension == i + 1 ? "ascension" : ((w.stop >> i) & 1u) != 0 ? "stop" : "";
        c.fresh = ((w.fresh >> i) & 1u) != 0;
        out.push_back(std::move(c));
    }
    std::stable_partition(out.begin(), out.end(), [](const Held& c) { return c.source == "ascension"; });
    return out;
}

}  // namespace rmre5::cursecard
