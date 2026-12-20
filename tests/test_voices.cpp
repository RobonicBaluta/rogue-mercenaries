// Voices (core/include/rm/voices.h; desk merchant-x-announcer-voice, the user's workshop answers, 2026-12-20): the packs'
// catalogue, the numbered moments' files, the combo marks (10, 25, 50, 100), Style Run kept for Wesker, the Merchant's gap,
// one greeting a visit, never the same take twice running, voices, moments and lines turned off (20 Dec: "can I also take
// out or deactivate existing ones?"), and the shipped configs\voices.json.
#include <algorithm>
#include <fstream>
#include <set>
#include <string>

#include <catch_amalgamated.hpp>

#include "rm/voices.h"

using namespace rm::voices;

namespace {

nlohmann::json Sample() {
    return nlohmann::json::parse(R"({
      "arena_max": 40, "combo_marks": [50, 10, 25, 100, 10],
      "packs": [
        {"id": "courier", "kind": "merchant", "name": "The Back-Room Courier", "starter": true},
        {"id": "stranger", "kind": "merchant", "name": "The Stranger", "price": 150},
        {"id": "tricell_pa", "kind": "announcer", "name": "Tricell's PA", "starter": true},
        {"id": "hype", "kind": "announcer", "price": 150},
        {"id": "bad", "kind": "shopkeeper"},
        {"id": "courier", "kind": "merchant"},
        {"id": "a/b", "kind": "merchant"}
      ]})");
}

}  // namespace

TEST_CASE("the catalogue: packs by kind, a starter each, prices; a bad kind, a duplicate or a path in an id is refused", "[voices]") {
    std::string error;
    const Catalog c = ParseCatalog(Sample(), &error);
    REQUIRE(c.packs.size() == 4);
    CHECK_FALSE(error.empty());
    CHECK(c.combo_marks == std::vector<int>{10, 25, 50, 100});  // sorted, once each
    CHECK(c.arena_max == 40);
    REQUIRE(c.Starter(Kind::Merchant) != nullptr);
    CHECK(c.Starter(Kind::Merchant)->id == "courier");
    CHECK(c.Starter(Kind::Announcer)->id == "tricell_pa");
    CHECK(c.Find("stranger")->price == 150);
    CHECK(c.Find("hype")->kind == Kind::Announcer);
    CHECK(c.Find("bad") == nullptr);
    CHECK(ParseCatalog(nlohmann::json::object()).packs.empty());
}

TEST_CASE("a player hears their pick when they own it, else the starter; everything unlocked owns them all", "[voices]") {
    const Catalog c = ParseCatalog(Sample());
    const rm::StringSet none, bought{"stranger"};
    CHECK(Active(c, Kind::Merchant, "stranger", none, false)->id == "courier");  // not bought: the starter
    CHECK(Active(c, Kind::Merchant, "stranger", bought, false)->id == "stranger");
    CHECK(Active(c, Kind::Merchant, "stranger", none, true)->id == "stranger");
    CHECK(Active(c, Kind::Merchant, "hype", bought, true)->id == "courier");  // an announcer is no Merchant
    CHECK(Active(c, Kind::Announcer, "", none, false)->id == "tricell_pa");
    CHECK(Owns(*c.Find("courier"), none, false));  // a starter is everyone's
    CHECK_FALSE(Owns(*c.Find("hype"), none, false));
}

TEST_CASE("a voice turned off is out of the catalogue: whoever picked it hears the starter, and has it back when it is on", "[voices]") {
    nlohmann::json j = Sample();
    const rm::StringSet bought{"stranger"};
    j["packs"][1]["off"] = true;  // the stranger
    const Catalog c = ParseCatalog(j);
    CHECK(c.Find("stranger") == nullptr);
    CHECK(c.packs.size() == 3);
    CHECK(c.off == std::vector<std::string>{"stranger"});
    CHECK(Active(c, Kind::Merchant, "stranger", bought, false)->id == "courier");
    CHECK(Active(c, Kind::Merchant, "stranger", bought, true)->id == "courier");  // everything unlocked too
    j["packs"][1]["off"] = "";  // as the desk and the package read it: on
    CHECK(ParseCatalog(j).Find("stranger") != nullptr);
    j["packs"][1]["off"] = false;
    const Catalog on = ParseCatalog(j);
    CHECK(Active(on, Kind::Merchant, "stranger", bought, false)->id == "stranger");
    CHECK(on.off.empty());
}

TEST_CASE("the starter turned off names who takes its place: everyone's and free meanwhile, sold again after", "[voices]") {
    nlohmann::json j = Sample();
    const rm::StringSet none;
    j["packs"][0]["off"] = "stranger";  // the courier: the Stranger in its place, listed after it
    std::string error;
    Catalog c = ParseCatalog(j, &error);
    CHECK(c.Find("courier") == nullptr);
    REQUIRE(c.Starter(Kind::Merchant) != nullptr);
    CHECK(c.Starter(Kind::Merchant)->id == "stranger");
    CHECK(c.Find("stranger")->price == 0);
    CHECK(Owns(*c.Find("stranger"), none, false));
    CHECK(Active(c, Kind::Merchant, "", none, false)->id == "stranger");
    CHECK(Active(c, Kind::Merchant, "courier", none, false)->id == "stranger");
    CHECK(c.Starter(Kind::Announcer)->id == "tricell_pa");  // the other kind as it was
    CHECK(error.find("takes its place") == std::string::npos);

    // Edited by hand, naming nobody: the kind still has a voice, and the log says so.
    j["packs"][0]["off"] = true;
    c = ParseCatalog(j, &error);
    REQUIRE(c.Starter(Kind::Merchant) != nullptr);
    CHECK(c.Starter(Kind::Merchant)->id == "stranger");
    CHECK(error.find("takes its place") != std::string::npos);
    // The one named is off itself, and it was the last: no Merchant, silent.
    j["packs"][0]["off"] = "stranger";
    j["packs"][1]["off"] = true;
    c = ParseCatalog(j, &error);
    CHECK(c.Starter(Kind::Merchant) == nullptr);
    CHECK(Active(c, Kind::Merchant, "stranger", none, true) == nullptr);

    j["packs"][0].erase("off");
    j["packs"][1].erase("off");
    c = ParseCatalog(j);
    CHECK(c.Starter(Kind::Merchant)->id == "courier");
    CHECK(c.Find("stranger")->price == 150);  // for sale again
}

TEST_CASE("only the lines voices.json lists are heard, less the ones turned off", "[voices]") {
    const nlohmann::json j = nlohmann::json::parse(R"({
      "arena_max": 12, "combo_marks": [10, 25],
      "packs": [
        {"id": "m", "kind": "merchant", "off_lines": ["greet/2", "sell", "buy/1"],
         "lines": {"greet": ["a", "b", "c"], "buy": ["a"], "sell": ["a", "b"], "refine": []}},
        {"id": "a", "kind": "announcer", "off_lines": ["combo/10", "arena/05"],
         "lines": {"arena": {"each": "Arena {n}."}, "combo": {"each": "{n}."}, "rank": {"S": "Rated S."}, "boss": ["a"]}},
        {"id": "own", "kind": "announcer", "voice": {"model": "files"}, "lines": {"boss": ["a", "b"], "arena": {"each": "unused {n}"}},
         "recordings": {"combo/each": {"file": "x"}, "boss/2": {"file": "y"}, "arena/07": {"file": "z"}}},
        {"id": "hand", "kind": "merchant", "off_lines": ["buy"]}
      ]})");
    const Catalog c = ParseCatalog(j);
    const Pack& m = *c.Find("m");
    CHECK(m.Heard(Moment::Greet, "1"));
    CHECK_FALSE(m.Heard(Moment::Greet, "2"));  // off
    CHECK(m.Heard(Moment::Greet, "3"));
    CHECK_FALSE(m.Heard(Moment::Greet, "4"));  // a file an older version left in the folder
    CHECK_FALSE(m.Silent(Moment::Greet));
    CHECK(m.Silent(Moment::Sell));  // the whole moment off
    CHECK_FALSE(m.Heard(Moment::Sell, "1"));
    CHECK(m.Silent(Moment::Buy));  // its only take off
    CHECK(m.Silent(Moment::Refine));
    CHECK(m.Silent(Moment::Leave));  // nothing said of it
    CHECK(SampleMoment(m) == Moment::Greet);

    const Pack& a = *c.Find("a");
    CHECK(a.Heard(Moment::Arena, "01"));
    CHECK(a.Heard(Moment::Arena, "12"));
    CHECK_FALSE(a.Heard(Moment::Arena, "05"));
    CHECK_FALSE(a.Heard(Moment::Arena, "13"));
    CHECK_FALSE(a.Heard(Moment::Arena, "endless"));  // no line of its own
    CHECK_FALSE(a.Heard(Moment::Combo, "10"));
    CHECK(a.Heard(Moment::Combo, "25"));
    CHECK(a.Heard(Moment::Rank, "S"));
    CHECK_FALSE(a.Heard(Moment::Rank, "S_plus"));

    const Pack& own = *c.Find("own");
    CHECK(own.Heard(Moment::Combo, "10"));  // one recording for every milestone
    CHECK(own.Heard(Moment::Combo, "25"));
    CHECK_FALSE(own.Heard(Moment::Boss, "1"));  // a line without its recording: no made voice to say it
    CHECK(own.Heard(Moment::Boss, "2"));
    CHECK(own.Heard(Moment::Arena, "07"));
    CHECK_FALSE(own.Heard(Moment::Arena, "01"));
    CHECK(SampleMoment(own) == Moment::Arena);

    // A pack put in by hand, without its lines: whatever its folder holds, but what is off.
    const Pack& hand = *c.Find("hand");
    CHECK(hand.Heard(Moment::Greet, "9"));
    CHECK_FALSE(hand.Silent(Moment::Greet));
    CHECK(hand.Silent(Moment::Buy));
    CHECK_FALSE(hand.Heard(Moment::Buy, "1"));

    CHECK(NumberedTakes(c, Moment::Arena).size() == 13);
    CHECK(NumberedTakes(c, Moment::Arena).back() == "endless");
    CHECK(NumberedTakes(c, Moment::Combo) == std::vector<std::string>{"10", "25"});
    CHECK(NumberedTakes(c, Moment::Rank) == std::vector<std::string>{"S", "S_plus"});
    CHECK(NumberedTakes(c, Moment::Greet).empty());

    // With its first moments off, a closer look plays the next one; with all of them off, nothing.
    nlohmann::json quiet = j;
    quiet["packs"][0]["off_lines"] = {"greet", "buy", "sell"};
    quiet["packs"][1]["off_lines"] = {"arena"};
    const Catalog q = ParseCatalog(quiet);
    CHECK_FALSE(SampleMoment(*q.Find("m")).has_value());
    CHECK(SampleMoment(*q.Find("a")) == Moment::Combo);
}

TEST_CASE("the moments: thirteen, the Merchant's six and the announcer's seven, by their folders", "[voices]") {
    std::set<std::string> ids;
    for (int i = 0; i < kMomentCount; ++i) {
        const Moment m = static_cast<Moment>(i);
        ids.insert(std::string(MomentId(m)));
        CHECK(MomentFromId(MomentId(m)) == m);
    }
    CHECK(ids.size() == 13);
    CHECK(KindOf(Moment::Greet) == Kind::Merchant);
    CHECK(KindOf(Moment::Leave) == Kind::Merchant);
    CHECK(KindOf(Moment::Arena) == Kind::Announcer);
    CHECK(KindOf(Moment::Rank) == Kind::Announcer);
    CHECK(Numbered(Moment::Arena));
    CHECK(Numbered(Moment::Combo));
    CHECK(Numbered(Moment::Rank));
    CHECK_FALSE(Numbered(Moment::Buy));
    CHECK_FALSE(MomentFromId("menushop"));  // not picked on the workshop
}

TEST_CASE("the numbered files: arenas 01 to 40 then endless, the combo marks passed, S and S+ alone", "[voices]") {
    CHECK(ArenaTake(1, 40) == "01");
    CHECK(ArenaTake(12, 40) == "12");
    CHECK(ArenaTake(40, 40) == "40");
    CHECK(ArenaTake(41, 40) == "endless");
    CHECK(ArenaTake(0, 40).empty());
    const std::vector<int> marks{10, 25, 50, 100};
    CHECK(ComboMark(9, 10, marks) == 10);
    CHECK(ComboMark(10, 11, marks) == 0);  // once: past it
    CHECK(ComboMark(24, 25, marks) == 25);
    CHECK(ComboMark(8, 30, marks) == 25);  // two at once: the higher
    CHECK(ComboMark(99, 100, marks) == 100);
    CHECK(ComboMark(100, 140, marks) == 0);
    CHECK(ComboMark(0, 0, marks) == 0);
    CHECK(ComboMark(30, 3, marks) == 0);  // a chain that broke and started again calls nothing on its way down
    CHECK(RankTake('S', false) == "S");
    CHECK(RankTake('S', true) == "S_plus");
    CHECK(RankTake('A', false).empty());
    CHECK(RankTake('C', true).empty());
}

TEST_CASE("the stamp's words are the announcer's; the Merchant stamps nothing", "[voices]") {
    CHECK(StampWords(Moment::Arena, 5, false) == "ARENA 5");
    CHECK(StampWords(Moment::Combo, 25, false) == "25 COMBO");
    CHECK(StampWords(Moment::Clear, 0, false) == "ARENA CLEAR");
    CHECK(StampWords(Moment::Won, 0, false) == "RUN COMPLETE");
    CHECK(StampWords(Moment::Over, 0, false) == "RUN OVER");
    CHECK(StampWords(Moment::Rank, 0, true) == "RATED S+");
    CHECK(StampWords(Moment::Boss, 0, false) == "WARNING");
    CHECK(StampWords(Moment::Buy, 0, false).empty());
}

TEST_CASE("Style Run keeps the announcer out (Wesker's alone), the Merchant still speaks; a volume of 0 is off", "[voices]") {
    CHECK(Speaks(Moment::Arena, false, 7));
    CHECK_FALSE(Speaks(Moment::Arena, true, 7));
    CHECK_FALSE(Speaks(Moment::Combo, true, 10));
    CHECK(Speaks(Moment::Buy, true, 7));
    CHECK_FALSE(Speaks(Moment::Buy, false, 0));
    CHECK_FALSE(Speaks(Moment::Clear, false, 0));
    CHECK(VolumeGain(0) == 0.0);
    CHECK(VolumeGain(10) * 0.89 < 1.0);  // a -1 dBFS clip at 10 does not clip
    CHECK(VolumeGain(kVolumeDefault) < VolumeGain(10));
}

TEST_CASE("the Merchant waits 1.5 s between lines and greets once a visit", "[voices]") {
    Caller c;
    CHECK(c.Greet(1, 10.0));
    CHECK_FALSE(c.Greet(1, 11.0));  // the same visit
    CHECK_FALSE(c.MerchantReady(11.0));  // inside the greeting's gap
    CHECK(c.MerchantReady(11.5));
    c.MerchantSpoke(12.0);
    CHECK_FALSE(c.MerchantReady(13.4));
    CHECK(c.MerchantReady(13.5));
    CHECK(c.Greet(2, 20.0));  // the next visit
}

TEST_CASE("a moment never says the same take twice running when it has two or more", "[voices]") {
    Caller c;
    int last = -1;
    for (std::uint32_t roll = 0; roll < 200; ++roll) {
        const int take = c.Pick(Moment::Buy, 3, roll * 2654435761u);
        CHECK(take >= 0);
        CHECK(take < 3);
        CHECK(take != last);
        last = take;
    }
    CHECK(c.Pick(Moment::Sell, 1, 5) == 0);
    CHECK(c.Pick(Moment::Sell, 1, 6) == 0);  // one take: it repeats
    CHECK(c.Pick(Moment::Boss, 0, 1) == -1);
    // Each of three takes comes up.
    std::set<int> seen;
    for (std::uint32_t roll = 0; roll < 30; ++roll) seen.insert(c.Pick(Moment::Clear, 3, roll * 7919u));
    CHECK(seen.size() == 3);
}

TEST_CASE("the shipped configs/voices.json: four Merchants (RE4's among them) and three announcers, a free starter each, lines for every moment", "[voices]") {
    std::ifstream in(RM_SOURCE_DIR "/configs/voices.json");
    REQUIRE(in);
    const nlohmann::json j = nlohmann::json::parse(in);
    std::string error;
    const Catalog c = ParseCatalog(j, &error);
    CHECK(error.empty());
    // Rogue Desk adds packs (a made voice, or the user's own sound files) and turns some off: the seven of 0.3.9i stay
    // listed, on or off (players bought them), more may come.
    const auto isOff = [&](const std::string& id) { return std::find(c.off.begin(), c.off.end(), id) != c.off.end(); };
    for (const char* id : {"courier", "stranger", "quartermaster", "re4_merchant", "tricell_pa", "hype", "bsaa_hq"}) {
        INFO(id);
        CHECK((c.Find(id) != nullptr) != isOff(id));
    }
    CHECK(c.packs.size() + c.off.size() >= 7);
    // RE4's Merchant in his own voice (scripts/voices/re4_merchant.py makes his files from the player's RE4): sold, not given.
    // Each of his lines has its recording (which ones they are is the user's to say on Rogue Desk).
    for (const nlohmann::json& p : j["packs"]) {
        if (p["id"] != "re4_merchant") continue;
        CHECK(p["kind"] == "merchant");
        CHECK_FALSE(p.value("starter", false));
        CHECK(p["price"].get<int>() > 0);
        for (const auto& [moment, takes] : p["lines"].items()) {
            for (std::size_t n = 1; n <= takes.size(); ++n) {
                INFO(moment << "/" << n);
                CHECK(p["recordings"].contains(moment + "/" + std::to_string(n)));
            }
        }
    }
    REQUIRE(c.Starter(Kind::Merchant) != nullptr);
    REQUIRE(c.Starter(Kind::Announcer) != nullptr);
    for (const auto& [kind, id] : {std::pair<Kind, std::string>{Kind::Merchant, "courier"}, {Kind::Announcer, "tricell_pa"}}) {
        INFO(id);
        CHECK(c.Starter(kind)->price == 0);
        CHECK((c.Starter(kind)->id == id) != isOff(id));  // 0.3.9i's, or while it is off the one in its place
    }
    for (const Pack& p : c.packs) {  // each in the game says something (a closer look in the SHOP has a line to play)
        INFO(p.id);
        CHECK(p.listed);
        CHECK(SampleMoment(p).has_value());
    }
    for (const nlohmann::json& p : j["packs"]) {
        const Kind kind = *KindFromId(p["kind"].get<std::string>());
        // A pack of the user's own sound files may be silent in a moment; a made voice says something in each.
        if (p["id"] != "re4_merchant" && p.contains("voice") && p["voice"].value("model", "") == "files") continue;
        for (int i = 0; i < kMomentCount; ++i) {
            const Moment m = static_cast<Moment>(i);
            if (KindOf(m) != kind) continue;
            INFO(p["id"].get<std::string>() << " " << MomentId(m));
            CHECK(p["lines"].contains(std::string(MomentId(m))));
        }
    }
}
