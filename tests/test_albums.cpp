// Rogue soundtracks (the user, 2026-12-07: albums bought in the SHOP, picked on MUSIC, playing in the arenas, the boss
// arenas and the menus): the catalogue, MUSIC's values, what plays where, and the converted streams' numbers.
#include <algorithm>
#include <cstdint>
#include <cstring>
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

TEST_CASE("albums: the shipped catalogue is Chelas's Goin' Rogue", "[music]") {
    // The user, 2026-12-07: "Call the album \"Goin' Rogue\"" (core/music/Goin' Rogue/: its songs and portada.jpg).
    std::string error;
    const Catalog c = ParseCatalog(nlohmann::json::parse(rm::test::ReadText(rm::test::ConfigDir() / "music.json")), &error);
    CHECK(error.empty());
    REQUIRE(c.albums.size() == 1);
    const Album& a = c.albums[0];
    CHECK(a.id == "goin-rogue");
    CHECK(a.title == "Goin' Rogue");
    CHECK(a.composer == "Chelas");
    CHECK(a.cover == "cover.png");
    CHECK(a.price == 150);
    CHECK_FALSE(a.public_release);  // closed betas only until Chelas says yes to public releases
    REQUIRE(a.tracks.size() == 3);
    for (const AlbumTrack& t : a.tracks) {
        CHECK(t.source.rfind("core/music/Goin' Rogue/", 0) == 0);
        CHECK(t.file == t.id + ".sngw");
        CHECK(t.later.empty());  // every place is one this build plays
    }
    CHECK(a.FindTrack("breaking-in") != nullptr);
    CHECK(a.FindTrack("granade-burst-tech") != nullptr);
    CHECK(a.FindTrack("patrols-reaper") != nullptr);  // in the album folder since 2026-12-07 20:52
    // The places the user set on Rogue Desk > Albums for 0.3.6e (2026-12-07): Patrols Reaper the menus', the shops' and the
    // battles', Granade Burst Tech the bosses', Breaking In the menus', the battles' and the bosses'. A song left with no
    // place stays out of every place another song is set for (TracksFor): Breaking In, unplaced beside the other two, was
    // heard in no run, only in the jukebox. Every shipped song plays somewhere in a run.
    const Pools p = PoolsFor(Setting{Choice::Album, "goin-rogue"}, c, rm::StringSet{"goin-rogue"});
    CHECK(p.arena == std::vector<std::string>{"album:goin-rogue/breaking-in", "album:goin-rogue/patrols-reaper"});
    CHECK(p.boss == std::vector<std::string>{"album:goin-rogue/breaking-in", "album:goin-rogue/granade-burst-tech"});
    CHECK(p.menu == std::vector<std::string>{"album:goin-rogue/breaking-in", "album:goin-rogue/patrols-reaper"});
    CHECK(p.shop == std::vector<std::string>{"album:goin-rogue/patrols-reaper"});
    for (const AlbumTrack& t : a.tracks) {
        const std::string key = TrackKey(a.id, t.id);
        const auto in = [&key](const std::vector<std::string>& pool) { return std::find(pool.begin(), pool.end(), key) != pool.end(); };
        INFO(key);
        CHECK((in(p.arena) || in(p.boss) || in(p.menu) || in(p.shop)));
    }
}
