#include "rm/nightmare.h"

#include <algorithm>

namespace rm::nightmare {

bool Has(const std::vector<std::string>& traits, std::string_view id) { return std::find(traits.begin(), traits.end(), id) != traits.end(); }

Offer DrawOffer(Rng& rng, std::vector<int> pool, const std::vector<int>& can_be_hard, bool hard_open, bool simple_gone) {
    Offer out;
    if (pool.empty()) return out;
    const auto hard = [&](int key) { return std::find(can_be_hard.begin(), can_be_hard.end(), key) != can_be_hard.end(); };
    rng.Shuffle(pool);
    out.simple = pool.front();
    if (!hard_open) return out;
    for (std::size_t i = 1; i < pool.size() && out.hard < 0; ++i) {
        if (hard(pool[i])) out.hard = pool[i];
    }
    if (out.hard < 0 && hard(out.simple)) out.hard = out.simple;
    // Only the Nightmare: the first drawn that can be one, so each is as likely.
    if (simple_gone && out.hard >= 0) {
        if (hard(out.simple)) out.hard = out.simple;
        out.simple = -1;
    }
    return out;
}

std::vector<std::string> DrawTraits(const EconomyConfig::Nightmare& cfg, Rng& rng, std::string_view unit_class, bool mixed) {
    std::vector<std::string> out;
    const bool own = cfg.OwnOf(unit_class) != nullptr;
    if (own) out.emplace_back(kOwn);
    for (int left = (own ? 0 : 1) + (mixed ? 1 : 0); left > 0; --left) {
        std::vector<std::string> open;
        for (const EconomyConfig::Nightmare::Mutator& m : cfg.mutators) {
            if (m.never.count(std::string(unit_class)) != 0 || Has(out, m.id)) continue;
            if ((m.id == kSwift && Has(out, kLastStand)) || (m.id == kLastStand && Has(out, kSwift))) continue;
            open.push_back(m.id);
        }
        if (open.empty()) break;
        out.push_back(open[rng.Index(open.size())]);
    }
    return out;
}

std::string Name(const EconomyConfig::Nightmare& cfg, std::string_view boss_name) {
    return cfg.name.empty() ? std::string(boss_name) : cfg.name + " " + std::string(boss_name);
}

std::vector<std::string> MutatorNames(const EconomyConfig::Nightmare& cfg, const std::vector<std::string>& traits) {
    std::vector<std::string> out;
    for (const std::string& t : traits) {
        if (const auto* m = cfg.Find(t)) out.push_back(m->name);
    }
    return out;
}

std::string Text(const EconomyConfig::Nightmare& cfg, std::string_view unit_class, const std::vector<std::string>& traits) {
    std::string out;
    const auto add = [&](const std::string& text) {
        if (!text.empty()) out += (out.empty() ? "" : " ") + text;
    };
    if (const auto* own = Has(traits, kOwn) ? cfg.OwnOf(unit_class) : nullptr) add(own->text);
    for (const std::string& t : traits) {
        if (const auto* m = cfg.Find(t)) add(m->text);
    }
    return out;
}

std::vector<std::string> Classes(const EconomyConfig::Nightmare& cfg, std::string_view unit_class, const std::vector<std::string>& traits) {
    std::vector<std::string> out;
    const auto add = [&](const std::string& c) {
        if (!c.empty() && std::find(out.begin(), out.end(), c) == out.end()) out.push_back(c);
    };
    if (const auto* own = Has(traits, kOwn) ? cfg.OwnOf(unit_class) : nullptr) {
        add(own->second_class);
        add(own->crew_class);
    }
    if (Has(traits, kEscort)) add(cfg.escort_class);
    if (Has(traits, kHunter)) add(cfg.hunter_class);
    return out;
}

std::string BeatenKey(std::string_view unit_class) { return "nightmare:" + std::string(unit_class); }

}  // namespace rm::nightmare
