// Achievements (rm/achievements.h; the user's answers on the Achievements workshop, 2026-12-10): configs/achievements.json
// read with its checks, the counters and tiers, what a moment earns and pays, the feats' rules, the looks, the server's
// part folded in, the profile's record saved and read back, and a run that earns them as it goes (and the unlocked package
// that earns nothing).
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>
#include <sstream>
#include <string>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "rm/achievements.h"
#include "rm/leaderboard.h"
#include "rm/profile.h"
#include "rm/receipt.h"
#include "rm/season.h"
#include "test_support.h"

using namespace rm;
using namespace rm::achievements;

namespace {

std::string ConfigText(const char* name) {
    std::ifstream in(test::ConfigDir() / name, std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

std::vector<CharacterName> ShippedCharacters() {
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    std::vector<CharacterName> out;
    for (const CharacterDef& c : shipped.content->characters())
        if (c.enabled && !c.tester_only) out.push_back({c.id, c.name, c.short_name});
    return out;
}

Catalogue Real() {
    std::string error;
    const auto c = LoadCatalogue(ConfigText("achievements.json"), ShippedCharacters(), &error);
    INFO(error);
    REQUIRE(c.has_value());
    return *c;
}

std::string Edited(const std::function<void(nlohmann::json&)>& edit) {
    nlohmann::json j = nlohmann::json::parse(ConfigText("achievements.json"), nullptr, true, true);
    edit(j);
    return j.dump();
}

bool Refused(const std::string& text, const std::string& says) {
    std::string error;
    const auto c = LoadCatalogue(text, ShippedCharacters(), &error);
    INFO(error);
    return !c.has_value() && error.find(says) != std::string::npos;
}

// A small catalogue for runs over the test fixture (alpha, beta, gamma).
constexpr const char* kSmall = R"({
  "schema": 1,
  "points": {"bronze": 10, "silver": 25, "gold": 50, "platinum": 100},
  "tier_metals": ["bronze", "bronze", "silver", "gold", "platinum"],
  "tier_credits": [100, 250, 500, 1000, 2500],
  "tabs": [{"id": "career", "name": "CAREER"}, {"id": "feats", "name": "FEATS"}, {"id": "secrets", "name": "SECRETS"},
           {"id": "characters", "name": "CHARACTERS"}],
  "achievements": [
    {"id": "car-kills", "tab": "career", "name": "Majini Hunter", "icon": "skull", "count": "kills", "tiers": [3, 6, 9, 12, 15], "text": "Kill {n} enemies."},
    {"id": "car-arenas", "tab": "career", "name": "Arena Rat", "icon": "flag", "count": "arenas", "tiers": [1, 2, 3, 40, 50], "text": "Clear {n} arenas."},
    {"id": "car-runs", "tab": "career", "name": "Contract Work", "icon": "trophy", "count": "runs", "tiers": [1, 10, 25, 50, 100], "text": "Complete {n} runs.", "text_one": "Complete a run."},
    {"id": "car-melee", "tab": "career", "name": "Hands On", "icon": "fist", "count": "melee_kills", "tiers": [2, 500, 2500, 7500, 20000], "text": "Make {n} melee kills."},
    {"id": "feat-frugal", "tab": "feats", "name": "Frugal", "icon": "credits", "metal": "silver", "feat": "no_shop", "text": "Complete a run without buying anything."},
    {"id": "feat-knuckles", "tab": "feats", "name": "Bare Knuckles", "icon": "fist", "metal": "silver", "feat": "melee_arena", "text": "Melee kills only."},
    {"id": "sec-night", "tab": "secrets", "name": "Night Shift", "icon": "clock", "metal": "bronze", "feat": "night_shift", "text": "3 in the morning.", "hint": "Can't sleep?"}
  ],
  "mastery": [{"id": "runs", "name": "Regular", "icon": "trophy", "metal": "bronze", "count": "runs_as", "target": 1, "text": "Complete a run as {name}."}],
  "mastery_title": "{short} Master"
})";

std::shared_ptr<const Catalogue> Small(const std::shared_ptr<const Content>& content) {
    std::vector<CharacterName> names;
    for (const CharacterDef& c : content->characters())
        if (c.enabled && !c.tester_only) names.push_back({c.id, c.name, c.short_name});
    std::string error;
    auto c = LoadCatalogue(kSmall, names, &error);
    INFO(error);
    REQUIRE(c.has_value());
    return std::make_shared<const Catalogue>(std::move(*c));
}

bool Has(const std::vector<Earned>& list, const std::string& id, int tier = 1) {
    return std::any_of(list.begin(), list.end(), [&](const Earned& e) { return e.id == id && e.tier == tier; });
}

void PlayWholeRun(RunController& rc, int clock_hour = 12) {
    rc.SetClockHour([clock_hour] { return clock_hour; });
    REQUIRE(rc.StartRun("alpha", 11).ok());
    for (int arena = 0; arena < 3; ++arena) {
        test::ClearArena(rc, arena * 100.0);
        REQUIRE(rc.ContinueToRewards().ok());
        if (arena < 2) {
            REQUIRE(rc.ChooseReward(0).ok());
            REQUIRE(rc.LeaveShop().ok());
            REQUIRE(rc.ChooseRoute(0).ok());
        }
    }
    REQUIRE(rc.phase() == Phase::RunComplete);
    REQUIRE(rc.EndRun().ok());
}

}  // namespace

TEST_CASE("achievements.json loads: every tab's achievements, five mastery ones a character, icons that exist", "[achievements]") {
    const Catalogue c = Real();
    const std::vector<CharacterName> chars = ShippedCharacters();
    int career = 0, feats = 0, ladder = 0, secrets = 0, mastery = 0;
    for (const Def& d : c.list) {
        INFO(d.id);
        CHECK(std::filesystem::exists(test::ConfigDir() / "icons" / (d.icon + ".png")));
        switch (d.tab) {
        case Tab::Career: ++career; CHECK(d.TierCount() == 5); break;
        case Tab::Feats: ++feats; break;
        case Tab::Ladder: ++ladder; CHECK_FALSE(d.PcCounted()); break;
        case Tab::Secrets: ++secrets; CHECK_FALSE(d.hint.empty()); break;
        case Tab::Characters: ++mastery; break;
        default: FAIL("a tab no achievement is listed in");
        }
    }
    // The workshop's 58: 16 CAREER, 15 FEATS (and Hourglass Hunter, 2026-12-15), 10 LADDER, 11 SECRETS (6 EVENTS missions below); CHARACTERS five each.
    CHECK(career == 16);
    // With the seven Nightmare bosses and all of them (the Boss Alternative workshop, 2026-12-17), and RANDOM's two (Roll the
    // Dice, Wheel of Fortune: the Random Character and Skin workshop, 2026-12-22), and Nightmare El Gigante (the Nightmare El
    // Gigante workshop, 2026-12-23), Nemesis' two (S.T.A.R.S., Nightmare Nemesis: the Nemesis as a boss workshop, 2026-12-25),
    // and GIANT SLAYERS (Project Bingo online, 2026-12-25), and MISSIONARIES (the "Los Iluminados on every map" workshop,
    // 2026-12-25), and SHOWMAN (own every taunt: the Taunts workshop, 2026-12-29).
    CHECK(feats == 32);
    CHECK(ladder == 10);
    CHECK(secrets == 12);  // Through the Looking Glass
    CHECK(mastery == static_cast<int>(chars.size()) * 5);
    CHECK(chars.size() == 16);
    REQUIRE(c.events.size() == 1);
    CHECK(c.events[0].missions.size() == 6);
    CHECK(c.events[0].starts == "2026-12-20T00:00:00Z");
    CHECK(c.events[0].ends == "2027-01-07T00:00:00Z");
    for (const Mission& m : c.events[0].missions) CHECK(std::filesystem::exists(test::ConfigDir() / "icons" / (m.icon + ".png")));
    CHECK(std::filesystem::exists(test::ConfigDir() / "icons" / (c.events[0].icon + ".png")));
    CHECK(c.MasteryTitle("chris") == "Chris Master");
    const Def* reg = c.Find(Catalogue::MasteryId("chris", "runs"));
    REQUIRE(reg != nullptr);
    CHECK(reg->TextAt(1) == "Complete 3 runs as Chris Redfield.");
    CHECK(reg->count == "runs_as:chris");
    CHECK(Total(c) == static_cast<int>(c.list.size()));
}

TEST_CASE("the event's looks are season.json items no shop sells, and the ladder's titles are there too", "[achievements]") {
    const Catalogue c = Real();
    std::string error;
    const auto season = season::LoadCatalogue(ConfigText("season.json"), &error);
    INFO(error);
    REQUIRE(season.has_value());
    for (const EventDef& e : c.events) {
        for (const std::string& id : {e.title_item, e.badge_item}) {
            INFO(id);
            const season::Item* item = season->Find(id);
            REQUIRE(item != nullptr);
            CHECK(item->hidden);
            CHECK(item->season == e.season);
        }
    }
    // The server's (LADDER, its SECRETS) give season.json's hidden items, so the boards show them; looks only.
    int given = 0;
    for (const Def& d : c.list) {
        if (d.PcCounted()) {
            CHECK(d.items.empty());
            continue;
        }
        for (const std::string& id : d.items) {
            INFO(d.id << " gives " << id);
            const season::Item* item = season->Find(id);
            REQUIRE(item != nullptr);
            CHECK(item->hidden);
            CHECK(item->price == 0);
            CHECK((item->kind == season::Kind::Title || item->kind == season::Kind::Plate || item->kind == season::Kind::Badge ||
                   item->kind == season::Kind::Colour));
            CHECK(item->metal >= 1);
            if (!item->picture.empty()) CHECK(c.FindPicture(item->picture) != nullptr);
            ++given;
        }
    }
    CHECK(given >= 11);
    const Def* champ = c.Find("lad-champ");
    REQUIRE(champ != nullptr);
    CHECK(champ->items == std::vector<std::string>{"ach-title-champ", "ach-badge-champ", "ach-banner-champ"});
    CHECK(season->Find("ach-banner-champ")->kind == season::Kind::Plate);
    CHECK(season->Find("ach-banner-champ")->picture == "predator");
    CHECK(season->Find("ach-emblem-one")->kind == season::Kind::Badge);
}

TEST_CASE("the loader refuses a broken achievements.json, saying why", "[achievements]") {
    CHECK(Refused(Edited([](nlohmann::json& j) { j["achievements"][1]["id"] = "car-kills"; }), "repeated"));
    CHECK(Refused(Edited([](nlohmann::json& j) { j["achievements"][0]["tiers"] = {1, 2, 3, 4}; }), "one goal for each tier"));
    CHECK(Refused(Edited([](nlohmann::json& j) { j["achievements"][0]["tiers"] = {5, 4, 6, 7, 8}; }), "do not go up"));
    CHECK(Refused(Edited([](nlohmann::json& j) { j["achievements"][0]["count"] = "hugs"; }), "unknown counter"));
    CHECK(Refused(Edited([](nlohmann::json& j) {
        for (auto& a : j["achievements"]) if (a["id"] == "feat-chain") a["feat"] = "chain_31";
    }), "unknown feat"));
    CHECK(Refused(Edited([](nlohmann::json& j) {
        for (auto& a : j["achievements"]) if (a["id"] == "sec-zero") a.erase("hint");
    }), "without a hint"));
    CHECK(Refused(Edited([](nlohmann::json& j) {
        for (auto& a : j["achievements"]) if (a["id"] == "lad-ten") a.erase("server");
    }), "without a server check"));
    CHECK(Refused(Edited([](nlohmann::json& j) { j["events"][0]["ends"] = "2026-12-19T00:00:00Z"; }), "in order"));
    CHECK(Refused(Edited([](nlohmann::json& j) { j["events"][0]["missions"][0]["kind"] = "hugs"; }), "unknown kind"));
    CHECK(Refused(Edited([](nlohmann::json& j) { j["achievements"][0]["tab"] = "events"; }), "cannot be listed"));
    CHECK(Refused("{", "not a JSON object"));
}

TEST_CASE("CAREER: five tiers, each paid once, the next goal and the words", "[achievements]") {
    const Catalogue c = Real();
    const Def& kills = *c.Find("car-kills");
    CHECK(kills.TextAt(1) == "Kill 100 enemies.");
    CHECK(kills.TextAt(5) == "Kill 50,000 enemies.");
    CHECK(c.Find("car-runs")->TextAt(1) == "Complete a run.");
    CHECK(c.Find("car-runs")->TextAt(2) == "Complete 10 runs.");
    CHECK(TierName(kills, 3) == "Majini Hunter III");
    CHECK(TierName(*c.Find("feat-chain"), 1) == "Chain Reaction");
    CHECK(Roman(4) == "IV");
    CHECK(Roman(9) == "IX");
    CHECK(kills.MetalAt(1, c.tier_metals) == Metal::Bronze);
    CHECK(kills.MetalAt(3, c.tier_metals) == Metal::Silver);
    CHECK(kills.MetalAt(5, c.tier_metals) == Metal::Platinum);

    Profile p;
    p.stats.total_kills = 1200;  // tiers I and II
    const std::int64_t before = p.credits.balance();
    const auto first = Award(c, p, {}, {}, "2026-12-10");
    CHECK(Has(first, "car-kills", 2));
    const auto it = std::find_if(first.begin(), first.end(), [](const Earned& e) { return e.id == "car-kills"; });
    CHECK(it->credits == 100 + 250);
    CHECK(it->name == "Majini Hunter II");
    CHECK(p.achievements.earned.at("car-kills").tier == 2);
    CHECK(p.achievements.unseen.count("car-kills") == 1);
    CHECK(p.credits.balance() - before >= 350);
    // Nothing new: nothing earned, nothing paid.
    const std::int64_t after = p.credits.balance();
    CHECK(Award(c, p, {}, {}, "2026-12-10").empty());
    CHECK(p.credits.balance() == after);
    // The run going on counts too (Live): 5,000 reached with what it has not banked.
    Live live;
    live.pending["kills"] = 3800;
    CHECK(Has(Award(c, p, live, {}, ""), "car-kills", 3));
    const Progress prog = ProgressOf(c, kills, p, {});
    CHECK(prog.tier == 3);
    CHECK(prog.count == 1200);
    CHECK(prog.next_goal == 20000);
    CHECK_FALSE(prog.done);
    // Points: I and II bronze (10 each), III silver (25).
    CHECK(Points(c, p) >= 45);
}

TEST_CASE("the counters read the profile's records and its own", "[achievements]") {
    Profile p;
    p.stats.runs_completed = 7;
    p.stats.no_damage_arenas = 4;
    p.stats.s_rank_arenas = 3;
    p.stats.credits_earned = 900;
    p.stats.runs_completed_as["chris"] = 2;
    p.style_runs = 5;
    p.ascension.won["chris"] = 4;
    p.ascension.won["sheva"] = 9;
    p.achievements.counters["arenas"] = 31;
    p.achievements.counters["kills_as:chris"] = 400;
    Live live;
    live.characters_open = 6;
    CHECK(CounterValue(p, "runs", live) == 7);
    CHECK(CounterValue(p, "clean_arenas", live) == 4);
    CHECK(CounterValue(p, "s_ratings", live) == 3);
    CHECK(CounterValue(p, "credits", live) == 900);
    CHECK(CounterValue(p, "runs_as:chris", live) == 2);
    CHECK(CounterValue(p, "style_runs", live) == 5);
    CHECK(CounterValue(p, "ascension", live) == 9);
    CHECK(CounterValue(p, "characters", live) == 6);
    CHECK(CounterValue(p, "arenas", live) == 31);
    CHECK(CounterValue(p, "kills_as:chris", live) == 400);
    CHECK(CounterValue(p, "stops", live) == 0);
    CHECK(KnownCounter("kills_as:chris"));
    CHECK_FALSE(KnownCounter("kills_as:"));
    CHECK_FALSE(KnownCounter("hugs"));
    CHECK(KnownFeat("boss_as:boss:uEm82:wesker"));
    CHECK_FALSE(KnownFeat("boss_as:uEm82:wesker"));
}

TEST_CASE("an arena's facts make its feats", "[achievements]") {
    ArenaFacts f;
    f.character = "wesker";
    f.kills = 12;
    f.melee_kills = 12;
    f.best_chain = 30;
    f.best_blast = 5;
    f.seconds = 40.0;
    f.par_seconds = 90.0;
    f.health_left = 0.04;
    f.local_hour = 3;
    f.boss = true;
    f.boss_key = "boss:uEm82";
    f.no_damage = true;
    f.knife_only = true;
    const StringSet s = ArenaFeats(f);
    for (const char* id : {"chain_30", "grenade_5", "melee_arena", "half_par", "low_health_clear", "night_shift", "boss_no_hit", "boss_knife",
                           "boss_as:boss:uEm82:wesker"}) {
        INFO(id);
        CHECK(s.count(id) == 1);
    }
    CHECK(s.count("duo_perfect") == 0);
    ArenaFacts g;
    g.kills = 10;
    g.melee_kills = 9;
    g.best_chain = 29;
    g.best_blast = 4;
    g.seconds = 46.0;
    g.par_seconds = 90.0;
    g.health_left = 0.0;  // not told
    g.local_hour = 4;
    CHECK(ArenaFeats(g).empty());
    ArenaFacts o;
    o.online = true;
    o.no_damage = o.partner_no_damage = o.splus = true;
    o.kills = 0;
    o.partner_kills = 14;
    const StringSet os = ArenaFeats(o);
    CHECK(os.count("duo_perfect") == 1);
    CHECK(os.count("partner_all_kills") == 1);
}

TEST_CASE("a run's facts make its feats; a style run and a lost run make fewer", "[achievements]") {
    RunFacts f;
    f.character = "barry";
    f.length = "short";
    f.completed = true;
    f.arenas_cleared = 4;
    f.kills = 80;
    f.handgun_only = true;
    f.all_splus = true;
    f.curses = 3;
    f.naira_left = 0;
    f.top_level = 11;
    const StringSet s = RunFeats(f);
    for (const char* id : {"flawless_short", "handgun_short", "no_shop", "all_splus", "three_curses", "zero_naira", "barry_m29_10"}) {
        INFO(id);
        CHECK(s.count(id) == 1);
    }
    f.top_level = 10;  // ten levels from 1 is 11
    CHECK(RunFeats(f).count("barry_m29_10") == 0);
    RunFacts lost = f;
    lost.completed = false;
    lost.died = true;
    lost.arenas_cleared = 0;
    lost.first_arena_seconds = 25.0;
    const StringSet ls = RunFeats(lost);
    CHECK(ls.count("flawless_short") == 0);
    CHECK(ls.count("no_shop") == 0);
    CHECK(ls.count("quick_death") == 1);
    RunFacts style = f;
    style.style = true;
    CHECK(RunFeats(style).count("no_shop") == 0);
    RunFacts longRun;
    longRun.length = "long";
    longRun.completed = true;
    longRun.heals = 0;
    longRun.bought = true;
    longRun.naira_left = 5;
    CHECK(RunFeats(longRun) == StringSet{"no_heal_long"});
    RunFacts endless;
    endless.length = "endless";
    endless.arenas_cleared = 30;
    endless.died = true;
    CHECK(RunFeats(endless).count("endless_30") == 1);
    RunFacts rebecca;
    rebecca.character = "rebecca";
    rebecca.heals = 25;
    CHECK(RunFeats(rebecca).count("rebecca_heals_25") == 1);
    RunFacts excella;
    excella.character = "excella";
    excella.stats_full = true;
    CHECK(RunFeats(excella).count("excella_full") == 1);
}

TEST_CASE("almost there: the nearest goals and their words", "[achievements]") {
    const Catalogue c = Real();
    Profile p;
    p.stats.total_kills = 90;  // 10 to Majini Hunter I
    p.stats.runs_completed = 0;
    p.achievements.counters["arenas"] = 5;  // 5 to Arena Rat I: half the step
    const auto near = NearOnes(c, p, {}, 0.25, 3);
    REQUIRE_FALSE(near.empty());
    CHECK(near[0].id == "car-kills");
    CHECK(near[0].name == "Majini Hunter I");
    CHECK(NearText(near[0]) == "10 KILLS TO GO");
    CHECK(std::none_of(near.begin(), near.end(), [](const Near& n) { return n.id == "car-arenas"; }));
    Near one{"x", "x", "bosses", 1};
    CHECK(NearText(one) == "1 BOSS TO GO");
    Near many{"x", "x", "kills_as:chris", 1500};
    CHECK(NearText(many) == "1,500 KILLS TO GO");
}

TEST_CASE("the server's achievements fold into the profile, a repeating one counted each time; pins hold three", "[achievements]") {
    const Catalogue c = Real();
    Profile p;
    auto first = MergeServer(c, p, {{"lad-champ", 1, "2026-12-11"}, {"lad-class", 1, "2026-12-11"}, {"car-kills", 1, ""}});
    CHECK(first.size() == 2);  // a PC-counted id from the server is not taken
    CHECK(p.achievements.earned.count("car-kills") == 0);
    CHECK(p.achievements.earned.at("lad-champ").times == 1);
    CHECK(p.achievements.earned.at("lad-class").times == 0);
    CHECK(MergeServer(c, p, {{"lad-champ", 1, ""}, {"lad-class", 1, ""}}).empty());
    const auto again = MergeServer(c, p, {{"lad-champ", 3, "2026-12-13"}});
    REQUIRE(again.size() == 1);
    CHECK(p.achievements.earned.at("lad-champ").times == 3);
    CHECK(EarnedCount(c, p) == 2);
    CHECK(Points(c, p) == 0);  // the server's own count the server's points

    p.achievements.earned["feat-chain"] = {1, ""};
    p.achievements.earned["feat-blitz"] = {1, ""};
    CHECK(TogglePin(c, p, "lad-champ"));
    CHECK(TogglePin(c, p, "lad-class"));
    CHECK(TogglePin(c, p, "feat-chain"));
    CHECK(TogglePin(c, p, "feat-blitz"));  // a fourth drops the oldest
    CHECK(p.achievements.pins == std::vector<std::string>{"lad-class", "feat-chain", "feat-blitz"});
    CHECK(TogglePin(c, p, "feat-chain"));  // off again
    CHECK(p.achievements.pins == std::vector<std::string>{"lad-class", "feat-blitz"});
    CHECK_FALSE(TogglePin(c, p, "feat-haul"));  // not earned
    CHECK_FALSE(TogglePin(c, p, "nope"));
}

TEST_CASE("the server's answer is read (earned, rarity, missions, points) and the claims carry every PC tier", "[achievements][season]") {
    const ServerState st = ParseServerState(R"({"season": null, "achievements": {
        "earned": [{"id": "lad-champ", "times": 3, "at": "2026-12-11T00:01:00Z"}, {"id": 7}, {"id": "lad-ten", "times": 0}],
        "rarity": {"car-kills": 0.04, "feat-chain": 2, "bad": "x"},
        "players": 250,
        "missions": [{"id": "ev-kills", "progress": 1200, "done": false}, {"id": "ev-boss", "progress": 10, "done": true}, {"progress": 1}],
        "points": 1240}})");
    REQUIRE(st.reached);
    REQUIRE(st.earned.size() == 2);
    CHECK(st.earned[0].id == "lad-champ");
    CHECK(st.earned[0].times == 3);
    CHECK(st.earned[0].at == "2026-12-11T00:01:00Z");
    CHECK(st.earned[1].times == 1);  // 0 read as once
    CHECK(st.rarity.at("car-kills") == Catch::Approx(0.04));
    CHECK(st.rarity.at("feat-chain") == 1.0);  // clamped
    CHECK(st.rarity.count("bad") == 0);
    CHECK(st.players == 250);
    REQUIRE(st.missions.size() == 2);
    CHECK(st.missions[0].progress == 1200);
    CHECK_FALSE(st.missions[0].done);
    CHECK(st.missions[1].done);
    CHECK(st.points == 1240);
    // An older server, a failed part, not JSON: nothing reached.
    CHECK_FALSE(ParseServerState(R"({"season": null})").reached);
    CHECK_FALSE(ParseServerState(R"({"achievements": null})").reached);
    CHECK_FALSE(ParseServerState("not json").reached);
    CHECK(ParseServerState(R"({"achievements": {}})").points == -1);

    const Catalogue c = Real();
    Profile p;
    CHECK(ClaimsJson(c, p) == "{}");
    p.achievements.earned["car-kills"] = {3, ""};
    p.achievements.earned["feat-chain"] = {1, ""};
    p.achievements.earned["lad-champ"] = {1, "", 2};  // the server's: never claimed
    p.achievements.earned["gone"] = {1, ""};          // not in the catalogue
    CHECK(nlohmann::json::parse(ClaimsJson(c, p)) == nlohmann::json{{"car-kills", 3}, {"feat-chain", 1}});

    leaderboard::Identity who;
    who.id = "aaaaaaaa-0000-4000-8000-000000000001";
    who.secret = "s";
    const auto body = nlohmann::json::parse(season::StateBody(who, ClaimsJson(c, p)));
    CHECK(body["action"] == "state");
    CHECK(body["claims"] == nlohmann::json{{"car-kills", 3}, {"feat-chain", 1}});
    CHECK_FALSE(nlohmann::json::parse(season::StateBody(who, "{}")).contains("claims"));
    CHECK_FALSE(nlohmann::json::parse(season::StateBody(who)).contains("claims"));
    // The ACHIEVEMENTS board is the season board's third kind; the two before keep their bodies.
    CHECK(nlohmann::json::parse(season::SeasonBoardKindBody("achievements", who.id, 50))["p_kind"] == "achievements");
    CHECK(nlohmann::json::parse(season::SeasonBoardBody(true, who.id, 50))["p_kind"] == "lifetime");
    CHECK(nlohmann::json::parse(season::SeasonBoardBody(false, "", 20))["p_kind"] == "season");
}

TEST_CASE("the first look counts the bosses and dailies the profile already tells", "[achievements]") {
    Profile p;
    p.stats.bosses_beaten = {"boss:uEm82", "boss:uEm84", "short:easy", "finale"};
    DailyRecord d;
    d.date = "2026-12-01";
    d.attempts = 1;
    p.daily.push_back(d);
    d.date = "2026-12-02";
    p.daily.push_back(d);
    SeedFromPast(p);
    CHECK(p.achievements.counters.at("bosses") == 2);
    CHECK(p.achievements.counters.at("dailies") == 2);
    Profile empty;
    SeedFromPast(empty);
    CHECK(empty.achievements.counters.empty());
}

TEST_CASE("the profile keeps achievements and an online arena's S+ and own kills, read back the same", "[achievements][persistence]") {
    Profile p;
    p.achievements.counters["arenas"] = 12;
    p.achievements.counters["kills_as:chris"] = 345;
    p.achievements.earned["car-kills"] = {3, "2026-12-10T10:00:00Z"};
    p.achievements.earned["lad-champ"] = {1, "2026-12-11T00:00:00Z", 4};
    p.achievements.unseen = {"car-kills"};
    p.achievements.pins = {"car-kills", "lad-champ"};
    p.achievements.title = "title:feat-flawless";
    p.achievements.badge = "ach-car-kills-badge-4";
    p.achievements.plate = "ach-feat-perfect-banner";
    p.achievements.colour = "ach-mas-chris-colour";
    p.achievements.looks_seen = {"ach-car-kills-badge-4", "ach-title-champ"};
    p.achievements.welcomed = true;
    p.achievements.welcome_count = 7;
    OnlineRunCheckpoint cp;
    cp.first_epoch = 9;
    cp.character_id = "chris";
    OnlineArenaEarnings a{30, 20, 500, Rating::S, true};
    a.plus = true;
    a.own_kills = 12;
    cp.arenas.push_back(a);
    cp.ach_counted = 1;
    cp.stops_counted = 3;  // Wanderer online's last stop (2026-12-28)
    p.online_run = cp;
    const auto parsed = ParseProfile(SerializeProfile(p));
    REQUIRE(parsed.ok());
    CHECK(parsed.value().profile.achievements == p.achievements);
    REQUIRE(parsed.value().profile.online_run.has_value());
    CHECK(parsed.value().profile.online_run->arenas == cp.arenas);
    CHECK(parsed.value().profile.online_run->ach_counted == 1);
    CHECK(parsed.value().profile.online_run->stops_counted == 3);
    // A profile from before achievements has none, and reads.
    Profile old;
    const auto plain = ParseProfile(SerializeProfile(old));
    REQUIRE(plain.ok());
    CHECK(plain.value().profile.achievements == AchievementsRecord{});
    CHECK(SerializeProfile(old).find("\"achievements\"") == std::string::npos);
    CHECK(nlohmann::json::parse(SerializeProfile(p))["achievements"]["earned"]["lad-champ"]["times"] == 4);
}

TEST_CASE("a run earns as it goes: kills mid-arena, arenas at their end, the run at its end, Credits paid", "[achievements][run]") {
    auto content = test::LoadFixture();
    test::Harness h(content);
    h.rc.SetAchievements(Small(content));
    h.rc.SetReceiptContext(ReceiptContext{"test", false});
    REQUIRE(h.rc.StartRun("alpha", 11).ok());
    h.rc.SetClockHour([] { return 12; });
    REQUIRE(h.rc.BeginArena(0.0).ok());
    test::KillN(h.rc, 3, 1.0);
    // Three kills: Majini Hunter I at once (mid-fight), before the arena ends.
    const auto mid = h.rc.TakeAchievements();
    CHECK(Has(mid, "car-kills", 1));
    CHECK(h.rc.TakeAchievements().empty());
    test::KillN(h.rc, h.rc.RemainingEnemies(), 2.0);
    REQUIRE(h.rc.IsArenaComplete());
    REQUIRE(h.rc.CompleteArena(30.0).ok());
    const auto end = h.rc.TakeAchievements();
    CHECK(Has(end, "car-arenas", 1));
    // The stage clear lists the arena's: its kills' and its end's.
    CHECK(Has(h.rc.ArenaAchievements(), "car-kills", 1));
    CHECK(Has(h.rc.ArenaAchievements(), "car-arenas", 1));
    CHECK(h.rc.profile().achievements.counters.at("arenas") == 1);
    CHECK(h.rc.profile().achievements.counters.at("kills_as:alpha") >= 5);
    CHECK(h.rc.profile().credits.Contains("ach:car-kills:1"));
    CHECK(h.rc.profile().credits.Contains("ach:car-arenas:1"));
}

TEST_CASE("a whole run: Contract Work, Frugal, the character's mastery; Night Shift on the clock; melee only", "[achievements][run]") {
    auto content = test::LoadFixture();
    test::Harness h(content);
    h.rc.SetAchievements(Small(content));
    PlayWholeRun(h.rc, 3);
    const auto all = h.rc.TakeAchievements();
    CHECK(Has(all, "car-runs", 1));
    CHECK(Has(all, "feat-frugal"));
    CHECK(Has(all, "sec-night"));
    CHECK(Has(all, Catalogue::MasteryId("alpha", "runs")));
    CHECK(Has(h.rc.RunAchievements(), "car-runs", 1));
    CHECK(h.rc.profile().achievements.earned.count("feat-knuckles") == 0);

    // Melee kills only: Bare Knuckles and Hands On I.
    test::Harness m(content);
    m.rc.SetAchievements(Small(content));
    m.rc.SetClockHour([] { return 12; });
    REQUIRE(m.rc.StartRun("alpha", 11).ok());
    REQUIRE(m.rc.BeginArena(0.0).ok());
    for (int i = 0; m.rc.RemainingEnemies() > 0; ++i) {
        KillEvent k;
        k.now = 1.0 + i;
        k.by_player = true;
        k.was_melee = true;
        m.rc.OnEnemyKilled(k);
    }
    REQUIRE(m.rc.CompleteArena(30.0).ok());
    const auto melee = m.rc.TakeAchievements();
    CHECK(Has(melee, "feat-knuckles"));
    CHECK(Has(melee, "car-melee", 1));
    CHECK_FALSE(Has(melee, "sec-night"));
}

TEST_CASE("the unlocked package and a controller without the catalogue earn nothing and count nothing", "[achievements][run]") {
    auto content = test::LoadFixture();
    test::Harness h(content);
    h.rc.SetAchievements(Small(content));
    h.rc.SetReceiptContext(ReceiptContext{"test", true});
    PlayWholeRun(h.rc);
    CHECK(h.rc.TakeAchievements().empty());
    CHECK(h.rc.profile().achievements == AchievementsRecord{});
    CHECK(h.rc.WelcomeAchievements() == -1);

    test::Harness bare(content);  // an online host's session controller has none
    PlayWholeRun(bare.rc);
    CHECK(bare.rc.TakeAchievements().empty());
    CHECK(bare.rc.profile().achievements == AchievementsRecord{});
}

TEST_CASE("the first look awards what past runs earned without a toast for each, once", "[achievements][run]") {
    auto content = test::LoadFixture();
    Profile past;
    past.stats.total_kills = 7;
    past.stats.runs_completed = 1;
    test::Harness h(content, past);
    h.rc.SetAchievements(Small(content));
    CHECK(h.rc.WelcomeAchievements() == 2);  // Majini Hunter II and Contract Work I
    CHECK(h.rc.TakeAchievements().empty());
    CHECK(h.rc.profile().achievements.welcomed);
    CHECK(h.rc.profile().achievements.welcome_count == 2);
    CHECK(h.rc.WelcomeAchievements() == -1);
    h.rc.MarkAchievementsSeen({"car-kills"});
    CHECK(h.rc.profile().achievements.unseen.count("car-kills") == 0);
    CHECK(h.rc.ToggleAchievementPin("car-runs"));
    CHECK(h.rc.profile().achievements.pins == std::vector<std::string>{"car-runs"});
}

TEST_CASE("online: an arena counts as it is recorded, once; both untouched at S+ is Perfect Partners", "[achievements][online]") {
    auto content = test::LoadFixture();
    std::vector<CharacterName> names;
    for (const CharacterDef& c : content->characters())
        if (c.enabled) names.push_back({c.id, c.name, c.short_name});
    nlohmann::json j = nlohmann::json::parse(kSmall);
    j["achievements"].push_back({{"id", "feat-duo"}, {"tab", "feats"}, {"name", "Perfect Partners"}, {"icon", "radio"}, {"metal", "gold"},
                                 {"feat", "duo_perfect"}, {"text", "Both untouched at S+."}});
    j["achievements"].push_back({{"id", "sec-support"}, {"tab", "secrets"}, {"name", "Moral Support"}, {"icon", "radio"}, {"metal", "bronze"},
                                 {"feat", "partner_all_kills"}, {"text", "Your partner made every kill."}, {"hint", "Let them."}});
    j["achievements"].push_back({{"id", "car-online"}, {"tab", "career"}, {"name", "Partners"}, {"icon", "radio"}, {"count", "online_arenas"},
                                 {"tiers", {1, 2, 3, 4, 5}}, {"text", "Clear {n} arenas online."}});
    std::string error;
    auto cat = LoadCatalogue(j.dump(), names, &error);
    INFO(error);
    REQUIRE(cat.has_value());
    test::Harness h(content);
    h.rc.SetAchievements(std::make_shared<const Catalogue>(std::move(*cat)));
    h.rc.SetClockHour([] { return 12; });
    const auto& credits = content->economy().credits;
    const auto paid = static_cast<std::int64_t>(std::llround(static_cast<double>(credits.per_kill) * 6 +
                                                             static_cast<double>(credits.per_arena_clear) * credits.rating_mult[RatingIndex(Rating::S)]));
    OnlineArenaEarnings a{30, 6, paid, Rating::S, true};
    a.plus = true;
    a.own_kills = 0;
    const Status first = h.rc.RecordOnlineEarnings(5, "alpha", 1, a);
    INFO(first.message);
    REQUIRE(first.ok());
    const auto got = h.rc.TakeAchievements();
    CHECK(Has(got, "feat-duo"));
    CHECK(Has(got, "sec-support"));
    CHECK(Has(got, "car-online", 1));
    // The stage's end and the run's end list them online too (2026-12-21, the "Online: the same run as solo" workshop's V),
    // from lists of their own: a solo run's (STATISTICS > LAST RUN) keep theirs, another run or arena gets none.
    REQUIRE(h.rc.OnlineArenaAchievements(5, 1) != nullptr);
    REQUIRE(h.rc.OnlineRunAchievements(5) != nullptr);
    CHECK(Has(*h.rc.OnlineArenaAchievements(5, 1), "feat-duo"));
    CHECK(Has(*h.rc.OnlineArenaAchievements(5, 1), "car-online", 1));
    CHECK(Has(*h.rc.OnlineRunAchievements(5), "sec-support"));
    CHECK(h.rc.OnlineArenaAchievements(5, 2) == nullptr);
    CHECK(h.rc.OnlineArenaAchievements(6, 1) == nullptr);
    CHECK(h.rc.OnlineRunAchievements(6) == nullptr);
    CHECK(h.rc.ArenaAchievements().empty());
    CHECK(h.rc.RunAchievements().empty());
    CHECK(h.rc.profile().achievements.counters.at("online_arenas") == 1);
    // The same award again (a retry): counted once.
    REQUIRE(h.rc.RecordOnlineEarnings(5, "alpha", 1, a).ok());
    CHECK(h.rc.profile().achievements.counters.at("online_arenas") == 1);
    CHECK(h.rc.TakeAchievements().empty());
    // A save that went on plays arena 1 again (a replay): its earnings replace the first's, its achievements never count
    // again (the checkpoint remembers how far they counted).
    const auto counted = h.rc.profile().achievements.counters;
    const Status replay = h.rc.RecordOnlineEarnings(5, "alpha", 1, a, true);
    INFO(replay.message);
    REQUIRE(replay.ok());
    CHECK(h.rc.profile().achievements.counters == counted);
    REQUIRE(h.rc.profile().online_run.has_value());
    CHECK(h.rc.profile().online_run->ach_counted == 1);
    // END THIS ARENA online (a cut arena): nothing of it counts, as offline.
    OnlineArenaEarnings cut{30, 4, std::llround(static_cast<double>(credits.per_kill) * 4 * content->routes().front().credit_mult),
                            Rating::C, false};
    cut.cut = true;
    cut.own_kills = 4;
    const Status cutStatus = h.rc.RecordOnlineEarnings(5, "alpha", 2, cut);
    INFO(cutStatus.message);
    REQUIRE(cutStatus.ok());
    CHECK(h.rc.profile().achievements.counters == counted);
    CHECK(h.rc.TakeAchievements().empty());
    REQUIRE(h.rc.OnlineArenaAchievements(5, 2) != nullptr);
    CHECK(h.rc.OnlineArenaAchievements(5, 2)->empty());        // the next arena's end lists its own: none
    CHECK(h.rc.OnlineArenaAchievements(5, 1) == nullptr);      // and the first arena's are no longer this arena's
    REQUIRE(h.rc.OnlineRunAchievements(5) != nullptr);
    CHECK(Has(*h.rc.OnlineRunAchievements(5), "feat-duo"));    // the run's end keeps the run's
    // The run's banking keeps the run's list; another online run on this PC then starts its own.
    REQUIRE(h.rc.BankOnlineEarnings(5, false).ok());
    REQUIRE(h.rc.OnlineRunAchievements(5) != nullptr);
    CHECK(Has(*h.rc.OnlineRunAchievements(5), "sec-support"));
    REQUIRE(h.rc.RecordOnlineEarnings(9, "alpha", 1, a).ok());
    REQUIRE(h.rc.OnlineRunAchievements(9) != nullptr);
    CHECK_FALSE(Has(*h.rc.OnlineRunAchievements(9), "sec-support"));
    CHECK(h.rc.OnlineRunAchievements(5) == nullptr);
    CHECK(h.rc.RunAchievements().empty());
}

TEST_CASE("the run's end counts its kills once: banked into the stats, never pending again", "[achievements][run]") {
    auto content = test::LoadFixture();
    // The run's kills first (the same run every time: seed 11), then Majini Hunter's goals at once and twice them.
    std::int64_t kills = 0;
    {
        test::Harness dry(content);
        PlayWholeRun(dry.rc);
        kills = dry.rc.profile().stats.total_kills;
    }
    INFO("the run's kills: " << kills);
    REQUIRE(kills > 0);
    nlohmann::json j = nlohmann::json::parse(kSmall);
    for (auto& d : j["achievements"])
        if (d["id"] == "car-kills") d["tiers"] = {kills, 2 * kills, 3 * kills, 4 * kills, 5 * kills};
    std::vector<CharacterName> names;
    for (const CharacterDef& c : content->characters())
        if (c.enabled && !c.tester_only) names.push_back({c.id, c.name, c.short_name});
    std::string error;
    auto cat = LoadCatalogue(j.dump(), names, &error);
    INFO(error);
    REQUIRE(cat.has_value());
    test::Harness h(content);
    h.rc.SetAchievements(std::make_shared<const Catalogue>(std::move(*cat)));
    h.rc.SetReceiptContext(ReceiptContext{"test", false});
    PlayWholeRun(h.rc);
    REQUIRE(h.rc.profile().stats.total_kills == kills);
    REQUIRE(h.rc.profile().achievements.earned.count("car-kills") == 1);
    CHECK(h.rc.profile().achievements.earned.at("car-kills").tier == 1);  // twice the kills would be tier II
    CHECK_FALSE(h.rc.profile().credits.Contains("ach:car-kills:2"));
}

TEST_CASE("Full Roster's first tier is one character past the ones open from the start", "[achievements]") {
    const Catalogue cat = Real();
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    StringSet none;
    std::int64_t open = 0;
    for (const CharacterDef& c : shipped.content->characters())
        if (c.enabled && !c.tester_only && CheckCharacter(&c, none) == CharacterGate::Selectable) ++open;
    const Def* roster = cat.Find("car-roster");
    REQUIRE(roster != nullptr);
    REQUIRE_FALSE(roster->tiers.empty());
    CHECK(roster->tiers.front() > open);  // a fresh profile earns nothing for the characters it starts with
    Profile fresh;
    Live live;
    live.characters_open = static_cast<int>(open);
    CHECK(ProgressOf(cat, *roster, fresh, live).tier == 0);
}
