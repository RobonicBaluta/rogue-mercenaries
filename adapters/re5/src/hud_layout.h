// The arena HUD as modules (2026-11-29, the user: "make it modular for me to add hud elements with options for each
// one"). Each element of the single-view HUD is a module the page "HUD Builder" switches on, places and tunes; its
// layout (configs/hud.json, the page's saved document) says where and how the mod draws each one. Positions are in the
// game's 1280x720 units, from the module's anchor: x from the left or right edge (or the centre line), y from the top or
// bottom edge. The defaults are "refined A" (the page "HUD options"): the strip and score at the top left, the rank badge
// at the top right only on a new rank, the virus over the special rings, the weapon card over the health ring.
#pragma once

#include <algorithm>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace rmre5::hudlayout {

constexpr float kWidth = 1280.0f, kHeight = 720.0f;

enum class Anchor { TopLeft, TopCenter, TopRight, BottomLeft, BottomCenter, BottomRight };

struct Module {
    bool on = true;
    Anchor anchor = Anchor::TopLeft;
    float x = 0.0f, y = 0.0f;
    float scale = 1.0f, opacity = 1.0f;
};
// `ascension`: the run's Ascension level after the arena ("ASC 3"), only in a run with one (rm/ascension.h, 2026-12-08).
struct Strip : Module { bool box = true, arena = true, ascension = true, time = true, par = true, naira = true, keys = true; };
struct Score : Module { bool gain = true, chain = true, clean = true; };
struct Next : Module { float width = 240.0f; bool text = true; };
struct Details : Module { bool kills = true, damage = true, dps = true, taken = true; };
struct Credits : Module { float seconds = 2.5f; };
struct Rank : Module { bool always = false, ring = true; float seconds = 2.6f; };
struct Boss : Module { float width = 200.0f; bool phases = true; };
struct Virus : Module { float width = 180.0f; bool ticks = true; };
struct Specials : Module { bool labels = true; };
struct Weapon : Module { float seconds = 4.0f; };
struct Messages : Module { int count = 3; float width = 300.0f; };
struct GameLine : Module {};  // RE5's own "ARENA 3 OF 12" text: on or off only
// The style mode (rm/style.h, 2026-12-01): the stage's time left, the style gauge's letter with its bar, its multiplier.
struct Style : Module { bool clock = true, gauge = true, mult = true; float width = 200.0f; };
// A style stage's 20-second missions (rm/missions.h, the user's look A, "a bit less space"): the order card under the clock.
struct Mission : Module { float width = 250.0f; bool streak = true; };
// The Rogue soundtracks (rm/albums.h, the user's pick, 2026-12-07): as an arena begins, the album song it plays and who made it.
struct NowPlaying : Module { float seconds = 4.0f; };
// Online: the partner's name as the Season Shop dresses it (flex-hud, 2026-12-10): their plate, colour, badge and title.
struct Partner : Module {};
// A "?" stop's contract on this arena (The Bounty Board; contract_card.h, bug report 2026-12-11): what it asks and pays, how far
// it is, met or broken, for the whole arena.
struct Contract : Module { float width = 236.0f; };
// The chest card (loot_cards.h; the QoL Ideas workshop, 2026-12-14: "top middle, where the line is now"): what a chest, a key,
// a build's melee kill and a supply crate give, with the game's pictures.
struct Loot : Module {};
// The run's curses (curse_card.h; the Curse HUD Notification workshop, 2026-12-20): a card in the contract card's place as an
// arena opens with a curse new to it (`seconds`), which then shrinks into a small CURSED tag that stays for the arena.
struct Curse : Module { float width = 250.0f; float seconds = 10.0f; };
// What a shot just cost under Frailty (curse_toll.h; the Frailty Rework workshop, 2026-12-20: "what a shot just cost you rises
// off the health ring in red"): its place as it starts, at the ring's upper left shoulder (the ring's middle is at 1040, 583,
// its radius 90), from where it rises.
struct Toll : Module {};
// The mod's own fight HUD (own_hud.h; the Custom UI workshop, 2026-12-20: "Everything you read in a fight"), shown while MOD
// SETTINGS' HUD says ROGUE; a part switched off here is the game's again (your ring, its counter) or gone (the partner's, the
// perks). Your health ring with the gun in your hands and its rounds, your name and the number on a tag at its lower right.
// These four keep their places to each other as HUD SIZE grows them: their x and y grow with it (OwnScaled).
struct Health : Module { bool gun = true, ammo = true, number = true; };
struct PartnerHealth : Module {};  // the partner's: their name, number and a flat bar, above yours
struct Counter : Module {};        // the enemies left (a boss's health, a timed fight's seconds) and what they are
struct Perks : Module {};          // the icon of each perk that is doing something, beside your health

struct Layout {
    Strip strip;
    Score score;
    Next next;
    Details details;
    Credits credits;
    Rank rank;
    Boss boss;
    Virus virus;
    Specials specials;
    Weapon weapon;
    Messages messages;
    GameLine gameline;
    Style style;
    Mission mission;
    NowPlaying nowplaying;
    Partner partner;
    Contract contract;
    Loot loot;
    Curse curse;
    Toll toll;
    Health health;
    PartnerHealth partnerHealth;
    Counter counter;
    Perks perks;
    // "Quiet until something happens" (the Custom UI workshop, u-quiet "calm"): the strip's time only as the par runs out, the
    // score line only on a new rank, no kills line, a skill's name only as it gets ready; a style stage's clock and gauge stay.
    // The RUN card and the stage clear have what is left out. False: every module as it is laid out, all the time.
    bool quiet = true;
};

inline Layout Defaults() {
    Layout l;
    const auto at = [](Module& m, Anchor a, float x, float y) { m.anchor = a; m.x = x; m.y = y; };
    at(l.strip, Anchor::TopLeft, 40, 30);
    at(l.score, Anchor::TopLeft, 42, 72);
    at(l.next, Anchor::TopLeft, 42, 104);
    at(l.details, Anchor::TopLeft, 42, 116);
    at(l.credits, Anchor::TopLeft, 42, 142);
    at(l.rank, Anchor::TopRight, 40, 30);
    at(l.boss, Anchor::TopCenter, 0, 196);
    at(l.virus, Anchor::BottomLeft, 58, 182);
    at(l.specials, Anchor::BottomLeft, 46, 48);
    at(l.weapon, Anchor::BottomRight, 30, 230);
    at(l.messages, Anchor::TopRight, 40, 124);
    at(l.gameline, Anchor::TopLeft, 174, 118);
    at(l.style, Anchor::TopCenter, 0, 24);
    at(l.mission, Anchor::TopCenter, 0, 80);
    at(l.nowplaying, Anchor::BottomCenter, 0, 120);
    at(l.partner, Anchor::BottomRight, 40, 290);
    at(l.contract, Anchor::TopLeft, 42, 172);  // the arena's column, under the details and the credits' pop
    at(l.loot, Anchor::TopCenter, 0, 58);       // under the HUD's top line; its three cards end above the boss bar (y 196)
    at(l.curse, Anchor::TopLeft, 42, 172);      // the contract card's place (under it when one shows: hud_modules.inc)
    at(l.toll, Anchor::BottomRight, 328, 172);  // left of the game's health ring; risen, still under the weapon card
    at(l.health, Anchor::BottomRight, 90, 36);  // where the game's ring is
    l.health.scale = 0.9f;
    at(l.partnerHealth, Anchor::BottomRight, 24, 226);
    l.partnerHealth.scale = 0.66f;
    at(l.counter, Anchor::TopCenter, 0, 24);
    l.counter.scale = 0.9f;
    at(l.perks, Anchor::BottomRight, 20, 124);  // right of the ring, over its tag and the "+100 MAX" on it
    l.perks.scale = 0.9f;
    l.gameline.on = false;  // the strip has the arena
    return l;
}

inline const char* AnchorName(Anchor a) {
    switch (a) {
        case Anchor::TopLeft: return "top_left";
        case Anchor::TopCenter: return "top_center";
        case Anchor::TopRight: return "top_right";
        case Anchor::BottomLeft: return "bottom_left";
        case Anchor::BottomCenter: return "bottom_center";
        case Anchor::BottomRight: return "bottom_right";
    }
    return "top_left";
}

// The page's saved document ({"modules": {"strip": {...}, ...}}) over the defaults: a module or key left out keeps its
// default; a value of the wrong kind or out of range is left out with its reason in `errors`.
inline Layout Parse(const nlohmann::json& doc, std::vector<std::string>* errors = nullptr) {
    Layout l = Defaults();
    const auto note = [&](const std::string& what) { if (errors) errors->push_back(what); };
    if (!doc.is_object() || !doc.contains("modules") || !doc["modules"].is_object()) {
        note("hud layout: no \"modules\" object");
        return l;
    }
    const nlohmann::json& mods = doc["modules"];
    const auto flag = [&](const nlohmann::json& m, const std::string& id, const char* key, bool& out) {
        if (!m.contains(key)) return;
        if (m[key].is_boolean()) out = m[key].get<bool>();
        else note(id + "." + key + ": not true or false");
    };
    const auto number = [&](const nlohmann::json& m, const std::string& id, const char* key, float lo, float hi, float& out) {
        if (!m.contains(key)) return;
        if (!m[key].is_number()) {
            note(id + "." + key + ": not a number");
            return;
        }
        const float v = m[key].get<float>();
        if (v < lo || v > hi) {
            note(id + "." + key + ": " + std::to_string(v) + " is outside " + std::to_string(lo) + ".." + std::to_string(hi));
            return;
        }
        out = v;
    };
    const auto common = [&](const char* id, Module& out, bool movable) -> const nlohmann::json* {
        if (!mods.contains(id)) return nullptr;
        const nlohmann::json& m = mods[id];
        if (!m.is_object()) {
            note(std::string(id) + ": not an object");
            return nullptr;
        }
        flag(m, id, "on", out.on);
        number(m, id, "opacity", 0.2f, 1.0f, out.opacity);
        if (!movable) return &m;
        if (m.contains("anchor")) {
            const std::string a = m["anchor"].is_string() ? m["anchor"].get<std::string>() : std::string();
            bool found = false;
            for (const Anchor c : {Anchor::TopLeft, Anchor::TopCenter, Anchor::TopRight, Anchor::BottomLeft, Anchor::BottomCenter,
                                   Anchor::BottomRight}) {
                if (a == AnchorName(c)) {
                    out.anchor = c;
                    found = true;
                }
            }
            if (!found) note(std::string(id) + ".anchor: \"" + a + "\" is not an anchor");
        }
        number(m, id, "x", -kWidth, kWidth, out.x);
        number(m, id, "y", -kHeight, kHeight, out.y);
        number(m, id, "scale", 0.5f, 2.0f, out.scale);
        return &m;
    };
    if (const auto* m = common("strip", l.strip, true)) {
        const std::pair<const char*, bool*> parts[] = {{"box", &l.strip.box},   {"arena", &l.strip.arena}, {"ascension", &l.strip.ascension},
                                                       {"time", &l.strip.time}, {"par", &l.strip.par},     {"naira", &l.strip.naira},
                                                       {"keys", &l.strip.keys}};
        for (const auto& [key, field] : parts) flag(*m, "strip", key, *field);
    }
    if (const auto* m = common("score", l.score, true)) {
        flag(*m, "score", "gain", l.score.gain);
        flag(*m, "score", "chain", l.score.chain);
        flag(*m, "score", "clean", l.score.clean);
    }
    if (const auto* m = common("next", l.next, true)) {
        number(*m, "next", "width", 60.0f, 600.0f, l.next.width);
        flag(*m, "next", "text", l.next.text);
    }
    if (const auto* m = common("details", l.details, true)) {
        flag(*m, "details", "kills", l.details.kills);
        flag(*m, "details", "damage", l.details.damage);
        flag(*m, "details", "dps", l.details.dps);
        flag(*m, "details", "taken", l.details.taken);
    }
    if (const auto* m = common("credits", l.credits, true)) number(*m, "credits", "seconds", 0.5f, 10.0f, l.credits.seconds);
    if (const auto* m = common("rank", l.rank, true)) {
        flag(*m, "rank", "always", l.rank.always);
        flag(*m, "rank", "ring", l.rank.ring);
        number(*m, "rank", "seconds", 0.5f, 10.0f, l.rank.seconds);
    }
    if (const auto* m = common("boss", l.boss, true)) {
        number(*m, "boss", "width", 60.0f, 800.0f, l.boss.width);
        flag(*m, "boss", "phases", l.boss.phases);
    }
    if (const auto* m = common("virus", l.virus, true)) {
        number(*m, "virus", "width", 60.0f, 600.0f, l.virus.width);
        flag(*m, "virus", "ticks", l.virus.ticks);
    }
    if (const auto* m = common("specials", l.specials, true)) flag(*m, "specials", "labels", l.specials.labels);
    if (const auto* m = common("weapon", l.weapon, true)) number(*m, "weapon", "seconds", 0.5f, 10.0f, l.weapon.seconds);
    if (const auto* m = common("messages", l.messages, true)) {
        float count = static_cast<float>(l.messages.count);
        number(*m, "messages", "count", 1.0f, 6.0f, count);
        l.messages.count = static_cast<int>(count + 0.5f);
        number(*m, "messages", "width", 120.0f, 600.0f, l.messages.width);
    }
    common("gameline", l.gameline, false);
    if (const auto* m = common("style", l.style, true)) {
        flag(*m, "style", "clock", l.style.clock);
        flag(*m, "style", "gauge", l.style.gauge);
        flag(*m, "style", "mult", l.style.mult);
        number(*m, "style", "width", 100.0f, 600.0f, l.style.width);
    }
    if (const auto* m = common("mission", l.mission, true)) {
        flag(*m, "mission", "streak", l.mission.streak);
        number(*m, "mission", "width", 160.0f, 500.0f, l.mission.width);
    }
    if (const auto* m = common("nowplaying", l.nowplaying, true)) number(*m, "nowplaying", "seconds", 1.0f, 10.0f, l.nowplaying.seconds);
    common("partner", l.partner, true);
    if (const auto* m = common("contract", l.contract, true)) number(*m, "contract", "width", 160.0f, 500.0f, l.contract.width);
    common("loot", l.loot, true);
    common("toll", l.toll, true);
    if (const auto* m = common("curse", l.curse, true)) {
        number(*m, "curse", "width", 160.0f, 500.0f, l.curse.width);
        number(*m, "curse", "seconds", 2.0f, 30.0f, l.curse.seconds);
    }
    if (const auto* m = common("health", l.health, true)) {
        flag(*m, "health", "gun", l.health.gun);
        flag(*m, "health", "ammo", l.health.ammo);
        flag(*m, "health", "number", l.health.number);
    }
    common("partner_health", l.partnerHealth, true);
    common("counter", l.counter, true);
    common("perks", l.perks, true);
    flag(doc, "hud layout", "quiet", l.quiet);
    for (const auto& [key, value] : mods.items()) {
        static const char* const kKnown[] = {"strip", "score", "next", "details", "credits", "rank", "boss",
                                             "virus", "specials", "weapon", "messages", "gameline", "style", "mission", "nowplaying",
                                             "partner", "contract", "loot", "curse", "toll", "health", "partner_health", "counter", "perks"};
        if (std::find_if(std::begin(kKnown), std::end(kKnown), [&](const char* k) { return key == k; }) == std::end(kKnown))
            note("hud layout: no module \"" + key + "\"");
        (void)value;
    }
    return l;
}

struct Point {
    float x = 0.0f, y = 0.0f;
};

// A part of the mod's own HUD as the fight's size `text` (own_hud.h SizeScale) leaves it: its distance from its edges grows with
// its size, so the ring, its tag, the perks beside it and the partner's panel over it stay as they are to each other.
inline Module OwnScaled(Module m, float text) {
    m.x *= text;
    m.y *= text;
    return m;
}

// A part placed beside the game's health ring (Toll: the ring's left edge at 950, its middle at 583), moved to the same place
// beside the mod's own one, whose left edge is at `left` and whose middle at `midY`. One anchored elsewhere stays.
constexpr float kGameRingLeft = 950.0f, kGameRingMidY = 583.0f;
template <class M>
M BesideRing(M m, float left, float midY) {
    if (m.anchor != Anchor::BottomRight) return m;
    m.x -= left - kGameRingLeft;
    m.y -= midY - kGameRingMidY;
    return m;
}

// The top left corner, in the game's 1280x720 units, of a module `w` by `h` (already at its scale).
inline Point Place(const Module& m, float w, float h) {
    Point p;
    switch (m.anchor) {
        case Anchor::TopLeft: case Anchor::BottomLeft: p.x = m.x; break;
        case Anchor::TopRight: case Anchor::BottomRight: p.x = kWidth - m.x - w; break;
        case Anchor::TopCenter: case Anchor::BottomCenter: p.x = kWidth * 0.5f + m.x - w * 0.5f; break;
    }
    const bool bottom = m.anchor == Anchor::BottomLeft || m.anchor == Anchor::BottomCenter || m.anchor == Anchor::BottomRight;
    p.y = bottom ? kHeight - m.y - h : m.y;
    return p;
}

/// A module on its way in (the Refine the HUD workshop, 2026-12-25: "parts slide in instead of popping on"): `out` (1 all the
/// way, 0 in its place) of `distance` nearer the edge it is anchored to, the side ones from the side, the middle ones from above or
/// below.
template <class M>
M Slid(M m, float out, float distance = 28.0f) {
    const float d = std::clamp(out, 0.0f, 1.0f) * distance;
    if (m.anchor == Anchor::TopCenter || m.anchor == Anchor::BottomCenter) m.y -= d;
    else m.x -= d;
    return m;
}

// How visible a module that shows for `seconds` after `since` is at `now`: whole for the time, then a 0.6 s fade.
inline float FadeAfter(double since, double now, float seconds) {
    const double age = now - since;
    if (age < 0.0) return 0.0f;
    if (age <= seconds) return 1.0f;
    return static_cast<float>(std::clamp(1.0 - (age - seconds) / 0.6, 0.0, 1.0));
}

}  // namespace rmre5::hudlayout
