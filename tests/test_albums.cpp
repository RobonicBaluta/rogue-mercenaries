// Rogue soundtracks (the user, 2026-12-07: albums bought in the SHOP, picked on MUSIC, playing in the arenas, the boss
// arenas and the menus): the catalogue, MUSIC's values, what plays where, and the converted streams' numbers.
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "rm/albums.h"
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
    // posibility to add character songs". Their album folder's subfolders say it (scripts/music_pack.py); this build plays
    // no shop or character song yet, and keeps them out of the places it plays.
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
    CHECK(mix->FindTrack("shop")->plays.empty());
    CHECK(mix->FindTrack("shop")->later == std::vector<std::string>{"shop"});
    CHECK(mix->FindTrack("wesker")->later == std::vector<std::string>{"character:wesker"});
    CHECK(mix->FindTrack("both")->plays == std::vector<Plays>{Plays::Menu});
    CHECK(mix->FindTrack("both")->later == std::vector<std::string>{"shop"});  // no repeats
    const rm::StringSet owned = {"mix", "shops"};
    Pools p = PoolsFor(Setting{Choice::Album, "mix"}, c, owned);
    CHECK(p.arena == std::vector<std::string>{"album:mix/any"});
    CHECK(p.boss == std::vector<std::string>{"album:mix/any"});
    CHECK(p.menu == std::vector<std::string>{"album:mix/both"});
    // An album of shop songs alone still plays them (nothing else would), as an album marked only for elsewhere does.
    p = PoolsFor(Setting{Choice::Album, "shops"}, c, owned);
    CHECK(p.arena == std::vector<std::string>{"album:shops/only"});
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
    REQUIRE(a.tracks.size() == 2);
    for (const AlbumTrack& t : a.tracks) {
        CHECK(t.source.rfind("core/music/Goin' Rogue/", 0) == 0);
        CHECK(t.file == t.id + ".sngw");
    }
    CHECK(a.FindTrack("breaking-in") != nullptr);
    CHECK(a.FindTrack("granade-burst-tech") != nullptr);
}
