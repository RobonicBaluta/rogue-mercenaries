// Voices (core/include/rm/voices.h; desk merchant-x-announcer-voice, the user's workshop answers, 2026-12-20): the packs'
// catalogue, the numbered moments' files, the combo marks (10, 25, 50, 100), Style Run kept for Wesker, the Merchant's gap,
// one greeting a visit, never the same take twice running, and the shipped configs\voices.json.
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
    // Rogue Desk adds packs (a made voice, or the user's own sound files): the seven of 0.3.9i stay, more may come.
    for (const char* id : {"courier", "stranger", "quartermaster", "re4_merchant", "tricell_pa", "hype", "bsaa_hq"}) {
        INFO(id);
        CHECK(c.Find(id) != nullptr);
    }
    CHECK(c.packs.size() >= 7);
    // RE4's Merchant in his own voice (scripts/voices/re4_merchant.py makes his files from the player's RE4): sold, not given.
    const Pack* re4 = c.Find("re4_merchant");
    REQUIRE(re4 != nullptr);
    CHECK(re4->kind == Kind::Merchant);
    CHECK_FALSE(re4->starter);
    CHECK(re4->price > 0);
    // His "Welcome!" is the one in his full voice (em18's), not the shop scene's radio one (the user, 20 Dec 2026: "there
    // should be a welcome from RE4 merchant that is not over the radio"); each of his lines has its recording.
    for (const nlohmann::json& p : j["packs"]) {
        if (p["id"] != "re4_merchant") continue;
        CHECK(p["recordings"]["greet/1"]["file"] == "re4_merchant/em18-006.wav");
        for (const auto& [moment, takes] : p["lines"].items()) {
            for (std::size_t n = 1; n <= takes.size(); ++n) {
                INFO(moment << "/" << n);
                CHECK(p["recordings"].contains(moment + "/" + std::to_string(n)));
            }
        }
    }
    REQUIRE(c.Starter(Kind::Merchant) != nullptr);
    REQUIRE(c.Starter(Kind::Announcer) != nullptr);
    CHECK(c.Starter(Kind::Merchant)->id == "courier");
    CHECK(c.Starter(Kind::Announcer)->id == "tricell_pa");
    CHECK(c.Starter(Kind::Merchant)->price == 0);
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
