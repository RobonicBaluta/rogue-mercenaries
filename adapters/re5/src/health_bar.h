#pragma once
// Your health in the run's shop and on the "?" stops (the QoL Ideas workshop, 2026-12-14; MrPatriot on Discord #suggestions
// 1578320266856108152: "The +50% health from the shop, showing you how much health you have left (I swear unless I was about
// to die, I never remember if it's worth the purchase or not)"). The user's answers: a health bar in the shop's top strip on
// every tab, and on the heal's square and panel, 62% -> 100% (h-where both); the panel says what the heal gives now and what
// is lost past full (h-full say), and their note "Can't heal when you are full health": at full the heal is not bought.
// Quick pick: the bar on the stops whose choices heal or hurt. Later: the partner's health in co-op shops.
// Since the Custom UI workshop (2026-12-20, u-words "same": "Skins, perks, the shop and the "?" stops all show health the
// way question 2 decides") health reads as the fight's ring has it: points and what the most is worth, "744 / 1,200" and a
// small boxed "x1.2" (own_hud.h). A percent only while the most isn't known.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

#include "own_hud.h"

namespace rmre5::healthbar {

// What a row does to the health bar, as shares of the most health (0..1).
struct Change {
    float now = -1.0f;   // the health now (-1: no bar)
    float gain = 0.0f;   // what it adds, up to full
    float lost = 0.0f;   // a heal's share past full: wasted
    float hurt = 0.0f;   // what it takes
    bool risk = false;   // `hurt` only when it goes wrong (a stop's lose outcome)
    int max = 0;         // the most health, in points (0: not known, percents instead)
    [[nodiscard]] bool Shown() const { return now >= 0.0f; }
};

// This player's health: a share of the most (-1: no reading) and the most in points (0: not known).
struct Reading {
    float share = -1.0f;
    int max = 0;
    Reading() = default;
    Reading(float s, int m = 0) : share(s), max(m) {}  // a share alone: the tests, and a PC that can't read the most
};

// A health reading's share (-1: none).
inline float Share(int hp, int max) { return max > 0 ? std::clamp(static_cast<float>(hp) / static_cast<float>(max), 0.0f, 1.0f) : -1.0f; }

// A percent as shown: rounded down, so a point short of full never reads "100%".
inline int Percent(float share) { return static_cast<int>(std::floor(std::clamp(share, 0.0f, 1.0f) * 100.0f + 0.001f)); }

// The shop's heal of `heal` (0.5: Heal 50%) at `now`. At full (`now` 1) all of it would be lost.
inline Change OfHeal(float now, float heal, int max = 0) {
    Change c;
    c.max = std::max(0, max);
    if (now < 0.0f) return c;
    c.now = std::clamp(now, 0.0f, 1.0f);
    heal = std::max(0.0f, heal);
    c.gain = std::min(heal, 1.0f - c.now);
    c.lost = heal - c.gain;
    return c;
}

// A stop's choice: heals `heal` (its win), hurts `hurt` (`risk`: only when it goes wrong). The game never takes the last
// point (rm::StopOutcome::hurt), so the bar stops short of empty.
inline Change OfStop(float now, float heal, float hurt, bool risk, int max = 0) {
    Change c = OfHeal(now, heal, max);
    if (!c.Shown()) return c;
    c.hurt = std::min(std::max(0.0f, hurt), std::max(0.0f, c.now - 0.01f));
    c.risk = risk && c.hurt > 0.0f;
    return c;
}

// "Heal 50%" (the snapshot's title of the shop's heal, online the same words): 0.5. 0: no percent in it.
inline float HealShare(std::string_view title) {
    const auto pct = title.find('%');
    if (pct == std::string_view::npos) return 0.0f;
    std::size_t from = pct;
    while (from > 0 && title[from - 1] >= '0' && title[from - 1] <= '9') --from;
    if (from == pct) return 0.0f;
    return static_cast<float>(std::atoi(std::string(title.substr(from, pct - from)).c_str())) / 100.0f;
}

// "62%".
inline std::string PercentText(float share) { return std::to_string(Percent(share)) + "%"; }

// `share` as shown: "744" of a known most, else "62%".
inline std::string Amount(float share, int max) {
    return max > 0 ? ownhud::Points(static_cast<int>(std::lround(std::clamp(share, 0.0f, 1.0f) * static_cast<float>(max)))) : PercentText(share);
}
// "744 / 1,200", else "62%".
inline std::string Whole(float share, int max) { return Amount(share, max) + (max > 0 ? " / " + ownhud::Points(max) : std::string()); }

// The health it leaves: up by a heal, else down by a hurt (a stop's worst case).
inline float After(const Change& c) { return c.gain > 0.0f ? c.now + c.gain : c.now - c.hurt; }

// The bar's ends in words: "744 TO 1,200" (a heal), "744 TO 444" (a hurt), "744" (nothing changes). (The menus' fonts have
// no arrow: the panel draws one between the two numbers.)
inline std::string Range(const Change& c) {
    if (!c.Shown()) return std::string();
    const std::string from = Amount(c.now, c.max);
    return c.gain > 0.0f || c.hurt > 0.0f ? from + " TO " + Amount(After(c), c.max) : from;
}

// What lies between two shares, in the points the bar's ends show (476 to 298 is 178, though 30 percent of 595 rounds to 179).
inline std::string Between(float a, float b, int max) {
    if (max <= 0) return PercentText(std::fabs(b - a));
    const auto points = [max](float share) { return static_cast<int>(std::lround(std::clamp(share, 0.0f, 1.0f) * static_cast<float>(max))); };
    return ownhud::Points(std::abs(points(b) - points(a)));
}

// What it does in words: "+456   144 LOST", "+600", "FULL HEALTH: NOTHING TO HEAL", "-300", "-300 IF IT GOES WRONG".
inline std::string Summary(const Change& c) {
    if (!c.Shown()) return std::string();
    std::string out;
    if (c.gain <= 0.0f && c.lost > 0.0f) {
        out = "FULL HEALTH: NOTHING TO HEAL";
    } else if (c.gain > 0.0f) {
        out = "+" + Between(c.now, c.now + c.gain, c.max);
        if (Percent(c.lost) > 0) out += "   " + Amount(c.lost, c.max) + " LOST";
    }
    if (c.hurt > 0.0f) {
        if (!out.empty()) out += "   ";
        out += "-" + Between(c.now, c.now - c.hurt, c.max) + (c.risk ? " IF IT GOES WRONG" : "");
    }
    return out;
}

// The shop's heal square (nativemenu::Item; a template so the header needs no menus): YOU 744 / 1,200 under its name, the bar's change
// in its panel; at full health it can't be bought (the user's note: "Can't heal when you are full health"). `now` -1 (no
// reading): as before.
template <class Item>
void OnHealSquare(Item& item, float now, float heal, int max = 0) {
    item.health = OfHeal(now, heal, max);
    if (!item.health.Shown()) return;
    item.level = "YOU " + Whole(now, max);
    if (now >= 1.0f) {
        item.locked = true;
        item.level = "FULL HEALTH";
        item.help = "You are at full health: nothing to heal.";
    }
}

// ---- what a skin or a perk makes of your most health (SKINS, PERKS, the menu's SHOP) ----
// A line of it: "HEALTH 700", "WITH PREDATOR 595", each with its tag (ownhud::MaxTag).
struct MaxRow {
    std::string label;
    int max = 0;
    bool operator==(const MaxRow&) const = default;
};
inline std::string UsualLine() { return "The usual is " + ownhud::Points(ownhud::kUsualMax) + "."; }
// The rows in words, for the game's own menu (it draws text only): "Health 700. With Predator 595. The usual is 1,000."
inline std::string RowsText(const std::vector<MaxRow>& rows) {
    std::string out;
    for (const MaxRow& row : rows) out += row.label + " " + ownhud::Points(row.max) + ". ";
    return out.empty() ? out : out + UsualLine();
}

}  // namespace rmre5::healthbar
