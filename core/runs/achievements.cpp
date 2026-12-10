// Achievements (rm/achievements.h): configs/achievements.json, the player's progress and what a moment earned.
#include "rm/achievements.h"
#include "rm/profile.h"

#include <algorithm>
#include <array>
#include <cstdio>

#include <nlohmann/json.hpp>

namespace rm::achievements {

using json = nlohmann::json;

namespace {

constexpr std::array<const char*, 16> kGlobalCounters = {
    "kills", "runs", "arenas", "clean_arenas", "s_ratings", "headshot_kills", "melee_kills", "explosive_kills",
    "bosses", "credits", "dailies", "style_runs", "online_arenas", "ascension", "characters", "stops"};
constexpr std::array<const char*, 5> kCharacterCounters = {"runs_as", "kills_as", "splus_as", "bosses_as", "marathons_as"};
constexpr std::array<const char*, 23> kFeats = {
    "flawless_short", "chain_30", "grenade_5", "melee_arena", "handgun_short", "no_heal_long", "no_shop", "all_splus",
    "boss_no_hit", "half_par", "marathon", "three_curses", "endless_30", "low_health_clear", "duo_perfect", "zero_naira",
    "quick_death", "boss_knife", "excella_full", "rebecca_heals_25", "barry_m29_10", "night_shift", "partner_all_kills"};
constexpr std::array<const char*, 6> kMissionKinds = {"kills", "clean_arenas", "dailies", "online_arenas", "bosses", "style_score"};

template <std::size_t N>
bool In(const std::array<const char*, N>& list, std::string_view s) {
    return std::any_of(list.begin(), list.end(), [&](const char* x) { return s == x; });
}

std::string Commas(std::int64_t n) {
    std::string digits = std::to_string(n < 0 ? -n : n);
    std::string out;
    for (std::size_t i = 0; i < digits.size(); ++i) {
        if (i > 0 && (digits.size() - i) % 3 == 0) out += ',';
        out += digits[i];
    }
    return n < 0 ? "-" + out : out;
}

void ReplaceAll(std::string& s, std::string_view from, std::string_view to) {
    for (std::size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size())) s.replace(at, from.size(), to);
}

bool IsoTime(std::string_view s) {
    // "YYYY-MM-DDTHH:MM:SSZ"
    if (s.size() != 20 || s[4] != '-' || s[7] != '-' || s[10] != 'T' || s[13] != ':' || s[16] != ':' || s[19] != 'Z') return false;
    for (std::size_t i : {0, 1, 2, 3, 5, 6, 8, 9, 11, 12, 14, 15, 17, 18})
        if (s[i] < '0' || s[i] > '9') return false;
    return true;
}

std::string Str(const json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}

int EarnedTier(const Profile& profile, std::string_view id) {
    const auto it = profile.achievements.earned.find(id);
    return it == profile.achievements.earned.end() ? 0 : it->second.tier;
}

std::optional<Catalogue> LoadChecked(std::string_view json_text, const std::vector<CharacterName>& characters, std::string* error) {
    auto fail = [&](std::string why) -> std::optional<Catalogue> {
        if (error) *error = "achievements.json: " + std::move(why);
        return std::nullopt;
    };
    const json j = json::parse(json_text, nullptr, false, true);
    if (!j.is_object()) return fail("not a JSON object");
    if (j.value("schema", 0) != 1) return fail("schema is not 1");
    Catalogue c;
    if (const auto p = j.find("points"); p != j.end()) {
        if (!p->is_object()) return fail("points is not an object");
        for (const auto& [name, v] : p->items()) {
            const auto m = MetalOf(name);
            if (!m || !v.is_number_integer() || v.get<int>() < 0) return fail("points has an unknown metal or a bad value: " + name);
            c.points[static_cast<int>(*m)] = v.get<int>();
        }
    }
    for (const json& m : j.at("tier_metals")) {
        const auto metal = m.is_string() ? MetalOf(m.get<std::string>()) : std::nullopt;
        if (!metal) return fail("tier_metals holds an unknown metal");
        c.tier_metals.push_back(*metal);
    }
    for (const json& v : j.at("tier_credits")) {
        if (!v.is_number_integer() || v.get<std::int64_t>() < 0) return fail("tier_credits holds a bad amount");
        c.tier_credits.push_back(v.get<std::int64_t>());
    }
    if (c.tier_metals.empty() || c.tier_metals.size() != c.tier_credits.size()) return fail("tier_metals and tier_credits differ in length");
    for (const json& t : j.at("tabs")) {
        TabDef tab;
        const auto id = TabOf(Str(t, "id"));
        if (!id) return fail("tabs holds an unknown tab: " + Str(t, "id"));
        tab.tab = *id;
        tab.name = Str(t, "name");
        tab.server = t.value("server", false);
        if (tab.name.empty()) return fail("tab " + Str(t, "id") + " has no name");
        c.tabs.push_back(std::move(tab));
    }
    StringSet ids;
    for (const json& a : j.at("achievements")) {
        Def d;
        d.id = Str(a, "id");
        if (d.id.empty() || !ids.insert(d.id).second) return fail("an achievement has no id or a repeated one: " + d.id);
        const auto tab = TabOf(Str(a, "tab"));
        if (!tab || *tab == Tab::Events || *tab == Tab::Characters || *tab == Tab::Unlocks)
            return fail(d.id + " has a tab achievements cannot be listed in");
        d.tab = *tab;
        d.name = Str(a, "name");
        d.icon = Str(a, "icon");
        d.text = Str(a, "text");
        d.text_one = Str(a, "text_one");
        d.hint = Str(a, "hint");
        d.count = Str(a, "count");
        d.feat = Str(a, "feat");
        d.server = Str(a, "server");
        d.title = Str(a, "title");
        d.badge = a.value("badge", false);
        d.repeats = a.value("repeats", false);
        if (d.name.empty() || d.icon.empty() || d.text.empty()) return fail(d.id + " needs a name, an icon and a text");
        if (const auto m = a.find("metal"); m != a.end()) {
            const auto metal = m->is_string() ? MetalOf(m->get<std::string>()) : std::nullopt;
            if (!metal) return fail(d.id + " has an unknown metal");
            d.metal = *metal;
        }
        if (const auto t = a.find("tiers"); t != a.end()) {
            for (const json& v : *t) {
                if (!v.is_number_integer() || v.get<std::int64_t>() < 1) return fail(d.id + " has a tier goal under 1");
                if (!d.tiers.empty() && v.get<std::int64_t>() <= d.tiers.back()) return fail(d.id + "'s tiers do not go up");
                d.tiers.push_back(v.get<std::int64_t>());
            }
        }
        switch (d.tab) {
        case Tab::Career:
            if (d.tiers.size() != c.tier_metals.size()) return fail(d.id + " needs one goal for each tier");
            if (!KnownCounter(d.count) || d.count.find(':') != std::string::npos) return fail(d.id + " counts an unknown counter: " + d.count);
            break;
        case Tab::Feats:
            if (!KnownFeat(d.feat)) return fail(d.id + " has an unknown feat: " + d.feat);
            break;
        case Tab::Secrets:
            if (d.hint.empty()) return fail(d.id + " is a secret without a hint");
            if (d.server.empty() && !KnownFeat(d.feat)) return fail(d.id + " has an unknown feat: " + d.feat);
            break;
        case Tab::Ladder:
            if (d.server.empty()) return fail(d.id + " is on the LADDER without a server check");
            break;
        default: break;
        }
        if (d.tab != Tab::Career && !d.tiers.empty()) return fail(d.id + " has tiers outside CAREER");
        c.list.push_back(std::move(d));
    }
    c.mastery_title = j.value("mastery_title", std::string("{short} Master"));
    std::vector<Def> kinds;
    if (const auto m = j.find("mastery"); m != j.end()) {
        for (const json& k : *m) {
            Def d;
            d.tab = Tab::Characters;
            d.mastery = Str(k, "id");
            d.name = Str(k, "name");
            d.icon = Str(k, "icon");
            d.count = Str(k, "count");
            d.text = Str(k, "text");
            d.target = k.value("target", std::int64_t{0});
            const auto metal = MetalOf(Str(k, "metal"));
            if (d.mastery.empty() || d.name.empty() || d.icon.empty() || d.text.empty() || !metal)
                return fail("a mastery entry needs an id, a name, an icon, a text and a metal");
            if (!In(kCharacterCounters, d.count)) return fail("mastery " + d.mastery + " counts an unknown counter: " + d.count);
            if (d.target < 1) return fail("mastery " + d.mastery + " needs a target from 1");
            d.metal = *metal;
            c.mastery_kinds.push_back(d.mastery);
            kinds.push_back(std::move(d));
        }
    }
    c.characters = characters;
    for (const CharacterName& ch : characters) {
        for (const Def& k : kinds) {
            Def d = k;
            d.id = Catalogue::MasteryId(ch.id, k.mastery);
            d.character = ch.id;
            d.count = k.count + ":" + ch.id;
            ReplaceAll(d.text, "{name}", ch.name);
            if (!ids.insert(d.id).second) return fail("a repeated id: " + d.id);
            c.list.push_back(std::move(d));
        }
    }
    StringSet mission_ids;
    if (const auto e = j.find("events"); e != j.end()) {
        for (const json& ev : *e) {
            EventDef d;
            d.id = Str(ev, "id");
            d.name = Str(ev, "name");
            d.season = ev.value("season", 0);
            d.starts = Str(ev, "starts");
            d.ends = Str(ev, "ends");
            d.icon = Str(ev, "icon");
            d.title_item = Str(ev, "title_item");
            d.badge_item = Str(ev, "badge_item");
            if (d.id.empty() || d.name.empty() || d.icon.empty()) return fail("an event needs an id, a name and an icon");
            if (!IsoTime(d.starts) || !IsoTime(d.ends) || !(d.starts < d.ends)) return fail("event " + d.id + "'s times are not YYYY-MM-DDTHH:MM:SSZ in order");
            for (const json& mi : ev.at("missions")) {
                Mission m;
                m.id = Str(mi, "id");
                m.name = Str(mi, "name");
                m.icon = Str(mi, "icon");
                m.kind = Str(mi, "kind");
                m.target = mi.value("target", std::int64_t{0});
                m.bounty = mi.value("bounty", std::int64_t{0});
                m.text = Str(mi, "text");
                if (m.id.empty() || !mission_ids.insert(m.id).second || ids.count(m.id)) return fail("event " + d.id + " has a mission without an id or a repeated one");
                if (!In(kMissionKinds, m.kind)) return fail("mission " + m.id + " has an unknown kind: " + m.kind);
                if (m.target < 1 || m.bounty < 0 || m.name.empty() || m.text.empty()) return fail("mission " + m.id + " needs a name, a text, a target and a bounty");
                d.missions.push_back(std::move(m));
            }
            if (d.missions.empty()) return fail("event " + d.id + " has no missions");
            c.events.push_back(std::move(d));
        }
    }
    return c;
}

}  // namespace

const char* MetalName(Metal m) {
    switch (m) {
    case Metal::Bronze: return "bronze";
    case Metal::Silver: return "silver";
    case Metal::Gold: return "gold";
    case Metal::Platinum: return "platinum";
    }
    return "bronze";
}

const char* MetalLabel(Metal m) {
    switch (m) {
    case Metal::Bronze: return "BRONZE";
    case Metal::Silver: return "SILVER";
    case Metal::Gold: return "GOLD";
    case Metal::Platinum: return "PLATINUM";
    }
    return "BRONZE";
}

std::optional<Metal> MetalOf(std::string_view name) {
    for (Metal m : {Metal::Bronze, Metal::Silver, Metal::Gold, Metal::Platinum})
        if (name == MetalName(m)) return m;
    return std::nullopt;
}

std::uint32_t MetalColour(Metal m) {
    switch (m) {
    case Metal::Bronze: return 0xC27C45;
    case Metal::Silver: return 0xB9C2CC;
    case Metal::Gold: return 0xE2B23A;
    case Metal::Platinum: return 0x9FDCE0;
    }
    return 0xC27C45;
}

std::uint32_t MetalLight(Metal m) {
    switch (m) {
    case Metal::Bronze: return 0xF2B384;
    case Metal::Silver: return 0xF0F4F8;
    case Metal::Gold: return 0xFFE7A0;
    case Metal::Platinum: return 0xE8FFFF;
    }
    return 0xF2B384;
}

const char* TabId(Tab t) {
    switch (t) {
    case Tab::Career: return "career";
    case Tab::Feats: return "feats";
    case Tab::Ladder: return "ladder";
    case Tab::Secrets: return "secrets";
    case Tab::Events: return "events";
    case Tab::Characters: return "characters";
    case Tab::Unlocks: return "unlocks";
    }
    return "career";
}

std::optional<Tab> TabOf(std::string_view id) {
    for (Tab t : {Tab::Career, Tab::Feats, Tab::Ladder, Tab::Secrets, Tab::Events, Tab::Characters, Tab::Unlocks})
        if (id == TabId(t)) return t;
    return std::nullopt;
}

Metal Def::MetalAt(int tier, const std::vector<Metal>& tier_metals) const {
    if (tiers.empty() || tier_metals.empty()) return metal;
    const int i = std::clamp(tier, 1, static_cast<int>(tier_metals.size())) - 1;
    return tier_metals[static_cast<std::size_t>(i)];
}

std::int64_t Def::GoalAt(int tier) const {
    if (tiers.empty()) return target;
    const int i = std::clamp(tier, 1, static_cast<int>(tiers.size())) - 1;
    return tiers[static_cast<std::size_t>(i)];
}

std::string Def::TextAt(int tier, std::string_view character_name) const {
    const std::int64_t goal = GoalAt(tier);
    std::string s = goal == 1 && !text_one.empty() ? text_one : text;
    ReplaceAll(s, "{n}", Commas(goal));
    if (!character_name.empty()) ReplaceAll(s, "{name}", character_name);
    return s;
}

const Def* Catalogue::Find(std::string_view id) const {
    for (const Def& d : list)
        if (d.id == id) return &d;
    return nullptr;
}

const TabDef* Catalogue::FindTab(Tab tab) const {
    for (const TabDef& t : tabs)
        if (t.tab == tab) return &t;
    return nullptr;
}

const EventDef* Catalogue::FindEvent(std::string_view id) const {
    for (const EventDef& e : events)
        if (e.id == id) return &e;
    return nullptr;
}

const CharacterName* Catalogue::FindCharacter(std::string_view id) const {
    for (const CharacterName& c : characters)
        if (c.id == id) return &c;
    return nullptr;
}

std::string Catalogue::MasteryId(std::string_view character, std::string_view kind) {
    return "mas-" + std::string(character) + "-" + std::string(kind);
}

std::string Catalogue::MasteryTitle(std::string_view character) const {
    const CharacterName* ch = FindCharacter(character);
    std::string s = mastery_title;
    ReplaceAll(s, "{short}", ch ? (ch->short_name.empty() ? ch->name : ch->short_name) : std::string(character));
    return s;
}

std::optional<Catalogue> LoadCatalogue(std::string_view json_text, const std::vector<CharacterName>& characters, std::string* error) {
    // nlohmann's at() and value() throw on a missing key or one of the wrong type: a broken file is refused, the game goes on.
    try {
        return LoadChecked(json_text, characters, error);
    } catch (const std::exception& e) {
        if (error) *error = std::string("achievements.json: ") + e.what();
        return std::nullopt;
    }
}

bool KnownCounter(std::string_view name) {
    const auto colon = name.find(':');
    if (colon == std::string_view::npos) return In(kGlobalCounters, name) || In(kCharacterCounters, name);
    return In(kCharacterCounters, name.substr(0, colon)) && colon + 1 < name.size();
}

bool KnownFeat(std::string_view feat) {
    if (feat.substr(0, 8) == "boss_as:") {
        // "boss_as:<boss key>:<character>", the key itself "boss:<class>"
        const auto last = feat.rfind(':');
        return last > 8 && last + 1 < feat.size() && feat.substr(8, 5) == "boss:";
    }
    return In(kFeats, feat);
}

std::int64_t CounterValue(const Profile& profile, std::string_view counter, const Live& live) {
    std::int64_t v = 0;
    const ProfileStats& s = profile.stats;
    const auto colon = counter.find(':');
    if (counter == "kills") v = s.total_kills;
    else if (counter == "runs") v = s.runs_completed;
    else if (counter == "clean_arenas") v = s.no_damage_arenas;
    else if (counter == "s_ratings") v = s.s_rank_arenas;
    else if (counter == "credits") v = s.credits_earned;
    else if (counter == "style_runs") v = profile.style_runs;
    else if (counter == "characters") v = live.characters_open;
    else if (counter == "ascension") {
        for (const auto& [id, level] : profile.ascension.won) v = std::max<std::int64_t>(v, level);
    } else if (colon != std::string_view::npos && counter.substr(0, colon) == "runs_as") {
        const auto it = s.runs_completed_as.find(counter.substr(colon + 1));
        v = it == s.runs_completed_as.end() ? 0 : it->second;
    } else {
        const auto it = profile.achievements.counters.find(counter);
        v = it == profile.achievements.counters.end() ? 0 : it->second;
    }
    if (const auto p = live.pending.find(counter); p != live.pending.end()) v += p->second;
    return v;
}

Progress ProgressOf(const Catalogue& cat, const Def& def, const Profile& profile, const Live& live) {
    (void)cat;
    Progress p;
    p.tiers = def.TierCount();
    p.tier = std::min(EarnedTier(profile, def.id), p.tiers);
    if (!def.count.empty()) p.count = CounterValue(profile, def.count, live);
    p.done = p.tier >= p.tiers;
    p.next_goal = p.done || def.count.empty() ? 0 : def.GoalAt(p.tier + 1);
    return p;
}

std::vector<Earned> Award(const Catalogue& cat, Profile& profile, const Live& live, const StringSet& feats, std::string_view at) {
    std::vector<Earned> out;
    AchievementsRecord& rec = profile.achievements;
    for (const Def& d : cat.list) {
        if (!d.PcCounted()) continue;
        const int had = EarnedTier(profile, d.id);
        int reach = 0;
        if (d.tab == Tab::Career) {
            const std::int64_t v = CounterValue(profile, d.count, live);
            for (std::size_t t = 0; t < d.tiers.size(); ++t)
                if (v >= d.tiers[t]) reach = static_cast<int>(t) + 1;
        } else if (d.tab == Tab::Characters) {
            reach = CounterValue(profile, d.count, live) >= d.target ? 1 : 0;
        } else if (!d.feat.empty()) {
            reach = feats.count(d.feat) ? 1 : 0;
        }
        if (reach <= had) continue;
        Earned e;
        e.id = d.id;
        e.tier = reach;
        e.metal = d.MetalAt(reach, cat.tier_metals);
        e.name = TierName(d, reach);
        if (d.tab == Tab::Career) {
            for (int t = had + 1; t <= reach; ++t) {
                const std::size_t i = static_cast<std::size_t>(t - 1);
                const std::int64_t amount = i < cat.tier_credits.size() ? cat.tier_credits[i] : 0;
                if (amount > 0 && profile.credits.Credit("ach:" + d.id + ":" + std::to_string(t), amount) == TxResult::Applied) e.credits += amount;
            }
        }
        AchievementMark& mark = rec.earned[d.id];
        mark.tier = reach;
        mark.at = std::string(at);
        rec.unseen.insert(d.id);
        out.push_back(std::move(e));
    }
    return out;
}

std::string Roman(int n) {
    static const std::array<std::pair<int, const char*>, 13> kParts = {{{1000, "M"}, {900, "CM"}, {500, "D"}, {400, "CD"}, {100, "C"},
                                                                        {90, "XC"}, {50, "L"}, {40, "XL"}, {10, "X"}, {9, "IX"},
                                                                        {5, "V"}, {4, "IV"}, {1, "I"}}};
    if (n <= 0) return std::string();
    std::string s;
    for (const auto& [v, r] : kParts)
        while (n >= v) {
            s += r;
            n -= v;
        }
    return s;
}

std::string TierName(const Def& def, int tier) {
    if (def.TierCount() <= 1) return def.name;
    return def.name + " " + Roman(std::clamp(tier, 1, def.TierCount()));
}

std::int64_t Points(const Catalogue& cat, const Profile& profile) {
    std::int64_t sum = 0;
    for (const Def& d : cat.list) {
        if (!d.PcCounted()) continue;
        const int tier = std::min(EarnedTier(profile, d.id), d.TierCount());
        for (int t = 1; t <= tier; ++t) sum += cat.PointsOf(d.MetalAt(t, cat.tier_metals));
    }
    return sum;
}

int Total(const Catalogue& cat) { return static_cast<int>(cat.list.size()); }

int EarnedCount(const Catalogue& cat, const Profile& profile) {
    int n = 0;
    for (const Def& d : cat.list)
        if (EarnedTier(profile, d.id) > 0) ++n;
    return n;
}

std::vector<LocalLook> LocalLooks(const Catalogue& cat, const Profile& profile) {
    std::vector<LocalLook> out;
    StringSet mastered_checked;
    for (const Def& d : cat.list) {
        if (!d.PcCounted()) continue;
        const int tier = EarnedTier(profile, d.id);
        if (tier <= 0) continue;
        if (d.tab == Tab::Career) {
            // IV gives the icon as a gold badge, V as a platinum one.
            for (int t = 4; t <= std::min(tier, d.TierCount()); ++t) {
                LocalLook l;
                l.id = "badge:" + d.id + ":" + std::to_string(t);
                l.icon = d.icon;
                l.metal = d.MetalAt(t, cat.tier_metals);
                l.from = TierName(d, t);
                out.push_back(std::move(l));
            }
        } else if (d.tab == Tab::Characters) {
            if (!mastered_checked.insert(d.character).second) continue;
            const bool all = std::all_of(cat.mastery_kinds.begin(), cat.mastery_kinds.end(), [&](const std::string& kind) {
                return EarnedTier(profile, Catalogue::MasteryId(d.character, kind)) > 0;
            });
            if (!all || cat.mastery_kinds.empty()) continue;
            LocalLook l;
            l.id = "title:mas-" + d.character;
            l.title = true;
            l.text = cat.MasteryTitle(d.character);
            l.metal = Metal::Gold;
            l.from = l.text;
            out.push_back(std::move(l));
        } else if (!d.title.empty()) {
            LocalLook l;
            l.id = "title:" + d.id;
            l.title = true;
            l.text = d.title;
            l.metal = d.metal;
            l.from = d.name;
            out.push_back(std::move(l));
        }
    }
    return out;
}

std::vector<Near> NearOnes(const Catalogue& cat, const Profile& profile, const Live& live, double within, std::size_t most) {
    struct Scored {
        Near n;
        double share;
    };
    std::vector<Scored> found;
    for (const Def& d : cat.list) {
        if (!d.PcCounted() || d.count.empty()) continue;
        const Progress p = ProgressOf(cat, d, profile, live);
        if (p.done || p.next_goal <= 0) continue;
        const std::int64_t before = p.tier > 0 ? d.GoalAt(p.tier) : 0;
        const std::int64_t step = std::max<std::int64_t>(1, p.next_goal - before);
        const std::int64_t left = p.next_goal - p.count;
        if (left <= 0) continue;
        const double share = static_cast<double>(left) / static_cast<double>(step);
        if (share > within) continue;
        Near n;
        n.id = d.id;
        n.count = d.count;
        n.left = left;
        if (d.tab == Tab::Characters) {
            const CharacterName* ch = cat.FindCharacter(d.character);
            n.name = d.name + " - " + (ch ? (ch->short_name.empty() ? ch->name : ch->short_name) : d.character);
        } else {
            n.name = TierName(d, p.tier + 1);
        }
        found.push_back({std::move(n), share});
    }
    std::stable_sort(found.begin(), found.end(), [](const Scored& a, const Scored& b) { return a.share < b.share; });
    std::vector<Near> out;
    for (std::size_t i = 0; i < found.size() && i < most; ++i) out.push_back(std::move(found[i].n));
    return out;
}

std::string NearText(const Near& goal) {
    const std::string c = goal.count.substr(0, goal.count.find(':'));
    const bool one = goal.left == 1;
    std::string word;
    if (c == "kills" || c == "kills_as") word = one ? "KILL" : "KILLS";
    else if (c == "runs" || c == "runs_as") word = one ? "RUN" : "RUNS";
    else if (c == "arenas") word = one ? "ARENA" : "ARENAS";
    else if (c == "clean_arenas") word = one ? "CLEAN ARENA" : "CLEAN ARENAS";
    else if (c == "s_ratings") word = one ? "S RATING" : "S RATINGS";
    else if (c == "splus_as") word = one ? "S PLUS" : "S PLUS RATINGS";
    else if (c == "headshot_kills") word = one ? "HEADSHOT" : "HEADSHOTS";
    else if (c == "melee_kills") word = one ? "MELEE KILL" : "MELEE KILLS";
    else if (c == "explosive_kills") word = one ? "BLAST KILL" : "BLAST KILLS";
    else if (c == "bosses" || c == "bosses_as") word = one ? "BOSS" : "BOSSES";
    else if (c == "credits") word = "CREDITS";
    else if (c == "dailies") word = one ? "DAILY" : "DAILIES";
    else if (c == "style_runs") word = one ? "STYLE RUN" : "STYLE RUNS";
    else if (c == "online_arenas") word = one ? "ONLINE ARENA" : "ONLINE ARENAS";
    else if (c == "ascension") word = one ? "LEVEL" : "LEVELS";
    else if (c == "characters") word = one ? "CHARACTER" : "CHARACTERS";
    else if (c == "stops") word = one ? "STOP" : "STOPS";
    else if (c == "marathons_as") word = one ? "MARATHON" : "MARATHONS";
    else word = "MORE";
    return Commas(goal.left) + " " + word + " TO GO";
}

StringSet ArenaFeats(const ArenaFacts& f) {
    StringSet s;
    if (f.best_chain >= 30) s.insert("chain_30");
    if (f.best_blast >= 5) s.insert("grenade_5");
    if (f.kills > 0 && f.melee_kills >= f.kills) s.insert("melee_arena");
    if (f.boss && f.no_damage) s.insert("boss_no_hit");
    if (f.boss && f.knife_only) s.insert("boss_knife");
    if (f.par_seconds > 0.0 && f.seconds > 0.0 && f.seconds <= f.par_seconds * 0.5) s.insert("half_par");
    if (f.health_left > 0.0 && f.health_left < 0.05) s.insert("low_health_clear");
    if (f.online && f.splus && f.no_damage && f.partner_no_damage) s.insert("duo_perfect");
    if (f.online && f.kills == 0 && f.partner_kills > 0) s.insert("partner_all_kills");
    if (f.local_hour == 3) s.insert("night_shift");
    if (f.boss && !f.boss_key.empty() && !f.character.empty()) s.insert("boss_as:" + f.boss_key + ":" + f.character);
    return s;
}

StringSet RunFeats(const RunFacts& f) {
    StringSet s;
    if (f.completed && !f.style) {
        if (f.length == "short" && !f.hit) s.insert("flawless_short");
        if (f.length == "short" && f.handgun_only && f.kills > 0) s.insert("handgun_short");
        if (f.length == "long" && f.heals == 0) s.insert("no_heal_long");
        if (f.length == "marathon") s.insert("marathon");
        if (!f.bought) s.insert("no_shop");
        if (f.all_splus && f.arenas_cleared > 0) s.insert("all_splus");
        if (f.curses >= 3) s.insert("three_curses");
        if (f.naira_left == 0) s.insert("zero_naira");
    }
    if (f.length == "endless" && f.arenas_cleared >= 30) s.insert("endless_30");
    if (f.died && f.arenas_cleared == 0 && f.first_arena_seconds > 0.0 && f.first_arena_seconds <= 30.0) s.insert("quick_death");
    if (f.character == "excella" && f.stats_full) s.insert("excella_full");
    if (f.character == "rebecca" && f.heals >= 25) s.insert("rebecca_heals_25");
    if (f.character == "barry" && f.top_level >= 11) s.insert("barry_m29_10");
    return s;
}

void SeedFromPast(Profile& profile) {
    auto& counters = profile.achievements.counters;
    std::int64_t bosses = 0;
    for (const std::string& key : profile.stats.bosses_beaten)
        if (key.rfind("boss:", 0) == 0) ++bosses;
    std::int64_t dailies = 0;
    for (const DailyRecord& d : profile.daily)
        if (d.attempts > 0 || d.finished) ++dailies;
    if (bosses > counters["bosses"]) counters["bosses"] = bosses;
    if (dailies > counters["dailies"]) counters["dailies"] = dailies;
    for (const auto& [key, n] : std::map<std::string, std::int64_t>{{"bosses", 0}, {"dailies", 0}})
        if (counters[key] == n) counters.erase(key);
}

std::vector<Earned> MergeServer(const Catalogue& cat, Profile& profile, const std::vector<ServerEarned>& list) {
    std::vector<Earned> out;
    AchievementsRecord& rec = profile.achievements;
    for (const ServerEarned& s : list) {
        const Def* d = cat.Find(s.id);
        if (!d || d->PcCounted()) continue;
        const int times = std::max(1, s.times);
        auto it = rec.earned.find(d->id);
        const bool fresh = it == rec.earned.end();
        const int had_times = fresh ? 0 : std::max(1, it->second.times);
        if (!fresh && !(d->repeats && times > had_times)) continue;
        AchievementMark& mark = rec.earned[d->id];
        mark.tier = 1;
        mark.at = s.at;
        mark.times = d->repeats ? times : 0;
        rec.unseen.insert(d->id);
        Earned e;
        e.id = d->id;
        e.tier = 1;
        e.metal = d->metal;
        e.name = d->name;
        out.push_back(std::move(e));
    }
    return out;
}

bool TogglePin(const Catalogue& cat, Profile& profile, std::string_view id) {
    if (!cat.Find(id) || EarnedTier(profile, id) <= 0) return false;
    auto& pins = profile.achievements.pins;
    if (const auto it = std::find(pins.begin(), pins.end(), id); it != pins.end()) {
        pins.erase(it);
        return true;
    }
    pins.emplace_back(id);
    if (pins.size() > 3) pins.erase(pins.begin());
    return true;
}

ServerState ParseServerState(std::string_view state_body) {
    ServerState out;
    const json j = json::parse(state_body, nullptr, false);
    if (!j.is_object()) return out;
    const auto part = j.find("achievements");
    if (part == j.end() || !part->is_object()) return out;
    out.reached = true;
    const json& a = *part;
    if (const auto e = a.find("earned"); e != a.end() && e->is_array()) {
        for (const json& r : *e) {
            if (!r.is_object() || !r.contains("id") || !r["id"].is_string()) continue;
            ServerEarned s;
            s.id = r["id"].get<std::string>();
            if (r.contains("times") && r["times"].is_number_integer()) s.times = std::max(1, r["times"].get<int>());
            if (r.contains("at") && r["at"].is_string()) s.at = r["at"].get<std::string>();
            out.earned.push_back(std::move(s));
        }
    }
    if (const auto r = a.find("rarity"); r != a.end() && r->is_object()) {
        for (auto it = r->begin(); it != r->end(); ++it) {
            if (it.value().is_number()) out.rarity[it.key()] = std::clamp(it.value().get<double>(), 0.0, 1.0);
        }
    }
    if (const auto p = a.find("players"); p != a.end() && p->is_number_integer()) out.players = std::max(0, p->get<int>());
    if (const auto m = a.find("missions"); m != a.end() && m->is_array()) {
        for (const json& r : *m) {
            if (!r.is_object() || !r.contains("id") || !r["id"].is_string()) continue;
            ServerState::MissionProgress mp;
            mp.id = r["id"].get<std::string>();
            if (r.contains("progress") && r["progress"].is_number()) mp.progress = std::max<std::int64_t>(0, r["progress"].get<std::int64_t>());
            mp.done = r.contains("done") && r["done"].is_boolean() && r["done"].get<bool>();
            out.missions.push_back(std::move(mp));
        }
    }
    if (const auto p = a.find("points"); p != a.end() && p->is_number_integer()) out.points = p->get<std::int64_t>();
    return out;
}

std::string ClaimsJson(const Catalogue& cat, const Profile& profile) {
    json out = json::object();
    for (const Def& d : cat.list) {
        if (!d.PcCounted()) continue;
        const int tier = EarnedTier(profile, d.id);
        if (tier > 0) out[d.id] = tier;
    }
    return out.dump();
}

}  // namespace rm::achievements
