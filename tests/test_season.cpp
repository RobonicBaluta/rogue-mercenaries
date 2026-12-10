// The Season Shop's client side (rm/season.h; the user's answers on the Season Shop and VIP workshop, 2026-12-10):
// configs/season.json read with the same checks as scripts/season_sync.py, functions/season's answers, the request
// bodies, the look that travels in the lobby's member data, the words the SHOP shows, and the Steam link's QR code.
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>
#include <string>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "rm/leaderboard.h"
#include "rm/season.h"
#include "test_support.h"

using namespace rm;
using namespace rm::season;

namespace {

std::string SeasonText() {
    std::ifstream in(test::ConfigDir() / "season.json", std::ios::binary);
    std::stringstream s;
    s << in.rdbuf();
    return s.str();
}

Catalogue RealCatalogue() {
    std::string error;
    const auto c = LoadCatalogue(SeasonText(), &error);
    INFO(error);
    REQUIRE(c.has_value());
    return *c;
}

// season.json with one edit, to show each check bites.
std::string Edited(const std::function<void(nlohmann::json&)>& edit) {
    nlohmann::json j = nlohmann::json::parse(SeasonText(), nullptr, true, true);
    edit(j);
    return j.dump();
}

std::string LoadError(const std::string& text) {
    std::string error;
    const auto c = LoadCatalogue(text, &error);
    return c ? std::string() : error;
}

nlohmann::json& ItemById(nlohmann::json& j, const std::string& id) {
    auto& items = j["items"];
    const auto it = std::find_if(items.begin(), items.end(), [&](const nlohmann::json& i) { return i["id"] == id; });
    INFO("item " << id);
    REQUIRE(it != items.end());
    return *it;
}

leaderboard::Identity Who() {
    leaderboard::Identity who;
    who.id = "0b6f5d1e-3c2a-4d7e-9f10-2a3b4c5d6e7f";
    who.secret = std::string(64, 'a');
    who.name = "OSO";
    return who;
}

const char* kState = R"({
  "season": {"id": 1, "name": "Winter", "year": 2026, "starts_at": "2026-12-10T12:00:00Z", "ends_at": "2027-03-01T00:00:00Z", "test": true},
  "tag": "RM-7K2QD", "linked": false,
  "wallet": {"balance": 12480330, "earned": 13930330, "lifetime": 13930330, "held": 1200000, "today": 1450000, "day_full": 2000000},
  "tier": {"id": "gold", "name": "Gold", "eur": 15, "next_id": "platinum", "next_eur": 20},
  "look": {"plate": "w1-plate-heat", "title": null, "badge": "w1-badge-wolf", "colour": "w1-colour-sun"},
  "owned": [{"item": "w1-plate-heat", "season": 1, "via": "buy"}, {"item": "w1-badge-wolf", "season": 1, "via": "gift"},
            {"item": "w1-colour-sun", "season": 1, "via": "buy"}],
  "shop": [{"item": "w1-plate-heat", "kind": "plate", "name": "Kijuju Heat", "price": 1500000, "season": 1, "sort": 30},
           {"item": "w1-badge-reaper", "kind": "badge", "name": "Reaper", "price": "150000", "season": 1, "sort": 1},
           {"item": "w1-hat-odd", "kind": "hat", "name": "Not a kind yet", "price": 5, "season": 1, "sort": 2}],
  "contracts": {"week": "2026-W50", "ends_at": "2026-12-14T00:00:00Z",
                "goals": [{"slot": 1, "text": "Clear 12 arenas as Sheva", "target": 12, "progress": 5, "done": false, "reward": 500000},
                          {"slot": 2, "text": "Beat Popokarimu", "target": 1, "progress": 1, "done": true, "reward": 500000},
                          {"slot": 3, "text": "Score 50000 in a daily", "target": 50000, "progress": 31200, "done": false, "reward": 500000}]},
  "gifts_left": 3
})";

}  // namespace

TEST_CASE("season.json: Season 1 Winter, its 18 shop items, the summit set and the five supporter metals", "[season]") {
    const Catalogue c = RealCatalogue();
    CHECK(c.currency == "BOUNTY");
    CHECK(c.rules.day_full == 2000000);
    CHECK(c.rules.past_day_full == Catch::Approx(0.25));
    CHECK(c.rules.review_run == 1000000);
    CHECK(c.rules.review_day == 3000000);
    CHECK(c.rules.daily_first_mult == Catch::Approx(2.0));
    CHECK(c.rules.online_mult == Catch::Approx(1.10));
    CHECK(c.rules.gifts_per_day == 3);

    REQUIRE(c.tiers.size() == 5);  // the user: five tiers, x = 5 EUR
    for (std::size_t i = 0; i < c.tiers.size(); ++i) CHECK(c.tiers[i].eur == 5 * static_cast<int>(i + 1));
    CHECK(c.FindTier("diamond")->name == "Diamond");
    CHECK(c.FindTier("wood") == nullptr);

    REQUIRE(c.FindSeason(1) != nullptr);
    CHECK(c.FindSeason(1)->name == "Winter");

    int on_sale = 0;
    for (const Item& item : c.items)
        if (!item.hidden && item.kind != Kind::Set) ++on_sale;
    CHECK(on_sale == 18);
    const Item* summit = c.Find("w1-summit");
    REQUIRE(summit != nullptr);
    CHECK(summit->kind == Kind::Set);
    CHECK(summit->price == 15000000);  // the user: the summit at 15M
    CHECK(summit->grants.size() == 3);
    for (const std::string& g : summit->grants) {
        const Item* given = c.Find(g);
        REQUIRE(given != nullptr);
        CHECK(given->hidden);
    }
    CHECK(c.Find("w1-plate-sun")->shine);
    CHECK(c.Find("w1-plate-sun")->ink == 0x1d0f02u);
    CHECK(c.Find("w1-plate-heat")->style == "stripes");
    CHECK(c.Find("w1-plate-heat")->colors == std::vector<std::uint32_t>{0x8a4a12u, 0x1d0f02u});
    CHECK(c.Find("w1-colour-ice")->glow == 0x3aa8ffu);
    CHECK(c.Find("w1-title-last")->text == "Last One Standing");
}

TEST_CASE("season.json: every badge's icon is in configs/icons", "[season]") {
    const Catalogue c = RealCatalogue();
    for (const Item& item : c.items) {
        if (item.kind != Kind::Badge) continue;
        INFO(item.id);
        CHECK(std::filesystem::exists(test::ConfigDir() / "icons" / (item.icon + ".png")));
    }
}

TEST_CASE("season.json: the checks catch a broken catalogue", "[season]") {
    CHECK(LoadError(Edited([](nlohmann::json& j) { j["schema"] = 2; })).find("schema") != std::string::npos);
    CHECK(LoadError(Edited([](nlohmann::json& j) { ItemById(j, "w1-badge-wolf")["id"] = "w1-badge-reaper"; }))
              .find("twice") != std::string::npos);
    CHECK(LoadError(Edited([](nlohmann::json& j) { ItemById(j, "w1-badge-wolf")["id"] = "W1 Wolf"; })).find("bad item id") !=
          std::string::npos);
    CHECK(LoadError(Edited([](nlohmann::json& j) { ItemById(j, "w1-badge-wolf").erase("price"); })).find("no price") !=
          std::string::npos);
    CHECK(LoadError(Edited([](nlohmann::json& j) { ItemById(j, "w1-badge-wolf")["kind"] = "hat"; })).find("unknown kind") !=
          std::string::npos);
    CHECK(LoadError(Edited([](nlohmann::json& j) { ItemById(j, "w1-badge-wolf")["season"] = 9; })).find("no listed season") !=
          std::string::npos);
    CHECK(LoadError(Edited([](nlohmann::json& j) { ItemById(j, "w1-plate-heat")["colors"] = nlohmann::json::array({"#8a4a12"}); }))
              .find("two colours") != std::string::npos);
    CHECK(LoadError(Edited([](nlohmann::json& j) { ItemById(j, "w1-colour-ice")["glow"] = "blue"; })).find("#rrggbb") !=
          std::string::npos);
    CHECK(LoadError(Edited([](nlohmann::json& j) { ItemById(j, "w1-summit")["grants"].push_back("w1-plate-gone"); }))
              .find("isn't listed") != std::string::npos);
    CHECK(LoadError(Edited([](nlohmann::json& j) { ItemById(j, "w1-summit")["grants"].push_back("w1-plate-heat"); }))
              .find("hidden") != std::string::npos);
    CHECK(LoadError(Edited([](nlohmann::json& j) { j["tiers"][1]["eur"] = 5; })).find("go up") != std::string::npos);
    CHECK(LoadError(Edited([](nlohmann::json& j) { ItemById(j, "w1-title-kijuju")["text"] = std::string(25, 'x'); }))
              .find("24") != std::string::npos);
    CHECK(LoadError("[1, 2]").find("object") != std::string::npos);
    CHECK(LoadError(Edited([](nlohmann::json&) {})).empty());
}

TEST_CASE("The season's state: wallet, tier, look, owned, the shop by its order, the week's contracts", "[season]") {
    State s;
    std::string error;
    REQUIRE(ParseState(kState, &s, &error));
    CHECK(s.in_season);
    CHECK(s.season_id == 1);
    CHECK(s.season_name == "Winter");
    CHECK(s.test);
    CHECK(s.tag == "RM-7K2QD");
    CHECK_FALSE(s.linked);
    CHECK(s.balance == 12480330);
    CHECK(s.held == 1200000);
    CHECK(s.today == 1450000);
    CHECK(s.tier == "gold");
    CHECK(s.next_eur == 20);
    CHECK(s.look.plate == "w1-plate-heat");
    CHECK(s.look.title.empty());  // null: nothing in that slot
    CHECK(s.look.tier == "gold");
    CHECK(s.Owns("w1-badge-wolf"));
    CHECK_FALSE(s.Owns("w1-badge-reaper"));
    REQUIRE(s.shop.size() == 2);  // a kind this game doesn't know is skipped
    CHECK(s.shop[0].item == "w1-badge-reaper");  // by sort
    CHECK(s.shop[0].price == 150000);           // a bigint that came as text
    CHECK(s.week == "2026-W50");
    REQUIRE(s.goals.size() == 3);
    CHECK(s.goals[1].done);
    CHECK(s.goals[2].progress == 31200);
    CHECK(s.gifts_left == 3);
}

TEST_CASE("Between seasons and broken answers", "[season]") {
    State s;
    std::string error;
    REQUIRE(ParseState(R"({"season": null, "tag": "RM-0000Z", "wallet": {"lifetime": 900}})", &s, &error));
    CHECK_FALSE(s.in_season);
    CHECK(s.lifetime == 900);
    CHECK(SeasonLine(s, "2026-12-10T12:00:00Z") == "BETWEEN SEASONS");

    CHECK_FALSE(ParseState("<html>", &s, &error));
    CHECK_FALSE(error.empty());
    REQUIRE(ParseState(R"({"tag": "rm-lower"})", &s, &error));
    CHECK(s.tag.empty());  // not a tag: never shown or sent
}

TEST_CASE("Request bodies carry the player's id, secret and the action", "[season]") {
    const leaderboard::Identity who = Who();
    const auto state = nlohmann::json::parse(StateBody(who));
    CHECK(state["id"] == who.id);
    CHECK(state["secret"] == who.secret);
    CHECK(state["action"] == "state");
    CHECK_FALSE(state.contains("name"));

    const auto buy = nlohmann::json::parse(BuyBody(who, "w1-summit"));
    CHECK(buy["action"] == "buy");
    CHECK(buy["item"] == "w1-summit");

    const auto equip = nlohmann::json::parse(EquipBody(who, Kind::Colour, "w1-colour-ice"));
    CHECK(equip["slot"] == "colour");
    CHECK(equip["item"] == "w1-colour-ice");
    const auto off = nlohmann::json::parse(EquipBody(who, Kind::Title, ""));
    CHECK(off["item"].is_null());

    const auto gift = nlohmann::json::parse(GiftBody(who, "w1-badge-star", "0f2c7a4e-9b1d-4c3e-8a5f-6d7e8f901234"));
    CHECK(gift["action"] == "gift");
    CHECK(gift["to_player"] == "0f2c7a4e-9b1d-4c3e-8a5f-6d7e8f901234");
    CHECK_FALSE(gift.contains("to"));
    CHECK(nlohmann::json::parse(LinkBody(who))["action"] == "link");

    std::vector<std::string> many(130, "0b6f5d1e-3c2a-4d7e-9f10-2a3b4c5d6e7f");
    CHECK(nlohmann::json::parse(LooksBody(many))["p_players"].size() == 100);
    const auto board = nlohmann::json::parse(SeasonBoardBody(true, "", 50));
    CHECK(board["p_kind"] == "lifetime");
    CHECK(board["p_player"].is_null());
    CHECK(nlohmann::json::parse(ProfileBody(who.id))["p_player"] == who.id);
}

TEST_CASE("The server's 404s and 503 read as what they are", "[season]") {
    CHECK(ActionOutcome(404, R"({"ok":false,"reason":"no such item"})") == Outcome::NotOnSale);
    CHECK(ActionOutcome(404, R"({"ok":false,"reason":"no such player"})") == Outcome::NoSuchTag);
    CHECK(ActionOutcome(404, R"({"ok":false,"reason":"register first"})") == Outcome::NotRegistered);
    CHECK(ActionOutcome(503, R"({"ok":false,"reason":"no season is on"})") == Outcome::NoSeason);
    CHECK(OutcomeText(Outcome::NoSeason) == "THE SEASON HAS ENDED");
    CHECK(ActionOutcome(503, "") == Outcome::Retry);
}

TEST_CASE("A wrong type in season.json is refused, not thrown", "[season]") {
    std::string error;
    CHECK_FALSE(LoadCatalogue(R"({"schema": 1, "rules": {"gifts_per_day": "3"}, "tiers": [], "seasons": [], "items": []})", &error));
    CHECK(error.find("season.json") == 0);
    CHECK_FALSE(LoadCatalogue(R"({"schema": "1"})", &error));
    CHECK_FALSE(LoadCatalogue(R"({"schema": 1, "currency": 5})", &error));
}

TEST_CASE("Buy, equip and gift answers become the SHOP's words", "[season]") {
    CHECK(ActionOutcome(200, R"({"balance": 5})") == Outcome::Done);
    CHECK(ActionOutcome(403, R"({"why": "link"})") == Outcome::NeedLink);
    CHECK(ActionOutcome(403, R"({"error": "wrong secret"})") == Outcome::Denied);
    CHECK(ActionOutcome(402, "{}") == Outcome::NotEnough);
    CHECK(ActionOutcome(409, "{}") == Outcome::OwnedAlready);
    CHECK(ActionOutcome(410, "{}") == Outcome::NotOnSale);
    CHECK(ActionOutcome(422, "{}") == Outcome::NotGiftable);
    CHECK(ActionOutcome(429, "{}") == Outcome::TooManyGifts);
    CHECK(ActionOutcome(404, R"({"reason": "register first"})") == Outcome::NotRegistered);
    CHECK(ActionOutcome(404, R"({"why": "tag"})") == Outcome::NoSuchTag);
    CHECK(ActionOutcome(0, "") == Outcome::Retry);
    CHECK(ActionOutcome(503, "") == Outcome::Retry);
    CHECK(ActionOutcome(400, "{}") == Outcome::Failed);
    CHECK(OutcomeText(Outcome::NeedLink).find("STEAM") != std::string::npos);
    CHECK(OutcomeText(Outcome::Done).empty());
}

TEST_CASE("The public reads: looks, the season board, a profile, the supporters, a run's pay", "[season]") {
    const auto looks = ParseLooks(R"([{"player": "a", "plate": "w1-plate-sun", "title": "w1-title-summit", "badge": null,
        "colour": null, "tier": "diamond", "seasons": [1], "summits": [1]}, {"player": "b"}])");
    REQUIRE(looks.size() == 2);
    CHECK(looks.at("a").plate == "w1-plate-sun");
    CHECK(looks.at("a").summits == std::vector<int>{1});
    CHECK(looks.at("b").Plain());

    const auto board = ParseSeasonBoard(R"([{"place": 1, "player": "a", "name": "OSO", "amount": "31000000", "mine": false},
        {"place": 212, "player": "b", "name": "ME", "amount": 40, "mine": true}])");
    REQUIRE(board.size() == 2);
    CHECK(board[0].amount == 31000000);
    CHECK(board[1].mine);

    const auto profile = ParseProfileCard(R"([{"name": "OSO", "tag_shown": false, "lifetime": 9000000, "earned": 400,
        "seasons": [{"id": 1, "name": "Winter", "year": 2026, "earned": 9000000, "summit": true}], "tier": "gold", "runs": 81,
        "since": "2026-12-02T10:00:00Z"}])");
    REQUIRE(profile.has_value());
    CHECK(profile->runs == 81);
    REQUIRE(profile->seasons.size() == 1);
    CHECK(profile->seasons[0].summit);
    CHECK_FALSE(ParseProfileCard("[]").has_value());

    const auto supporters = ParseSupporters(R"([{"name": "Chelas", "tier": "diamond"}, {"name": "", "tier": "gold"}])");
    REQUIRE(supporters.size() == 1);
    CHECK(supporters[0].tier == "diamond");

    const auto pay = ParseRunPay(R"({"id": "r", "bounty": {"amount": 84200, "status": "paid", "why": "",
        "contracts": ["Beat Popokarimu"]}})");
    REQUIRE(pay.has_value());
    CHECK(pay->amount == 84200);
    CHECK(pay->contracts == std::vector<std::string>{"Beat Popokarimu"});
    CHECK_FALSE(ParseRunPay(R"({"id": "r"})").has_value());  // an older server: no bounty line
}

TEST_CASE("Amounts, days left and the season's line", "[season]") {
    CHECK(Amount(0) == "0");
    CHECK(Amount(999) == "999");
    CHECK(Amount(1000) == "1,000");
    CHECK(Amount(12480330) == "12,480,330");
    CHECK(Amount(-150000) == "-150,000");
    CHECK(Amount(150000, true) == "150K");
    CHECK(Amount(1500000, true) == "1.5M");
    CHECK(Amount(15000000, true) == "15M");
    CHECK(Amount(1999999, true) == "1.9M");  // never rounded up past what it is
    CHECK(Amount(640, true) == "640");

    CHECK(DaysLeft("2027-03-01T00:00:00Z", "2027-02-28T00:00:00Z") == 1);
    CHECK(DaysLeft("2027-03-01T00:00:00Z", "2027-02-27T23:00:00Z") == 2);
    CHECK(DaysLeft("2027-03-01T00:00:00Z", "2026-12-31T00:00:00Z") == 60);
    CHECK(DaysLeft("2027-03-01T00:00:00Z", "2027-03-02T00:00:00Z") == 0);
    CHECK(DaysLeft("2027-03-01 00:00:00+00", "2027-02-20T00:00:00.123Z") == 9);
    CHECK(DaysLeft("soon", "2027-02-20T00:00:00Z") == -1);

    State s;
    std::string error;
    REQUIRE(ParseState(kState, &s, &error));
    CHECK(SeasonLine(s, "2026-12-31T00:00:00Z") == "WINTER SEASON (TEST) \xC2\xB7 60 DAYS LEFT");
    s.test = false;
    CHECK(SeasonLine(s, "2027-02-28T12:00:00Z") == "WINTER SEASON \xC2\xB7 1 DAY LEFT");
}

TEST_CASE("The look online: written and read back, a bad field dropped, an unknown item left out", "[season]") {
    Look look;
    look.plate = "w1-plate-sun";
    look.title = "w1-title-summit";
    look.badge = "w1-badge-crown";
    look.colour = "w1-colour-ice";
    look.tier = "platinum";
    const std::string id = "0f2c7a4e-9b1d-4c3e-8a5f-6d7e8f901234";
    const std::string wire = LookWire(look, id);
    CHECK(wire == "p=w1-plate-sun;t=w1-title-summit;b=w1-badge-crown;c=w1-colour-ice;v=platinum;i=" + id);
    // The season tag never goes out (lobby data is public; the tag claims the Discord role).
    CHECK(LookWire(look, "RM-7K2QD").find("RM-") == std::string::npos);
    Look back;
    std::string tag;
    REQUIRE(ParseLookWire(wire, &back, &tag));
    CHECK(back.plate == look.plate);
    CHECK(back.title == look.title);
    CHECK(back.badge == look.badge);
    CHECK(back.colour == look.colour);
    CHECK(back.tier == look.tier);
    CHECK(tag == id);
    CHECK(PlayerIdText(id));
    CHECK_FALSE(PlayerIdText("0F2C7A4E-9B1D-4C3E-8A5F-6D7E8F901234"));
    CHECK_FALSE(PlayerIdText("RM-7K2QD"));
    CHECK_FALSE(PlayerIdText("0f2c7a4e-9b1d-4c3e-8a5f-6d7e8f90123"));

    CHECK(LookWire(Look{}, "").empty());
    REQUIRE(ParseLookWire("", &back, &tag));
    CHECK(back.Plain());

    REQUIRE(ParseLookWire("p=W1 PLATE;b=w1-badge-wolf;z=future;i=nope;g=RM-7K2QD", &back, &tag));
    CHECK(back.plate.empty());  // not an id: dropped alone
    CHECK(back.badge == "w1-badge-wolf");
    CHECK(tag.empty());
    CHECK_FALSE(ParseLookWire("garbage without fields", &back, &tag));

    const Catalogue c = RealCatalogue();
    Look mixed;
    mixed.plate = "w9-plate-from-a-newer-mod";
    mixed.title = "w1-badge-wolf";  // the wrong kind for the slot
    mixed.badge = "w1-badge-crown";
    mixed.tier = "wood";
    const Look known = Known(c, mixed);
    CHECK(known.plate.empty());
    CHECK(known.title.empty());
    CHECK(known.badge == "w1-badge-crown");
    CHECK(known.tier.empty());
}

TEST_CASE("The Steam link's QR code: square, finder patterns in three corners", "[season]") {
    int size = 0;
    const std::string url = "https://thnvcpqrmradrzxktisc.supabase.co/functions/v1/steam-link?c=7K2QD9XA";
    const std::vector<bool> m = QrModules(url, &size);
    REQUIRE(size >= 21);
    REQUIRE(m.size() == static_cast<std::size_t>(size) * static_cast<std::size_t>(size));
    CHECK((size - 17) % 4 == 0);  // a QR version's size
    auto at = [&](int x, int y) { return m[static_cast<std::size_t>(y) * static_cast<std::size_t>(size) + static_cast<std::size_t>(x)]; };
    for (const auto [ox, oy] : {std::pair{0, 0}, std::pair{size - 7, 0}, std::pair{0, size - 7}}) {
        CHECK(at(ox, oy));
        CHECK(at(ox + 6, oy + 6));
        CHECK_FALSE(at(ox + 1, oy + 1));  // the white ring
        CHECK(at(ox + 3, oy + 3));        // the dark centre
    }


    int none = 0;
    CHECK(QrModules(std::string(5000, 'x'), &none).empty());  // too long for any QR code
    CHECK(none == 0);
}
