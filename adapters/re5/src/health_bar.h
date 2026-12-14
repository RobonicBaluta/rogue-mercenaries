#pragma once
// Your health in the run's shop and on the "?" stops (the QoL Ideas workshop, 2026-12-14; MrPatriot on Discord #suggestions
// 1578320266856108152: "The +50% health from the shop, showing you how much health you have left (I swear unless I was about
// to die, I never remember if it's worth the purchase or not)"). The user's answers: a health bar in the shop's top strip on
// every tab, and on the heal's square and panel, 62% -> 100% (h-where both); the panel says what the heal gives now and what
// is lost past full (h-full say), and their note "Can't heal when you are full health": at full the heal is not bought.
// Quick pick: the bar on the stops whose choices heal or hurt. Later: the partner's health in co-op shops.
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>

namespace rmre5::healthbar {

// What a row does to the health bar, as shares of the most health (0..1).
struct Change {
    float now = -1.0f;   // the health now (-1: no bar)
    float gain = 0.0f;   // what it adds, up to full
    float lost = 0.0f;   // a heal's share past full: wasted
    float hurt = 0.0f;   // what it takes
    bool risk = false;   // `hurt` only when it goes wrong (a stop's lose outcome)
    [[nodiscard]] bool Shown() const { return now >= 0.0f; }
};

// A health reading's share (-1: none).
inline float Share(int hp, int max) { return max > 0 ? std::clamp(static_cast<float>(hp) / static_cast<float>(max), 0.0f, 1.0f) : -1.0f; }

// A percent as shown: rounded down, so a point short of full never reads "100%".
inline int Percent(float share) { return static_cast<int>(std::floor(std::clamp(share, 0.0f, 1.0f) * 100.0f + 0.001f)); }

// The shop's heal of `heal` (0.5: Heal 50%) at `now`. At full (`now` 1) all of it would be lost.
inline Change OfHeal(float now, float heal) {
    Change c;
    if (now < 0.0f) return c;
    c.now = std::clamp(now, 0.0f, 1.0f);
    heal = std::max(0.0f, heal);
    c.gain = std::min(heal, 1.0f - c.now);
    c.lost = heal - c.gain;
    return c;
}

// A stop's choice: heals `heal` (its win), hurts `hurt` (`risk`: only when it goes wrong). The game never takes the last
// point (rm::StopOutcome::hurt), so the bar stops short of empty.
inline Change OfStop(float now, float heal, float hurt, bool risk) {
    Change c = OfHeal(now, heal);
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

// The health it leaves: up by a heal, else down by a hurt (a stop's worst case).
inline float After(const Change& c) { return c.gain > 0.0f ? c.now + c.gain : c.now - c.hurt; }

// The bar's ends in words: "62% TO 100%" (a heal), "62% TO 37%" (a hurt), "62%" (nothing changes). (The menus' fonts have
// no arrow: the panel draws one between the two numbers.)
inline std::string Range(const Change& c) {
    if (!c.Shown()) return std::string();
    const std::string from = PercentText(c.now);
    return c.gain > 0.0f || c.hurt > 0.0f ? from + " TO " + PercentText(After(c)) : from;
}

// What it does in words: "+38%   12% LOST", "+50%", "FULL HEALTH: NOTHING TO HEAL", "-25%", "-25% IF IT GOES WRONG".
inline std::string Summary(const Change& c) {
    if (!c.Shown()) return std::string();
    std::string out;
    if (c.gain <= 0.0f && c.lost > 0.0f) {
        out = "FULL HEALTH: NOTHING TO HEAL";
    } else if (c.gain > 0.0f) {
        out = "+" + PercentText(c.gain);
        if (Percent(c.lost) > 0) out += "   " + PercentText(c.lost) + " LOST";
    }
    if (c.hurt > 0.0f) {
        if (!out.empty()) out += "   ";
        out += "-" + PercentText(c.hurt) + (c.risk ? " IF IT GOES WRONG" : "");
    }
    return out;
}

// The shop's heal square (nativemenu::Item; a template so the header needs no menus): YOU 62% under its name, the bar's change
// in its panel; at full health it can't be bought (the user's note: "Can't heal when you are full health"). `now` -1 (no
// reading): as before.
template <class Item>
void OnHealSquare(Item& item, float now, float heal) {
    item.health = OfHeal(now, heal);
    if (!item.health.Shown()) return;
    item.level = "YOU " + PercentText(now);
    if (now >= 1.0f) {
        item.locked = true;
        item.level = "FULL HEALTH";
        item.help = "You are at full health: nothing to heal.";
    }
}

}  // namespace rmre5::healthbar
