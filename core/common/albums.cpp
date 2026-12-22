#include "rm/albums.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "rm/run_state.h"

namespace rm::music {
namespace {

bool PlaysFrom(std::string_view s, Plays& out) {
    if (s == "arena" || s == "battle") out = Plays::Arena;
    else if (s == "boss") out = Plays::Boss;
    else if (s == "menu") out = Plays::Menu;
    else if (s == "shop") out = Plays::Shop;
    else return false;
    return true;
}

double Seconds(const nlohmann::json& j, const char* key) {
    const auto it = j.find(key);
    return it != j.end() && it->is_number() ? it->get<double>() : -1.0;
}

std::string Text(const nlohmann::json& j, const char* key, std::string fallback = {}) {
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::move(fallback);
}

void Note(std::string* error, const std::string& why) {
    if (error == nullptr) return;
    if (!error->empty()) *error += "; ";
    *error += why;
}

std::uint32_t Le32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8 | static_cast<std::uint32_t>(p[2]) << 16 |
           static_cast<std::uint32_t>(p[3]) << 24;
}

std::uint64_t Le64(const std::uint8_t* p) { return static_cast<std::uint64_t>(Le32(p)) | static_cast<std::uint64_t>(Le32(p + 4)) << 32; }

// An Ogg page at `at` of `b`: its header's size and its body's, or false.
bool PageAt(const std::vector<std::uint8_t>& b, std::size_t at, std::size_t& header, std::size_t& body) {
    if (at + 27 > b.size() || std::memcmp(b.data() + at, "OggS", 4) != 0 || b[at + 4] != 0) return false;
    const std::size_t segments = b[at + 26];
    if (at + 27 + segments > b.size()) return false;
    header = 27 + segments;
    body = 0;
    for (std::size_t i = 0; i < segments; ++i) body += b[at + 27 + i];
    return true;
}

std::uint32_t Samples(double seconds) { return static_cast<std::uint32_t>(std::llround(seconds * 48000.0)); }

}  // namespace

bool AlbumTrack::MarkedFor(Plays p) const { return std::find(plays.begin(), plays.end(), p) != plays.end(); }

bool AlbumTrack::ForCharacter(std::string_view character_id) const {
    return !character_id.empty() && std::find(characters.begin(), characters.end(), character_id) != characters.end();
}

bool AlbumTrack::ForMap(std::string_view map_id) const {
    return !map_id.empty() && std::find(maps.begin(), maps.end(), map_id) != maps.end();
}

const AlbumTrack* Album::FindTrack(std::string_view track_id) const {
    for (const AlbumTrack& t : tracks) {
        if (t.id == track_id) return &t;
    }
    return nullptr;
}

const Album* Catalog::Find(std::string_view album_id) const {
    for (const Album& a : albums) {
        if (a.id == album_id) return &a;
    }
    return nullptr;
}

Catalog ParseCatalog(const nlohmann::json& json, std::string* error) {
    Catalog out;
    if (error != nullptr) error->clear();
    const auto list = json.find("albums");
    if (!json.is_object() || list == json.end() || !list->is_array()) {
        Note(error, "no \"albums\" list");
        return out;
    }
    for (const nlohmann::json& a : *list) {
        if (!a.is_object()) continue;
        Album album;
        album.id = Text(a, "id");
        if (album.id.empty() || album.id.find_first_of("/\\:") != std::string::npos || out.Find(album.id) != nullptr) {
            Note(error, "an album without a usable id");
            continue;
        }
        album.title = Text(a, "title", album.id);
        album.composer = Text(a, "composer");
        album.cover = Text(a, "cover");
        album.color = Text(a, "color", album.color);
        if (const auto p = a.find("price"); p != a.end() && p->is_number_integer()) album.price = std::max<std::int64_t>(0, p->get<std::int64_t>());
        if (const auto p = a.find("public"); p != a.end() && p->is_boolean()) album.public_release = p->get<bool>();
        if (const auto t = a.find("tracks"); t != a.end() && t->is_array()) {
            for (const nlohmann::json& tj : *t) {
                if (!tj.is_object()) continue;
                AlbumTrack track;
                track.id = Text(tj, "id");
                if (track.id.empty() || track.id.find_first_of("/\\:") != std::string::npos || album.FindTrack(track.id) != nullptr) {
                    Note(error, album.id + ": a track without a usable id");
                    continue;
                }
                track.title = Text(tj, "title", track.id);
                track.file = Text(tj, "file", track.id + ".sngw");
                track.source = Text(tj, "source");
                if (const auto p = tj.find("plays"); p != tj.end() && p->is_array()) {
                    for (const nlohmann::json& w : *p) {
                        Plays where{};
                        if (!w.is_string() || w.get<std::string>().empty()) continue;
                        const std::string place = w.get<std::string>();
                        if (PlaysFrom(place, where)) {
                            if (!track.MarkedFor(where)) track.plays.push_back(where);
                        } else if (place.rfind("character:", 0) == 0 && place.size() > 10) {
                            if (!track.ForCharacter(place.substr(10))) track.characters.push_back(place.substr(10));
                        } else if (place.rfind("map:", 0) == 0 && place.size() > 4) {
                            if (!track.ForMap(place.substr(4))) track.maps.push_back(place.substr(4));
                        } else if (std::find(track.later.begin(), track.later.end(), place) == track.later.end()) {
                            track.later.push_back(place);  // a place a later build plays
                        }
                    }
                }
                track.loop_start = Seconds(tj, "loop_start");
                track.loop_end = Seconds(tj, "loop_end");
                if (track.loop_start < 0.0 || track.loop_end <= track.loop_start) track.loop_start = track.loop_end = -1.0;
                album.tracks.push_back(std::move(track));
            }
        }
        if (album.tracks.empty()) {
            Note(error, album.id + ": no tracks");
            continue;
        }
        out.albums.push_back(std::move(album));
    }
    return out;
}

std::string TrackKey(std::string_view album_id, std::string_view track_id) {
    return "album:" + std::string(album_id) + "/" + std::string(track_id);
}

bool IsTrackKey(std::string_view key) { return key.rfind("album:", 0) == 0; }

bool SplitTrackKey(std::string_view key, std::string& album_id, std::string& track_id) {
    if (!IsTrackKey(key)) return false;
    key.remove_prefix(6);
    const std::size_t slash = key.find('/');
    if (slash == std::string_view::npos || slash == 0 || slash + 1 >= key.size()) return false;
    album_id = std::string(key.substr(0, slash));
    track_id = std::string(key.substr(slash + 1));
    return true;
}

std::vector<const AlbumTrack*> TracksFor(const Album& album, Plays where, bool fallback) {
    std::vector<const AlbumTrack*> out;
    for (const AlbumTrack& t : album.tracks) {
        if (t.MarkedFor(where)) out.push_back(&t);
    }
    if (out.empty() && fallback) {
        // Unmarked songs fill a place no song is marked for; one marked only for elsewhere (a shop or character song) only
        // comes in when nothing else would.
        for (const AlbumTrack& t : album.tracks) {
            if (t.Unmarked()) out.push_back(&t);
        }
        if (out.empty()) {
            // A song set for maps alone plays on those and nowhere else.
            for (const AlbumTrack& t : album.tracks) {
                if (t.maps.empty() || !t.plays.empty() || !t.characters.empty() || !t.later.empty()) out.push_back(&t);
            }
        }
    }
    return out;
}

Setting ParseSetting(std::string_view text, bool legacy_rotation) {
    Setting s;
    if (text.empty()) {
        s.choice = legacy_rotation ? Choice::BattleThemes : Choice::Mercenaries;
    } else if (text == "mercenaries") {
        s.choice = Choice::Mercenaries;
    } else if (text == "everything") {
        s.choice = Choice::Everything;
    } else if (text.rfind("album:", 0) == 0 && text.size() > 6) {
        s.choice = Choice::Album;
        s.album = std::string(text.substr(6));
    } else {
        s.choice = Choice::BattleThemes;
    }
    return s;
}

std::string SettingText(const Setting& s) {
    switch (s.choice) {
        case Choice::Mercenaries: return "mercenaries";
        case Choice::Album: return "album:" + s.album;
        case Choice::Everything: return "everything";
        default: return "battle";
    }
}

std::vector<Setting> SettingValues(const Catalog& catalog, const StringSet& owned) {
    std::vector<Setting> out = {Setting{Choice::Mercenaries, {}}, Setting{Choice::BattleThemes, {}}};
    bool any = false;
    for (const Album& a : catalog.albums) {
        if (owned.count(a.id) == 0) continue;
        out.push_back(Setting{Choice::Album, a.id});
        any = true;
    }
    if (any) out.push_back(Setting{Choice::Everything, {}});
    return out;
}

Setting NextSetting(const Setting& current, const Catalog& catalog, const StringSet& owned) {
    const std::vector<Setting> values = SettingValues(catalog, owned);
    const auto it = std::find(values.begin(), values.end(), current);
    if (it == values.end() || it + 1 == values.end()) return values.front();
    return *(it + 1);
}

Setting Effective(const Setting& s, const Catalog& catalog, const StringSet& owned) {
    if (s.choice == Choice::Album && (catalog.Find(s.album) == nullptr || owned.count(s.album) == 0)) return Setting{Choice::BattleThemes, {}};
    if (s.choice == Choice::Everything) {
        for (const Album& a : catalog.albums) {
            if (owned.count(a.id) > 0) return s;
        }
        return Setting{Choice::BattleThemes, {}};
    }
    return s;
}

Pools PoolsFor(const Setting& effective, const Catalog& catalog, const StringSet& owned, const std::vector<std::string>& characters) {
    Pools p;
    const auto keys = [](const Album& a, const std::vector<const AlbumTrack*>& tracks, std::vector<std::string>& into) {
        for (const AlbumTrack* t : tracks) {
            std::string key = TrackKey(a.id, t->id);
            if (std::find(into.begin(), into.end(), key) == into.end()) into.push_back(std::move(key));
        }
    };
    // The players' character songs, in the album's order (a song for both players once).
    const auto characterSongs = [&characters](const Album& a) {
        std::vector<const AlbumTrack*> out;
        for (const AlbumTrack& t : a.tracks) {
            if (std::any_of(characters.begin(), characters.end(), [&t](const std::string& c) { return t.ForCharacter(c); })) out.push_back(&t);
        }
        return out;
    };
    switch (effective.choice) {
        case Choice::Mercenaries:
            break;
        case Choice::BattleThemes:
            p.battle = true;
            p.boss_campaign = true;
            break;
        case Choice::Album: {
            const Album* a = catalog.Find(effective.album);
            if (a == nullptr || owned.count(a->id) == 0) {
                p.battle = true;
                p.boss_campaign = true;
                break;
            }
            p.theme = false;
            p.menu_game = false;
            keys(*a, TracksFor(*a, Plays::Arena, true), p.arena);
            const std::vector<const AlbumTrack*> boss = TracksFor(*a, Plays::Boss, false);
            keys(*a, boss.empty() ? TracksFor(*a, Plays::Arena, true) : boss, p.boss);
            keys(*a, characterSongs(*a), p.arena);
            keys(*a, TracksFor(*a, Plays::Menu, true), p.menu);
            keys(*a, TracksFor(*a, Plays::Shop, false), p.shop);
            break;
        }
        case Choice::Everything:
            p.battle = true;
            p.boss_campaign = true;
            for (const Album& a : catalog.albums) {
                if (owned.count(a.id) == 0) continue;
                keys(a, TracksFor(a, Plays::Arena, true), p.arena);
                keys(a, characterSongs(a), p.arena);
                keys(a, TracksFor(a, Plays::Boss, false), p.boss);
                keys(a, TracksFor(a, Plays::Menu, false), p.menu);
                keys(a, TracksFor(a, Plays::Shop, false), p.shop);
            }
            break;
    }
    return p;
}

std::string NextShopSong(const std::vector<std::string>& pool, std::string_view last, std::uint64_t random) {
    if (pool.empty()) return {};
    std::vector<const std::string*> others;
    for (const std::string& k : pool) {
        if (k != last) others.push_back(&k);
    }
    if (others.empty()) return pool.front();
    return *others[static_cast<std::size_t>(random % others.size())];
}

ShopSongPick ShopVisit(const ShopSongMemory& memory, const std::vector<std::string>& pool, std::string_view run, std::uint64_t random) {
    const bool listed = std::find(pool.begin(), pool.end(), memory.key) != pool.end();
    if (!memory.key.empty() && listed && memory.run == run) return ShopSongPick{memory.key, std::max(0.0, memory.position)};
    return ShopSongPick{NextShopSong(pool, memory.key, random), 0.0};
}

ShopSongPick ShopSongEnded(std::string_view ended, const std::vector<std::string>& pool, double loop_start, std::uint64_t random) {
    ShopSongPick next{NextShopSong(pool, ended, random), 0.0};
    if (!next.key.empty() && next.key == ended && loop_start > 0.0) next.from = loop_start;
    return next;
}

SafeZone SafeZoneOf(const RunState& s) {
    if (!s.active) return SafeZone::None;
    const bool merchantPick = !s.results.empty() && s.results.back().stop_id == "merchant";
    switch (s.phase) {
        case Phase::Shop: return SafeZone::Shop;
        case Phase::RouteSelection: return s.route_chosen ? SafeZone::Leaving : SafeZone::Map;
        case Phase::Stop: return s.stop_id == "merchant" ? SafeZone::Merchant : SafeZone::Stop;
        case Phase::RewardSelection:  // a stop's pick (no shop after it); an arena's rewards are the fight's own
            if (!s.stop_pick) return SafeZone::None;
            return merchantPick ? SafeZone::Merchant : SafeZone::Stop;
        default: return SafeZone::None;
    }
}

std::vector<std::string> MenuPool(const Pools& pools) {
    std::vector<std::string> out = pools.menu;
    if (pools.menu_game || out.empty()) out.emplace_back(kGameMenuMusic);
    return out;
}

// ---- the MUSIC screen ------------------------------------------------------------------------------------------------

namespace {
// The game's tiles, in the screen's order.
constexpr const char* kGameTiles[] = {kThemeTile, kBattleTile, kReunionTile};
// The ones an update added, switched on once (OfferNewTiles).
constexpr const char* kNewTiles[] = {kReunionTile};
}  // namespace

bool IsGameTile(std::string_view id) { return id == kThemeTile || id == kBattleTile || id == kReunionTile; }

bool IsGameSong(std::string_view key) { return key == kReunionMenuSong || key == kReunionShopSong; }

bool IsOn(const Selection& on, std::string_view id) { return std::find(on.begin(), on.end(), id) != on.end(); }

Selection SelectionFromSetting(const Setting& s, const Catalog& catalog, const StringSet& owned) {
    switch (s.choice) {
        case Choice::Mercenaries: return {kThemeTile, kReunionTile};
        case Choice::Album: return {s.album, kReunionTile};
        case Choice::Everything: {
            Selection out = {kThemeTile, kBattleTile, kReunionTile};
            for (const Album& a : catalog.albums) {
                if (owned.count(a.id) > 0) out.push_back(a.id);
            }
            return out;
        }
        default: return {kThemeTile, kBattleTile, kReunionTile};
    }
}

Selection EffectiveSelection(const Selection& on, const Catalog& catalog, const StringSet& owned) {
    Selection out;
    for (const char* tile : kGameTiles) {
        if (IsOn(on, tile) && (tile != std::string_view(kReunionTile) || catalog.reunion)) out.emplace_back(tile);
    }
    for (const Album& a : catalog.albums) {
        if (owned.count(a.id) > 0 && IsOn(on, a.id)) out.push_back(a.id);
    }
    if (out.empty()) out = {kThemeTile, kBattleTile};
    return out;
}

bool OfferNewTiles(Selection& on, bool saved, std::vector<std::string>& offered, const Catalog& catalog) {
    bool changed = false;
    for (const char* tile : kNewTiles) {
        if (std::find(offered.begin(), offered.end(), tile) != offered.end()) continue;
        if (tile == std::string_view(kReunionTile) && !catalog.reunion) continue;
        offered.emplace_back(tile);
        changed = true;
        if (saved && !IsOn(on, tile)) on.emplace_back(tile);
    }
    return changed;
}

bool Toggle(Selection& on, std::string_view id, const Catalog& catalog, const StringSet& owned) {
    if (!IsGameTile(id) && (catalog.Find(id) == nullptr || owned.count(id) == 0)) return false;
    if (id == kReunionTile && !catalog.reunion) return false;
    Selection now = EffectiveSelection(on, catalog, owned);
    if (IsOn(now, id)) {
        if (now.size() <= 1) return false;
        now.erase(std::remove(now.begin(), now.end(), id), now.end());
    } else {
        now.emplace_back(id);
        now = EffectiveSelection(now, catalog, owned);  // in the screen's order
    }
    on = std::move(now);
    return true;
}

Selection WithAlbum(const Selection& on, std::string_view album_id, const Catalog& catalog, const StringSet& owned) {
    Selection now = EffectiveSelection(on, catalog, owned);
    if (!IsOn(now, album_id)) now.emplace_back(album_id);
    return EffectiveSelection(now, catalog, owned);
}

Setting SettingForOlderBuilds(const Selection& effective) {
    const bool theme = IsOn(effective, kThemeTile), battle = IsOn(effective, kBattleTile);
    std::vector<std::string> albums;
    for (const std::string& id : effective) {
        if (!IsGameTile(id)) albums.push_back(id);
    }
    if (albums.empty()) return Setting{battle ? Choice::BattleThemes : Choice::Mercenaries, {}};
    if (albums.size() == 1 && !theme && !battle) return Setting{Choice::Album, albums.front()};
    return Setting{Choice::Everything, {}};
}

PlacePools PoolsForSelection(const Selection& effective, const Catalog& catalog, const StringSet& owned,
                             const std::vector<std::string>& characters, std::string_view map) {
    PlacePools p;
    std::vector<SongGroup> ownSongs;  // the map's, by album
    const auto keysOf = [](const Album& a, const std::vector<const AlbumTrack*>& tracks, std::vector<std::string> into = {}) {
        for (const AlbumTrack* t : tracks) {
            std::string key = TrackKey(a.id, t->id);
            if (std::find(into.begin(), into.end(), key) == into.end()) into.push_back(std::move(key));
        }
        return into;
    };
    // The players' character songs, in the album's order.
    const auto characterSongs = [&characters](const Album& a) {
        std::vector<const AlbumTrack*> out;
        for (const AlbumTrack& t : a.tracks) {
            if (std::any_of(characters.begin(), characters.end(), [&t](const std::string& c) { return t.ForCharacter(c); })) out.push_back(&t);
        }
        return out;
    };
    for (const char* tile : kGameTiles) {
        if (!IsOn(effective, tile)) continue;
        p.arena.push_back({tile, {}});
        p.boss.push_back({tile, {}});
        p.boss_fallback.push_back({tile, {}});
    }
    if (IsOn(effective, kThemeTile) || IsOn(effective, kBattleTile)) p.menu.push_back({kGameMenuGroup, {kGameMenuMusic}});
    if (IsOn(effective, kReunionTile)) {
        p.menu.push_back({kReunionTile, {kReunionMenuSong}});
        p.shop.push_back({kReunionTile, {kReunionShopSong}});
    }
    std::vector<SongGroup> menuFallback;
    for (const std::string& id : effective) {
        if (IsGameTile(id)) continue;
        const Album* a = catalog.Find(id);
        if (a == nullptr || owned.count(a->id) == 0) continue;
        const std::vector<std::string> battle = keysOf(*a, TracksFor(*a, Plays::Arena, true));
        p.boss_fallback.push_back({a->id, battle});
        p.arena.push_back({a->id, keysOf(*a, characterSongs(*a), battle)});
        if (const auto boss = TracksFor(*a, Plays::Boss, false); !boss.empty()) p.boss.push_back({a->id, keysOf(*a, boss)});
        if (const auto menu = TracksFor(*a, Plays::Menu, false); !menu.empty()) p.menu.push_back({a->id, keysOf(*a, menu)});
        menuFallback.push_back({a->id, keysOf(*a, TracksFor(*a, Plays::Menu, true))});
        if (const auto shop = TracksFor(*a, Plays::Shop, false); !shop.empty()) p.shop.push_back({a->id, keysOf(*a, shop)});
        std::vector<const AlbumTrack*> ofMap;
        for (const AlbumTrack& t : a->tracks) {
            if (t.ForMap(map)) ofMap.push_back(&t);
        }
        if (!ofMap.empty()) ownSongs.push_back({a->id, keysOf(*a, ofMap)});
    }
    if (!ownSongs.empty()) p.arena = p.boss = p.boss_fallback = ownSongs;
    if (p.boss.empty()) p.boss = p.boss_fallback;
    if (p.menu.empty()) p.menu = std::move(menuFallback);
    return p;
}

std::vector<std::string> GroupKeys(const std::vector<SongGroup>& groups) {
    std::vector<std::string> out;
    for (const SongGroup& g : groups) {
        for (const std::string& k : g.keys) {
            if (std::find(out.begin(), out.end(), k) == out.end()) out.push_back(k);
        }
    }
    return out;
}

GroupTurns::GroupTurns(std::uint64_t seed) : state_(seed != 0 ? seed : 0x5DEECE66Dull) {}

std::uint64_t GroupTurns::NextRandom() {
    // xorshift64*, as Rotation's
    state_ ^= state_ >> 12;
    state_ ^= state_ << 25;
    state_ ^= state_ >> 27;
    return state_ * 0x2545F4914F6CDD1Dull;
}

std::string GroupTurns::Next(const std::vector<SongGroup>& groups) {
    std::vector<const SongGroup*> live;
    for (const SongGroup& g : groups) {
        if (!g.keys.empty() && std::none_of(live.begin(), live.end(), [&g](const SongGroup* l) { return l->id == g.id; })) live.push_back(&g);
    }
    if (live.empty()) return {};
    std::sort(live.begin(), live.end(), [](const SongGroup* a, const SongGroup* b) { return a->id < b->id; });
    std::vector<const SongGroup*> choices = live;
    if (choices.size() > 1 && run_ >= 2) {
        choices.erase(std::remove_if(choices.begin(), choices.end(), [this](const SongGroup* g) { return g->id == last_; }), choices.end());
    }
    const SongGroup* g = choices[static_cast<std::size_t>(NextRandom() % choices.size())];
    if (g->id == last_) {
        ++run_;
    } else {
        last_ = g->id;
        run_ = 1;
    }
    auto it = std::find_if(rounds_.begin(), rounds_.end(), [g](const auto& r) { return r.first == g->id; });
    if (it == rounds_.end()) {
        rounds_.emplace_back(g->id, Rotation(NextRandom()));
        it = rounds_.end() - 1;
    }
    it->second.SetPool(g->keys);
    return it->second.Next();
}

std::string NextGroupedSong(const std::vector<SongGroup>& groups, std::string_view last, std::uint64_t random) {
    std::vector<const SongGroup*> live, fresh;
    for (const SongGroup& g : groups) {
        if (g.keys.empty()) continue;
        live.push_back(&g);
        if (std::any_of(g.keys.begin(), g.keys.end(), [last](const std::string& k) { return k != last; })) fresh.push_back(&g);
    }
    if (live.empty()) return {};
    if (fresh.empty()) return live.front()->keys.front();  // the lone song, again
    const SongGroup* g = fresh[static_cast<std::size_t>(random % fresh.size())];
    std::vector<const std::string*> songs;
    for (const std::string& k : g->keys) {
        if (k != last) songs.push_back(&k);
    }
    return *songs[static_cast<std::size_t>((random / fresh.size()) % songs.size())];
}

ShopSongPick GroupedVisit(const ShopSongMemory& memory, const std::vector<SongGroup>& groups, std::string_view run, std::uint64_t random) {
    const std::vector<std::string> pool = GroupKeys(groups);
    const bool listed = std::find(pool.begin(), pool.end(), memory.key) != pool.end();
    if (!memory.key.empty() && listed && memory.run == run) return ShopSongPick{memory.key, std::max(0.0, memory.position)};
    return ShopSongPick{NextGroupedSong(groups, memory.key, random), 0.0};
}

ShopSongPick GroupedSongEnded(std::string_view ended, const std::vector<SongGroup>& groups, double loop_start, std::uint64_t random) {
    ShopSongPick next{NextGroupedSong(groups, ended, random), 0.0};
    if (!next.key.empty() && next.key == ended && loop_start > 0.0) next.from = loop_start;
    return next;
}

double LoopedTurn(double from, double loop_start, double loop_end, double turn) {
    const double loop = loop_end - loop_start;
    if (loop < 1.0) return 0.0;
    // To the loop's first end (from its start when `from` is at or past it), then whole rounds.
    double played = from < loop_end ? loop_end - std::max(0.0, from) : loop;
    while (played < turn) played += loop;
    return played;
}

Envelope PlayEnvelope(double played, double fade_in, double limit, double fade_out, double stop_at, double stop_fade) {
    Envelope e;
    double level = 1.0, ending = 1.0;
    if (fade_in > 0.0 && played < fade_in) level = std::max(0.0, played) / fade_in;
    if (limit > 0.0) ending = std::min(ending, fade_out > 0.0 ? (limit - played) / fade_out : (played < limit ? 1.0 : 0.0));
    if (stop_at >= 0.0) ending = std::min(ending, stop_fade > 0.0 ? 1.0 - (played - stop_at) / stop_fade : 0.0);
    // Only the end's fades end a play; the fade-in starts it silent.
    e.done = ending <= 0.0;
    e.level = e.done ? 0.0f : static_cast<float>(std::clamp(std::min(level, ending), 0.0, 1.0));
    return e;
}

bool ProbeOgg(const std::vector<std::uint8_t>& head, const std::vector<std::uint8_t>& tail, OggInfo& out, std::string* error) {
    out = {};
    const auto fail = [&](const char* why) {
        if (error != nullptr) *error = why;
        return false;
    };
    // The first two packets (identification, comments), whole, from the pages of `head`.
    std::vector<std::vector<std::uint8_t>> packets(1);
    std::size_t at = 0;
    while (packets.size() <= 2 && at < head.size()) {
        std::size_t header = 0, body = 0;
        if (!PageAt(head, at, header, body)) return fail("not an Ogg file (or its headers run past the bytes read)");
        if (at + header + body > head.size()) return fail("its header pages run past the bytes read");
        std::size_t pos = at + header;
        for (std::size_t i = 0; i < head[at + 26] && packets.size() <= 2; ++i) {
            const std::size_t lace = head[at + 27 + i];
            packets.back().insert(packets.back().end(), head.begin() + static_cast<std::ptrdiff_t>(pos),
                                  head.begin() + static_cast<std::ptrdiff_t>(pos + lace));
            pos += lace;
            if (lace < 255) packets.emplace_back();
        }
        at += header + body;
    }
    if (packets.size() < 3) return fail("its header packets are not all there");
    const std::vector<std::uint8_t>& id = packets[0];
    if (id.size() < 30 || id[0] != 1 || std::memcmp(id.data() + 1, "vorbis", 6) != 0) return fail("not Ogg Vorbis");
    out.channels = id[11];
    out.rate = Le32(id.data() + 12);
    const std::vector<std::uint8_t>& c = packets[1];
    if (c.size() < 15 || c[0] != 3 || std::memcmp(c.data() + 1, "vorbis", 6) != 0) return fail("no Vorbis comment header");
    std::size_t p = 7;
    const auto room = [&](std::size_t n) { return p + n <= c.size(); };
    if (!room(4)) return fail("a broken comment header");
    const std::uint32_t vendor = Le32(c.data() + p);
    p += 4;
    if (!room(vendor + 4)) return fail("a broken comment header");
    p += vendor;
    const std::uint32_t count = Le32(c.data() + p);
    p += 4;
    for (std::uint32_t i = 0; i < count && room(4); ++i) {
        const std::uint32_t len = Le32(c.data() + p);
        p += 4;
        if (!room(len)) break;
        const std::string comment(reinterpret_cast<const char*>(c.data() + p), len);
        p += len;
        const std::size_t eq = comment.find('=');
        if (eq == std::string::npos) continue;
        std::string key = comment.substr(0, eq);
        for (char& ch : key) ch = static_cast<char>(ch >= 'a' && ch <= 'z' ? ch - 32 : ch);
        const std::string value = comment.substr(eq + 1);
        const auto number = [&](std::uint32_t& into) {
            char* end = nullptr;
            const unsigned long v = std::strtoul(value.c_str(), &end, 10);
            if (end != value.c_str()) into = static_cast<std::uint32_t>(v);
        };
        if (key == "LOOPSTART") number(out.loop_start);
        else if (key == "LOOPEND") number(out.loop_end);
        else if (key == "TITLE") out.title = value;
    }
    // The last page in `tail`: its granule position is the track's length in samples.
    for (std::size_t i = tail.size() >= 27 ? tail.size() - 27 : 0;; --i) {
        std::size_t header = 0, body = 0;
        if (PageAt(tail, i, header, body) && i + header + body <= tail.size()) {
            const std::uint64_t granule = Le64(tail.data() + i + 6);
            if (granule != ~std::uint64_t{0}) {
                out.samples = granule;
                break;
            }
        }
        if (i == 0) break;
    }
    if (out.samples == 0) return fail("no last page with a length");
    if (error != nullptr) error->clear();
    return true;
}

StreamEntry EntryFor(const OggInfo& info, std::uint32_t file_size, const AlbumTrack& track, std::string path) {
    StreamEntry e;
    e.path = std::move(path);
    e.size = file_size;
    e.length = static_cast<std::uint32_t>(std::min<std::uint64_t>(info.samples, 0xFFFFFFF0u));
    e.channels = static_cast<std::uint32_t>(info.channels);
    if (track.loop_start >= 0.0 && track.loop_end > track.loop_start) {
        e.loop_start = Samples(track.loop_start);
        e.loop_end = std::min(Samples(track.loop_end), e.length);
    } else if (info.loop_start != kNoLoop && info.loop_end != kNoLoop && info.loop_end > info.loop_start) {
        e.loop_start = info.loop_start;
        e.loop_end = std::min(info.loop_end, e.length);
    } else {
        e.loop_start = 0;
        e.loop_end = e.length;
    }
    if (e.loop_end <= e.loop_start) {
        e.loop_start = 0;
        e.loop_end = e.length;
    }
    return e;
}

}  // namespace rm::music
