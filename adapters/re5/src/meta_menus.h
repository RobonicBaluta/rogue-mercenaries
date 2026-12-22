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
#include "rm/supply_gifts.h"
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
            // A gun supply perk lists each skin's gun (the Wesker Supply Perk workshop, 2026-12-09): "Wesker starts with an
            // S and W M500 and 6 magnum rounds. As STARS, a Lightning Hawk. As RE4, his Lightning Hawk made Epic."
            const std::string gifts = rm::SupplyGunShopText(content, perk);
            const std::string what = std::string(PerkSlotWord(slot)) + " for " + PerkFor(content, perk) + ".\n" +
                                     plain(gifts.empty() ? perk.description : gifts);
            price(item, perk.unlock_cost_credits, profile.unlocked_perks.count(perk.id) > 0, what + "\nYours: pick it on PERKS.", what);
            items.push_back(std::move(item));
        }
    }
    return items;
}

// ---- the Rogue soundtracks ----------------------------------------------------------------------------------------
// (the user, 2026-12-07: "Custom sountracks ... unlock them via store with credits"; on the workshop: "We will make albums
// ... once you buy the album you can select it"): the SHOP's MUSIC tab sells albums; the MUSIC screen (below) switches
// them on and plays their songs.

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
        help += mine ? "\nYours: switch it on or off on the MUSIC screen (View, or M)." : "\nOnce bought it comes on at once: it plays in the arenas,\nthe boss fights and the menus (the MUSIC screen: View, or M).";
        if (!mine && a.price > balance) help += "\nShort by " + rm::CreditsText(a.price - balance) + ".";
        item.help = std::move(help);
        items.push_back(std::move(item));
    }
    return items;
}

/// An album's songs (the MUSIC screen's Y), a row each (key "track/<album>/<track>"); `playing` the one the jukebox plays
/// (its key, "album:<album>/<track>"). `album` empty: every album owned.
inline std::vector<nativemenu::Item> JukeboxItems(const rm::music::Catalog& catalog, const rm::StringSet& owned, const std::string& playing,
                                                  const TextFn& plain = Same, const std::string& album = {}) {
    std::vector<nativemenu::Item> items;
    for (const rm::music::Album& a : catalog.albums) {
        if (owned.count(a.id) == 0 || (!album.empty() && a.id != album)) continue;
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

// ---- the MUSIC screen (the user's Music Menu answers, 2026-12-08; desk dedicated-button-in-menu-to-open-the-mus) -----
// "A grid of covers": the game's two tiles (MERCENARIES THEME, BATTLE THEMES) and every album, A switching each on or off
// ("One switch per album"); a locked album shows dark with its price, A buys it with Credits and it comes on at once; X
// plays a 20 s taste of each of its songs in turn; Y lists an owned album's songs (STATISTICS' jukebox moved here). The
// right panel shows the cursor's tile larger, its songs and where each one plays.

inline constexpr const char* kMusicTileKey = "music/";  // a tile's item key: "music/<tile id>"

/// B on the MUSIC screen or an album's songs (`index` -1: the game's cancel key or the mouse's right button): back to the
/// screen under it (the songs to MUSIC). The title menu closes its own screens, but over the SHOP between arenas the screens
/// ask the model (match_ui.cpp), and it had no answer for these two: B did nothing there and only View (M) left (a tester,
/// 2026-12-09, "Stuck at the Music section in the shop [after an arena]").
inline bool MusicBack(nativemenu::ScreenId id, int index) {
    return index < 0 && (id == nativemenu::ScreenId::Music || id == nativemenu::ScreenId::Jukebox);
}

/// Where a song plays with its tile on (`pools`: rm::music::PoolsForSelection with the tile on): MENU, SHOP, BATTLE, BOSS,
/// then the characters whose runs it joins and the maps it plays on (`others`: their names). A boss arena plays the boss songs of the tiles
/// on, else the battle songs (the Music Overlaps answer "with no boss songs, the battle songs play").
inline std::vector<std::string> SongPlaces(const rm::music::PlacePools& pools, const std::string& key, const std::vector<std::string>& others = {}) {
    const auto in = [&key](const std::vector<rm::music::SongGroup>& groups) {
        for (const rm::music::SongGroup& g : groups) {
            if (std::find(g.keys.begin(), g.keys.end(), key) != g.keys.end()) return true;
        }
        return false;
    };
    std::vector<std::string> out;
    if (in(pools.menu)) out.push_back("MENU");
    if (in(pools.shop)) out.push_back("SHOP");
    if (in(pools.arena)) out.push_back("BATTLE");
    if (in(pools.boss.empty() ? pools.boss_fallback : pools.boss)) out.push_back("BOSS");
    for (const std::string& o : others) out.push_back(Caps(o));
    return out;
}

struct MusicScreenParts {
    std::vector<nativemenu::Item> items;  // by tile: key "music/<id>"
    nativemenu::MusicShelf shelf;
};

/// The MUSIC screen's tiles: the game's (MERCENARIES REUNION only with Catalog::reunion), then the catalogue's albums. `on`: the tiles that play
/// (rm::music::EffectiveSelection); `balance`: the player's Credits; `tasting`: the taste the mod's player plays
/// ("@battle#2", "album:<album>/<track>"; empty none); `characterName`, `mapName`: a character's and a map's name by id.
inline MusicScreenParts MusicScreen(const rm::music::Catalog& catalog, const rm::StringSet& owned, const rm::music::Selection& on,
                                    std::int64_t balance, const std::string& tasting = {}, const TextFn& plain = Same,
                                    const TextFn& characterName = Same, const TextFn& mapName = Same) {
    using nativemenu::MusicShelf;
    MusicScreenParts out;
    int ownedTiles = 0, onTiles = 0;
    const auto add = [&](MusicShelf::Tile tile, const std::string& icon, const std::string& help) {
        nativemenu::Item item;
        item.key = kMusicTileKey + tile.id;
        item.label = tile.title;
        item.icon = icon;
        item.color = tile.argb;
        item.locked = tile.state == MusicShelf::State::Locked;
        item.detail = tile.state == MusicShelf::State::On ? "ON" : tile.state == MusicShelf::State::Off ? "OFF" : tile.price;
        item.help = help;
        if (tile.state != MusicShelf::State::Locked) ++ownedTiles;
        if (tile.state == MusicShelf::State::On) ++onTiles;
        out.items.push_back(std::move(item));
        out.shelf.tiles.push_back(std::move(tile));
    };
    const bool alone = on.size() == 1;

    // The game's tiles ("Two tiles of the game's"; the Reunion Music answers, 2026-12-22: MERCENARIES REUNION "its own tile, the
    // third of the game's", its three tracks "each in its place").
    struct GameTile {
        const char* id;
        const char* title;
        std::vector<MusicShelf::Song> songs;
        const char* about;
    };
    const GameTile game[] = {
        {rm::music::kThemeTile, "MERCENARIES THEME",
         {{"THE MERCENARIES", {"BATTLE", "BOSS"}, false}, {"THE GAME'S MENU MUSIC", {"MENU"}, false}},
         "The game's Mercenaries theme in the arenas and the boss\nfights."},
        {rm::music::kBattleTile, "BATTLE THEMES",
         {{"THE GAME'S BATTLE THEMES", {"BATTLE"}, false}, {"A BOSS'S CAMPAIGN TRACK", {"BOSS"}, false}, {"THE GAME'S MENU MUSIC", {"MENU"}, false}},
         "The game's battle themes in the arenas, a boss its\ncampaign track."},
        {rm::music::kReunionTile, "MERCENARIES REUNION",
         {{"THE MERCENARIES REUNION", {"BATTLE", "BOSS"}, false}, {"COLORS -REUNION MIX-", {"MENU"}, false},
          {"DREAMY LOOPS -REUNION MIX-", {"SHOP"}, false}},
         "The Mercenaries Reunion's theme in the arenas and the\nboss fights, its two mixes in the menus and the shops."},
    };
    for (const GameTile& g : game) {
        if (g.id == std::string_view(rm::music::kReunionTile) && !catalog.reunion) continue;
        MusicShelf::Tile t;
        t.id = g.id;
        t.title = g.title;
        t.by = "RESIDENT EVIL 5";
        t.argb = 0xFF8A2A1Cu;
        t.game = true;
        t.state = rm::music::IsOn(on, g.id) ? MusicShelf::State::On : MusicShelf::State::Off;
        t.last = t.state == MusicShelf::State::On && alone;
        t.tasting = tasting.rfind(std::string(g.id) + "#", 0) == 0;
        t.songs = g.songs;
        t.line = t.last ? "The only one on: switch another on first."
                 : t.state == MusicShelf::State::On ? "A: switch it off (from the next song)."
                                                    : "A: switch it on (from the next song).";
        add(std::move(t), "star", std::string(g.about) + "\nX: a taste of it.");
    }

    // The albums, the catalogue's order.
    std::string tastingAlbum, tastingTrack;
    if (tasting.rfind("album:", 0) == 0) rm::music::SplitTrackKey(tasting, tastingAlbum, tastingTrack);
    for (const rm::music::Album& a : catalog.albums) {
        MusicShelf::Tile t;
        t.id = a.id;
        t.title = Caps(plain(a.title));
        t.by = Caps(plain(a.composer));
        t.cover = AlbumIcon(a);
        t.argb = HexColour(a.color);
        const bool mine = owned.count(a.id) > 0;
        t.state = !mine ? MusicShelf::State::Locked : rm::music::IsOn(on, a.id) ? MusicShelf::State::On : MusicShelf::State::Off;
        t.price = Caps(rm::CreditsText(a.price));
        t.afford = a.price <= balance;
        t.last = t.state == MusicShelf::State::On && alone;
        t.tasting = tastingAlbum == a.id;
        // Where each song plays with this album on (as it plays now, or as it would once switched on or bought).
        rm::StringSet with = owned;
        with.insert(a.id);
        rm::music::Selection sel = on;
        if (!rm::music::IsOn(sel, a.id)) sel.push_back(a.id);
        const rm::music::PlacePools pools = rm::music::PoolsForSelection(rm::music::EffectiveSelection(sel, catalog, with), catalog, with);
        for (const rm::music::AlbumTrack& song : a.tracks) {
            std::vector<std::string> names;
            for (const std::string& c : song.characters) names.push_back(characterName(c));
            for (const std::string& m : song.maps) names.push_back(mapName(m));
            MusicShelf::Song row;
            row.title = Caps(plain(song.title));
            row.places = SongPlaces(pools, rm::music::TrackKey(a.id, song.id), names);
            row.playing = t.tasting && tastingTrack == song.id;
            t.songs.push_back(std::move(row));
        }
        std::string help = "An album" + (a.composer.empty() ? std::string() : " by " + plain(a.composer)) + ": " +
                           Count(static_cast<std::int64_t>(a.tracks.size()), "song", "songs") + ".";
        switch (t.state) {
            case MusicShelf::State::Locked:
                t.line = t.afford ? "A: buy it for " + rm::CreditsText(a.price) + "; it comes on at once."
                                  : "Short by " + rm::CreditsText(a.price - balance) + ".";
                help += "\nX: a taste of each song in turn.";
                break;
            case MusicShelf::State::On:
                t.line = t.last ? "The only one on: switch another on first." : "A: switch it off (from the next song).";
                help += "\nX: a taste of each song. Y: its songs, to play.";
                break;
            default:
                t.line = "A: switch it on (from the next song).";
                help += "\nX: a taste of each song. Y: its songs, to play.";
                break;
        }
        const std::string icon = t.cover;
        add(std::move(t), icon, help);
    }
    out.shelf.count = std::to_string(onTiles) + " OF " + std::to_string(ownedTiles) + " ON";
    return out;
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
/// it was completed; none: no last run) whose row (key "last_run") opens its results. Each row is also a tile: its big
/// number, the caption under it and its section (the user's quick pick, 2026-12-09: "Runs, kills, bosses and characters,
/// each in a section with big numbers").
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
    const auto tile = [&](const char* section, std::string number, std::string caption) {
        nativemenu::Item& item = items.back();
        item.tileSection = section;
        item.tileNumber = std::move(number);
        item.tileCaption = std::move(caption);
    };
    const auto word = [](std::int64_t n, const char* one, const char* many) { return std::string(n == 1 ? one : many); };
    add("earned", Caps(Count(s.credits_earned, "credit", "credits")) + " EARNED",
        "Every credit your runs have banked.\nYou have " + rm::CreditsText(profile.credits.balance()) + " to spend in the SHOP.", "credits");
    tile("RUNS", rm::score::FormatPoints(s.credits_earned), word(s.credits_earned, "CREDIT EARNED", "CREDITS EARNED"));
    add("runs", Caps(Count(s.runs_completed, "run", "runs")) + " COMPLETED",
        Count(s.runs_started, "run", "runs") + " started, " + Count(s.runs_failed, "run", "runs") + " ended early.", "trophy");
    tile("RUNS", rm::score::FormatPoints(s.runs_completed), word(s.runs_completed, "RUN COMPLETED", "RUNS COMPLETED"));
    add("best", "BEST RUN   " + Caps(Count(s.best_arena, "arena", "arenas")), "The most arenas cleared in one run.", "flag");
    tile("RUNS", rm::score::FormatPoints(s.best_arena), word(s.best_arena, "ARENA IN THE BEST RUN", "ARENAS IN THE BEST RUN"));
    add("kills", Caps(Count(s.total_kills, "kill", "kills")), "Enemies killed in all your runs.", "crosshair");
    tile("KILLS", rm::score::FormatPoints(s.total_kills), word(s.total_kills, "KILL", "KILLS"));
    add("ratings", Caps(Count(s.s_rank_arenas, "S rating", "S ratings")),
        Count(s.no_damage_arenas, "arena", "arenas") + " cleared without taking damage.", "medal");
    tile("KILLS", rm::score::FormatPoints(s.s_rank_arenas), word(s.s_rank_arenas, "S RATING", "S RATINGS"));
    const std::vector<std::string> bosses = BossesBeaten(content, profile);
    add("bosses", Caps(Count(static_cast<std::int64_t>(bosses.size()), "boss", "bosses")) + " BEATEN",
        bosses.empty() ? std::string("No boss beaten yet.") : Join(bosses) + ".", "skull");
    tile("BOSSES", std::to_string(bosses.size()), word(static_cast<std::int64_t>(bosses.size()), "BOSS BEATEN", "BOSSES BEATEN"));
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
        tile("CHARACTERS", rm::score::FormatPoints(mostRuns), word(mostRuns, "RUN", "RUNS") + " AS " + Caps(most->name));
    }
    if (profile.daily_best) {
        const rm::DailyRecord& d = *profile.daily_best;
        add("daily", "BEST DAILY   " + rm::score::FormatPoints(d.score) + " POINTS",
            rm::DailyLabel(d.date) + " as " + Who(content, d.character_id, d.skin_id) + ", " + std::to_string(d.arenas_cleared) +
                " of " + Count(d.arena_count, "arena", "arenas") + ".\n" +
                Count(static_cast<std::int64_t>(profile.daily.size()), "daily run", "daily runs") + " in your last " +
                std::to_string(content.economy().daily.keep_days) + " days.",
            "clock");
        tile("RECORDS", rm::score::FormatPoints(d.score), "BEST DAILY POINTS");
    }
    if (profile.style_best) {
        const rm::StyleRecord& r = *profile.style_best;
        const std::string rank = rm::score::MarkLetter(r.marks);
        add("style", "BEST STYLE RUN   " + rm::score::FormatPoints(r.points) + " POINTS",
            (rank.empty() ? std::string("No rank") : "Rank " + rank) + " as " + Who(content, r.character_id, r.skin_id) + ", " +
                std::to_string(r.stages_cleared) + " of " + Count(r.stage_count, "stage", "stages") + ".\n" +
                Count(profile.style_runs, "style run", "style runs") + " played.",
            "star");
        tile("RECORDS", rm::score::FormatPoints(r.points), "BEST STYLE POINTS");
    }
    if (last) {
        add("last_run", std::string("LAST RUN   ") + (*last ? "COMPLETE" : "OVER"), "The results of your last run. Press to see them.", "clock");
        tile("LAST RUN", *last ? "COMPLETE" : "OVER", "PRESS TO SEE ITS RESULTS");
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
    // The fan-made maps runs can have from the mods folder (economy.json fan_maps), a row a page.
    if (const auto& fans = content.economy().fan_maps; fans.enabled) {
        std::vector<std::string> told;
        for (const auto& map : fans.known) {
            if (std::find(told.begin(), told.end(), map.url) != told.end()) continue;
            told.push_back(map.url);
            std::vector<std::string> names;
            for (const auto& other : fans.known) {
                if (other.url == map.url) names.push_back(other.name);
            }
            add(map.mod_name, "FAN MAP", plain("by " + map.author + "\nArenas: " + Join(names) + "."), map.url, "flag");
        }
    }
    // The enemies of the player's own download of Project Bingo (economy.json project_bingo).
    if (const auto& bingo = content.economy().project_bingo; bingo.enabled && !bingo.mod_name.empty()) {
        add(bingo.mod_name, "ENEMY MOD",
            plain("by " + Join(bingo.credits.empty() ? std::vector<std::string>{bingo.author} : bingo.credits) + "\n" + bingo.cult.name + ", the " +
                  bingo.sisters.name + " and " + bingo.giant.name + "."),
            bingo.url, "skull");
    }
    for (const CreditLine& l : file.thanks) {
        add(l.what.empty() ? l.name : l.what, Caps(l.kind), l.what.empty() || l.name.empty() ? std::string() : "by " + plain(l.name), l.url,
            "star");
    }
    return items;
}

}  // namespace rmre5::metamenus
