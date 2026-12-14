#include "rm/achievement_looks.h"

#include <algorithm>
#include <functional>
#include <set>

#include "rm/profile.h"

namespace rm::looks {
namespace {

using achievements::Catalogue;
using achievements::Def;
using achievements::Give;
using achievements::GiveKind;
using achievements::Metal;
using achievements::Tab;

// Item ids are [a-z0-9-], at most 32 (season.json's, the look's wire).
bool ItemIdText(std::string_view s) {
    if (s.empty() || s.size() > 32) return false;
    return std::all_of(s.begin(), s.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
}

std::string Caps(std::string s) {
    for (char& c : s)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    return s;
}

season::Kind SlotOfGive(GiveKind k) {
    switch (k) {
        case GiveKind::Title: return season::Kind::Title;
        case GiveKind::Plate:
        case GiveKind::Banner: return season::Kind::Plate;
        case GiveKind::Badge:
        case GiveKind::Emblem: return season::Kind::Badge;
        case GiveKind::Colour: return season::Kind::Colour;
    }
    return season::Kind::Title;
}

// CAREER's badge climbs: one item for each tier its metal starts at (I bronze, III silver, IV gold, V platinum).
bool Climbs(const Def& d, const Give& g) { return d.tab == Tab::Career && g.kind == GiveKind::Badge; }
std::vector<int> Steps(const Catalogue& cat, const Def& d, const Give& g) {
    std::vector<int> steps;
    for (int t = std::max(1, g.tier); t <= d.TierCount(); ++t)
        if (t == std::max(1, g.tier) || d.MetalAt(t, cat.tier_metals) != d.MetalAt(t - 1, cat.tier_metals)) steps.push_back(t);
    return steps;
}

std::string GiveId(const Def& d, const Give& g, int step) {
    if (d.tab == Tab::Characters) return std::string(kPrefix) + "mas-" + d.character + "-" + achievements::GiveKindName(g.kind);
    std::string id = std::string(kPrefix) + d.id + "-" + achievements::GiveKindName(g.kind);
    if (step > 0) id += "-" + std::to_string(step);
    return id;
}
std::string MasterId(std::string_view character) { return std::string(kPrefix) + "mas-" + std::string(character) + "-master"; }

// A look of an achievement: its def and give (none: a master title), the tier it comes at, its id and its metal.
struct Entry {
    const Def* def = nullptr;
    const Give* give = nullptr;
    std::string character;  // a master title's
    int tier = 1;
    std::string id;
    Metal metal = Metal::Gold;
};

void ForEach(const Catalogue& cat, const std::function<void(const Entry&)>& fn) {
    for (const Def& d : cat.list) {
        if (!d.PcCounted()) continue;
        for (const Give& g : d.gives) {
            if (Climbs(d, g)) {
                for (const int t : Steps(cat, d, g)) {
                    const Entry e{&d, &g, {}, t, GiveId(d, g, t), d.MetalAt(t, cat.tier_metals)};
                    if (ItemIdText(e.id)) fn(e);
                }
                continue;
            }
            const int tier = std::clamp(g.tier, 1, d.TierCount());
            const Entry e{&d, &g, {}, tier, GiveId(d, g, 0), d.tab == Tab::Career ? d.MetalAt(tier, cat.tier_metals) : d.metal};
            if (ItemIdText(e.id)) fn(e);
        }
    }
    if (cat.mastery_kinds.empty()) return;
    for (const achievements::CharacterName& ch : cat.characters) {
        Entry e;
        e.character = ch.id;
        e.id = MasterId(ch.id);
        e.metal = Metal::Gold;
        if (ItemIdText(e.id)) fn(e);
    }
}

std::string ShortName(const Catalogue& cat, std::string_view character) {
    const achievements::CharacterName* ch = cat.FindCharacter(character);
    if (ch == nullptr) return std::string(character);
    return ch->short_name.empty() ? ch->name : ch->short_name;
}

season::Item ToItem(const Catalogue& cat, const Entry& e) {
    season::Item it;
    it.id = e.id;
    it.season = 0;
    it.hidden = true;
    it.metal = MetalRank(e.metal);
    const bool platinum = e.metal == Metal::Platinum;
    if (e.give == nullptr) {  // a master title
        it.kind = season::Kind::Title;
        it.text = cat.MasteryTitle(e.character);
        it.name = it.text;
        it.achievement = "mas-" + e.character;
        it.about = "All five of " + ShortName(cat, e.character) + "'s masteries.";
        return it;
    }
    const Def& d = *e.def;
    const Give& g = *e.give;
    it.achievement = d.tab == Tab::Characters ? "mas-" + d.character : d.id;
    const std::string from = d.tab == Tab::Characters ? d.name + " as " + ShortName(cat, d.character) : achievements::TierName(d, e.tier);
    it.about = from + ": " + d.TextAt(e.tier);
    switch (g.kind) {
        case GiveKind::Title:
            it.kind = season::Kind::Title;
            it.text = g.text;
            it.name = g.text;
            break;
        case GiveKind::Plate:
            it.kind = season::Kind::Plate;
            it.name = g.name;
            it.style = g.style.empty() ? std::string("gradient") : g.style;
            it.colors = g.colors;
            it.line = g.line;
            it.shine = platinum;
            break;
        case GiveKind::Banner:
            it.kind = season::Kind::Plate;
            it.name = g.name;
            it.style = "gradient";
            it.colors = {0x1A120C, 0x3A2A1C, 0x1A120C};  // what a PC without the picture draws
            it.line = achievements::MetalLight(e.metal);
            it.picture = g.picture;
            it.shine = platinum;
            break;
        case GiveKind::Badge:
            it.kind = season::Kind::Badge;
            it.name = d.tab == Tab::Characters ? ShortName(cat, d.character) : d.name;
            it.icon = g.icon.empty() ? d.icon : g.icon;
            it.tint = achievements::MetalColour(e.metal);
            it.shine = platinum;
            break;
        case GiveKind::Emblem:
            it.kind = season::Kind::Badge;
            it.name = g.name.empty() ? (d.tab == Tab::Characters ? ShortName(cat, d.character) : d.name) : g.name;
            it.icon = g.icon.empty() ? (d.tab == Tab::Characters ? std::string("person") : d.icon) : g.icon;  // a PC without the picture
            it.tint = achievements::MetalColour(e.metal);
            it.picture = g.picture;
            it.shine = platinum;
            break;
        case GiveKind::Colour:
            it.kind = season::Kind::Colour;
            it.name = g.name;
            it.color = g.color;
            it.glow = g.glow;
            break;
    }
    return it;
}

int EarnedTier(const Profile& p, std::string_view id) {
    const auto it = p.achievements.earned.find(id);
    return it == p.achievements.earned.end() ? 0 : it->second.tier;
}

bool MasteredAll(const Catalogue& cat, const Profile& p, std::string_view character) {
    if (cat.mastery_kinds.empty()) return false;
    return std::all_of(cat.mastery_kinds.begin(), cat.mastery_kinds.end(),
                       [&](const std::string& kind) { return EarnedTier(p, Catalogue::MasteryId(character, kind)) > 0; });
}

// Whether the profile has `e` (a climbing badge: only its highest step earned).
bool Has(const Catalogue& cat, const Profile& p, const Entry& e) {
    if (e.give == nullptr) return MasteredAll(cat, p, e.character);
    const int tier = std::min(EarnedTier(p, e.def->id), e.def->TierCount());
    if (tier < e.tier) return false;
    if (!Climbs(*e.def, *e.give)) return true;
    int top = 0;
    for (const int t : Steps(cat, *e.def, *e.give))
        if (t <= tier) top = t;
    return top == e.tier;
}

std::optional<Entry> Find(const Catalogue& cat, std::string_view item) {
    std::optional<Entry> found;
    if (item.substr(0, 4) != kPrefix) return found;
    ForEach(cat, [&](const Entry& e) {
        if (!found && e.id == item) found = e;
    });
    return found;
}

season::Kind SlotOf(const Entry& e) { return e.give == nullptr ? season::Kind::Title : SlotOfGive(e.give->kind); }

const char* Word(GiveKind k) {
    switch (k) {
        case GiveKind::Title: return "TITLE";
        case GiveKind::Plate: return "PLATE";
        case GiveKind::Banner: return "BANNER";
        case GiveKind::Badge: return "BADGE";
        case GiveKind::Emblem: return "EMBLEM";
        case GiveKind::Colour: return "NAME COLOUR";
    }
    return "LOOK";
}

// "the title EXTERMINATOR", "the banner THE HORDE", "the grenade badge in silver", "the emblem M29".
std::string Phrase(const Def& d, const Give& g, Metal metal) {
    switch (g.kind) {
        case GiveKind::Title: return "the title " + Caps(g.text);
        case GiveKind::Plate: return "the plate " + Caps(g.name);
        case GiveKind::Banner: return "the banner " + Caps(g.name);
        case GiveKind::Badge: {
            const std::string icon = g.icon.empty() ? d.icon : g.icon;
            std::string words = icon;
            std::replace(words.begin(), words.end(), '_', ' ');
            return "the " + words + " badge in " + achievements::MetalName(metal);
        }
        case GiveKind::Emblem: return "the emblem " + Caps(g.name);
        case GiveKind::Colour: return "the name colour " + Caps(g.name);
    }
    return {};
}

std::string Join(const std::vector<std::string>& parts) {
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) out += i + 1 == parts.size() ? " and " : ", ";
        out += parts[i];
    }
    return out;
}

}  // namespace

int MetalRank(Metal m) { return static_cast<int>(m) + 1; }

bool IsLook(const Catalogue& cat, std::string_view item) { return Find(cat, item).has_value(); }

std::vector<season::Item> Items(const Catalogue& cat) {
    std::vector<season::Item> out;
    ForEach(cat, [&](const Entry& e) { out.push_back(ToItem(cat, e)); });
    return out;
}

void AddTo(season::Catalogue& season, const Catalogue& cat) {
    for (season::Item& it : Items(cat))
        if (season.Find(it.id) == nullptr) season.items.push_back(std::move(it));
}

std::vector<Owned> OwnedBy(const Catalogue& cat, const Profile& profile) {
    std::vector<Owned> out;
    ForEach(cat, [&](const Entry& e) {
        if (!Has(cat, profile, e)) return;
        Owned o;
        o.item = e.id;
        o.slot = SlotOf(e);
        if (e.give == nullptr) {
            o.from = cat.MasteryTitle(e.character);
            o.achievement = "mas-" + e.character;
        } else if (e.def->tab == Tab::Characters) {
            o.from = e.def->name + " as " + ShortName(cat, e.def->character);
            o.achievement = "mas-" + e.def->character;
        } else {
            o.from = achievements::TierName(*e.def, e.tier);
            o.achievement = e.def->id;
        }
        out.push_back(std::move(o));
    });
    return out;
}

std::vector<std::pair<std::string, int>> Needs(const Catalogue& cat, std::string_view item) {
    std::vector<std::pair<std::string, int>> out;
    const auto e = Find(cat, item);
    if (!e) return out;
    if (e->give == nullptr) {  // a master title: all five
        for (const std::string& kind : cat.mastery_kinds) out.emplace_back(Catalogue::MasteryId(e->character, kind), 1);
        return out;
    }
    out.emplace_back(e->def->id, e->tier);
    return out;
}

bool Owns(const Catalogue& cat, const Profile& profile, std::string_view item) {
    const auto e = Find(cat, item);
    return e && Has(cat, profile, *e);
}

std::string Current(const Catalogue& cat, const Profile& profile, std::string_view worn, bool everything) {
    if (worn.empty()) return {};
    std::string id(worn);
    // The looks of before (rm::achievements::LocalLook ids, 2026-12-10).
    if (id.rfind("title:mas-", 0) == 0) {
        id = MasterId(id.substr(10));
    } else if (id.rfind("title:", 0) == 0) {
        id = std::string(kPrefix) + id.substr(6) + "-title";
    } else if (id.rfind("badge:", 0) == 0) {
        const std::string rest = id.substr(6);
        const auto colon = rest.rfind(':');
        id = colon == std::string::npos ? std::string() : std::string(kPrefix) + rest.substr(0, colon) + "-badge-" + rest.substr(colon + 1);
    }
    const auto e = Find(cat, id);
    if (!e) return {};
    if (everything || Has(cat, profile, *e)) return id;
    // A CAREER badge worn in a metal of before: the one earned now.
    if (e->give != nullptr && Climbs(*e->def, *e->give)) {
        std::string now;
        ForEach(cat, [&](const Entry& other) {
            if (other.def == e->def && other.give == e->give && Has(cat, profile, other)) now = other.id;
        });
        return now;
    }
    return {};
}

std::string& Slot(AchievementsRecord& record, season::Kind slot) {
    switch (slot) {
        case season::Kind::Plate: return record.plate;
        case season::Kind::Badge: return record.badge;
        case season::Kind::Colour: return record.colour;
        default: return record.title;
    }
}

season::Look Worn(const Catalogue& cat, const Profile& profile, bool everything) {
    season::Look out;
    const AchievementsRecord& r = profile.achievements;
    const auto keep = [&](const std::string& worn, season::Kind slot) {
        std::string id = Current(cat, profile, worn, everything);
        const auto e = id.empty() ? std::nullopt : Find(cat, id);
        return e && SlotOf(*e) == slot ? id : std::string();
    };
    out.plate = keep(r.plate, season::Kind::Plate);
    out.title = keep(r.title, season::Kind::Title);
    out.badge = keep(r.badge, season::Kind::Badge);
    out.colour = keep(r.colour, season::Kind::Colour);
    return out;
}

season::Look Combined(season::Look server, const season::Look& pc) {
    if (!pc.plate.empty()) server.plate = pc.plate;
    if (!pc.title.empty()) server.title = pc.title;
    if (!pc.badge.empty()) server.badge = pc.badge;
    if (!pc.colour.empty()) server.colour = pc.colour;
    return server;
}

std::optional<season::Kind> Toggle(const Catalogue& cat, Profile& profile, std::string_view item, bool everything) {
    const auto e = Find(cat, item);
    if (!e || !(everything || Has(cat, profile, *e))) return std::nullopt;
    const season::Kind slot = SlotOf(*e);
    std::string& worn = Slot(profile.achievements, slot);
    if (Current(cat, profile, worn, everything) == item) worn.clear();
    else worn = std::string(item);
    return slot;
}

std::vector<std::string> TileLooks(const Catalogue& cat, const Profile& profile, std::string_view tile, bool everything) {
    // One a slot; within a slot the later wins, but a banner beats a plate and a master title the character's own.
    struct Pick {
        std::string id;
        int rank = -1;
    };
    Pick slots[4];
    const auto put = [&](const Entry& e) {
        const season::Kind slot = SlotOf(e);
        const int i = slot == season::Kind::Plate ? 0 : slot == season::Kind::Title ? 1 : slot == season::Kind::Badge ? 2 : 3;
        int rank = 1;
        if (e.give == nullptr || (e.give->kind == GiveKind::Banner)) rank = 2;
        if (rank >= slots[i].rank) slots[i] = {e.id, rank};
    };
    const bool character = tile.rfind("mas-", 0) == 0 && cat.FindCharacter(tile.substr(4)) != nullptr;
    const std::string who = character ? std::string(tile.substr(4)) : std::string();
    ForEach(cat, [&](const Entry& e) {
        const bool mine = character ? (e.give == nullptr ? e.character == who : e.def->tab == Tab::Characters && e.def->character == who)
                                    : e.give != nullptr && e.def->id == tile;
        if (!mine) return;
        if (everything) {
            // Developer mode: every look of it (a climbing badge in its last metal).
            if (e.give != nullptr && Climbs(*e.def, *e.give)) {
                const std::vector<int> steps = Steps(cat, *e.def, *e.give);
                if (steps.empty() || steps.back() != e.tier) return;
            }
            put(e);
        } else if (Has(cat, profile, e)) {
            put(e);
        }
    });
    std::vector<std::string> out;
    for (const Pick& p : slots)
        if (!p.id.empty()) out.push_back(p.id);
    return out;
}

bool TileWorn(const Catalogue& cat, const Profile& profile, std::string_view tile, bool everything) {
    const std::vector<std::string> ids = TileLooks(cat, profile, tile, everything);
    if (ids.empty()) return false;
    AchievementsRecord r = profile.achievements;
    for (const std::string& id : ids) {
        const auto e = Find(cat, id);
        if (!e || Current(cat, profile, Slot(r, SlotOf(*e)), everything) != id) return false;
    }
    return true;
}

bool ToggleTile(const Catalogue& cat, Profile& profile, std::string_view tile, bool everything) {
    const std::vector<std::string> ids = TileLooks(cat, profile, tile, everything);
    if (ids.empty()) return false;
    const bool off = TileWorn(cat, profile, tile, everything);
    for (const std::string& id : ids) {
        const auto e = Find(cat, id);
        if (!e) continue;
        Slot(profile.achievements, SlotOf(*e)) = off ? std::string() : id;
    }
    return !off;
}

std::string GivesText(const Catalogue& cat, const Def& def) {
    if (def.tab == Tab::Characters) return CharacterGivesText(cat, def.character);
    std::vector<std::string> parts;
    for (const Give& g : def.gives) {
        if (Climbs(def, g)) {
            std::string climb;
            const std::vector<int> steps = Steps(cat, def, g);
            for (std::size_t i = 1; i < steps.size(); ++i) {
                climb += (climb.empty() ? "" : ", ") + std::string(achievements::MetalName(def.MetalAt(steps[i], cat.tier_metals))) + " at " +
                         achievements::Roman(steps[i]);
            }
            std::string icon = g.icon.empty() ? def.icon : g.icon;
            std::replace(icon.begin(), icon.end(), '_', ' ');
            parts.push_back("its " + icon + " badge from tier " + achievements::Roman(std::max(1, g.tier)) + " (" +
                            std::string(achievements::MetalName(def.MetalAt(std::max(1, g.tier), cat.tier_metals))) +
                            (climb.empty() ? ")" : "; " + climb + ")"));
            continue;
        }
        const Metal m = def.tab == Tab::Career ? def.MetalAt(g.tier, cat.tier_metals) : def.metal;
        std::string p = Phrase(def, g, m);
        if (def.tab == Tab::Career) p += " at " + achievements::Roman(g.tier);
        parts.push_back(std::move(p));
    }
    if (parts.empty()) return {};
    return "Gives " + Join(parts) + ".";
}

std::string CharacterGivesText(const Catalogue& cat, std::string_view character) {
    std::string out;
    for (const std::string& kind : cat.mastery_kinds) {
        const Def* d = cat.Find(Catalogue::MasteryId(character, kind));
        if (d == nullptr || d->gives.empty()) continue;
        const Give& g = d->gives.front();
        std::string what;
        switch (g.kind) {
            case GiveKind::Emblem: what = "their bust as an icon"; break;
            case GiveKind::Plate: what = "the plate " + Caps(g.name); break;
            case GiveKind::Colour: what = "the name colour " + Caps(g.name); break;
            case GiveKind::Title: what = "the title " + Caps(g.text); break;
            case GiveKind::Banner: what = "their banner"; break;
            default: what = Phrase(*d, g, d->metal); break;
        }
        out += (out.empty() ? "" : " ") + d->name + ": " + what + ".";
    }
    if (!cat.mastery_kinds.empty()) out += (out.empty() ? "" : " ") + std::string("All five: the title ") + Caps(cat.MasteryTitle(character)) + ".";
    return out;
}

std::vector<GiveLine> GiveLines(const Catalogue& cat, const Def& def) {
    std::vector<GiveLine> out;
    for (const Give& g : def.gives) {
        GiveLine line;
        line.tier = def.tab == Tab::Career ? std::max(1, g.tier) : 1;
        line.climbs = Climbs(def, g);
        line.kind = Word(g.kind);
        switch (g.kind) {
            case GiveKind::Title: line.name = Caps(g.text); break;
            case GiveKind::Plate:
            case GiveKind::Banner:
            case GiveKind::Emblem:
            case GiveKind::Colour: line.name = Caps(g.name); break;
            case GiveKind::Badge: {
                std::string icon = g.icon.empty() ? def.icon : g.icon;
                std::replace(icon.begin(), icon.end(), '_', ' ');
                line.name = Caps(icon);
                break;
            }
        }
        // A character's mastery: their own piece (CharacterGivesText's words): their bust as an icon, their banner.
        if (def.tab == Tab::Characters) {
            if (g.kind == GiveKind::Emblem) {
                line.kind = "BUST ICON";
                line.name.clear();
            } else if (g.kind == GiveKind::Banner) {
                line.name.clear();
            }
        }
        out.push_back(std::move(line));
    }
    (void)cat;
    return out;
}

std::vector<std::string> NewLooks(const Catalogue& cat, const Profile& profile, const achievements::Earned& earned) {
    std::vector<std::string> out;
    const Def* d = cat.Find(earned.id);
    if (d == nullptr || !d->PcCounted()) return out;
    for (const Give& g : d->gives) {
        if (Climbs(*d, g)) {
            for (const int t : Steps(cat, *d, g)) {
                if (t <= earned.had || t > earned.tier) continue;
                out.push_back(t == Steps(cat, *d, g).front() ? "NEW BADGE: " + Caps(d->name)
                                                             : "BADGE NOW " + std::string(achievements::MetalLabel(d->MetalAt(t, cat.tier_metals))));
            }
            continue;
        }
        if (g.tier <= earned.had || g.tier > earned.tier) continue;
        const std::string name = g.kind == GiveKind::Title ? g.text
                                 : g.kind == GiveKind::Emblem && d->tab == Tab::Characters ? ShortName(cat, d->character)
                                 : g.kind == GiveKind::Badge ? d->name
                                                             : g.name;
        out.push_back("NEW " + std::string(Word(g.kind)) + ": " + Caps(name));
    }
    // A character's fifth: their master title too.
    if (d->tab == Tab::Characters && earned.had == 0 && MasteredAll(cat, profile, d->character))
        out.push_back("NEW TITLE: " + Caps(cat.MasteryTitle(d->character)));
    return out;
}

std::vector<std::vector<std::string>> NewLooks(const Catalogue& cat, const Profile& profile, const std::vector<achievements::Earned>& batch) {
    std::vector<std::vector<std::string>> out;
    out.reserve(batch.size());
    for (const achievements::Earned& e : batch) out.push_back(NewLooks(cat, profile, e));
    std::set<std::string> named;  // characters whose master title a later card names
    for (std::size_t i = batch.size(); i-- > 0;) {
        const Def* d = cat.Find(batch[i].id);
        if (d == nullptr || d->tab != Tab::Characters || out[i].empty()) continue;
        if (out[i].back() != "NEW TITLE: " + Caps(cat.MasteryTitle(d->character))) continue;  // NewLooks puts it last
        if (!named.insert(d->character).second) out[i].pop_back();
    }
    return out;
}

int Repeats(const Catalogue& cat, const Profile& profile, std::string_view item) {
    for (const Def& d : cat.list) {
        if (!d.repeats || std::find(d.items.begin(), d.items.end(), item) == d.items.end()) continue;
        const auto it = profile.achievements.earned.find(d.id);
        return it == profile.achievements.earned.end() ? 0 : it->second.times;
    }
    return 0;
}

std::vector<std::string> Unseen(const Catalogue& cat, const Profile& profile, const std::vector<std::string>& server_owned) {
    std::vector<std::string> out;
    const StringSet& seen = profile.achievements.looks_seen;
    for (const Owned& o : OwnedBy(cat, profile))
        if (!seen.count(o.item)) out.push_back(o.item);
    for (const std::string& s : server_owned)
        if (!seen.count(s) && std::find(out.begin(), out.end(), s) == out.end()) out.push_back(s);
    return out;
}

bool MarkSeen(Profile& profile, const std::vector<std::string>& items) {
    bool changed = false;
    for (const std::string& s : items) changed = profile.achievements.looks_seen.insert(s).second || changed;
    return changed;
}

}  // namespace rm::looks
