// The looks achievements give (core/include/rm/achievement_looks.h; the user's answers on the Achievement Looks workshop,
// 2026-12-12): every look in configs/achievements.json made a WARDROBE item (ids, pictures, each character's), who has
// which (CAREER's badge climbing its metals), the looks of before read as today's, wearing slot by slot and a tile's all at
// once, the look shown over the season's, what each achievement says it gives, what the card names, the repeats' count on
// the wire and the WARDROBE's NEW marks.
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "rm/achievement_looks.h"
#include "rm/achievements.h"
#include "rm/content.h"
#include "rm/profile.h"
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

std::vector<CharacterName> Playable() {
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    std::vector<CharacterName> out;
    for (const CharacterDef& c : shipped.content->characters())
        if (c.enabled && !c.tester_only) out.push_back({c.id, c.name, c.short_name});
    return out;
}

Catalogue Real() {
    std::string error;
    const auto c = LoadCatalogue(ConfigText("achievements.json"), Playable(), &error);
    INFO(error);
    REQUIRE(c.has_value());
    return *c;
}

season::Catalogue Season() {
    std::string error;
    auto c = season::LoadCatalogue(ConfigText("season.json"), &error);
    INFO(error);
    REQUIRE(c.has_value());
    return *c;
}

bool Refused(const std::function<void(nlohmann::json&)>& edit, const std::string& says) {
    nlohmann::json j = nlohmann::json::parse(ConfigText("achievements.json"), nullptr, true, true);
    edit(j);
    std::string error;
    const auto c = LoadCatalogue(j.dump(), Playable(), &error);
    INFO(error);
    return !c.has_value() && error.find(says) != std::string::npos;
}

nlohmann::json& Ach(nlohmann::json& j, const std::string& id) {
    for (auto& a : j["achievements"])
        if (a["id"] == id) return a;
    FAIL("no " << id);
    return j;
}

std::set<std::string> Ids(const std::vector<looks::Owned>& owned) {
    std::set<std::string> out;
    for (const looks::Owned& o : owned) out.insert(o.item);
    return out;
}

}  // namespace

TEST_CASE("every look the achievements give is a WARDROBE item: ids, pictures, each character's own", "[achievements][looks]") {
    const Catalogue cat = Real();
    const season::Catalogue shop = Season();
    const std::vector<season::Item> items = looks::Items(cat);
    std::set<std::string> ids;
    for (const season::Item& it : items) {
        INFO(it.id);
        CHECK(it.id.rfind(looks::kPrefix, 0) == 0);
        CHECK(it.id.size() <= 32);
        CHECK(std::all_of(it.id.begin(), it.id.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; }));
        CHECK(ids.insert(it.id).second);
        CHECK(shop.Find(it.id) == nullptr);  // never one of the server's
        CHECK(it.hidden);
        CHECK(it.price == 0);
        CHECK(it.metal >= 1);
        CHECK(it.metal <= 4);
        CHECK_FALSE(it.achievement.empty());
        CHECK((it.kind == season::Kind::Title || it.kind == season::Kind::Plate || it.kind == season::Kind::Badge || it.kind == season::Kind::Colour));
        if (it.kind == season::Kind::Title) CHECK_FALSE(it.text.empty());
        if (it.kind == season::Kind::Plate) CHECK(it.colors.size() >= 2);  // a banner's too: what a PC without the picture draws
        if (it.kind == season::Kind::Badge) CHECK_FALSE(it.icon.empty());
        if (!it.picture.empty()) {
            const std::string& p = it.picture;
            const bool named = cat.FindPicture(p) != nullptr;
            CHECK((named || p.rfind("slot:", 0) == 0 || p.rfind("item:0x", 0) == 0 ||
                   (p.rfind("bust:", 0) == 0 && cat.FindCharacter(p.substr(5)) != nullptr)));
        }
        CHECK(looks::IsLook(cat, it.id));
    }
    // Each playable character: five pieces and the master title; CAREER's badge one a metal (I, III, IV, V).
    for (const CharacterName& ch : cat.characters) {
        INFO(ch.id);
        CHECK(cat.mastery_looks.count(ch.id) == 1);
        for (const char* kind : {"emblem", "plate", "colour", "title", "banner", "master"})
            CHECK(ids.count("ach-mas-" + ch.id + "-" + kind) == 1);
    }
    for (const char* step : {"1", "3", "4", "5"}) CHECK(ids.count(std::string("ach-car-kills-badge-") + step) == 1);
    CHECK(ids.count("ach-car-kills-badge-2") == 0);
    // Every named picture's part lies inside its texture (the loader checks; here: they are the shipped ones).
    for (const auto& [name, pic] : cat.pictures) {
        INFO(name);
        CHECK(pic.rect[2] <= pic.width);
        CHECK(pic.rect[3] <= pic.height);
    }
    // The season's hidden items with a picture name one of the same table.
    for (const season::Item& it : shop.items)
        if (!it.picture.empty()) CHECK(cat.FindPicture(it.picture) != nullptr);
    // Joined to the season's catalogue they resolve, and a look made of them survives Known() (the partner's PC).
    season::Catalogue both = shop;
    looks::AddTo(both, cat);
    CHECK(both.items.size() == shop.items.size() + items.size());
    season::Look l;
    l.title = "ach-feat-flawless-title";
    l.plate = "ach-car-kills-banner";
    l.badge = "ach-sec-mirror-emblem";
    l.colour = "ach-mas-chris-colour";
    CHECK(season::Known(both, l) == l);
    CHECK(season::Known(shop, l).Plain());  // an older PC drops them
    const season::Item* banner = both.Find("ach-car-kills-banner");
    REQUIRE(banner != nullptr);
    CHECK(banner->kind == season::Kind::Plate);
    CHECK(banner->picture == "mob");
    CHECK(banner->metal == 4);
    CHECK(banner->shine);
    CHECK(both.Find("ach-mas-jill-title")->text == "Master of Unlocking");
    CHECK(both.Find("ach-mas-jill-master")->text == "Jill Master");
    CHECK(both.Find("ach-mas-jill-emblem")->picture == "bust:jill");
    CHECK(both.Find("ach-sec-reliable-emblem")->picture == "item:0x010B");
    CHECK(both.Find("ach-feat-flawless-title")->metal == 3);  // gold
}

TEST_CASE("the looks' loader refuses what can't be drawn or given, saying why", "[achievements][looks]") {
    CHECK(Refused([](nlohmann::json& j) { Ach(j, "feat-flawless")["title"] = "Ghost"; }, "of before"));
    CHECK(Refused([](nlohmann::json& j) { Ach(j, "feat-flawless")["items"] = {"ach-title-champ"}; }, "not `items`"));
    CHECK(Refused([](nlohmann::json& j) { Ach(j, "lad-champ")["gives"] = nlohmann::json::array({{{"kind", "title"}, {"text", "X"}}}); }, "not `gives`"));
    CHECK(Refused([](nlohmann::json& j) { Ach(j, "feat-perfect")["gives"][1]["picture"] = "nowhere"; }, "unknown picture"));
    CHECK(Refused([](nlohmann::json& j) { Ach(j, "car-kills")["gives"][2]["tier"] = 6; }, "tier it doesn't have"));
    CHECK(Refused([](nlohmann::json& j) { Ach(j, "feat-flawless")["gives"][0]["kind"] = "hat"; }, "unknown kind"));
    CHECK(Refused([](nlohmann::json& j) { Ach(j, "feat-chain")["gives"][0]["colors"] = {"#fff"}; }, "#rrggbb"));
    CHECK(Refused([](nlohmann::json& j) { j["mastery_looks"]["chris"]["banner"] = "nowhere"; }, "mastery_looks chris"));
    CHECK(Refused([](nlohmann::json& j) { j["pictures"]["mob"]["rect"] = {0, 0, 2048, 576}; }, "outside its texture"));
}

TEST_CASE("who has which: each tier's looks, CAREER's badge in its highest metal, a character's five and the master title", "[achievements][looks]") {
    const Catalogue cat = Real();
    Profile p;
    CHECK(looks::OwnedBy(cat, p).empty());
    p.achievements.earned["car-kills"] = {3, ""};
    CHECK(Ids(looks::OwnedBy(cat, p)) == std::set<std::string>{"ach-car-kills-badge-3", "ach-car-kills-title"});
    p.achievements.earned["car-kills"] = {5, ""};
    CHECK(Ids(looks::OwnedBy(cat, p)) == std::set<std::string>{"ach-car-kills-badge-5", "ach-car-kills-title", "ach-car-kills-banner"});
    CHECK_FALSE(looks::Owns(cat, p, "ach-car-kills-badge-3"));
    CHECK(looks::Owns(cat, p, "ach-car-kills-badge-5"));
    p.achievements.earned["lad-champ"] = {1, "", 3};  // the server's: its looks are season items, none here
    p.achievements.earned[Catalogue::MasteryId("chris", "runs")] = {1, ""};
    std::set<std::string> ids = Ids(looks::OwnedBy(cat, p));
    CHECK(ids.count("ach-mas-chris-emblem") == 1);
    CHECK(ids.count("ach-mas-chris-master") == 0);
    for (const std::string& kind : cat.mastery_kinds) p.achievements.earned[Catalogue::MasteryId("chris", kind)] = {1, ""};
    ids = Ids(looks::OwnedBy(cat, p));
    for (const char* kind : {"emblem", "plate", "colour", "title", "banner", "master"}) CHECK(ids.count(std::string("ach-mas-chris-") + kind) == 1);
    const auto owned = looks::OwnedBy(cat, p);
    const auto master = std::find_if(owned.begin(), owned.end(), [](const looks::Owned& o) { return o.item == "ach-mas-chris-master"; });
    REQUIRE(master != owned.end());
    CHECK(master->from == "Chris Master");
    CHECK(master->achievement == "mas-chris");
    CHECK(master->slot == season::Kind::Title);
}

TEST_CASE("worn looks: the ids of before read as today's, slot by slot, over the season's look", "[achievements][looks]") {
    const Catalogue cat = Real();
    Profile p;
    p.achievements.earned["feat-flawless"] = {1, ""};
    p.achievements.earned["car-kills"] = {5, ""};
    for (const std::string& kind : cat.mastery_kinds) p.achievements.earned[Catalogue::MasteryId("jill", kind)] = {1, ""};
    CHECK(looks::Current(cat, p, "title:feat-flawless", false) == "ach-feat-flawless-title");
    CHECK(looks::Current(cat, p, "title:mas-jill", false) == "ach-mas-jill-master");
    CHECK(looks::Current(cat, p, "badge:car-kills:4", false) == "ach-car-kills-badge-5");  // its metal now
    CHECK(looks::Current(cat, p, "badge:car-kills:5", false) == "ach-car-kills-badge-5");
    CHECK(looks::Current(cat, p, "ach-car-kills-badge-1", false) == "ach-car-kills-badge-5");
    CHECK(looks::Current(cat, p, "ach-feat-sidearm-title", false).empty());  // not earned
    CHECK(looks::Current(cat, p, "ach-feat-sidearm-title", true) == "ach-feat-sidearm-title");  // developer mode
    CHECK(looks::Current(cat, p, "nonsense", true).empty());

    p.achievements.title = "title:feat-flawless";
    p.achievements.badge = "badge:car-kills:4";
    p.achievements.earned["feat-sidearm"] = {1, ""};
    p.achievements.plate = "ach-feat-sidearm-title";  // a title in the plate's slot: dropped
    season::Look worn = looks::Worn(cat, p, false);
    CHECK(worn.title == "ach-feat-flawless-title");
    CHECK(worn.badge == "ach-car-kills-badge-5");
    CHECK(worn.plate.empty());

    // One look a slot: the PC's over the season's, the rest the season's.
    season::Look server;
    server.plate = "s1-plate-ember";
    server.title = "s1-title-x";
    server.tier = "gold";
    const season::Look shown = looks::Combined(server, worn);
    CHECK(shown.plate == "s1-plate-ember");
    CHECK(shown.title == "ach-feat-flawless-title");
    CHECK(shown.badge == "ach-car-kills-badge-5");
    CHECK(shown.tier == "gold");

    // Toggle: on in its slot, off again; not theirs: nothing (any with developer mode).
    p.achievements = {};
    p.achievements.earned["feat-hexed"] = {1, ""};
    CHECK(looks::Toggle(cat, p, "ach-feat-hexed-plate", false) == season::Kind::Plate);
    CHECK(p.achievements.plate == "ach-feat-hexed-plate");
    CHECK(looks::Toggle(cat, p, "ach-feat-hexed-plate", false) == season::Kind::Plate);
    CHECK(p.achievements.plate.empty());
    CHECK_FALSE(looks::Toggle(cat, p, "ach-feat-perfect-banner", false));
    CHECK(looks::Toggle(cat, p, "ach-feat-perfect-banner", true) == season::Kind::Plate);
    CHECK(p.achievements.plate == "ach-feat-perfect-banner");
    CHECK_FALSE(looks::Toggle(cat, p, "s1-plate-ember", true));  // the server's: the WARDROBE's own way
}

TEST_CASE("Y on a tile: all its looks on, one a slot, then all off", "[achievements][looks]") {
    const Catalogue cat = Real();
    Profile p;
    CHECK(looks::TileLooks(cat, p, "feat-hexed", false).empty());
    CHECK_FALSE(looks::ToggleTile(cat, p, "feat-hexed", false));
    p.achievements.earned["feat-hexed"] = {1, ""};
    CHECK(looks::TileLooks(cat, p, "feat-hexed", false) == std::vector<std::string>{"ach-feat-hexed-plate", "ach-feat-hexed-title"});
    CHECK(looks::ToggleTile(cat, p, "feat-hexed", false));
    CHECK(p.achievements.plate == "ach-feat-hexed-plate");
    CHECK(p.achievements.title == "ach-feat-hexed-title");
    CHECK(looks::TileWorn(cat, p, "feat-hexed", false));
    CHECK_FALSE(looks::ToggleTile(cat, p, "feat-hexed", false));
    CHECK(p.achievements.plate.empty());
    CHECK(p.achievements.title.empty());
    // A character's: a banner over their plate, the master title over their own.
    for (const std::string& kind : cat.mastery_kinds) p.achievements.earned[Catalogue::MasteryId("chris", kind)] = {1, ""};
    CHECK(looks::TileLooks(cat, p, "mas-chris", false) ==
          std::vector<std::string>{"ach-mas-chris-banner", "ach-mas-chris-master", "ach-mas-chris-emblem", "ach-mas-chris-colour"});
    // CAREER's: the badge in its metal now, the title, the banner.
    p.achievements.earned["car-kills"] = {4, ""};
    CHECK(looks::TileLooks(cat, p, "car-kills", false) == std::vector<std::string>{"ach-car-kills-title", "ach-car-kills-badge-4"});
    CHECK(looks::TileLooks(cat, p, "car-kills", true) ==
          std::vector<std::string>{"ach-car-kills-banner", "ach-car-kills-title", "ach-car-kills-badge-5"});
}

TEST_CASE("what each achievement says it gives, and what its card names", "[achievements][looks]") {
    const Catalogue cat = Real();
    CHECK(looks::GivesText(cat, *cat.Find("car-kills")) ==
          "Gives its skull badge from tier I (bronze; silver at III, gold at IV, platinum at V), the title EXTERMINATOR at III and "
          "the banner THE HORDE at V.");
    CHECK(looks::GivesText(cat, *cat.Find("feat-hexed")) == "Gives the title HEXED and the plate HEX.");
    CHECK(looks::GivesText(cat, *cat.Find("sec-medic")) == "Gives the title FIELD MEDIC and the heal badge in silver.");
    CHECK(looks::GivesText(cat, *cat.Find("lad-champ")).empty());  // the server's: the menus name its season items
    CHECK(looks::CharacterGivesText(cat, "chris") ==
          "Regular: their bust as an icon. Seasoned: the plate CHRIS COLOURS. Showpiece: the name colour CHRIS. Giant Slayer: the title "
          "BOULDER PUNCHER. Distance: their banner. All five: the title CHRIS MASTER.");

    Profile p;
    Earned e;
    e.id = "car-kills";
    e.tier = 3;
    e.had = 0;
    CHECK(looks::NewLooks(cat, p, e) == std::vector<std::string>{"NEW BADGE: MAJINI HUNTER", "BADGE NOW SILVER", "NEW TITLE: EXTERMINATOR"});
    e.tier = 4;
    e.had = 3;
    CHECK(looks::NewLooks(cat, p, e) == std::vector<std::string>{"BADGE NOW GOLD"});
    e.id = "feat-perfect";
    e.tier = 1;
    e.had = 0;
    CHECK(looks::NewLooks(cat, p, e) == std::vector<std::string>{"NEW TITLE: PERFECTIONIST", "NEW BANNER: PERFECT"});
    for (const std::string& kind : cat.mastery_kinds) p.achievements.earned[Catalogue::MasteryId("chris", kind)] = {1, ""};
    e.id = Catalogue::MasteryId("chris", "marathon");
    CHECK(looks::NewLooks(cat, p, e) == std::vector<std::string>{"NEW BANNER: CHRIS", "NEW TITLE: CHRIS MASTER"});
    // Two of Chris's last masteries in one batch (S+ and the boss on one arena): the master title once, on the last card.
    Earned splus = e, boss = e, kills = e;
    splus.id = Catalogue::MasteryId("chris", cat.mastery_kinds[2]);
    boss.id = Catalogue::MasteryId("chris", cat.mastery_kinds[3]);
    kills.id = "car-kills";
    kills.tier = 1;
    const auto batch = looks::NewLooks(cat, p, std::vector<Earned>{splus, kills, boss});
    REQUIRE(batch.size() == 3);
    CHECK(batch[0] == std::vector<std::string>{"NEW NAME COLOUR: CHRIS"});
    CHECK(batch[1] == std::vector<std::string>{"NEW BADGE: MAJINI HUNTER"});
    CHECK(batch[2] == std::vector<std::string>{"NEW TITLE: BOULDER PUNCHER", "NEW TITLE: CHRIS MASTER"});
    e.id = "lad-champ";
    CHECK(looks::NewLooks(cat, p, e).empty());
}

TEST_CASE("a repeating one's count goes on the wire with its title, the WARDROBE's NEW marks go once seen", "[achievements][looks]") {
    const Catalogue cat = Real();
    Profile p;
    p.achievements.earned["lad-champ"] = {1, "", 3};
    CHECK(looks::Repeats(cat, p, "ach-title-champ") == 3);
    CHECK(looks::Repeats(cat, p, "ach-title-podium") == 0);  // not earned
    CHECK(looks::Repeats(cat, p, "ach-feat-flawless-title") == 0);

    season::Look l;
    l.title = "ach-title-champ";
    l.plate = "ach-mas-chris-banner";
    l.count = 3;
    const std::string wire = season::LookWire(l, "");
    CHECK(wire == "p=ach-mas-chris-banner;t=ach-title-champ;n=3");
    season::Look back;
    REQUIRE(season::ParseLookWire(wire, &back, nullptr));
    CHECK(back == l);
    l.count = 1;
    CHECK(season::LookWire(l, "").find("n=") == std::string::npos);  // once: no count
    REQUIRE(season::ParseLookWire("t=ach-title-champ;n=zz", &back, nullptr));  // a bad count drops alone
    CHECK(back.count == 0);
    CHECK(back.title == "ach-title-champ");

    // NEW: every look had and not looked at (the server's owned too), then none.
    p.achievements.earned["feat-flawless"] = {1, ""};
    const auto unseen = looks::Unseen(cat, p, {"s1-plate-ember"});
    CHECK(unseen == std::vector<std::string>{"ach-feat-flawless-title", "s1-plate-ember"});
    CHECK(looks::MarkSeen(p, unseen));
    CHECK(looks::Unseen(cat, p, {"s1-plate-ember"}).empty());
    CHECK_FALSE(looks::MarkSeen(p, unseen));
}

// The desk card wardrobe (2026-12-14, the user: "the wardrobe should be applied to the leaderboards too"): the boards'
// server shows a worn look only when the wallet's claims have it, by its own copy of the looks (PC_LOOKS in
// achievements_data.ts, written by scripts/achievements_sync.py). It must name every look the game has, in its slot, from
// the same claims: a look the game wears that the table lacks would never show on the boards.
TEST_CASE("the boards' server knows every look and the claims that give it, as the game does", "[achievements][looks]") {
    const Catalogue cat = Real();
    std::ifstream in(test::ConfigDir().parent_path() / "server" / "supabase" / "functions" / "_shared" / "achievements_data.ts",
                     std::ios::binary);
    REQUIRE(in.good());
    std::string line;
    bool inside = false;
    std::map<std::string, std::pair<std::string, std::map<std::string, int>>> server;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("export const PC_LOOKS", 0) == 0) {
            inside = true;
            continue;
        }
        if (!inside) continue;
        if (line == "};") break;
        // `  "ach-car-kills-title": {"slot": "title", "needs": {"car-kills": 3}},`
        const auto colon = line.find("\": {");
        REQUIRE(colon != std::string::npos);
        const std::string id = line.substr(line.find('"') + 1, colon - line.find('"') - 1);
        const auto entry = nlohmann::json::parse(line.substr(colon + 3, line.rfind('}') - colon - 2), nullptr, false);
        INFO(line);
        REQUIRE(entry.is_object());
        std::map<std::string, int> needs;
        for (const auto& [k, v] : entry.at("needs").items()) needs[k] = v.get<int>();
        server[id] = {entry.at("slot").get<std::string>(), needs};
    }
    REQUIRE(inside);

    const std::vector<season::Item> items = looks::Items(cat);
    CHECK(server.size() == items.size());
    for (const season::Item& it : items) {
        INFO(it.id);
        const auto found = server.find(it.id);
        REQUIRE(found != server.end());
        CHECK(found->second.first == season::KindName(it.kind));
        std::map<std::string, int> needs;
        for (const auto& [id, tier] : looks::Needs(cat, it.id)) needs[id] = tier;
        CHECK_FALSE(needs.empty());
        CHECK(found->second.second == needs);
    }
    // What a few stand on, in the game's words.
    using Needs = std::vector<std::pair<std::string, int>>;
    CHECK(looks::Needs(cat, "ach-car-kills-title") == Needs{{"car-kills", 3}});
    CHECK(looks::Needs(cat, "ach-car-kills-badge-4") == Needs{{"car-kills", 4}});
    CHECK(looks::Needs(cat, "ach-mas-chris-master").size() == cat.mastery_kinds.size());
    CHECK(looks::Needs(cat, "ach-title-champ").empty());  // LADDER's: the server's own item
    CHECK(looks::Needs(cat, "s1-plate-ember").empty());   // the season's
}
