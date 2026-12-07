#pragma once

// The Rogue menu's SHOP, STATISTICS and CREDITS (the user, 2026-12-02: "I need to separate statistics, credits where we
// will put modders who let us use their content and then shop where you can spend your credits"). The old CREDITS screen
// held the balance, the lifetime records, the last run and the guns sold for Credits. Now STATISTICS has the records and
// the last run; the SHOP everything Credits buy, a tab per kind (the guns, then the perks by slot); and CREDITS the people
// whose work is in the mod: its makers and those who let it include their work (configs/credits.json), the costume and
// weapon mods it supports (from the content), the libraries, the fonts and the game.

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "intermission_screens.h"
#include "native_menu.h"
#include "rm/albums.h"
#include "rm/characters.h"
#include "rm/content.h"
#include "rm/daily.h"
#include "rm/director.h"
#include "rm/economy.h"
#include "rm/perks.h"
#include "rm/profile.h"
#include "rm/rarity.h"
#include "rm/score.h"
#include "rm/weapons.h"

namespace rmre5::metamenus {

/// How a text is made ready for the game's menu font (mod.cpp's Plain spells out the glyphs it lacks); tests keep it.
using TextFn = std::function<std::string(const std::string&)>;
inline std::string Same(const std::string& s) { return s; }

inline std::string Caps(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

/// "1,080 kills", "1 kill".
inline std::string Count(std::int64_t n, std::string_view one, std::string_view many) {
    return rm::score::FormatPoints(n) + " " + std::string(n == 1 ? one : many);
}

/// "a, b and c".
inline std::string Join(const std::vector<std::string>& parts) {
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) out += i + 1 == parts.size() ? " and " : ", ";
        out += parts[i];
    }
    return out;
}

// ---- SHOP -----------------------------------------------------------------------------------------------------------

inline constexpr const char* kGunsTab = "GUNS";

/// A perk slot's tab and its word in a sentence.
inline const char* PerkTab(rm::PerkCategory c) {
    switch (c) {
        case rm::PerkCategory::Style: return "STYLE";
        case rm::PerkCategory::Supply: return "SUPPLY";
        case rm::PerkCategory::Support: return "SUPPORT";
        default: return "PERKS";
    }
}
inline const char* PerkSlotWord(rm::PerkCategory c) {
    switch (c) {
        case rm::PerkCategory::Style: return "A Style perk";
        case rm::PerkCategory::Supply: return "A Supply perk";
        case rm::PerkCategory::Support: return "A Support perk";
        default: return "A perk";
    }
}

/// Who a perk is for: "Josh", "Chris and Sheva", "everyone".
inline std::string PerkFor(const rm::Content& content, const rm::PerkDef& perk) {
    if (perk.characters.empty()) return "everyone";
    std::vector<std::string> names;
    for (const std::string& id : perk.characters) {
        const rm::CharacterDef* c = content.FindCharacter(id);
        names.push_back(c != nullptr ? c->name : id);
    }
    return Join(names);
}

/// The SHOP's rows: every gun and every perk sold for Credits, a tab each kind (GUNS, then STYLE, SUPPLY and SUPPORT, in
/// the content's order). A row's key is "weapon/<id>" or "perk/<id>"; one owned reads OWNED and has no price; one the
/// balance can't pay for is locked and its help says by how much.
inline std::vector<nativemenu::Item> ShopItems(const rm::Content& content, const rm::Profile& profile, const TextFn& plain = Same) {
    const std::int64_t balance = profile.credits.balance();
    std::vector<nativemenu::Item> items;
    const auto price = [&](nativemenu::Item& item, std::int64_t cost, bool owned, const std::string& yours, const std::string& sale) {
        item.price = owned ? -1 : cost;
        item.detail = owned ? "OWNED" : Caps(rm::CreditsText(cost));
        item.locked = owned || cost > balance;
        item.help = owned ? yours : sale;
        if (!owned && cost > balance) item.help += "\nShort by " + rm::CreditsText(cost - balance) + ".";
    };
    for (const rm::WeaponBaseDef& w : content.weapons()) {
        if (!w.enabled || w.unlock_cost_credits <= 0) continue;
        nativemenu::Item item;
        item.key = "weapon/" + w.id;
        item.label = Caps(plain(w.name));
        item.category = kGunsTab;
        item.icon = intermission::WeaponIconFor(w);
        if (w.game_item > 0) item.gameItem = static_cast<std::uint32_t>(w.game_item);
        price(item, w.unlock_cost_credits, profile.unlocked_weapons.count(w.id) > 0,
              "Yours: it comes in your runs' rewards and shops.", "Once bought, it comes in your runs' rewards and shops.");
        items.push_back(std::move(item));
    }
    for (const rm::PerkCategory slot : {rm::PerkCategory::Style, rm::PerkCategory::Supply, rm::PerkCategory::Support}) {
        for (const rm::PerkDef& perk : content.perks()) {
            if (!perk.enabled || perk.category != slot || perk.unlock_cost_credits <= 0) continue;
            nativemenu::Item item;
            item.key = "perk/" + perk.id;
            item.label = Caps(plain(perk.name));
            item.category = PerkTab(slot);
            item.icon = perk.icon;
            item.color = intermission::RarityColour(rm::RarityName(perk.rarity));
            const std::string what = std::string(PerkSlotWord(slot)) + " for " + PerkFor(content, perk) + ".\n" + plain(perk.description);
            price(item, perk.unlock_cost_credits, profile.unlocked_perks.count(perk.id) > 0, what + "\nYours: pick it on PERKS.", what);
            items.push_back(std::move(item));
        }
    }
    return items;
}

// ---- the Rogue soundtracks ----------------------------------------------------------------------------------------
// (the user, 2026-12-07: "Custom sountracks ... unlock them via store with credits"; on the workshop: "We will make albums
// ... once you buy the album you can select it"): the SHOP's MUSIC tab sells albums, STATISTICS' MUSIC page plays them.

inline constexpr const char* kMusicTab = "MUSIC";

/// An album's picture: its cover (icons' "music/<album>/<cover>", the .png left off), else a star.
inline std::string AlbumIcon(const rm::music::Album& a) {
    std::string cover = a.cover;
    if (cover.size() > 4 && cover.compare(cover.size() - 4, 4, ".png") == 0) cover.resize(cover.size() - 4);
    return cover.empty() ? std::string("star") : "music/" + a.id + "/" + cover;
}

/// "#C9A227" as 0xFFC9A227 (0: none).
inline std::uint32_t HexColour(const std::string& hex) {
    if (hex.size() != 7 || hex[0] != '#') return 0;
    std::uint32_t v = 0;
    for (std::size_t i = 1; i < 7; ++i) {
        const char c = hex[i];
        const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) return 0;
        v = v << 4 | static_cast<std::uint32_t>(d);
    }
    return 0xFF000000u | v;
}

/// The SHOP's MUSIC tab: an album a row (key "album/<id>"), its cover, its price or OWNED, its songs in its help; Y plays
/// a taste of each song in turn (`tasting`: the track key whose taste plays, "album:<album>/<track>", or empty).
inline std::vector<nativemenu::Item> AlbumShopItems(const rm::music::Catalog& catalog, const rm::StringSet& owned, std::int64_t balance,
                                                     const std::string& tasting = {}, const TextFn& plain = Same) {
    std::vector<nativemenu::Item> items;
    for (const rm::music::Album& a : catalog.albums) {
        nativemenu::Item item;
        item.key = "album/" + a.id;
        item.label = Caps(plain(a.title));
        item.category = kMusicTab;
        item.icon = AlbumIcon(a);
        item.color = HexColour(a.color);
        const bool mine = owned.count(a.id) > 0;
        item.price = mine ? -1 : a.price;
        item.detail = mine ? "OWNED" : Caps(rm::CreditsText(a.price));
        item.locked = mine || a.price > balance;
        std::vector<std::string> titles;
        std::string playing;
        for (const rm::music::AlbumTrack& t : a.tracks) {
            titles.push_back(plain(t.title));
            if (rm::music::TrackKey(a.id, t.id) == tasting) playing = plain(t.title);
        }
        std::string help = "An album" + (a.composer.empty() ? std::string() : " by " + plain(a.composer)) + ": " +
                           Count(static_cast<std::int64_t>(a.tracks.size()), "song", "songs") + ".\n" + Join(titles) + ".\n";
        help += playing.empty() ? std::string("Y: hear a taste of each song in turn.") : "Now playing: " + playing + ". Y: the next song.";
        help += mine ? "\nYours: pick it on MOD SETTINGS' MUSIC." : "\nOnce bought, pick it on MOD SETTINGS' MUSIC: it plays in\nthe arenas, the boss fights and the menus.";
        if (!mine && a.price > balance) help += "\nShort by " + rm::CreditsText(a.price - balance) + ".";
        item.help = std::move(help);
        items.push_back(std::move(item));
    }
    return items;
}

/// STATISTICS' MUSIC page: every song of the albums owned, a row each (key "track/<album>/<track>"); `playing` the one
/// the jukebox plays (its key, "album:<album>/<track>").
inline std::vector<nativemenu::Item> JukeboxItems(const rm::music::Catalog& catalog, const rm::StringSet& owned, const std::string& playing,
                                                  const TextFn& plain = Same) {
    std::vector<nativemenu::Item> items;
    for (const rm::music::Album& a : catalog.albums) {
        if (owned.count(a.id) == 0) continue;
        for (const rm::music::AlbumTrack& t : a.tracks) {
            nativemenu::Item item;
            item.key = "track/" + a.id + "/" + t.id;
            item.label = Caps(plain(t.title));
            item.icon = AlbumIcon(a);
            item.color = HexColour(a.color);
            const bool now = rm::music::TrackKey(a.id, t.id) == playing;
            item.detail = now ? "PLAYING" : Caps(plain(a.title));
            item.help = plain(t.title) + ", from " + plain(a.title) + (a.composer.empty() ? std::string() : " by " + plain(a.composer)) + ".\n" +
                        (now ? "Press to stop. The next song plays after it." : "Press to play it, start to end; the next song follows.");
            items.push_back(std::move(item));
        }
    }
    return items;
}

/// STATISTICS' row that opens the MUSIC page (key "music"); locked with no album owned.
inline nativemenu::Item JukeboxRow(const rm::music::Catalog& catalog, const rm::StringSet& owned) {
    std::int64_t songs = 0, albums = 0;
    for (const rm::music::Album& a : catalog.albums) {
        if (owned.count(a.id) == 0) continue;
        ++albums;
        songs += static_cast<std::int64_t>(a.tracks.size());
    }
    nativemenu::Item item;
    item.key = "music";
    item.label = "MUSIC";
    item.icon = "star";
    item.locked = songs == 0;
    item.detail = songs == 0 ? std::string() : Caps(Count(songs, "song", "songs"));
    item.help = songs == 0 ? std::string("Albums from the SHOP's MUSIC tab play here.")
                           : "Listen to your " + Count(albums, "album", "albums") + ", any song, start to end.";
    return item;
}

// ---- STATISTICS -----------------------------------------------------------------------------------------------------

/// "Sheva Alomar (BSAA)", or the character alone.
inline std::string Who(const rm::Content& content, const std::string& character_id, const std::string& skin_id) {
    const rm::CharacterDef* c = content.FindCharacter(character_id);
    if (c == nullptr) return character_id;
    for (const rm::SkinDef& s : c->skins) {
        if (s.id == skin_id && !s.name.empty()) return c->name + " (" + s.name + ")";
    }
    return c->name;
}

/// The bosses a profile has beaten ("boss:<class>"), by the names the maps give them, each once.
inline std::vector<std::string> BossesBeaten(const rm::Content& content, const rm::Profile& profile) {
    std::vector<std::string> names;
    for (const std::string& entry : profile.stats.bosses_beaten) {
        if (entry.rfind("boss:", 0) != 0) continue;
        const std::string cls = entry.substr(5);
        std::string name = cls;
        for (const rm::MapDef& m : content.maps()) {
            if (m.boss && m.boss->unit_class == cls) {
                name = m.boss->name;
                break;
            }
        }
        if (std::find(names.begin(), names.end(), name) == names.end()) names.push_back(name);
    }
    return names;
}

/// STATISTICS' rows: the lifetime records, the best daily and style runs once played, and the last run (`last`: whether
/// it was completed; none: no last run) whose row (key "last_run") opens its results.
inline std::vector<nativemenu::Item> StatisticsItems(const rm::Content& content, const rm::Profile& profile, std::optional<bool> last) {
    const rm::ProfileStats& s = profile.stats;
    std::vector<nativemenu::Item> items;
    const auto add = [&](std::string key, std::string label, std::string help, const char* icon) {
        nativemenu::Item item;
        item.key = std::move(key);
        item.label = std::move(label);
        item.help = std::move(help);
        item.icon = icon;
        items.push_back(std::move(item));
    };
    add("earned", Caps(Count(s.credits_earned, "credit", "credits")) + " EARNED",
        "Every credit your runs have banked.\nYou have " + rm::CreditsText(profile.credits.balance()) + " to spend in the SHOP.", "credits");
    add("runs", Caps(Count(s.runs_completed, "run", "runs")) + " COMPLETED",
        Count(s.runs_started, "run", "runs") + " started, " + Count(s.runs_failed, "run", "runs") + " ended early.", "trophy");
    add("best", "BEST RUN   " + Caps(Count(s.best_arena, "arena", "arenas")), "The most arenas cleared in one run.", "flag");
    add("kills", Caps(Count(s.total_kills, "kill", "kills")), "Enemies killed in all your runs.", "crosshair");
    add("ratings", Caps(Count(s.s_rank_arenas, "S rating", "S ratings")),
        Count(s.no_damage_arenas, "arena", "arenas") + " cleared without taking damage.", "medal");
    const std::vector<std::string> bosses = BossesBeaten(content, profile);
    add("bosses", Caps(Count(static_cast<std::int64_t>(bosses.size()), "boss", "bosses")) + " BEATEN",
        bosses.empty() ? std::string("No boss beaten yet.") : Join(bosses) + ".", "skull");
    // The character with the most completed runs (the first in the content's order on a tie).
    const rm::CharacterDef* most = nullptr;
    std::int64_t mostRuns = 0;
    for (const rm::CharacterDef& c : content.characters()) {
        const auto it = s.runs_completed_as.find(c.id);
        if (it != s.runs_completed_as.end() && it->second > mostRuns) {
            most = &c;
            mostRuns = it->second;
        }
    }
    if (most != nullptr) {
        add("favourite", "MOST RUNS   " + Caps(most->name), Count(mostRuns, "run", "runs") + " completed as " + most->name + ".", "person");
    }
    if (profile.daily_best) {
        const rm::DailyRecord& d = *profile.daily_best;
        add("daily", "BEST DAILY   " + rm::score::FormatPoints(d.score) + " POINTS",
            rm::DailyLabel(d.date) + " as " + Who(content, d.character_id, d.skin_id) + ", " + std::to_string(d.arenas_cleared) +
                " of " + Count(d.arena_count, "arena", "arenas") + ".\n" +
                Count(static_cast<std::int64_t>(profile.daily.size()), "daily run", "daily runs") + " in your last " +
                std::to_string(content.economy().daily.keep_days) + " days.",
            "clock");
    }
    if (profile.style_best) {
        const rm::StyleRecord& r = *profile.style_best;
        const std::string rank = rm::score::MarkLetter(r.marks);
        add("style", "BEST STYLE RUN   " + rm::score::FormatPoints(r.points) + " POINTS",
            (rank.empty() ? std::string("No rank") : "Rank " + rank) + " as " + Who(content, r.character_id, r.skin_id) + ", " +
                std::to_string(r.stages_cleared) + " of " + Count(r.stage_count, "stage", "stages") + ".\n" +
                Count(profile.style_runs, "style run", "style runs") + " played.",
            "star");
    }
    if (last) {
        add("last_run", std::string("LAST RUN   ") + (*last ? "COMPLETE" : "OVER"), "The results of your last run. Press to see them.", "clock");
    }
    return items;
}

// ---- CREDITS --------------------------------------------------------------------------------------------------------

/// A line of configs/credits.json: who, what of theirs, its kind ("library"), and a page.
struct CreditLine {
    std::string name, what, kind, url;
};
struct CreditsFile {
    std::vector<CreditLine> madeBy;          // the mod's makers, first
    std::vector<CreditLine> withPermission;  // the mod makers who let it include their work
    std::vector<CreditLine> thanks;          // everyone else whose work is in it
};

/// configs/credits.json read leniently: a missing or broken file, section or field is left out.
inline CreditsFile ParseCredits(const std::string& text) {
    CreditsFile file;
    const nlohmann::json j = nlohmann::json::parse(text, nullptr, false);
    if (!j.is_object()) return file;
    const auto field = [](const nlohmann::json& e, const char* key) {
        const auto it = e.find(key);
        return it != e.end() && it->is_string() ? it->get<std::string>() : std::string();
    };
    const auto section = [&](const char* key, std::vector<CreditLine>& out) {
        const auto it = j.find(key);
        if (it == j.end() || !it->is_array()) return;
        for (const nlohmann::json& e : *it) {
            if (!e.is_object()) continue;
            CreditLine line{field(e, "name"), field(e, "what"), field(e, "kind"), field(e, "url")};
            if (!line.name.empty() || !line.what.empty()) out.push_back(std::move(line));
        }
    };
    section("made_by", file.madeBy);
    section("with_permission", file.withPermission);
    section("thanks", file.thanks);
    return file;
}

/// A page CREDITS may open: a mod's page (a Nexus Mods page or a modding forum thread, as rm::AllowedModPage says) or a
/// library's on GitHub.
inline bool AllowedCreditsPage(std::string_view url) {
    return rm::AllowedModPage(url) || (url.rfind("https://github.com/", 0) == 0 && url.size() > 19);
}

/// The page a CREDITS row opens: its key "page/<n>/<url>"; empty for any other row.
inline std::string PageOf(const std::string& key) {
    if (key.rfind("page/", 0) != 0) return {};
    const std::size_t slash = key.find('/', 5);
    return slash == std::string::npos ? std::string() : key.substr(slash + 1);
}

/// CREDITS' rows: the makers (MADE BY), those who let the mod include their work (THEIR WORK INSIDE), each costume and
/// weapon mod the content supports once (what it dresses or arms, by whom), then the rest of the thanks. A row with a
/// page it may open has the key "page/<n>/<url>" (PageOf) and says so in its help; every other row "line/<n>" (n: its row).
inline std::vector<nativemenu::Item> CreditsItems(const rm::Content& content, const CreditsFile& file, const TextFn& plain = Same) {
    std::vector<nativemenu::Item> items;
    const auto add = [&](const std::string& label, const std::string& detail, std::string help, const std::string& url, const char* icon) {
        const bool page = !url.empty() && AllowedCreditsPage(url);
        std::string key = (page ? "page/" : "line/") + std::to_string(items.size()) + (page ? "/" + url : std::string());
        if (page) help += (help.empty() ? "" : "\n") + std::string("Press to open its page.");
        nativemenu::Item item;
        item.key = std::move(key);
        item.label = Caps(plain(label));
        item.detail = detail;
        item.help = std::move(help);
        item.icon = icon;
        items.push_back(std::move(item));
    };
    // Its makers: MADE BY, or what they made for it (MrPatriot's PORTRAITS, 2026-12-07).
    for (const CreditLine& l : file.madeBy) {
        add(l.name.empty() ? l.what : l.name, l.kind.empty() ? "MADE BY" : Caps(l.kind), plain(l.what), l.url, "star");
    }
    for (const CreditLine& l : file.withPermission) {
        add(l.name.empty() ? l.what : l.name, "THEIR WORK INSIDE",
            (l.what.empty() ? std::string() : plain(l.what) + "\n") + "In Rogue Mercenaries with their permission. Thank you.", l.url, "medal");
    }
    // The supported mods, a row a page in the content's order: the costumes (who wears what), then the guns.
    struct Mod {
        std::string name, author, url;
        bool weapon = false;
        std::vector<std::pair<std::string, std::vector<std::string>>> worn;  // a character, the skins it wears
        std::vector<std::string> guns;
    };
    std::vector<Mod> mods;
    const auto find = [&](const rm::SkinMod& m, bool weapon) -> Mod& {
        for (Mod& mod : mods) {
            if (mod.url == m.url && mod.name == m.name) return mod;
        }
        mods.push_back(Mod{m.name, m.author, m.url, weapon, {}, {}});
        return mods.back();
    };
    for (const rm::CharacterDef& c : content.characters()) {
        for (const rm::SkinDef& s : c.skins) {
            if (!s.mod) continue;
            Mod& mod = find(*s.mod, false);
            if (mod.worn.empty() || mod.worn.back().first != c.name) mod.worn.push_back({c.name, {}});
            mod.worn.back().second.push_back(s.name);
        }
    }
    for (const rm::NamedWeaponDef& n : content.named_weapons()) {
        if (n.mod && !n.custom) find(*n.mod, true).guns.push_back(n.name);
    }
    for (const Mod& mod : mods) {
        std::vector<std::string> parts;
        for (const auto& [who, skins] : mod.worn) parts.push_back(who + ": " + Join(skins));
        std::string help = mod.author.empty() ? std::string() : "by " + mod.author + "\n";
        help += mod.weapon ? "Guns: " + Join(mod.guns) + "." : Join(parts) + ".";
        add(mod.name, mod.weapon ? "WEAPON MOD" : "COSTUME MOD", plain(help), mod.url, mod.weapon ? "handgun" : "person");
    }
    for (const CreditLine& l : file.thanks) {
        add(l.what.empty() ? l.name : l.what, Caps(l.kind), l.what.empty() || l.name.empty() ? std::string() : "by " + plain(l.name), l.url,
            "star");
    }
    return items;
}

}  // namespace rmre5::metamenus
