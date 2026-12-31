// Rogue soundtracks (the user, 2026-12-07: albums bought in the SHOP, picked on MUSIC, playing in the arenas, the boss
// arenas and the menus): the catalogue, MUSIC's values, what plays where, and the converted streams' numbers.
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "rm/albums.h"
#include "rm/run_state.h"
#include "test_support.h"

using namespace rm::music;

namespace {

Catalog TwoAlbums() {
    const auto json = nlohmann::json::parse(R"({"albums": [
      {"id": "test", "title": "Test Album", "composer": "Chelas", "cover": "cover.png", "price": 150,
       "tracks": [{"id": "burst", "title": "Burst", "file": "burst.sngw"}, {"id": "area-1", "title": "Area 1"}]},
      {"id": "full", "title": "Full", "price": 300, "public": true,
       "tracks": [{"id": "menu", "plays": ["menu"]}, {"id": "boss", "plays": ["boss"], "loop_start": 2.0, "loop_end": 60.5},
                  {"id": "fight", "plays": ["arena"]}, {"id": "fight2", "plays": ["arena", "bogus", "arena"]}]},
      {"id": "", "tracks": [{"id": "x"}]},
      {"id": "empty", "tracks": []}
    ]})");
    std::string error;
    Catalog c = ParseCatalog(json, &error);
    CHECK_FALSE(error.empty());  // the album without an id and the empty one
    return c;
}

void Page(std::vector<std::uint8_t>& out, std::uint64_t granule, const std::vector<std::vector<std::uint8_t>>& packets) {
    std::vector<std::uint8_t> lacing, body;
    for (const auto& p : packets) {
        std::size_t left = p.size();
        do {
            const std::size_t s = left >= 255 ? 255 : left;
            lacing.push_back(static_cast<std::uint8_t>(s));
            left -= s;
            if (s < 255) break;
        } while (true);
        body.insert(body.end(), p.begin(), p.end());
    }
    const std::uint8_t head[] = {'O', 'g', 'g', 'S', 0, 0};
    out.insert(out.end(), head, head + 6);
    for (int i = 0; i < 8; ++i) out.push_back(static_cast<std::uint8_t>(granule >> (8 * i)));
    for (int i = 0; i < 12; ++i) out.push_back(0);  // serial, sequence, CRC (not checked)
    out.push_back(static_cast<std::uint8_t>(lacing.size()));
    out.insert(out.end(), lacing.begin(), lacing.end());
    out.insert(out.end(), body.begin(), body.end());
}

void Le32(std::vector<std::uint8_t>& b, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}

std::vector<std::uint8_t> Comments(const std::vector<std::string>& entries) {
    std::vector<std::uint8_t> c = {3, 'v', 'o', 'r', 'b', 'i', 's'};
    const std::string vendor = "Xiph.Org libVorbis I 20050304";
    Le32(c, static_cast<std::uint32_t>(vendor.size()));
    c.insert(c.end(), vendor.begin(), vendor.end());
    Le32(c, static_cast<std::uint32_t>(entries.size()));
    for (const std::string& e : entries) {
        Le32(c, static_cast<std::uint32_t>(e.size()));
        c.insert(c.end(), e.begin(), e.end());
    }
    c.push_back(1);
    return c;
}

std::vector<std::uint8_t> Ident(int channels, std::uint32_t rate) {
    std::vector<std::uint8_t> id = {1, 'v', 'o', 'r', 'b', 'i', 's', 0, 0, 0, 0, static_cast<std::uint8_t>(channels)};
    Le32(id, rate);
    id.resize(30, 0);
    return id;
}

}  // namespace

TEST_CASE("albums: the catalogue", "[music]") {
    const Catalog c = TwoAlbums();
    REQUIRE(c.albums.size() == 2);
    const Album* test = c.Find("test");
    REQUIRE(test != nullptr);
    CHECK(test->title == "Test Album");
    CHECK(test->composer == "Chelas");
    CHECK(test->price == 150);
    CHECK_FALSE(test->public_release);
    REQUIRE(test->tracks.size() == 2);
    CHECK(test->tracks[1].file == "area-1.sngw");  // a track without a file: "<id>.sngw"
    CHECK(test->tracks[1].title == "Area 1");
    CHECK(test->tracks[0].loop_start < 0.0);
    const Album* full = c.Find("full");
    REQUIRE(full != nullptr);
    CHECK(full->public_release);
    CHECK(full->FindTrack("boss")->loop_start == 2.0);
    CHECK(full->FindTrack("fight2")->plays == std::vector<Plays>{Plays::Arena});  // an unknown word skipped, no repeats
    CHECK(c.Find("empty") == nullptr);
}

TEST_CASE("albums: a track's key", "[music]") {
    const std::string key = TrackKey("test", "area-1");
    CHECK(key == "album:test/area-1");
    std::string album, track;
    REQUIRE(SplitTrackKey(key, album, track));
    CHECK(album == "test");
    CHECK(track == "area-1");
    CHECK_FALSE(SplitTrackKey("sound\\bgm\\oto\\bgm\\b_bgm\\b_bgm001", album, track));
    CHECK_FALSE(SplitTrackKey("album:test", album, track));
}

TEST_CASE("albums: MUSIC's values follow the albums owned", "[music]") {
    const Catalog c = TwoAlbums();
    rm::StringSet owned;
    auto values = SettingValues(c, owned);
    REQUIRE(values.size() == 2);  // MERCENARIES, BATTLE THEMES: no album, no EVERYTHING
    CHECK(NextSetting(values[1], c, owned) == values[0]);
    owned.insert("full");
    values = SettingValues(c, owned);
    REQUIRE(values.size() == 4);
    CHECK(values[2] == Setting{Choice::Album, "full"});
    CHECK(values[3].choice == Choice::Everything);
    owned.insert("test");
    values = SettingValues(c, owned);
    REQUIRE(values.size() == 5);
    CHECK(values[2].album == "test");  // the catalogue's order
    CHECK(NextSetting(Setting{Choice::BattleThemes, {}}, c, owned) == Setting{Choice::Album, "test"});
    CHECK(NextSetting(Setting{Choice::Everything, {}}, c, owned).choice == Choice::Mercenaries);
    CHECK(NextSetting(Setting{Choice::Album, "gone"}, c, owned).choice == Choice::Mercenaries);
}

TEST_CASE("albums: the setting's words and what it plays as", "[music]") {
    CHECK(ParseSetting("", true).choice == Choice::BattleThemes);  // older settings: music_rotation
    CHECK(ParseSetting("", false).choice == Choice::Mercenaries);
    CHECK(ParseSetting("album:test", true) == Setting{Choice::Album, "test"});
    CHECK(ParseSetting("everything", false).choice == Choice::Everything);
    CHECK(ParseSetting("nonsense", false).choice == Choice::BattleThemes);
    for (const Setting& s : {Setting{Choice::Mercenaries, {}}, Setting{Choice::BattleThemes, {}}, Setting{Choice::Album, "x"},
                             Setting{Choice::Everything, {}}}) {
        CHECK(ParseSetting(SettingText(s), false) == s);
    }
    const Catalog c = TwoAlbums();
    rm::StringSet owned;
    CHECK(Effective(Setting{Choice::Album, "test"}, c, owned).choice == Choice::BattleThemes);  // not owned
    CHECK(Effective(Setting{Choice::Everything, {}}, c, owned).choice == Choice::BattleThemes);
    owned.insert("test");
    CHECK(Effective(Setting{Choice::Album, "test"}, c, owned) == Setting{Choice::Album, "test"});
    CHECK(Effective(Setting{Choice::Album, "gone"}, c, owned).choice == Choice::BattleThemes);
}

TEST_CASE("albums: an album plays everywhere, its songs where they are marked", "[music]") {
    const Catalog c = TwoAlbums();
    const rm::StringSet owned = {"test", "full"};
    // The test album marks nothing: both songs play in the arenas, the boss arenas and the menus.
    Pools p = PoolsFor(Setting{Choice::Album, "test"}, c, owned);
    CHECK_FALSE(p.theme);
    CHECK_FALSE(p.battle);
    CHECK_FALSE(p.boss_campaign);
    CHECK_FALSE(p.menu_game);
    const std::vector<std::string> both = {"album:test/burst", "album:test/area-1"};
    CHECK(p.arena == both);
    CHECK(p.boss == both);
    CHECK(p.menu == both);
    // The full album: each place its own songs.
    p = PoolsFor(Setting{Choice::Album, "full"}, c, owned);
    CHECK(p.arena == std::vector<std::string>{"album:full/fight", "album:full/fight2"});
    CHECK(p.boss == std::vector<std::string>{"album:full/boss"});
    CHECK(p.menu == std::vector<std::string>{"album:full/menu"});
}

TEST_CASE("albums: MERCENARIES, BATTLE THEMES and EVERYTHING", "[music]") {
    const Catalog c = TwoAlbums();
    const rm::StringSet owned = {"test", "full"};
    Pools p = PoolsFor(Setting{Choice::Mercenaries, {}}, c, owned);
    CHECK(p.theme);
    CHECK_FALSE(p.battle);
    CHECK_FALSE(p.boss_campaign);  // as before: the theme, bosses too
    CHECK(p.arena.empty());
    CHECK(p.menu_game);
    p = PoolsFor(Setting{Choice::BattleThemes, {}}, c, owned);
    CHECK(p.theme);
    CHECK(p.battle);
    CHECK(p.boss_campaign);
    CHECK(p.arena.empty());
    p = PoolsFor(Setting{Choice::Everything, {}}, c, owned);
    CHECK(p.theme);
    CHECK(p.battle);
    CHECK(p.boss_campaign);
    CHECK(p.menu_game);
    // Every owned album's arena songs join the turns; bosses and menus only take songs marked for them.
    CHECK(p.arena == std::vector<std::string>{"album:test/burst", "album:test/area-1", "album:full/fight", "album:full/fight2"});
    CHECK(p.boss == std::vector<std::string>{"album:full/boss"});
    CHECK(p.menu == std::vector<std::string>{"album:full/menu"});
}

TEST_CASE("albums: a converted stream's numbers", "[music]") {
    std::vector<std::uint8_t> file;
    Page(file, 0, {Ident(2, 48000)});
    Page(file, 0, {Comments({"TITLE=Area 1", "LoopStart=96000", "LoopEnd=480000"}), std::vector<std::uint8_t>(600, 5)});
    Page(file, 240000, {std::vector<std::uint8_t>(300, 7)});
    Page(file, 7227351, {std::vector<std::uint8_t>(100, 7)});
    OggInfo info;
    std::string error;
    REQUIRE(ProbeOgg(file, file, info, &error));
    INFO(error);
    CHECK(info.channels == 2);
    CHECK(info.rate == 48000);
    CHECK(info.samples == 7227351);
    CHECK(info.title == "Area 1");
    CHECK(info.loop_start == 96000);
    CHECK(info.loop_end == 480000);
    // Only the file's last bytes for its length.
    const std::vector<std::uint8_t> tail(file.end() - 200, file.end());
    REQUIRE(ProbeOgg(file, tail, info, &error));
    CHECK(info.samples == 7227351);

    AlbumTrack track;
    StreamEntry e = EntryFor(info, 2740326, track, "album:test/area-1");
    CHECK(e.size == 2740326);
    CHECK(e.length == 7227351);
    CHECK(e.channels == 2);
    CHECK(e.loop_start == 96000);  // the file's comments
    CHECK(e.loop_end == 480000);
    track.loop_start = 1.5;
    track.loop_end = 9999.0;  // past the end: the end
    e = EntryFor(info, 2740326, track, "x");
    CHECK(e.loop_start == 72000);
    CHECK(e.loop_end == 7227351);
    info.loop_start = info.loop_end = kNoLoop;
    e = EntryFor(info, 1, AlbumTrack{}, "x");
    CHECK(e.loop_start == 0);  // no points anywhere: the whole track
    CHECK(e.loop_end == 7227351);
    CHECK(e.Loops());

    // Not Ogg, not Vorbis, headers cut short.
    std::vector<std::uint8_t> junk(64, 1);
    CHECK_FALSE(ProbeOgg(junk, junk, info, &error));
    std::vector<std::uint8_t> cut(file.begin(), file.begin() + 40);
    CHECK_FALSE(ProbeOgg(cut, file, info, &error));
}

TEST_CASE("albums: a shop or a character song stays out of the arenas, the bosses and the menus", "[music]") {
    // The user, 2026-12-07: "how can I select what song is supposed to be menu or shop or boss we also want for the future
    // posibility to add character songs". Their album folder's subfolders say it (scripts/music_pack.py); a shop song plays
    // in the shops only (the Shop Songs answers, 2026-12-07), a character song only in its character's runs.
    const auto json = nlohmann::json::parse(R"({"albums": [
      {"id": "mix", "tracks": [{"id": "any"}, {"id": "shop", "plays": ["shop"]}, {"id": "wesker", "plays": ["character:wesker"]},
                               {"id": "both", "plays": ["menu", "shop", "shop"]}]},
      {"id": "shops", "tracks": [{"id": "only", "plays": ["shop"]}]}
    ]})");
    const Catalog c = ParseCatalog(json);
    const Album* mix = c.Find("mix");
    REQUIRE(mix != nullptr);
    CHECK(mix->FindTrack("any")->Unmarked());
    CHECK_FALSE(mix->FindTrack("shop")->Unmarked());
    CHECK(mix->FindTrack("shop")->plays == std::vector<Plays>{Plays::Shop});
    CHECK(mix->FindTrack("shop")->later.empty());
    CHECK(mix->FindTrack("wesker")->characters == std::vector<std::string>{"wesker"});
    CHECK(mix->FindTrack("wesker")->later.empty());
    CHECK(mix->FindTrack("wesker")->ForCharacter("wesker"));
    CHECK_FALSE(mix->FindTrack("wesker")->ForCharacter("sheva"));
    CHECK_FALSE(mix->FindTrack("wesker")->Unmarked());
    CHECK(mix->FindTrack("both")->plays == std::vector<Plays>{Plays::Menu, Plays::Shop});  // no repeats
    CHECK(mix->FindTrack("both")->later.empty());
    const rm::StringSet owned = {"mix", "shops"};
    Pools p = PoolsFor(Setting{Choice::Album, "mix"}, c, owned);
    CHECK(p.arena == std::vector<std::string>{"album:mix/any"});
    CHECK(p.boss == std::vector<std::string>{"album:mix/any"});
    CHECK(p.menu == std::vector<std::string>{"album:mix/both"});
    CHECK(p.shop == std::vector<std::string>{"album:mix/shop", "album:mix/both"});  // "a song in shop/ and arena/ plays in both"
    // An album of shop songs alone still plays them (nothing else would), as an album marked only for elsewhere does.
    p = PoolsFor(Setting{Choice::Album, "shops"}, c, owned);
    CHECK(p.arena == std::vector<std::string>{"album:shops/only"});
    CHECK(p.shop == std::vector<std::string>{"album:shops/only"});
}

TEST_CASE("albums: a character's songs join the battle songs in their runs", "[music]") {
    // The user's Music Overlaps answers (2026-12-07): "Joins the battle songs" ("Their songs join the battle songs' turns
    // when you play them ... Bosses keep the boss songs and the menus keep the menu songs"), "Per character" (every costume
    // of theirs), split screen "Take turns" (both players' songs in the turns), online: this PC's own player's.
    const auto json = nlohmann::json::parse(R"({"albums": [
      {"id": "a", "tracks": [{"id": "fight", "plays": ["battle"]}, {"id": "boss", "plays": ["boss"]}, {"id": "menu", "plays": ["menu"]},
                             {"id": "wesker", "plays": ["character:wesker"]}, {"id": "sheva", "plays": ["character:sheva", "menu"]},
                             {"id": "both", "plays": ["character:wesker", "character:sheva"]}]},
      {"id": "b", "tracks": [{"id": "any"}, {"id": "jill", "plays": ["character:jill"]}]}
    ]})");
    const Catalog c = ParseCatalog(json);
    const rm::StringSet owned = {"a", "b"};
    const Album* a = c.Find("a");
    REQUIRE(a != nullptr);
    CHECK(a->FindTrack("fight")->plays == std::vector<Plays>{Plays::Arena});  // BATTLE is the arenas
    // Nobody's songs: the battle songs alone.
    Pools p = PoolsFor(Setting{Choice::Album, "a"}, c, owned);
    CHECK(p.arena == std::vector<std::string>{"album:a/fight"});
    // Playing Wesker: his songs join the turns; the bosses and the menus keep theirs.
    p = PoolsFor(Setting{Choice::Album, "a"}, c, owned, {"wesker"});
    CHECK(p.arena == std::vector<std::string>{"album:a/fight", "album:a/wesker", "album:a/both"});
    CHECK(p.boss == std::vector<std::string>{"album:a/boss"});
    CHECK(p.menu == std::vector<std::string>{"album:a/menu", "album:a/sheva"});
    // Split screen, Wesker and Sheva: both players' songs take turns, a song for both of them once.
    p = PoolsFor(Setting{Choice::Album, "a"}, c, owned, {"wesker", "sheva"});
    CHECK(p.arena == std::vector<std::string>{"album:a/fight", "album:a/wesker", "album:a/sheva", "album:a/both"});
    // Another character's song stays out.
    CHECK(PoolsFor(Setting{Choice::Album, "b"}, c, owned, {"wesker"}).arena == std::vector<std::string>{"album:b/any"});
    // EVERYTHING: every owned album's songs for the players join the battle themes' turns.
    p = PoolsFor(Setting{Choice::Everything, {}}, c, owned, {"jill", "sheva"});
    CHECK(p.battle);
    CHECK(p.arena == std::vector<std::string>{"album:a/fight", "album:a/sheva", "album:a/both", "album:b/any", "album:b/jill"});
    CHECK(p.boss == std::vector<std::string>{"album:a/boss"});
    // MERCENARIES and BATTLE THEMES play no album, so no character song either.
    CHECK(PoolsFor(Setting{Choice::BattleThemes, {}}, c, owned, {"wesker"}).arena.empty());
    CHECK(PoolsFor(Setting{Choice::Mercenaries, {}}, c, owned, {"wesker"}).arena.empty());
}

TEST_CASE("albums: with no boss songs a boss arena plays the battle songs", "[music]") {
    // The user's Music Overlaps answer (2026-12-07), "Every boss alike": "BOSS is one place. Every boss arena plays a boss
    // song, taking turns; with no boss songs, the battle songs play."
    const auto json = nlohmann::json::parse(R"({"albums": [
      {"id": "a", "tracks": [{"id": "fight", "plays": ["arena"]}, {"id": "menu", "plays": ["menu"]}, {"id": "wesker", "plays": ["character:wesker"]}]}
    ]})");
    const Catalog c = ParseCatalog(json);
    const Pools p = PoolsFor(Setting{Choice::Album, "a"}, c, {"a"}, {"wesker"});
    CHECK(p.boss == std::vector<std::string>{"album:a/fight"});  // not the menu song, nor Wesker's
}

TEST_CASE("albums: the menus' turns", "[music]") {
    // The user's Music Overlaps answer (2026-12-07): "One menu song throughout". An album: its menu songs only; EVERYTHING:
    // the game's own menu music among the albums' menu songs; MERCENARIES and BATTLE THEMES: the game's own alone.
    const Catalog c = TwoAlbums();
    const rm::StringSet owned = {"test", "full"};
    CHECK(MenuPool(PoolsFor(Setting{Choice::Album, "full"}, c, owned)) == std::vector<std::string>{"album:full/menu"});
    CHECK(MenuPool(PoolsFor(Setting{Choice::Album, "test"}, c, owned)) == std::vector<std::string>{"album:test/burst", "album:test/area-1"});
    CHECK(MenuPool(PoolsFor(Setting{Choice::Everything, {}}, c, owned)) == std::vector<std::string>{"album:full/menu", kGameMenuMusic});
    CHECK(MenuPool(PoolsFor(Setting{Choice::Mercenaries, {}}, c, owned)) == std::vector<std::string>{kGameMenuMusic});
    CHECK(MenuPool(PoolsFor(Setting{Choice::BattleThemes, {}}, c, owned)) == std::vector<std::string>{kGameMenuMusic});
    // One stretch of menus: its song where it was left; the next stretch (after a run): the next song from the top.
    const std::vector<std::string> pool = {"album:full/menu", "album:test/burst"};
    ShopSongPick pick = ShopVisit(ShopSongMemory{"menus:0", "album:full/menu", 42.0}, pool, "menus:0", 1);
    CHECK(pick.key == "album:full/menu");
    CHECK(pick.from == 42.0);
    pick = ShopVisit(ShopSongMemory{"menus:0", "album:full/menu", 42.0}, pool, "menus:1", 1);
    CHECK(pick.key == "album:test/burst");
    CHECK(pick.from == 0.0);
}

TEST_CASE("albums: the player's fade-in is not a song's end", "[music]") {
    // The 20:42 log of 2026-12-07: a play's 0.15 s fade-in made its first frame silent and the player took that for the
    // song's end, so the shop song started 152 times and the jukebox and the SHOP's taste never made a sound.
    Envelope e = PlayEnvelope(0.0, 0.15, 0.0, 0.6, -1.0, 0.25);
    CHECK_FALSE(e.done);
    CHECK(e.level == 0.0f);
    e = PlayEnvelope(0.075, 0.15, 0.0, 0.6, -1.0, 0.25);
    CHECK_FALSE(e.done);
    CHECK(e.level == Catch::Approx(0.5f));
    CHECK(PlayEnvelope(30.0, 0.15, 0.0, 0.6, -1.0, 0.25).level == 1.0f);
    // A taste of 20 s: down over its last 0.6 s, over at its end.
    CHECK(PlayEnvelope(19.7, 0.15, 20.0, 0.6, -1.0, 0.25).level == Catch::Approx(0.5f));
    CHECK_FALSE(PlayEnvelope(19.7, 0.15, 20.0, 0.6, -1.0, 0.25).done);
    CHECK(PlayEnvelope(20.0, 0.15, 20.0, 0.6, -1.0, 0.25).done);
    // A stop asked at 10 s: down over 0.25 s, then over.
    CHECK(PlayEnvelope(10.125, 0.15, 0.0, 0.6, 10.0, 0.25).level == Catch::Approx(0.5f));
    CHECK(PlayEnvelope(10.25, 0.15, 0.0, 0.6, 10.0, 0.25).done);
    // A stop during the fade-in is still the end of it.
    CHECK(PlayEnvelope(0.30, 1.0, 0.0, 0.6, 0.05, 0.25).done);
}

TEST_CASE("albums: the shops play only songs marked for them", "[music]") {
    // The user's Shop Songs answers (2026-12-07): an album with no shop song changes nothing ("keep"); the game's own music
    // (MERCENARIES, BATTLE THEMES) keeps the arena's song in the shops ("keep"); EVERYTHING: every owned album's shop songs.
    const auto json = nlohmann::json::parse(R"({"albums": [
      {"id": "a", "tracks": [{"id": "fight"}, {"id": "buy", "plays": ["shop"]}, {"id": "menu", "plays": ["menu"]}]},
      {"id": "b", "tracks": [{"id": "fight"}, {"id": "browse", "plays": ["shop", "arena"]}]},
      {"id": "none", "tracks": [{"id": "fight"}, {"id": "menu", "plays": ["menu"]}]},
      {"id": "unowned", "tracks": [{"id": "sale", "plays": ["shop"]}]}
    ]})");
    const Catalog c = ParseCatalog(json);
    const rm::StringSet owned = {"a", "b", "none"};
    CHECK(PoolsFor(Setting{Choice::Album, "a"}, c, owned).shop == std::vector<std::string>{"album:a/buy"});
    CHECK(PoolsFor(Setting{Choice::Album, "b"}, c, owned).shop == std::vector<std::string>{"album:b/browse"});
    CHECK(PoolsFor(Setting{Choice::Album, "b"}, c, owned).arena == std::vector<std::string>{"album:b/browse"});
    CHECK(PoolsFor(Setting{Choice::Album, "none"}, c, owned).shop.empty());  // its "anywhere" and menu songs stay out
    CHECK(PoolsFor(Setting{Choice::Mercenaries, {}}, c, owned).shop.empty());
    CHECK(PoolsFor(Setting{Choice::BattleThemes, {}}, c, owned).shop.empty());
    CHECK(PoolsFor(Setting{Choice::Everything, {}}, c, owned).shop == std::vector<std::string>{"album:a/buy", "album:b/browse"});
    // An album no longer owned plays as BATTLE THEMES: no shop song.
    CHECK(PoolsFor(Effective(Setting{Choice::Album, "unowned"}, c, owned), c, owned).shop.empty());
}

TEST_CASE("albums: a shop song carries on where the last visit left it", "[music]") {
    // The user's Shop Songs answers (2026-12-07), "Where it left off": "The song carries on from where your last visit left
    // it. At its end the next shop song starts. A new run starts from the top again"; several shop songs take turns,
    // never the same one twice in a row.
    const std::vector<std::string> pool = {"album:a/one", "album:a/two", "album:a/three"};
    CHECK(NextShopSong({}, "", 7).empty());
    CHECK(NextShopSong({"album:a/one"}, "album:a/one", 7) == "album:a/one");  // alone: it again
    for (std::uint64_t r = 0; r < 12; ++r) {
        const std::string next = NextShopSong(pool, "album:a/two", r);
        CHECK(next != "album:a/two");
        CHECK(std::find(pool.begin(), pool.end(), next) != pool.end());
    }
    CHECK(NextShopSong(pool, "", 0) == "album:a/one");
    CHECK(NextShopSong(pool, "", 2) == "album:a/three");

    // The first visit: a song from the top.
    ShopSongMemory m;
    ShopSongPick p = ShopVisit(m, pool, "run-1", 1);
    CHECK(p.key == "album:a/two");
    CHECK(p.from == 0.0);
    // The next visit of the run: where it was left.
    m = ShopSongMemory{"run-1", p.key, 75.5};
    p = ShopVisit(m, pool, "run-1", 1);
    CHECK(p.key == "album:a/two");
    CHECK(p.from == 75.5);
    // A new run: from the top again, the next song.
    p = ShopVisit(m, pool, "run-2", 0);
    CHECK(p.key == "album:a/one");
    CHECK(p.from == 0.0);
    // The Rogue menu's SHOP after the run: not the run's song any more.
    CHECK(ShopVisit(m, pool, "", 0).from == 0.0);
    // The song no longer a shop song (MUSIC changed): another from the top.
    p = ShopVisit(ShopSongMemory{"run-1", "album:b/gone", 40.0}, pool, "run-1", 2);
    CHECK(p.key == "album:a/three");
    CHECK(p.from == 0.0);
    // No shop song at all: none.
    CHECK(ShopVisit(m, {}, "run-1", 0).key.empty());

    // A song's end: the next one from the top; a lone one again from its loop's start (the top without one).
    p = ShopSongEnded("album:a/one", pool, 18.0, 0);
    CHECK(p.key == "album:a/two");
    CHECK(p.from == 0.0);
    p = ShopSongEnded("album:a/one", {"album:a/one"}, 18.0, 0);
    CHECK(p.key == "album:a/one");
    CHECK(p.from == 18.0);
    CHECK(ShopSongEnded("album:a/one", {"album:a/one"}, -1.0, 0).from == 0.0);
}

TEST_CASE("albums: the shops' song plays from the SHOP to the next fight", "[music]") {
    // The user's Map Music ask (2026-12-08): "The shop music should be there while we are on the map too, since it's still
    // technically the safe zone. It feels kinda weird to hear the battle music come back while calmly thinking on my next
    // move". The 00:29 log of that night: SHOP -> map, the shop song stopped and the arena's music came back.
    rm::RunState s;
    CHECK(SafeZoneOf(s) == SafeZone::None);  // no run
    s.active = true;
    s.phase = rm::Phase::ArenaActive;
    CHECK(SafeZoneOf(s) == SafeZone::None);  // the fight
    s.phase = rm::Phase::ArenaResults;
    CHECK(SafeZoneOf(s) == SafeZone::None);
    s.phase = rm::Phase::RewardSelection;
    CHECK(SafeZoneOf(s) == SafeZone::None);  // the arena's own rewards
    s.phase = rm::Phase::Shop;
    CHECK(SafeZoneOf(s) == SafeZone::Shop);

    // The map, after the SHOP: still the safe zone, a song starts there if none plays.
    s.phase = rm::Phase::RouteSelection;
    CHECK(SafeZoneOf(s) == SafeZone::Map);
    CHECK(StartsShopSong(SafeZone::Map));

    // A "?" stop met on the map, and the pick it gives: the safe zone too (the Merchant as before).
    s.phase = rm::Phase::Stop;
    s.stop_id = "shrine";
    CHECK(SafeZoneOf(s) == SafeZone::Stop);
    s.stop_id = "merchant";
    CHECK(SafeZoneOf(s) == SafeZone::Merchant);
    s.stop_id.clear();
    rm::ArenaResult stop;
    stop.stop_id = "shrine";
    s.results.push_back(stop);
    s.phase = rm::Phase::RewardSelection;
    s.stop_pick = true;
    CHECK(SafeZoneOf(s) == SafeZone::Stop);
    s.results.back().stop_id = "merchant";
    CHECK(SafeZoneOf(s) == SafeZone::Merchant);
    s.stop_pick = false;

    // The next arena chosen: the song playing carries on until the match is left or the fight begins, none starts (the
    // next match opens on that same moment).
    s.phase = rm::Phase::RouteSelection;
    s.route_chosen = true;
    CHECK(SafeZoneOf(s) == SafeZone::Leaving);
    CHECK_FALSE(StartsShopSong(SafeZone::Leaving));
    CHECK(StartsShopSong(SafeZone::Shop));
    CHECK(StartsShopSong(SafeZone::Stop));
    CHECK_FALSE(StartsShopSong(SafeZone::None));

    s.phase = rm::Phase::RunComplete;
    CHECK(SafeZoneOf(s) == SafeZone::None);
    s.phase = rm::Phase::RouteSelection;
    s.active = false;
    CHECK(SafeZoneOf(s) == SafeZone::None);
}

TEST_CASE("albums: the shipped catalogue is the one set on Rogue Desk", "[music]") {
    // The user on Rogue Desk > Albums, 2026-12-08: Goin' Rogue ("Call the album \"Goin' Rogue\"", 2026-12-07) with
    // Comercial Break, Morpholical Ascense and Self-devouring Bio-Weapon added, and albums of Resident Evil 3: Nemesis,
    // Resident Evil and Resident Evil 2, their places, prices and covers set there; shipped in 0.3.6f ("sure"). Each is
    // marked Public on its form: a closed beta has every album either way, a public release those marked (package_release.ps1).
    // 2026-12-10 (0.3.7e, the user: "also the new music"): Goin' Rogue gained Open Fire (its menu song) and Confort Shoppe (a
    // second shop song); Patrols Reaper plays in the arenas only.
    std::string error;
    const Catalog c = ParseCatalog(nlohmann::json::parse(rm::test::ReadText(rm::test::ConfigDir() / "music.json")), &error);
    CHECK(error.empty());
    // 2026-12-13 on the desk's Albums view: Resident Evil Code: Veronica X, twelve songs at 350 Credits (0.3.8b).
    // 2026-12-19 on the desk's Albums view: BLACKOUT PROTOCOL, six songs at 150 Credits, not public (closed betas only; 0.3.9h).
    struct Want {
        const char* id;
        const char* title;
        const char* composer;
        std::int64_t price;
        std::size_t songs;
    };
    // 2026-12-12 on the desk's Albums view: Goin' Rogue's composer is Stanley Cooper (the user: "change the credits name from
    // Chelas to Stanley Cooper"), Mutated Horizon joins the arenas and Death Club Lazarus plays in Piers's runs (0.3.8).
    // 2026-12-17 on the desk's Albums view: Chimerical Perfection joins Goin' Rogue's arena songs (0.3.9d).
    // 2026-12-21 on the desk's Albums view: The Run MUST DIE joins Goin' Rogue's arena songs, its twelfth (0.3.9k).
    // 2026-12-26 on the desk's Albums view: Out With The BANG! joins Goin' Rogue's arena songs, its thirteenth (0.4.0c).
    const Want want[] = {{"goin-rogue", "Goin' Rogue", "Stanley Cooper", 150, 13},
                         {"resident-evil-3-nemesis", "Resident Evil 3: Nemesis", "Saori Maeda, Masami Ueda", 250, 9},
                         {"resident-evil", "Resident Evil", "Masami Ueda", 150, 8},
                         {"resident-evil-2", "Resident Evil 2", "Shusaku Uchiyama, Masami Ueda, Shun Nishigaki", 250, 8},
                         {"resident-evil-code-veronica", "Resident Evil Code: Veronica X", "Takeshi Miura, Hijiri Anze, Sanae Kasahara", 350, 12},
                         {"blackout-protocol", "BLACKOUT PROTOCOL", "OsoLibertoso, IA generated", 150, 6},
                         {"rust-machine", "Rust Machine", "Ekeno", 150, 5}};
    REQUIRE(c.albums.size() == std::size(want));
    for (std::size_t i = 0; i < c.albums.size(); ++i) {
        const Album& a = c.albums[i];
        INFO(want[i].id);
        CHECK(a.id == want[i].id);
        CHECK(a.title == want[i].title);
        CHECK(a.composer == want[i].composer);
        CHECK(a.price == want[i].price);
        CHECK(a.tracks.size() == want[i].songs);
        CHECK(a.cover == "cover.png");
        CHECK(a.public_release == (a.id != "blackout-protocol"));
        for (const AlbumTrack& t : a.tracks) {
            INFO(t.id);
            CHECK(t.source.rfind("core/music/", 0) == 0);
            CHECK(t.file == t.id + ".sngw");
            CHECK(t.later.empty());  // every place is one this build plays
        }
    }
    const auto key = [](const char* album, const char* track) { return TrackKey(album, track); };
    const auto pools = [&c](const char* album, const std::vector<std::string>& characters = {}) {
        return PoolsFor(Setting{Choice::Album, album}, c, rm::StringSet{album}, characters);
    };
    using Keys = std::vector<std::string>;

    const char* rust = "rust-machine";
    const Pools machine = pools(rust);
    CHECK(machine.arena == Keys{key(rust, "destoroyah")});
    CHECK(machine.boss == Keys{key(rust, "king-ghidorah")});
    CHECK(machine.menu == Keys{key(rust, "godzilla"), key(rust, "christmas-grief")});
    CHECK(machine.shop == Keys{key(rust, "mechagodzilla"), key(rust, "godzilla")});

    const Pools g = pools("goin-rogue");
    CHECK(g.arena == Keys{key("goin-rogue", "patrols-reaper"), key("goin-rogue", "breaking-in"), key("goin-rogue", "granade-burst-tech"),
                          key("goin-rogue", "exodus-2-mutated-horizon"), key("goin-rogue", "the-run-must-die"),
                          key("goin-rogue", "chimerical-perfection"), key("goin-rogue", "out-with-the-bang")});
    const std::string lazarus = key("goin-rogue", "stanley-cooper");
    CHECK(std::find(g.arena.begin(), g.arena.end(), lazarus) == g.arena.end());
    const Pools gp = pools("goin-rogue", {"piers"});
    CHECK(std::find(gp.arena.begin(), gp.arena.end(), lazarus) != gp.arena.end());
    CHECK(g.boss == Keys{key("goin-rogue", "morpholical-ascense"), key("goin-rogue", "self-devouring-bio-weapon")});
    CHECK(g.menu == Keys{key("goin-rogue", "exodus-1-open-fire")});
    CHECK(g.shop == Keys{key("goin-rogue", "comercial-break"), key("goin-rogue", "shop-extra-confort-shoppe-vaporwave")});

    const char* re3 = "resident-evil-3-nemesis";
    const Pools n = pools(re3);
    CHECK(n.arena == Keys{key(re3, "hellish-agony"), key(re3, "emergency-level-d"), key(re3, "missle-approaching"), key(re3, "the-doomed-city")});
    CHECK(n.boss == Keys{key(re3, "nemesis-doesnt-give-up"), key(re3, "nemesis-theme"), key(re3, "the-grave-digger")});
    CHECK(n.menu == Keys{key(re3, "valediction")});
    CHECK(n.shop == Keys{key(re3, "free-from-fear")});

    const Pools r = pools("resident-evil");
    CHECK(r.arena == Keys{key("resident-evil", "second-floor-mansion"), key("resident-evil", "first-floor-mansion")});
    CHECK(r.boss == Keys{key("resident-evil", "plant-42"), key("resident-evil", "tyrant-breaking-loose"), key("resident-evil", "big-big-spider")});
    CHECK(r.menu == Keys{key("resident-evil", "still-dawn")});
    CHECK(r.shop == Keys{key("resident-evil", "peace-of-mind")});
    // Wesker's Theme is Wesker's: it joins the arenas' turns in his runs only.
    const std::string wesker = key("resident-evil", "weskers-theme");
    CHECK(std::find(r.arena.begin(), r.arena.end(), wesker) == r.arena.end());
    const Pools rw = pools("resident-evil", {"wesker"});
    CHECK(std::find(rw.arena.begin(), rw.arena.end(), wesker) != rw.arena.end());

    // Resident Evil 2: its songs' ids come from the files' names as dropped on the page. Its files came named by the YouTube
    // downloader ("YTSave.to_YouTube_Media_NK-iFx2Us-U_Escape-From-Laboratory_005_128k.m4a") and were renamed on the desk;
    // since 2026-12-12 (desk item re2-album, the user: "change the file names to match the album ones") a song's file, id
    // and game file follow its name (bugdesk.py name_song_files).
    const Album& two = c.albums[3];
    for (const AlbumTrack& t : two.tracks) {
        INFO(t.title);
        CHECK(t.id.find("ytsave") == std::string::npos);
        CHECK(t.source == "core/music/Resident Evil 2/" + t.title + ".m4a");
    }
    CHECK(two.FindTrack("escape-from-laboratory") != nullptr);
    CHECK(two.FindTrack("adas-theme") != nullptr);
    const auto id2 = [&two](const char* title) {
        for (const AlbumTrack& t : two.tracks) {
            if (t.title == title) return TrackKey(two.id, t.id);
        }
        FAIL("no song " << title << " in Resident Evil 2");
        return std::string();
    };
    const Pools t = pools("resident-evil-2");
    CHECK(t.arena == Keys{id2("Escape From Laboratory"), id2("Raccoon City")});
    CHECK(t.boss == Keys{id2("The Second Malformation Of G"), id2("T-B"), id2("T-A")});
    CHECK(t.menu == Keys{id2("The Front Hall")});
    CHECK(t.shop == Keys{id2("Secure Place")});
    const std::string ada = id2("Ada's Theme");
    CHECK(std::find(t.arena.begin(), t.arena.end(), ada) == t.arena.end());
    const Pools ta = pools("resident-evil-2", {"ada"});
    CHECK(std::find(ta.arena.begin(), ta.arena.end(), ada) != ta.arena.end());

    // Resident Evil Code: Veronica X (2026-12-13): The Opening plays in Claire's runs, Awesome Powers in Wesker's.
    const char* cv = "resident-evil-code-veronica";
    const Pools v = pools(cv);
    CHECK(v.arena == Keys{key(cv, "here-comes-the-knight"), key(cv, "through-the-scope"), key(cv, "a-state-of-emergency"), key(cv, "death-siege")});
    CHECK(v.boss == Keys{key(cv, "the-theme-of-tyrant-3-ver-b"), key(cv, "the-theme-of-nosferatu"), key(cv, "the-theme-of-alexia-type-2")});
    CHECK(v.menu == Keys{key(cv, "piano-roll"), key(cv, "prologue")});
    CHECK(v.shop == Keys{key(cv, "a-moment-of-relief")});
    const std::string opening = key(cv, "the-opening-claire-version");
    const std::string powers = key(cv, "awesome-powers");
    CHECK(std::find(v.arena.begin(), v.arena.end(), opening) == v.arena.end());
    CHECK(std::find(v.arena.begin(), v.arena.end(), powers) == v.arena.end());
    const Pools vc = pools(cv, {"claire"});
    CHECK(std::find(vc.arena.begin(), vc.arena.end(), opening) != vc.arena.end());
    CHECK(std::find(vc.arena.begin(), vc.arena.end(), powers) == vc.arena.end());
    const Pools vw = pools(cv, {"wesker"});
    CHECK(std::find(vw.arena.begin(), vw.arena.end(), powers) != vw.arena.end());

    // Every shipped song plays somewhere: in a place, or in its character's runs.
    for (const Album& a : c.albums) {
        std::vector<std::string> characters;
        for (const AlbumTrack& s : a.tracks) characters.insert(characters.end(), s.characters.begin(), s.characters.end());
        const Pools p = PoolsFor(Setting{Choice::Album, a.id}, c, rm::StringSet{a.id}, characters);
        for (const AlbumTrack& s : a.tracks) {
            const std::string k = TrackKey(a.id, s.id);
            const auto in = [&k](const std::vector<std::string>& pool) { return std::find(pool.begin(), pool.end(), k) != pool.end(); };
            INFO(k);
            CHECK((in(p.arena) || in(p.boss) || in(p.menu) || in(p.shop)));
        }
    }
}

// ---- the MUSIC screen (the user's Music Menu answers, 2026-12-08) --------------------------------------------------------

TEST_CASE("albums: MUSIC's value of before carries over as tiles", "[music]") {
    // The workshop's "decided without asking": MERCENARIES the theme alone, BATTLE THEMES the theme with the game's battle
    // themes, an album that album alone, EVERYTHING every album on; the Reunion beside each (its workshop, 2026-12-22: "on,
    // taking turns").
    const Catalog c = TwoAlbums();
    const rm::StringSet owned = {"full"};
    CHECK(SelectionFromSetting(Setting{Choice::Mercenaries, {}}, c, owned) == Selection{kThemeTile, kReunionTile});
    CHECK(SelectionFromSetting(Setting{Choice::BattleThemes, {}}, c, owned) == Selection{kThemeTile, kBattleTile, kReunionTile});
    CHECK(SelectionFromSetting(Setting{Choice::Album, "full"}, c, owned) == Selection{"full", kReunionTile});
    CHECK(SelectionFromSetting(Setting{Choice::Everything, {}}, c, owned) == Selection{kThemeTile, kBattleTile, kReunionTile, "full"});
    CHECK(SelectionFromSetting(Setting{Choice::Everything, {}}, c, {"full", "test"}) ==
          Selection{kThemeTile, kBattleTile, kReunionTile, "test", "full"});
    // And back, for an older build reading the same file (it has no Reunion tile: what is left of the selection).
    CHECK(SettingForOlderBuilds({kThemeTile, kReunionTile}) == Setting{Choice::Mercenaries, {}});
    CHECK(SettingForOlderBuilds({kReunionTile}) == Setting{Choice::Mercenaries, {}});
    CHECK(SettingForOlderBuilds({kReunionTile, "full"}) == Setting{Choice::Album, "full"});
    CHECK(SettingForOlderBuilds({kThemeTile}) == Setting{Choice::Mercenaries, {}});
    CHECK(SettingForOlderBuilds({kThemeTile, kBattleTile}) == Setting{Choice::BattleThemes, {}});
    CHECK(SettingForOlderBuilds({kBattleTile}) == Setting{Choice::BattleThemes, {}});
    CHECK(SettingForOlderBuilds({"full"}) == Setting{Choice::Album, "full"});
    CHECK(SettingForOlderBuilds({kThemeTile, "full"}) == Setting{Choice::Everything, {}});
    CHECK(SettingForOlderBuilds({"test", "full"}) == Setting{Choice::Everything, {}});
}

TEST_CASE("albums: the tiles that play, and the last one stays on", "[music]") {
    const Catalog c = TwoAlbums();
    const rm::StringSet owned = {"test", "full"};
    // The screen's order, whatever the saved order; an album no longer owned or listed drops out; nothing left: the battle
    // themes, as an album no longer owned played before.
    CHECK(EffectiveSelection({"full", kBattleTile, "test"}, c, owned) == Selection{kBattleTile, "test", "full"});
    CHECK(EffectiveSelection({"full", "gone"}, c, {"test"}) == Selection{kThemeTile, kBattleTile});
    CHECK(EffectiveSelection({}, c, owned) == Selection{kThemeTile, kBattleTile});

    Selection on = {"full"};
    CHECK_FALSE(Toggle(on, "full", c, owned));  // "The last album that's on can't be switched off"
    CHECK(on == Selection{"full"});
    CHECK(Toggle(on, kThemeTile, c, owned));
    CHECK(on == Selection{kThemeTile, "full"});
    CHECK(Toggle(on, "full", c, owned));
    CHECK(on == Selection{kThemeTile});
    CHECK_FALSE(Toggle(on, kThemeTile, c, owned));
    CHECK_FALSE(Toggle(on, "test", c, {"full"}));  // not owned: bought first
    CHECK_FALSE(Toggle(on, "nowhere", c, owned));
    CHECK(Toggle(on, "test", c, owned));
    CHECK(on == Selection{kThemeTile, "test"});
    // Switching from the default (nothing saved): the theme and the battle themes were on.
    Selection fresh;
    CHECK(Toggle(fresh, kThemeTile, c, owned));
    CHECK(fresh == Selection{kBattleTile});
    // "An album you buy comes on straight away, beside the ones already on."
    CHECK(WithAlbum({kThemeTile}, "full", c, owned) == Selection{kThemeTile, "full"});
    CHECK(WithAlbum({}, "test", c, owned) == Selection{kThemeTile, kBattleTile, "test"});
    CHECK(WithAlbum({"test"}, "test", c, owned) == Selection{"test"});
}

TEST_CASE("albums: MERCENARIES REUNION, the game's third tile", "[music]") {
    // The Reunion Music answers (2026-12-22): its own tile after BATTLE THEMES, switched on and off by itself; the Reunion theme
    // in the arenas and the boss arenas, Colors -Reunion Mix- the menus' song, Dreamy Loops -Reunion Mix- the shops'; free.
    const Catalog c = TwoAlbums();
    const rm::StringSet owned = {"test", "full"};
    CHECK(IsGameTile(kReunionTile));
    CHECK(IsGameSong(kReunionMenuSong));
    CHECK(IsGameSong(kReunionShopSong));
    CHECK_FALSE(IsGameSong(kReunionTile));
    CHECK_FALSE(IsTrackKey(kReunionMenuSong));
    CHECK_FALSE(IsGameSong("album:full/menu"));
    // After BATTLE THEMES, before the albums, whatever the saved order.
    CHECK(EffectiveSelection({"full", kReunionTile, kThemeTile}, c, owned) == Selection{kThemeTile, kReunionTile, "full"});

    PlacePools p = PoolsForSelection({kReunionTile}, c, owned);
    CHECK(p.arena == std::vector<SongGroup>{{kReunionTile, {}}});
    CHECK(p.boss == std::vector<SongGroup>{{kReunionTile, {}}});
    CHECK(p.boss_fallback == std::vector<SongGroup>{{kReunionTile, {}}});
    CHECK(p.menu == std::vector<SongGroup>{{kReunionTile, {kReunionMenuSong}}});
    CHECK(p.shop == std::vector<SongGroup>{{kReunionTile, {kReunionShopSong}}});
    // Beside the theme and an album: a turn each in every place (the game's own menu music with the theme on).
    p = PoolsForSelection({kThemeTile, kReunionTile, "full"}, c, owned);
    REQUIRE(p.arena.size() == 3);
    CHECK(p.arena[1] == SongGroup{kReunionTile, {}});
    CHECK(p.boss == std::vector<SongGroup>{{kThemeTile, {}}, {kReunionTile, {}}, {"full", {"album:full/boss"}}});
    CHECK(p.menu == std::vector<SongGroup>{{kGameMenuGroup, {kGameMenuMusic}}, {kReunionTile, {kReunionMenuSong}}, {"full", {"album:full/menu"}}});
    REQUIRE_FALSE(p.shop.empty());
    CHECK(p.shop.front() == SongGroup{kReunionTile, {kReunionShopSong}});

    // Switched on and off by itself, free; the last one on stays on.
    Selection on = {kReunionTile};
    CHECK_FALSE(Toggle(on, kReunionTile, c, owned));
    CHECK(Toggle(on, kBattleTile, c, owned));
    CHECK(on == Selection{kBattleTile, kReunionTile});
    CHECK(Toggle(on, kReunionTile, c, owned));
    CHECK(on == Selection{kBattleTile});

    // An install without the Gold edition's files: no tile, nothing of it plays, and it can't be switched on.
    Catalog without = c;
    without.reunion = false;
    CHECK(EffectiveSelection({kReunionTile, "full"}, without, owned) == Selection{"full"});
    CHECK(EffectiveSelection({kReunionTile}, without, owned) == Selection{kThemeTile, kBattleTile});
    on = {kThemeTile};
    CHECK_FALSE(Toggle(on, kReunionTile, without, owned));
    CHECK(on == Selection{kThemeTile});
}

TEST_CASE("albums: a new game tile comes on once beside a saved selection", "[music]") {
    // "On, taking turns": it comes on beside what they have, even an album alone; once offered, a player who switched it off
    // keeps it off.
    const Catalog c = TwoAlbums();
    Selection on = {"full"};
    std::vector<std::string> offered;
    CHECK(OfferNewTiles(on, true, offered, c));
    CHECK(on == Selection{"full", kReunionTile});
    CHECK(offered == std::vector<std::string>{kReunionTile});
    CHECK_FALSE(OfferNewTiles(on, true, offered, c));
    CHECK(on == Selection{"full", kReunionTile});
    on = {kThemeTile};  // switched off since
    CHECK_FALSE(OfferNewTiles(on, true, offered, c));
    CHECK(on == Selection{kThemeTile});
    // Already on: only marked offered.
    on = {kReunionTile, kBattleTile};
    offered.clear();
    CHECK(OfferNewTiles(on, true, offered, c));
    CHECK(on == Selection{kReunionTile, kBattleTile});
    // No selection saved (the old MUSIC value's tiles, which have it): only marked offered.
    Selection none;
    offered.clear();
    CHECK(OfferNewTiles(none, false, offered, c));
    CHECK(none.empty());
    CHECK(offered == std::vector<std::string>{kReunionTile});
    // An install without the Reunion's files: nothing offered yet, so it still comes on once they are there (the second
    // read: offered and dropped unseen, it stayed off for good).
    Catalog without = c;
    without.reunion = false;
    on = {"full"};
    offered.clear();
    CHECK_FALSE(OfferNewTiles(on, true, offered, without));
    CHECK(on == Selection{"full"});
    CHECK(offered.empty());
    CHECK(OfferNewTiles(on, true, offered, c));
    CHECK(on == Selection{"full", kReunionTile});
}

TEST_CASE("albums: a song with loop points goes round its loop for a turn", "[music]") {
    // The Reunion's mixes (the game's loop points): Dreamy Loops 10.27 to 34.27 s, Colors 3.49 to 67.50 s. Played to their loop's
    // end and back in from its start, the shops' song dipped every 24 s (the build's second read, 2026-12-22): now one turn
    // goes round the loop without a break for at least the turn's length, ending at the loop's end.
    CHECK(LoopedTurn(0.0, 10.27, 34.27, 150.0) == Catch::Approx(34.27 + 5 * 24.0));   // 154.27 s: to the loop's end, five more rounds
    CHECK(LoopedTurn(10.27, 10.27, 34.27, 150.0) == Catch::Approx(24.0 * 7));         // from the loop's start: seven rounds
    CHECK(LoopedTurn(30.0, 10.27, 34.27, 150.0) == Catch::Approx(4.27 + 7 * 24.0));   // left mid-loop: to its end, then rounds
    CHECK(LoopedTurn(40.0, 10.27, 34.27, 150.0) == Catch::Approx(24.0 * 7));          // past the loop's end: from its start
    CHECK(LoopedTurn(0.0, 3.49, 67.50, 150.0) == Catch::Approx(67.50 + 2 * 64.01));
    CHECK(LoopedTurn(0.0, 0.0, 200.0, 150.0) == Catch::Approx(200.0));                // a long song: to its loop's end once
    // No loop: none.
    CHECK(LoopedTurn(0.0, 0.0, 0.0, 150.0) == 0.0);
    CHECK(LoopedTurn(5.0, 10.0, 10.5, 150.0) == 0.0);
    CHECK(LoopedTurn(5.0, 30.0, 20.0, 150.0) == 0.0);
}

TEST_CASE("albums: one album on sounds as picking it did", "[music]") {
    // "With one album on, everything sounds exactly as picking that album does today."
    const auto json = nlohmann::json::parse(R"({"albums": [
      {"id": "a", "tracks": [{"id": "fight", "plays": ["battle"]}, {"id": "boss", "plays": ["boss"]}, {"id": "menu", "plays": ["menu"]},
                             {"id": "wesker", "plays": ["character:wesker"]}, {"id": "sheva", "plays": ["character:sheva", "menu"]},
                             {"id": "shop", "plays": ["shop"]}]},
      {"id": "b", "tracks": [{"id": "any"}, {"id": "jill", "plays": ["character:jill"]}]},
      {"id": "c", "tracks": [{"id": "fight", "plays": ["arena"]}, {"id": "loose"}]}
    ]})");
    const Catalog c = ParseCatalog(json);
    const rm::StringSet owned = {"a", "b", "c"};
    for (const char* album : {"a", "b", "c"}) {
        for (const std::vector<std::string>& who : {std::vector<std::string>{}, {"wesker"}, {"jill", "sheva"}}) {
            INFO(album << " with " << who.size() << " characters");
            const Pools before = PoolsFor(Setting{Choice::Album, album}, c, owned, who);
            const PlacePools now = PoolsForSelection({album}, c, owned, who);
            REQUIRE(now.arena.size() == 1);
            CHECK(now.arena.front().id == album);
            CHECK(GroupKeys(now.arena) == before.arena);
            CHECK(GroupKeys(now.boss) == before.boss);
            CHECK(GroupKeys(now.menu) == MenuPool(before));
            CHECK(GroupKeys(now.shop) == before.shop);
        }
    }
}

TEST_CASE("albums: each place plays the songs set for it from the tiles on", "[music]") {
    const Catalog c = TwoAlbums();
    const rm::StringSet owned = {"test", "full"};
    // The theme alone: the theme in the arenas and at the bosses, the game's menu music, no shop song (as MERCENARIES).
    PlacePools p = PoolsForSelection({kThemeTile}, c, owned);
    CHECK(p.arena == std::vector<SongGroup>{{kThemeTile, {}}});
    CHECK(p.boss == std::vector<SongGroup>{{kThemeTile, {}}});
    CHECK(p.menu == std::vector<SongGroup>{{kGameMenuGroup, {kGameMenuMusic}}});
    CHECK(p.shop.empty());
    // Every tile: each its own group; at the bosses the game's tiles and the album with boss songs; "test" has none, so it
    // sits the bosses out (its songs are its battle songs) and the menus take the songs marked for them only.
    p = PoolsForSelection({kThemeTile, kBattleTile, "test", "full"}, c, owned);
    REQUIRE(p.arena.size() == 4);
    CHECK(p.arena[0] == SongGroup{kThemeTile, {}});
    CHECK(p.arena[1] == SongGroup{kBattleTile, {}});
    CHECK(p.arena[2] == SongGroup{"test", {"album:test/burst", "album:test/area-1"}});
    CHECK(p.arena[3] == SongGroup{"full", {"album:full/fight", "album:full/fight2"}});
    CHECK(p.boss == std::vector<SongGroup>{{kThemeTile, {}}, {kBattleTile, {}}, {"full", {"album:full/boss"}}});
    CHECK(p.menu == std::vector<SongGroup>{{kGameMenuGroup, {kGameMenuMusic}}, {"full", {"album:full/menu"}}});
    // The boss arena's fallback: the battle songs without the character songs.
    CHECK(p.boss_fallback.size() == 4);
    // Two albums, neither with boss songs nor menu songs: each one's battle songs at the bosses, each one's songs in the menus.
    const auto json = nlohmann::json::parse(R"({"albums": [
      {"id": "x", "tracks": [{"id": "one"}]}, {"id": "y", "tracks": [{"id": "two", "plays": ["battle"]}, {"id": "three"}]}]})");
    const Catalog xy = ParseCatalog(json);
    p = PoolsForSelection({"x", "y"}, xy, {"x", "y"});
    CHECK(p.boss == std::vector<SongGroup>{{"x", {"album:x/one"}}, {"y", {"album:y/two"}}});
    CHECK(p.menu == std::vector<SongGroup>{{"x", {"album:x/one"}}, {"y", {"album:y/three"}}});
    CHECK(p.shop.empty());
    CHECK(GroupKeys(p.boss) == std::vector<std::string>{"album:x/one", "album:y/two"});
}

TEST_CASE("albums: several albums on take turns, at random", "[music]") {
    // The user's pick "Albums take turns" and their note "a bit more random, not sequencial": every tile on as likely, in no
    // fixed order, never one three arenas in a row; an album's songs go round before one comes again.
    const std::vector<SongGroup> groups = {{kThemeTile, {"theme"}}, {"gr", {"g1", "g2", "g3"}}, {"re3", {"r1", "r2", "r3", "r4"}}};
    GroupTurns turns(12345);
    std::map<std::string, int> share;
    std::map<std::string, int> songs;
    std::string last;
    int run = 0, repeats = 0, longest = 0;
    std::vector<std::string> sequence;
    for (int i = 0; i < 3000; ++i) {
        const std::string key = turns.Next(groups);
        const std::string group = turns.LastGroup();
        ++share[group];
        ++songs[key];
        sequence.push_back(group);
        run = group == last ? run + 1 : 1;
        if (group == last) ++repeats;
        longest = std::max(longest, run);
        last = group;
    }
    for (const auto& g : groups) {
        INFO(g.id << " " << share[g.id]);
        CHECK(share[g.id] > 850);  // a third each, give or take
        CHECK(share[g.id] < 1150);
    }
    CHECK(longest <= 2);    // never three in a row
    CHECK(repeats > 100);   // but not a fixed rotation either: twice in a row happens
    // RE3's four songs share its turns evenly (its own round).
    for (const char* k : {"r1", "r2", "r3", "r4"}) CHECK(std::abs(songs[k] - share["re3"] / 4) <= 1);
    // Not the same order each time round.
    bool differs = false;
    for (std::size_t i = 3; i + 3 <= sequence.size() && !differs; i += 3) {
        differs = !std::equal(sequence.begin(), sequence.begin() + 3, sequence.begin() + static_cast<std::ptrdiff_t>(i));
    }
    CHECK(differs);
    // One group: always it; none with a song: nothing.
    GroupTurns lone(7);
    for (int i = 0; i < 5; ++i) CHECK(lone.Next({{"a", {"s"}}}) == "s");
    CHECK(lone.Next({{"a", {}}}).empty());
    CHECK(lone.Next({}).empty());
}

TEST_CASE("albums: the menus' and shops' next song takes albums in turn too", "[music]") {
    const std::vector<SongGroup> groups = {{kGameMenuGroup, {kGameMenuMusic}}, {"gr", {"g1", "g2", "g3", "g4"}}};
    std::map<std::string, int> share;
    for (std::uint64_t r = 0; r < 4000; ++r) {
        const std::string k = NextGroupedSong(groups, "", r * 2654435761ull);
        ++share[k == kGameMenuMusic ? std::string(kGameMenuGroup) : std::string("gr")];
    }
    CHECK(share[kGameMenuGroup] > 1800);  // half, though the album has four songs
    CHECK(share["gr"] > 1800);
    // Never the song that just ended while another is there; a lone song again.
    for (std::uint64_t r = 0; r < 50; ++r) CHECK(NextGroupedSong(groups, kGameMenuMusic, r) != kGameMenuMusic);
    for (std::uint64_t r = 0; r < 50; ++r) CHECK(NextGroupedSong({{"gr", {"g1", "g2"}}}, "g1", r) == "g2");
    CHECK(NextGroupedSong({{"gr", {"g1"}}}, "g1", 3) == "g1");
    CHECK(NextGroupedSong({}, "g1", 3).empty());
    // A visit: where it was left while it is still on; else the next.
    const ShopSongMemory memory{"run-1", "g2", 41.0};
    CHECK(GroupedVisit(memory, groups, "run-1", 9).key == "g2");
    CHECK(GroupedVisit(memory, groups, "run-1", 9).from == 41.0);
    CHECK(GroupedVisit(memory, groups, "run-2", 9).from == 0.0);
    CHECK(GroupedVisit(memory, {{"x", {"x1"}}}, "run-1", 9).key == "x1");
    const ShopSongPick again = GroupedSongEnded("x1", {{"x", {"x1"}}}, 12.5, 4);
    CHECK(again.key == "x1");
    CHECK(again.from == 12.5);
}
