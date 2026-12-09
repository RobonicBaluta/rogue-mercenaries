// S3, the user's "keep" (Smaller Improvements, 2026-12-09): "Every quit and crash keeps the run. From arena 1, and from
// every screen between arenas. The shop, rewards and map come back with the same offers. Only ABANDON RUN ends a run."
// A resume point at the run's start and at each screen between arenas (the results, the reward, the shop, the next route,
// a "?" stop and its pick, a style stage's boxes, both players' screens in co-op): the same offers after it, what is drawn
// after it never what was drawn before, and an older resume point still read.
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "rm/profile.h"
#include "rm/run_resume.h"
#include "test_support.h"

using namespace rm;
using nlohmann::json;

namespace {

// The fixture with a NEW STOCK price and Naira enough to shop.
ContentSources ShopSources() {
    return test::EditFixture([](json&, json&, json&, json&, json& eco) {
        eco["shop"]["restock_price"] = 5;
        eco["run"]["starting_supplies"] = 1000;
    });
}

// One stop, "gift": Naira, or a pick (test_stops.cpp's).
constexpr const char* kStops = R"({"schema_version": 1, "enabled": true, "layer_chance": 1.0, "min_gap": 2,
  "stops": [
    {"id": "gift", "kind": "GIFT", "title": "A Gift", "scene": "A crate.", "weight": 1,
     "choices": [
       {"label": "Take it", "win": {"naira": 500, "text": "Yours."}},
       {"label": "A Legendary pick", "win": {"reward": "legendary", "text": "Pick one."}}]}
  ]})";

ContentSources StopSources() {
    ContentSources src = test::EditFixture([](json&, json&, json&, json&, json& eco) { eco["run"]["arena_count"] = 6; });
    src.stops = kStops;
    return src;
}

ContentSources StyleSources() {
    return test::EditFixture([](json&, json&, json&, json&, json& eco) {
        eco["style"] = {{"enabled", true},
                        {"stages", 3},
                        {"seconds", 100.0},
                        {"step", 100},
                        {"drain", {5, 7, 9, 12, 15}},
                        {"mult", {1.0, 1.5, 2.0, 2.5, 3.0}},
                        {"kill_gain", 30},
                        {"melee_gain", 1.5},
                        {"big_gain", 2.0},
                        {"big_hp", 2000},
                        {"repeat_gain", 0.5},
                        {"variety", 2},
                        {"hit_letters", 1},
                        {"par_per_second", 10},
                        {"par_per_level", 0.25},
                        {"marks", {0.4, 0.6, 0.8, 1.0, 1.3}},
                        {"tiers", {"common", "uncommon", "rare", "epic", "legendary"}},
                        {"wheel", {{"none", {7, 3, 0, 0, 0}}, {"C", {5, 4, 1, 0, 0}}, {"B", {3, 4, 3, 0, 0}}, {"A", {1, 3, 4, 2, 0}},
                                   {"S", {0, 1, 4, 4, 1}}}},
                        {"splus_min", 2},
                        {"splus_max", 3},
                        {"loot", 3},
                        {"named_chance", 0.0}};
    });
}

std::string Text(const WeaponInstance& w) {
    return w.instance_id + ":" + w.base_id + ":" + std::string(RarityName(w.rarity)) + ":" + std::to_string(w.level) + ":" +
           std::to_string(w.affixes.size()) + ":" + std::to_string(w.elements.size());
}

// Everything a reward choice is, its gun's instance included.
std::string Text(const RewardChoice& c) {
    return std::string(RewardKindName(c.kind)) + "/" + std::string(RarityName(c.rarity)) + "/" + c.perk_id + "/" + Text(c.weapon) + "/" +
           std::to_string(c.supplies) + "/" + c.item_id + "x" + std::to_string(c.item_count) + "/" + c.target_instance_id;
}

std::vector<std::string> Texts(const std::vector<RewardChoice>& offer) {
    std::vector<std::string> out;
    for (const RewardChoice& c : offer) out.push_back(Text(c));
    return out;
}

// Everything a shop offer is: what it sells, its price, whether it was bought.
std::vector<std::string> ShopTexts(const std::vector<ShopOffer>& offers) {
    std::vector<std::string> out;
    for (const ShopOffer& o : offers) {
        out.push_back(std::string(ShopOfferKindName(o.kind)) + "/" + std::to_string(o.price) + "/" + (o.purchased ? "bought" : "-") + "/" +
                      std::to_string(o.purchases) + "/" + std::string(RarityName(o.rarity)) + "/" + std::to_string(o.heal_fraction) + "/" +
                      o.perk_id + "/" + o.item_id + "/" + o.target_instance_id + "/" + std::to_string(o.target_level) + "/" + Text(o.weapon) +
                      "/" + (o.restricted ? "restricted" : "-"));
    }
    return out;
}

// The stock as the player sees it: what is for sale and at what price (a new gun's instance id is new whatever it is).
std::vector<std::string> Goods(const std::vector<ShopOffer>& offers) {
    std::vector<std::string> out;
    for (const ShopOffer& o : offers) {
        out.push_back(std::string(ShopOfferKindName(o.kind)) + "/" + std::string(RarityName(o.rarity)) + "/" + o.perk_id + "/" + o.item_id +
                      "/" + o.weapon.base_id + "/" + std::to_string(o.weapon.affixes.size()) + "/" + std::to_string(o.price));
    }
    return out;
}

std::vector<std::string> RouteTexts(const std::vector<RouteChoice>& choices) {
    std::vector<std::string> out;
    for (const RouteChoice& c : choices) {
        out.push_back(c.route_id + "/" + c.curse_perk_id + "/" + std::to_string(c.map_key) + "/" + std::to_string(c.node));
    }
    return out;
}

// Saves the run where it is, leaves it as a quit does and goes on from the point: the run as CONTINUE RUN gives it back.
void SaveQuitContinue(test::Harness& h, double now) {
    REQUIRE(h.rc.SaveResumePoint(R"({"carry":[]})").ok());
    REQUIRE(h.rc.SuspendRun(now, "test").ok());
    REQUIRE_FALSE(h.rc.HasActiveRun());
    REQUIRE(h.rc.CanResumeRun());
    const Result<std::string> adapter = h.rc.ResumeRun();
    INFO(adapter.status().message);
    REQUIRE(adapter.ok());
    CHECK(*adapter == R"({"carry":[]})");
}

// The first offer of the shop it can buy (not restricted, affordable, bought for good): its index after the purchase.
std::size_t BuySomething(test::Harness& h) {
    const auto& offers = h.rc.ShopOffers();
    for (std::size_t i = 0; i < offers.size(); ++i) {
        if (offers[i].restricted || offers[i].kind == ShopOfferKind::Item || offers[i].price > h.rc.state().supplies.balance()) continue;
        if (h.rc.Purchase(i).ok()) return i;
    }
    FAIL("nothing in the shop could be bought");
    return 0;
}

// The value of an event's field as text ("" when it has none).
std::string FieldText(const Event& e, std::string_view key) {
    const FieldValue* v = e.Find(key);
    return v != nullptr && std::holds_alternative<std::string>(*v) ? std::get<std::string>(*v) : std::string();
}

}  // namespace

TEST_CASE("between arenas: the results, the reward, the shop and the route come back as they were left", "[resume]") {
    test::Harness h(test::Load(ShopSources()));
    REQUIRE(h.rc.StartRun("alpha", 42).ok());

    // Arena 1 cleared: its results, the reward it drew waiting behind them.
    const ArenaResult cleared = test::ClearArena(h.rc, 0.0);
    REQUIRE(h.rc.phase() == Phase::ArenaResults);
    REQUIRE_FALSE(h.rc.state().reward_offer.empty());
    const std::vector<std::string> offer = Texts(h.rc.state().reward_offer);
    const int marks = h.rc.state().reward_rank_marks;
    const bool sure = h.rc.state().reward_refine_sure;
    const double shift = h.rc.state().reward_rarity_shift;
    const std::int64_t supplies = h.rc.state().supplies.balance();
    SaveQuitContinue(h, 50.0);
    CHECK(h.rc.phase() == Phase::ArenaResults);
    CHECK(h.rc.state().arena_index == 1);
    REQUIRE(h.rc.state().results.size() == 1);
    CHECK(h.rc.state().results.back().kills == cleared.kills);
    CHECK(h.rc.state().results.back().rating == cleared.rating);
    CHECK(h.rc.state().results.back().score == cleared.score);
    CHECK(Texts(h.rc.state().reward_offer) == offer);
    CHECK(h.rc.state().reward_rank_marks == marks);
    CHECK(h.rc.state().reward_refine_sure == sure);
    CHECK(h.rc.state().reward_rarity_shift == Catch::Approx(shift));
    CHECK_FALSE(h.rc.state().reward_chosen);
    CHECK(h.rc.state().supplies.balance() == supplies);

    // Its reward.
    REQUIRE(h.rc.ContinueToRewards().ok());
    SaveQuitContinue(h, 60.0);
    CHECK(h.rc.phase() == Phase::RewardSelection);
    CHECK(Texts(h.rc.state().reward_offer) == offer);
    CHECK_FALSE(h.rc.state().reward_chosen);
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.phase() == Phase::Shop);

    // The shop, something bought before and after a NEW STOCK.
    (void)BuySomething(h);
    REQUIRE(h.rc.RerollShop().ok());
    const std::size_t bought = BuySomething(h);
    REQUIRE(h.rc.ShopOffers()[bought].purchased);
    const std::vector<std::string> shop = ShopTexts(h.rc.ShopOffers());
    const int restocks = h.rc.state().shop_restocks;
    const int generation = h.rc.state().shop_generation;
    const std::int64_t balance = h.rc.state().supplies.balance();
    const std::int64_t restockPrice = h.rc.ShopRestockPrice();
    const std::size_t weapons = h.rc.state().weapons.size();
    const StringMap<int> perks = h.rc.state().perks;
    SaveQuitContinue(h, 70.0);
    CHECK(h.rc.phase() == Phase::Shop);
    CHECK(h.rc.CanShop());
    CHECK(ShopTexts(h.rc.ShopOffers()) == shop);
    CHECK(h.rc.state().shop_restocks == restocks);
    CHECK(h.rc.state().shop_generation == generation);
    CHECK(h.rc.ShopRestockPrice() == restockPrice);
    CHECK(h.rc.state().supplies.balance() == balance);
    CHECK(h.rc.state().weapons.size() == weapons);
    CHECK(h.rc.state().perks == perks);
    CHECK(h.rc.Purchase(bought).code == ErrorCode::AlreadyBought);  // what was bought stays bought

    // The next route, before it is chosen.
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.phase() == Phase::RouteSelection);
    REQUIRE_FALSE(h.rc.state().route_chosen);
    const std::vector<std::string> routes = RouteTexts(h.rc.RouteChoices());
    REQUIRE_FALSE(routes.empty());
    const int layer = h.rc.state().map_layer, node = h.rc.state().map_node;
    SaveQuitContinue(h, 80.0);
    CHECK(h.rc.phase() == Phase::RouteSelection);
    CHECK_FALSE(h.rc.state().route_chosen);
    CHECK(RouteTexts(h.rc.RouteChoices()) == routes);
    CHECK(h.rc.state().map_layer == layer);
    CHECK(h.rc.state().map_node == node);

    // It plays on: the route, then arena 2.
    REQUIRE(h.rc.ChooseRoute(0, 90.0).ok());
    REQUIRE(h.rc.BeginArena(100.0).ok());
    CHECK(h.rc.state().arena_index == 2);
    CHECK(h.rc.state().map_layer == layer + 1);
}

TEST_CASE("a shop left twice: the same stock each time, and each NEW STOCK after it a new one", "[resume]") {
    test::Harness h(test::Load(ShopSources()));
    REQUIRE(h.rc.StartRun("alpha", 42).ok());
    test::ClearArena(h.rc, 0.0);
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.phase() == Phase::Shop);
    const std::vector<std::string> shown = ShopTexts(h.rc.ShopOffers());

    // Left at the shop: the same stock comes back.
    SaveQuitContinue(h, 40.0);
    REQUIRE(h.rc.phase() == Phase::Shop);
    CHECK(ShopTexts(h.rc.ShopOffers()) == shown);

    // A NEW STOCK, then left again: that stock comes back.
    REQUIRE(h.rc.RerollShop().ok());
    const std::vector<std::string> first = ShopTexts(h.rc.ShopOffers());
    const std::vector<std::string> firstGoods = Goods(h.rc.ShopOffers());
    CHECK(first != shown);
    SaveQuitContinue(h, 50.0);
    REQUIRE(h.rc.phase() == Phase::Shop);
    CHECK(ShopTexts(h.rc.ShopOffers()) == first);
    CHECK(h.rc.state().resumes == 2);

    // The next NEW STOCK is drawn on a stream no earlier visit drew: never the stock the first one showed.
    REQUIRE(h.rc.RerollShop().ok());
    CHECK(Goods(h.rc.ShopOffers()) != firstGoods);
}

TEST_CASE("a crash in the shop: the profile on disk holds the shop as it was", "[resume][persistence]") {
    test::TempDir dir("resume_between");
    const std::filesystem::path main = dir.path() / "profile.json";
    std::vector<std::string> shop;
    std::int64_t balance = 0;
    {
        ProfileStore store(main);
        test::Harness h(test::Load(ShopSources()), store.Load().profile, Capabilities::All(), &store);
        REQUIRE(h.rc.StartRun("alpha", 7).ok());
        test::ClearArena(h.rc, 0.0);
        REQUIRE(h.rc.ContinueToRewards().ok());
        REQUIRE(h.rc.ChooseReward(0).ok());
        (void)BuySomething(h);
        REQUIRE(h.rc.SaveResumePoint(R"({"carry":[[258,1]]})").ok());
        shop = ShopTexts(h.rc.ShopOffers());
        balance = h.rc.state().supplies.balance();
        // The game crashes: no EndRun, no SuspendRun.
    }
    ProfileStore store(main);
    ProfileLoadResult loaded = store.Load();
    REQUIRE(loaded.profile.active_run.has_value());
    test::Harness h(test::Load(ShopSources()), loaded.profile, Capabilities::All(), &store);
    REQUIRE(h.rc.CanResumeRun());
    const Result<std::string> adapter = h.rc.ResumeRun();
    INFO(adapter.status().message);
    REQUIRE(adapter.ok());
    CHECK(*adapter == R"({"carry":[[258,1]]})");
    CHECK(h.rc.phase() == Phase::Shop);
    CHECK(ShopTexts(h.rc.ShopOffers()) == shop);
    CHECK(h.rc.state().supplies.balance() == balance);
    REQUIRE(h.rc.LeaveShop().ok());
    CHECK(h.rc.phase() == Phase::RouteSelection);
}

TEST_CASE("arena 1: a run saved at its start goes on at arena 1 after a quit or a crash", "[resume]") {
    // A quit in arena 1: suspended (not abandoned), arena 1 again.
    test::Harness h;
    REQUIRE(h.rc.StartRun("alpha", 11).ok());
    REQUIRE(h.rc.SaveResumePoint("{}").ok());
    const std::int64_t supplies = h.rc.state().supplies.balance();
    REQUIRE(h.rc.BeginArena(0.0).ok());
    const int budget = h.rc.RemainingEnemies();
    test::KillN(h.rc, 2, 1.0);
    CHECK(h.rc.SaveResumePoint("{}").code == ErrorCode::WrongPhase);  // never in the middle of an arena
    h.sink.Clear();
    REQUIRE(h.rc.SuspendRun(5.0, "match_left").ok());
    REQUIRE(h.sink.Count(EventType::RunSuspended) == 1);
    for (const Event& e : h.sink.events) {
        if (e.type == EventType::RunSuspended) CHECK(FieldText(e, "reason") == "match_left");
    }
    REQUIRE(h.rc.CanResumeRun());
    REQUIRE(h.rc.ResumeRun().ok());
    CHECK(h.rc.phase() == Phase::Idle);
    CHECK(h.rc.state().arena_index == 0);
    CHECK(h.rc.state().arenas.empty());
    CHECK(h.rc.state().results.empty());
    CHECK(h.rc.state().supplies.balance() == supplies);
    REQUIRE(h.rc.BeginArena(10.0).ok());
    CHECK(h.rc.state().arena_index == 1);
    CHECK(h.rc.RemainingEnemies() == budget);

    // A crash in arena 1: the point on disk.
    test::TempDir dir("resume_first");
    const std::filesystem::path main = dir.path() / "profile.json";
    std::string runId;
    {
        ProfileStore store(main);
        test::Harness c(test::LoadFixture(), store.Load().profile, Capabilities::All(), &store);
        REQUIRE(c.rc.StartRun("alpha", 12).ok());
        REQUIRE(c.rc.SaveResumePoint("{}").ok());
        REQUIRE(c.rc.BeginArena(0.0).ok());
        runId = c.rc.state().run_id;
    }
    ProfileStore store(main);
    test::Harness c(test::LoadFixture(), store.Load().profile, Capabilities::All(), &store);
    REQUIRE(c.rc.CanResumeRun());
    REQUIRE(c.rc.ResumeRun().ok());
    CHECK(c.rc.state().run_id == runId);
    CHECK(c.rc.phase() == Phase::Idle);
    REQUIRE(c.rc.BeginArena(1.0).ok());
    CHECK(c.rc.state().arena_index == 1);
}

TEST_CASE("an older resume point (version 1) is still read, before its arena; an unknown version is refused", "[resume]") {
    test::Harness h;
    REQUIRE(h.rc.StartRun("alpha", 21).ok());
    test::ClearArena(h.rc, 0.0);
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(0).ok());
    REQUIRE(h.rc.SaveResumePoint("{}").ok());
    // Before the next arena: still written as version 1, as older builds wrote it.
    json j = json::parse(h.rc.profile().active_run->resume);
    CHECK(j["version"] == 1);
    CHECK_FALSE(j.contains("phase"));
    CHECK_FALSE(j.contains("offers"));
    j.erase("resumes");  // as 0.3.6 wrote it
    const int arena = h.rc.state().arena_index;
    const std::int64_t supplies = h.rc.state().supplies.balance();

    Profile p = h.rc.profile();
    p.active_run->resume = j.dump();
    test::Harness old(test::LoadFixture(), p);
    REQUIRE(old.rc.CanResumeRun());
    const Result<std::string> adapter = old.rc.ResumeRun();
    INFO(adapter.status().message);
    REQUIRE(adapter.ok());
    CHECK(old.rc.phase() == Phase::RouteSelection);
    CHECK(old.rc.state().route_chosen);
    CHECK(old.rc.state().arena_index == arena);
    CHECK(old.rc.state().supplies.balance() == supplies);
    REQUIRE(old.rc.BeginArena(10.0).ok());
    CHECK(old.rc.state().arena_index == arena + 1);

    // A screen between arenas is version 2; an older build refuses it rather than misread it.
    test::Harness b;
    REQUIRE(b.rc.StartRun("alpha", 21).ok());
    test::ClearArena(b.rc, 0.0);
    REQUIRE(b.rc.SaveResumePoint("{}").ok());
    json between = json::parse(b.rc.profile().active_run->resume);
    CHECK(between["version"] == kRunResumeVersion);
    CHECK(between["phase"] == "arena_results");
    // Versions out of range are refused.
    RunState back;
    j["version"] = kRunResumeVersion + 1;
    CHECK(ParseRunResume(j.dump(), back).code == ErrorCode::ParseError);
    j["version"] = 0;
    CHECK(ParseRunResume(j.dump(), back).code == ErrorCode::ParseError);
    j.erase("version");
    CHECK(ParseRunResume(j.dump(), back).code == ErrorCode::ParseError);
}

TEST_CASE("a \"?\" stop and its pick come back as they were left", "[resume][stops]") {
    test::Harness h(test::Load(StopSources()));
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    test::ClearArena(h.rc, 0.0);
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.LeaveShop().ok());
    int toStop = -1;
    const auto& next = h.rc.state().run_map.layers[static_cast<std::size_t>(h.rc.state().map_layer + 1)];
    for (std::size_t i = 0; i < h.rc.RouteChoices().size(); ++i) {
        const int n = h.rc.RouteChoices()[i].node;
        if (n >= 0 && next[static_cast<std::size_t>(n)].stop) toStop = static_cast<int>(i);
    }
    REQUIRE(toStop >= 0);
    REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(toStop), 50.0).ok());
    REQUIRE(h.rc.phase() == Phase::Stop);

    // The stop's scene.
    SaveQuitContinue(h, 60.0);
    REQUIRE(h.rc.phase() == Phase::Stop);
    REQUIRE(h.rc.CurrentStop() != nullptr);
    CHECK(h.rc.CurrentStop()->id == "gift");
    CHECK(h.rc.state().stops_met == std::vector<std::string>{"gift"});

    // Its pick.
    REQUIRE(h.rc.ChooseStop(1, false, 70.0).ok());
    REQUIRE(h.rc.phase() == Phase::RewardSelection);
    REQUIRE(h.rc.state().stop_pick);
    const std::vector<std::string> pick = Texts(h.rc.state().reward_offer);
    SaveQuitContinue(h, 80.0);
    CHECK(h.rc.phase() == Phase::RewardSelection);
    CHECK(h.rc.state().stop_pick);
    CHECK(Texts(h.rc.state().reward_offer) == pick);
    CHECK(h.rc.RerollReward().code != ErrorCode::Ok);  // a stop's pick is still not rerolled
    REQUIRE(h.rc.ChooseReward(0).ok());
    CHECK(h.rc.phase() == Phase::RouteSelection);  // no shop after a stop's pick
    CHECK_FALSE(h.rc.state().route_chosen);
}

TEST_CASE("a style stage's boxes and roulette come back as they were drawn", "[resume][style]") {
    test::Harness h(test::Load(StyleSources()));
    REQUIRE(h.rc.StartStyleRun("alpha", 9).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    test::KillN(h.rc, 12, 1.0, "pistol");
    REQUIRE(h.rc.CompleteArena(100.0).ok());
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE_FALSE(h.rc.state().style_boxes.empty());
    const auto boxes = [](const RunState& s) {
        std::vector<std::string> out;
        for (const StyleBox& b : s.style_boxes) {
            out.push_back(std::to_string(b.tier) + "/" + std::string(RarityName(b.rarity)));
            for (const std::string& t : Texts(b.loot)) out.push_back("  " + t);
        }
        return out;
    };
    const std::vector<std::string> shown = boxes(h.rc.state());
    const std::vector<int> wheel = h.rc.state().style_wheel;
    const std::vector<int> spins = h.rc.state().style_spins;
    SaveQuitContinue(h, 110.0);
    CHECK(h.rc.phase() == Phase::RewardSelection);
    CHECK(h.rc.state().style);
    CHECK(boxes(h.rc.state()) == shown);
    CHECK(h.rc.state().style_wheel == wheel);
    CHECK(h.rc.state().style_spins == spins);
    REQUIRE(h.rc.TakeStyleBoxes().ok());
    CHECK(h.rc.phase() == Phase::Shop);
}

TEST_CASE("co-op: each player's reward and shop come back, and who has left the shop", "[resume][coop]") {
    test::Harness h(test::Load(ShopSources()));
    REQUIRE(h.rc.StartRun("alpha", 12).ok());
    REQUIRE(h.rc.AddSeat("beta", "").ok());
    test::ClearArena(h.rc, 0.0);
    REQUIRE(h.rc.ContinueToRewards().ok());
    std::vector<std::string> offers[2];
    for (int seat = 0; seat < 2; ++seat) {
        SeatScope s(h.rc, seat);
        offers[seat] = Texts(h.rc.state().reward_offer);
        REQUIRE_FALSE(offers[seat].empty());
    }
    // Player 1 has taken theirs and is in their shop; player 2 has not chosen.
    {
        SeatScope s(h.rc, 0);
        REQUIRE(h.rc.ChooseReward(0).ok());
    }
    REQUIRE(h.rc.phase() == Phase::RewardSelection);
    std::vector<std::string> shop1;
    {
        SeatScope s(h.rc, 0);
        shop1 = ShopTexts(h.rc.ShopOffers());
    }
    SaveQuitContinue(h, 50.0);
    CHECK(h.rc.phase() == Phase::RewardSelection);
    CHECK(h.rc.SeatCount() == 2);
    {
        SeatScope s(h.rc, 0);
        CHECK(h.rc.state().reward_chosen);
        CHECK(h.rc.CanShop());
        CHECK(ShopTexts(h.rc.ShopOffers()) == shop1);
    }
    {
        SeatScope s(h.rc, 1);
        CHECK_FALSE(h.rc.state().reward_chosen);
        CHECK(Texts(h.rc.state().reward_offer) == offers[1]);
        REQUIRE(h.rc.ChooseReward(0).ok());
    }
    REQUIRE(h.rc.phase() == Phase::Shop);

    // Player 1 has left the shop; player 2 is still in theirs. Saved in player 2's turn.
    {
        SeatScope s(h.rc, 0);
        REQUIRE(h.rc.LeaveShop().ok());
    }
    std::vector<std::string> shop2;
    {
        SeatScope s(h.rc, 1);
        shop2 = ShopTexts(h.rc.ShopOffers());
        REQUIRE(h.rc.SaveResumePoint("{}").ok());
    }
    REQUIRE(h.rc.SuspendRun(60.0, "test").ok());
    REQUIRE(h.rc.ResumeRun().ok());
    CHECK(h.rc.phase() == Phase::Shop);
    REQUIRE(h.rc.state().seat_status.size() == 2);
    CHECK(h.rc.state().seat_status[0].shop_done);
    CHECK_FALSE(h.rc.state().seat_status[1].shop_done);
    {
        SeatScope s(h.rc, 0);
        CHECK_FALSE(h.rc.CanShop());
    }
    {
        SeatScope s(h.rc, 1);
        CHECK(h.rc.CanShop());
        CHECK(ShopTexts(h.rc.ShopOffers()) == shop2);
        REQUIRE(h.rc.LeaveShop().ok());
    }
    CHECK(h.rc.phase() == Phase::RouteSelection);
    CHECK_FALSE(h.rc.RouteChoices().empty());
}

TEST_CASE("no resume point during an arena or once the run is over", "[resume]") {
    test::Harness h;
    REQUIRE(h.rc.StartRun("alpha", 5).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    CHECK(h.rc.SaveResumePoint("{}").code == ErrorCode::WrongPhase);
    REQUIRE(h.rc.OnPlayerDied(1.0).ok());
    CHECK(h.rc.phase() == Phase::RunFailed);
    CHECK(h.rc.SaveResumePoint("{}").code == ErrorCode::WrongPhase);
}
