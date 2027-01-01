#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_inventory_plan.h"
#include "../adapters/re5/src/online_intermission_run.h"
#include "../adapters/re5/src/online_shop_heals.h"
#include "../adapters/re5/src/online_arena_codec.h"
#include "../adapters/re5/src/online_character_pick.h"
#include "../adapters/re5/src/online_check.h"
#include "../adapters/re5/src/online_stage_results_bridge.h"
#include "../adapters/re5/src/online_stage_results_runtime.h"
#include "../adapters/re5/src/online_stage_reward_inventory.h"
#include "test_support.h"

using namespace rm;
using namespace rmre5::online_run;
namespace inv = rmre5::online_inventory;
namespace aw = rmre5::netprobe::arena_wire;

TEST_CASE("An online run has the length its host chose, with no boss arena (M11b B1)", "[online][online_length]") {
    const auto content = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(content.ok());
    Profile seasoned;
    seasoned.stats.bosses_beaten = {"short:easy", "short:hard", "long:easy", "long:hard"};
    const Player host{"chris", "chris_bsaa"}, guest{"sheva", "sheva_bsaa"};
    const std::vector<int> duoStages{0, 1, 5, 6, 7};
    const auto& ladder = content.content->economy().ladder;
    for (const char* length : {"", "short", "long", "marathon", "endless"}) {
        INFO("length '" << length << "'");
        HostSession session(content.content, seasoned, Capabilities::All());
        REQUIRE(session.SetArenaPool(duoStages).ok());
        REQUIRE(session.AllowOnlyClasses({"uEm10"}).ok());
        REQUIRE(session.Start(host, guest, 108, 0, 1, length).ok());
        const RunState& st = session.controller()->state();
        const bool endless = std::string(length) == "endless";
        const auto* def = endless ? nullptr : ladder.Find(*length ? length : ladder.lengths.front().id);
        CHECK(st.arena_count == (endless ? ladder.endless.boss_every : def->arenas));
        CHECK(st.run_map.layers.size() == static_cast<std::size_t>(st.arena_count));
        for (const auto& layer : st.run_map.layers) {
            for (const RunMapNode& n : layer) {
                CHECK(std::find(duoStages.begin(), duoStages.end(), n.map_key) != duoStages.end());
                CHECK_FALSE(content.content->FindMapByStage(n.map_key)->boss.has_value());
            }
        }
    }
    // A length the host has not opened is refused (the menu offers only open ones).
    HostSession fresh(content.content, {}, Capabilities::All());
    REQUIRE(fresh.SetArenaPool(duoStages).ok());
    CHECK_FALSE(fresh.Start(host, guest, 108, 0, 1, "marathon").ok());
}

TEST_CASE("Field Training heals only the verified direct killer in either online seat", "[online][online_heal]") {
    const auto content = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(content.ok());
    const int sheva = GENERATE(0, 1);
    const Player medic{"sheva", "sheva_bsaa"}, partner{"chris", "chris_bsaa"};
    HostSession session(content.content, {}, Capabilities::All());
    REQUIRE(session.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(session.Start(sheva == 0 ? medic : partner, sheva == 1 ? medic : partner, 108, 0, 1).ok());
    session.ObserveHealth(sheva, 1100, 1234, 2);
    session.ObserveHealth(1 - sheva, 900, 1000, 2);
    CHECK(session.EarnedHealHp() == std::array<std::uint32_t, 2>{0, 0});
    const std::vector<PlayerSpot> spots{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    int deaths = 0;
    for (double now = 3; deaths < 3 && now < 100; ++now) {
        for (const auto& spawn : session.Tick(now, spots)) {
            REQUIRE(session.Spawned(spawn.ticket));
            const int seat = deaths == 0 ? -1 : deaths == 1 ? 1 - sheva : sheva;
            KillEvent kill;
            kill.now = now; kill.enemy_class = spawn.unit_class;
            kill.by_player = kill.grant_seat_effects = seat >= 0;
            const auto outcome = session.Killed(spawn.ticket, seat, kill);
            REQUIRE(outcome.counted);
            CHECK(session.Killed(spawn.ticket, seat, kill).ignored);
            CHECK(session.EarnedHealHp()[1 - sheva] == 0u);
            CHECK(session.EarnedHealHp()[sheva] == (seat == sheva ? 25u : 0u));
            CHECK((outcome.heal_fraction_queued > 0) == (seat == sheva));
            if (++deaths == 3) break;
        }
    }
    REQUIRE(deaths == 3);
}

// The Sherry surge rework (2026-12-27): online the host counts each seat's G-Virus Surge (a guest's use comes as HostUsesSkill on
// its seat): a kill of hers in it earns her player 10 percent (her PC heals it), her partner's kills nothing; and the host fills a
// guest's skill when it says it got up and her G-Virus does that (HostFillsGuestSkill: GetUpFillsSkill, then FillSkill).
TEST_CASE("online: the basket and fifth survivor follow their owner in either seat", "[online][gift]") {
    const auto content = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(content.ok());
    const int jill = GENERATE(0, 1);
    const Player fairy{"jill", "jill_fairytale"}, lady{"ladyhunk", "lady_hunk_v3"};
    HostSession host(content.content, {}, Capabilities::All());
    OnlineSeatContext outfit;
    outfit.unlocked_characters = {"jill", "jill_fairytale", "ladyhunk", "lady_hunk_v3"};
    outfit.installed_mod_skins = {"jill_fairytale", "lady_hunk_v3"};
    REQUIRE(host.SetSeatContext(0, outfit).ok());
    REQUIRE(host.SetSeatContext(1, outfit).ok());
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    const auto started = host.Start(jill == 0 ? fairy : lady, jill == 1 ? fairy : lady, 108, 0, 1);
    INFO(started.message);
    REQUIRE(started.ok());
    REQUIRE(host.WithSeatRun(jill, [](RunController& run) {
        CHECK(run.EatGoldenEgg());
        CHECK_FALSE(run.TriggerFifthSurvivor());
    }));
    REQUIRE(host.WithSeatRun(1 - jill, [](RunController& run) {
        CHECK_FALSE(run.EatGoldenEgg());
        CHECK(run.state().basket_stacks == 0);
        CHECK(run.TriggerFifthSurvivor());
        CHECK_FALSE(run.TriggerFifthSurvivor());
    }));
    REQUIRE(host.WithSeatRun(jill, [](RunController& run) { CHECK(run.state().basket_stacks == 1); }));
}

TEST_CASE("online: G-Virus Surge heals the seat that used it, and her get-up fills it", "[online][online_heal][sherry_surge]") {
    const auto content = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(content.ok());
    const int sherry = GENERATE(0, 1);
    OnlineSeatContext her;
    her.unlocked_characters = {"sherry", "sherry_asia"};
    her.installed_mod_skins.insert("sherry_asia");
    her.unlocked_perks.insert("sherry_g_virus");
    her.equipped[0] = "sherry_g_virus";
    const Player surge{"sherry", "sherry_asia"}, partner{"chris", "chris_bsaa"};
    HostSession session(content.content, {}, Capabilities::All());
    REQUIRE(session.SetSeatContext(sherry, her).ok());
    REQUIRE(session.AllowOnlyClasses({"uEm10"}).ok());
    const auto started = session.Start(sherry == 0 ? surge : partner, sherry == 1 ? surge : partner, 108, 0, 1);
    INFO(started.message);
    REQUIRE(started.ok());
    session.ObserveHealth(sherry, 400, 1000, 2);
    session.ObserveHealth(1 - sherry, 900, 1000, 2);
    // Her get-up: her skill full (G-Virus), once.
    bool fills = false, filled = false, again = true;
    REQUIRE(session.WithSeatRun(sherry, [&](RunController& run) {
        fills = run.GetUpFillsSkill();
        filled = run.FillSkill(1.0, "get_up");
        again = run.FillSkill(1.5, "get_up");
    }));
    CHECK(fills);
    CHECK(filled);
    CHECK_FALSE(again);  // full already
    bool partnerFills = true;
    REQUIRE(session.WithSeatRun(1 - sherry, [&](RunController& run) { partnerFills = run.GetUpFillsSkill(); }));
    CHECK_FALSE(partnerFills);

    const std::vector<PlayerSpot> spots{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    int deaths = 0;
    for (double now = 3; deaths < 3 && now < 100; ++now) {
        for (const auto& spawn : session.Tick(now, spots)) {
            REQUIRE(session.Spawned(spawn.ticket));
            if (deaths == 0) {
                bool used = false;
                REQUIRE(session.WithSeatRun(sherry, [&](RunController& run) { used = run.HostUsesSkill(now - 0.5); }));
                REQUIRE(used);
            }
            const int seat = deaths == 1 ? 1 - sherry : sherry;
            KillEvent kill;
            kill.now = now;
            kill.enemy_class = spawn.unit_class;
            kill.by_player = kill.grant_seat_effects = true;
            REQUIRE(session.Killed(spawn.ticket, seat, kill).counted);
            const std::uint32_t hers = deaths == 0 ? 100u : deaths == 1 ? 100u : 200u;
            CHECK(session.EarnedHealHp()[sherry] == hers);
            CHECK(session.EarnedHealHp()[1 - sherry] == 0u);
            if (++deaths == 3) break;
        }
    }
    REQUIRE(deaths == 3);
}

TEST_CASE("Either online survivor can clear, shop and revive only their partner", "[online][online_falls]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const int fallen = GENERATE(0, 1);
    const int survivor = 1 - fallen;
    HostSession host(loaded.content, {}, Capabilities::All());
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, 1234, 0, 1).ok());
    REQUIRE(host.PlayerFell(fallen, 2));
    REQUIRE(host.PlayerFell(fallen, 3));
    CHECK(host.controller()->state().arenas.back().deaths == 1);
    REQUIRE(host.controller()->SeatDown(fallen));
    CHECK_FALSE(host.controller()->SeatDown(survivor));
    const auto hud = host.CombatHud(3);
    REQUIRE(hud);
    CHECK_FALSE(hud->seats[fallen].keysNeeded);
    CHECK(hud->seats[survivor].keysNeeded);
    if (GENERATE(false, true)) {
        REQUIRE(host.PlayerFell(survivor, 4));
        CHECK(host.phase() == rm::Phase::RunFailed);
        CHECK_FALSE(host.FinishArena(5).ok());
        return;
    }
    const std::vector<PlayerSpot> players{{survivor, {0,0,0}}};
    for (int t = 4; t < 200 && host.remaining(); ++t) {
        for (const auto& spawn : host.Tick(t, players)) {
            REQUIRE(host.Spawned(spawn.ticket));
            KillEvent kill; kill.now = t + .1; kill.enemy_class = spawn.unit_class; kill.by_player = true;
            REQUIRE(host.Killed(spawn.ticket, survivor, kill).counted);
        }
    }
    REQUIRE(host.FinishArena(201).ok());
    for (int seat : {fallen, survivor}) {
        REQUIRE(host.ApplyCommand({seat, 1, CommandKind::ResultsReady, 0}).status.ok());
        REQUIRE(host.ApplyCommand({seat, 2, CommandKind::ChooseReward, 0}).status.ok());
        if (auto grants = host.PendingGrantsForSeat(seat)) REQUIRE(host.AcknowledgeGrants(seat, grants->revision));
        REQUIRE(host.ApplyCommand({seat, 3, CommandKind::LeaveShop, 0}).status.ok());
        REQUIRE(host.ApplyCommand({seat, 4, CommandKind::VoteRoute, 0}).status.ok());
    }
    REQUIRE(host.BeginNextArena(0, 205).ok());
    const auto& seats = host.controller()->state().seat_status;
    REQUIRE(seats.size() == 2);
    CHECK(seats[fallen].revive);
    CHECK_FALSE(seats[fallen].down);
    CHECK_FALSE(seats[survivor].revive);
}

TEST_CASE("online purchases are independent and spend shared supplies exactly once", "[online][online_intermission]") {
    namespace im = rmre5::online_intermission;
    const int budget = GENERATE(20, 60);
    auto sources = test::EditFixture([&](auto&, auto&, auto&, auto&, auto& economy) {
        economy["run"]["starting_supplies"] = budget;
        economy["supplies"]["per_kill"] = 0;
        economy["supplies"]["per_arena_clear"] = 0;
        economy["shop"]["item_offers"] = 1;
        economy["rewards"]["kind_weights"] = {{"perk", 1}, {"weapon", 0}, {"supplies", 0}};
    });
    sources.maps = R"({"schema_version":1,"maps":[{"id":"arena","name":"Arena","stage":0,
        "points":[[1000,0,0],[0,0,1000]],"roster":[{"class":"uEm10","weight":1}]}]})";
    sources.loadouts = R"({"schema_version":1,"budget":0,"equipment":[
        {"id":"spray","name":"Spray","cost":2,"max":1,"game_item":772,"price":20},
        {"id":"ammo","name":"Ammo","cost":2,"max":1,"game_item":513,"price":20,"bundle":5}]})";
    HostSession host(test::Load(sources), {}, Capabilities::All());
    REQUIRE(host.Start({"alpha", ""}, {"beta", ""}, 42, 0, 1.0).ok());
    const std::vector<PlayerSpot> players{{0, {0, 0, 0}}, {1, {0, 0, 0}}};
    for (int t = 2; t < 200 && host.remaining(); ++t) {
        for (const auto& spawn : host.Tick(t, players)) {
            REQUIRE(host.Spawned(spawn.ticket));
            KillEvent kill; kill.now = t + 0.1; kill.enemy_class = spawn.unit_class; kill.by_player = true;
            REQUIRE(host.Killed(spawn.ticket, 0, kill).counted);
        }
    }
    REQUIRE(host.FinishArena(201).ok());
    if (budget == 60) {
        const int buyer = GENERATE(0, 1);
        REQUIRE(host.ApplyCommand({buyer, 1, CommandKind::ResultsReady}).status.ok());
        REQUIRE(host.ApplyCommand({buyer, 2, CommandKind::ChooseReward, 0}).status.ok());
        if (const auto reward = host.PendingGrantsForSeat(buyer))
            REQUIRE(host.AcknowledgeGrants(buyer, reward->revision));
        const auto opened = im::RunView(host, buyer, 203);
        REQUIRE(opened);
        REQUIRE(opened->phase == im::Phase::Shop);
        const auto stock = std::find_if(opened->rows.begin(), opened->rows.begin() + opened->count,
                                       [](const auto& row) { return row.kind == im::Kind::Purchase; });
        REQUIRE(stock != opened->rows.begin() + opened->count);
        const int basket = GENERATE(0, 1, 2);
        if (basket == 2) {
            const auto heal = std::find_if(opened->rows.begin(), opened->rows.begin() + opened->count,
                                           [](const auto& row) { return row.kind == im::Kind::BuyHeal; });
            REQUIRE(heal != opened->rows.begin() + opened->count);
            REQUIRE(heal->enabled);
            const Command buy{buyer, 3, im::CommandFor(heal->kind), heal->choice};
            const auto accepted = host.ApplyCommand(buy);
            REQUIRE(accepted.status.ok());
            REQUIRE(accepted.healFraction == host.controller()->content().economy().shop.heal_fraction);
            REQUIRE(host.ApplyCommand(buy).duplicate);
            REQUIRE(host.ApplyCommand(buy).healFraction == accepted.healFraction);
            REQUIRE(host.SnapshotForSeat(buyer, 204)->supplies == 60 - static_cast<std::int64_t>(heal->price));
            REQUIRE(host.SnapshotForSeat(buyer, 204)->pending_heal == 0); // routed to its owner
            const auto rejected = host.ApplyCommand({buyer, 4, buy.kind, buy.choice});
            CHECK_FALSE(rejected.status.ok());
            CHECK(rejected.healFraction == 0);
            CHECK(host.SnapshotForSeat(buyer, 205)->supplies == 60 - static_cast<std::int64_t>(heal->price));
            return;
        }
        if (basket == 1) { // Buy a token and spend it next arena in both player orders.
            const auto token = std::find_if(opened->rows.begin(), opened->rows.begin() + opened->count,
                                            [](const auto& row) { return row.kind == im::Kind::BuyRewardToken; });
            REQUIRE(token != opened->rows.begin() + opened->count);
            REQUIRE(token->enabled);
            im::Action action{99, 1, 1, token->kind, token->choice};
            REQUIRE(im::wire::ValidAction(action)); // no inventory slot or snapshot required for this purchase
            Command buy{buyer, 3, im::CommandFor(token->kind), token->choice};
            REQUIRE(host.ApplyCommand(buy).status.ok());
            REQUIRE(host.ApplyCommand(buy).duplicate);
            REQUIRE(host.SnapshotForSeat(buyer, 203)->reroll_tokens == 1);
            REQUIRE(host.SnapshotForSeat(1 - buyer, 203)->reroll_tokens == 0);
            REQUIRE(host.SnapshotForSeat(buyer, 203)->supplies == 60 - static_cast<std::int64_t>(token->price));
            auto dispatch = [&](int seat, CommandKind kind, std::size_t choice = 0) {
                const Command command{seat, *host.NextCommandRevision(seat), kind, choice};
                REQUIRE(host.ApplyCommand(command).status.ok());
                REQUIRE(host.ApplyCommand(command).duplicate);
            };
            dispatch(1 - buyer, CommandKind::ResultsReady);
            dispatch(1 - buyer, CommandKind::ChooseReward);
            if (const auto reward = host.PendingGrantsForSeat(1 - buyer))
                REQUIRE(host.AcknowledgeGrants(1 - buyer, reward->revision));
            for (const int seat : {0, 1}) dispatch(seat, CommandKind::LeaveShop);
            for (const int seat : {0, 1}) dispatch(seat, CommandKind::VoteRoute);
            REQUIRE(host.BeginNextArena(0, 205).ok());
            for (int t = 206; t < 405 && host.remaining(); ++t) {
                for (const auto& spawn : host.Tick(t, players)) {
                    REQUIRE(host.Spawned(spawn.ticket));
                    KillEvent kill; kill.now = t + 0.1; kill.enemy_class = spawn.unit_class; kill.by_player = true;
                    REQUIRE(host.Killed(spawn.ticket, buyer, kill).counted);
                }
            }
            REQUIRE(host.FinishArena(406).ok());
            dispatch(buyer, CommandKind::ResultsReady);
            dispatch(buyer, CommandKind::RerollReward);
            REQUIRE_FALSE(host.ResultsReady(1 - buyer));
            REQUIRE(host.SnapshotForSeat(buyer, 407)->reroll_tokens == 0);
            REQUIRE_FALSE(host.SnapshotForSeat(buyer, 407)->reward_chosen);
            const auto extra = host.ApplyCommand({buyer, *host.NextCommandRevision(buyer), CommandKind::RerollReward});
            CHECK(extra.status.code == ErrorCode::NoRerollTokens);
            dispatch(buyer, CommandKind::ChooseReward);
            return;
        }
        for (std::uint32_t purchase = 0; purchase < 3; ++purchase) {
            // The other player can idle on Results for the entire shopping visit.
            auto current = im::RunView(host, buyer, 250 + purchase * 45);
            REQUIRE(current);
            REQUIRE(im::SameShopStock(*opened, *current));
            current->epoch = 55; current->revision = 1 + purchase;
            CHECK(im::AllowsAction(*current, {55, 1, 1 + purchase, im::Kind::Purchase, stock->choice}, 1));
            REQUIRE(current->supplies == static_cast<std::uint64_t>(60 - 20 * purchase));
            const Command buy{buyer, 3 + purchase, CommandKind::Purchase, stock->choice};
            REQUIRE(host.ApplyCommand(buy).status.ok());
            REQUIRE(host.ApplyCommand(buy).duplicate);
            const auto items = host.PendingGrantsForSeat(buyer);
            REQUIRE(items);
            REQUIRE(items->items.size() == 1);
            REQUIRE(host.AcknowledgeGrants(buyer, items->revision));
            CHECK_FALSE(host.ResultsReady(1 - buyer));
        }
        REQUIRE(host.ApplyCommand({buyer, 6, CommandKind::LeaveShop}).status.ok());
        REQUIRE(host.phase() == Phase::RewardSelection);
        return;
    }
    for (int seat = 0; seat < 2; ++seat)
        REQUIRE(host.ApplyCommand({seat, 1, CommandKind::ResultsReady}).status.ok());
    for (int seat = 0; seat < 2; ++seat)
        REQUIRE(host.ApplyCommand({seat, 2, CommandKind::ChooseReward, 0}).status.ok());
    std::array<im::Action, 2> intents{};
    for (int seat = 0; seat < 2; ++seat) {
        if (const auto reward = host.PendingGrantsForSeat(seat))
            REQUIRE(host.AcknowledgeGrants(seat, reward->revision));
        auto view = im::RunView(host, seat, 202);
        REQUIRE(view);
        REQUIRE(view->supplies == 20);
        REQUIRE(view->count > 0);
        const auto stock = std::find_if(view->rows.begin(), view->rows.begin() + view->count,
                                        [](const auto& row) { return row.kind == im::Kind::Purchase; });
        REQUIRE(stock != view->rows.begin() + view->count);
        REQUIRE(stock->price == 20);
        view->epoch = 55; view->revision = 1;
        intents[seat] = {55, 1, 1, im::Kind::Purchase, stock->choice, 4};
        REQUIRE(im::AllowsAction(*view, intents[seat]));
    }
    const int winner = GENERATE(0, 1);
    const int other = 1 - winner;
    const Command accepted{winner, 3, CommandKind::Purchase, intents[winner].choice};
    REQUIRE(host.ApplyCommand(accepted).status.ok());
    CHECK(host.ApplyCommand(accepted).duplicate);
    auto updated = im::RunView(host, other, 203);
    REQUIRE(updated);
    updated->epoch = 55; updated->revision = 2;
    CHECK(updated->supplies == 0);
    CHECK_FALSE(im::AllowsAction(*updated, intents[other]));
    CHECK_FALSE(im::AllowsAction(*updated, intents[other], 1));
    const auto item = std::find_if(updated->rows.begin(), updated->rows.begin() + updated->count,
                                   [](const auto& row) { return row.kind == im::Kind::Purchase; });
    REQUIRE(item != updated->rows.begin() + updated->count);
    CHECK_FALSE(item->enabled);
    CHECK_FALSE(item->purchased);
    // Even if a caller submits the stale offer directly, the core's per-seat
    // receipt records the refusal and replaying either intent cannot grant twice.
    const Command refused{other, 3, CommandKind::Purchase, intents[other].choice};
    CHECK(host.ApplyCommand(refused).status.code == ErrorCode::InsufficientFunds);
    // no_shop's part (2026-12-21, L): the seat whose purchase went through bought something, the other did not.
    CHECK(host.SeatBought(winner));
    CHECK_FALSE(host.SeatBought(other));
    const auto retry = host.ApplyCommand(refused);
    CHECK(retry.duplicate);
    CHECK(retry.status.code == ErrorCode::InsufficientFunds);
    REQUIRE_FALSE(host.PendingGrantsForSeat(other));
    const auto delivered = host.PendingGrantsForSeat(winner);
    REQUIRE(delivered);
    REQUIRE(delivered->items.size() == 1);
    REQUIRE(host.AcknowledgeGrants(winner, delivered->revision));
    CHECK_FALSE(host.PendingGrantsForSeat(winner));
    CHECK(host.ApplyCommand(accepted).duplicate);
    CHECK_FALSE(host.PendingGrantsForSeat(winner));
}

TEST_CASE("online observed starting weapons are seat-scoped, idempotent and frozen before spawning", "[online][online_run]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    HostSession host(loaded.content, {}, Capabilities::All());
    CHECK_FALSE(host.SetObservedStartingWeapon(0, "m92f").ok());
    REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, 42, 0, 1.0).ok());
    CHECK_FALSE(host.SetObservedStartingWeapon(2, "m92f").ok());
    CHECK_FALSE(host.SetObservedStartingWeapon(0, "no-such-gun").ok());
    REQUIRE(host.SetObservedStartingWeapon(0, "m92f").ok());
    REQUIRE(host.SetObservedStartingWeapon(0, "m92f").ok());
    CHECK_FALSE(host.SetObservedStartingWeapon(0, "h_and_k_p8").ok());
    REQUIRE(host.SetObservedStartingWeapon(1, "hydra").ok());
    REQUIRE(host.LoadoutForSeat(0));
    REQUIRE(host.LoadoutForSeat(1));
    CHECK(host.LoadoutForSeat(0)->weapon_id == "m92f");
    CHECK(host.LoadoutForSeat(1)->weapon_id == "hydra");
    host.Tick(2.0, std::vector<PlayerSpot>{{0, {0.0, 0.0, 0.0}}});
    CHECK_FALSE(host.SetObservedStartingWeapon(1, "hydra").ok());
}

TEST_CASE("online retirement replaces a verified missing unit without awarding a kill", "[online][online_run][online_retire]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    HostSession host(loaded.content, {}, Capabilities::All());
    CHECK_FALSE(host.RetireMissing(1));
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, 1234, 0, 1.0).ok());
    const std::vector<PlayerSpot> players{{0, {0.0, 0.0, 0.0}}, {1, {200.0, 0.0, 0.0}}};
    const auto requests = host.Tick(2.0, players);
    REQUIRE_FALSE(requests.empty());
    const auto retired = requests.front();
    CHECK_FALSE(host.RetireMissing(retired.ticket)); // still pending, not a live unit
    for (const auto& request : requests) REQUIRE(host.Spawned(request.ticket));
    REQUIRE(host.controller()->director());
    const int aliveBefore = host.controller()->director()->alive();
    const int seatBefore = host.controller()->director()->ForSeat(retired.seat);
    const int remainingBefore = host.remaining();
    const auto snapshotBefore = host.SnapshotForSeat(0, 2.0);
    REQUIRE(snapshotBefore);
    REQUIRE(host.RetireMissing(retired.ticket));
    CHECK_FALSE(host.RetireMissing(retired.ticket));
    CHECK(host.controller()->director()->alive() == aliveBefore - 1);
    CHECK(host.controller()->director()->ForSeat(retired.seat) == seatBefore - 1);
    CHECK(host.remaining() == remainingBefore);
    CHECK(host.controller()->director()->dead() == 0);
    const auto snapshotAfter = host.SnapshotForSeat(0, 2.1);
    REQUIRE(snapshotAfter);
    CHECK(snapshotAfter->kills == snapshotBefore->kills);
    CHECK(snapshotAfter->supplies == snapshotBefore->supplies);
    CHECK(snapshotAfter->pending_heal == snapshotBefore->pending_heal);
    KillEvent stale; stale.now = 2.2; stale.by_player = true;
    CHECK_FALSE(host.Killed(retired.ticket, 0, stale).counted);
    CHECK_FALSE(host.PendingGrantsForSeat(0));
    std::optional<SpawnRequest> replacement;
    for (double now = 3.0; now < 20.0 && !replacement; ++now) {
        const auto next = host.Tick(now, players);
        if (!next.empty()) replacement = next.front();
    }
    REQUIRE(replacement);
    for (const auto& original : requests) CHECK(replacement->ticket != original.ticket);
    REQUIRE(host.Spawned(replacement->ticket));
    CHECK(host.remaining() == remainingBefore);
    CHECK(host.controller()->director()->alive() == aliveBefore);
    KillEvent confirmed; confirmed.now = 20.0; confirmed.by_player = true;
    CHECK(host.Killed(replacement->ticket, 1, confirmed).counted);
    CHECK(host.remaining() == remainingBefore - 1);
    CHECK_FALSE(host.RetireMissing(replacement->ticket));
}

TEST_CASE("the online director moves only its live enemies, to a point the caller accepts", "[online][online_run][online_rescue]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    HostSession host(loaded.content, {}, Capabilities::All());
    const auto anywhere = [](const std::array<double, 3>&) { return true; };
    CHECK_FALSE(host.Relocate(1, std::array<double, 3>{0.0, 0.0, 0.0}, anywhere, false));  // no run
    CHECK(host.MapPoints() == nullptr);  // no arena: no floor for a fall out of the map
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, 1234, 0, 1.0).ok());
    // The arena map's points, where its floor ends (stuck_enemies.h MapFloor: an enemy 30 m under it fell out).
    REQUIRE(host.MapPoints() != nullptr);
    CHECK_FALSE(host.MapPoints()->empty());
    const std::vector<PlayerSpot> players{{0, {0.0, 0.0, 0.0}}, {1, {200.0, 0.0, 0.0}}};
    const auto requests = host.Tick(2.0, players);
    REQUIRE(requests.size() >= 2);
    const std::array<double, 3> around{0.0, 0.0, 0.0};
    CHECK_FALSE(host.Relocate(requests[0].ticket, around, anywhere, false));  // still pending
    REQUIRE(host.Spawned(requests[0].ticket));
    const auto to = host.Relocate(requests[0].ticket, around, anywhere, false);
    REQUIRE(to);
    for (const double c : *to) CHECK(std::isfinite(c));
    // Every point refused (all in the players' sight): nowhere to go; the director's state is unchanged by asking.
    const auto nowhere = [](const std::array<double, 3>&) { return false; };
    CHECK_FALSE(host.Relocate(requests[0].ticket, around, nowhere, false));
    const int remaining = host.remaining();
    // The nearest accepted point of all for a pull (the last one brought towards the players).
    const auto pulled = host.Relocate(requests[0].ticket, around, anywhere, true);
    REQUIRE(pulled);
    CHECK(host.remaining() == remaining);
    // A killed enemy is no longer the director's to move.
    KillEvent kill; kill.now = 3.0; kill.by_player = true;
    REQUIRE(host.Killed(requests[0].ticket, 0, kill).counted);
    CHECK_FALSE(host.Relocate(requests[0].ticket, around, anywhere, false));
}

TEST_CASE("online session continues the same core run through shop route and a second arena", "[online][online_run][online_continuation]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    Profile original;
    original.stats.runs_started = 17;
    const auto profileBefore = SerializeProfile(original);
    HostSession host(loaded.content, original, Capabilities::All());
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, 1234, 0, 1.0).ok());
    const auto* controller = host.controller();
    const auto runId = host.SnapshotForSeat(0, 1.0)->run_id;
    CHECK_FALSE(host.BeginNextArena(0, 1.0).ok());
    CHECK(host.NextCommandRevision(0) == 1);
    CHECK_FALSE(host.NextCommandRevision(2));
    const std::vector<PlayerSpot> players{{0, {0.0, 0.0, 0.0}}, {1, {200.0, 0.0, 0.0}}};
    bool sawNeutral = false;
    for (double now = 2.0; now < 200.0 && host.remaining(); ++now) {
        for (const auto& request : host.Tick(now, players)) {
            REQUIRE(host.Spawned(request.ticket));
            KillEvent kill; kill.now = now + 0.1; kill.by_player = true; kill.enemy_class = request.unit_class;
            if (!sawNeutral) {
                kill.by_player = false;
                kill.grant_seat_effects = false;
                const auto neutral = host.Killed(request.ticket, -1, kill);
                REQUIRE(neutral.counted);
                CHECK(neutral.heal_fraction_queued == 0.0);
                CHECK(neutral.triggered.empty());
                sawNeutral = true;
            } else REQUIRE(host.Killed(request.ticket, static_cast<int>(request.ticket % 2), kill).counted);
        }
    }
    REQUIRE(sawNeutral);
    REQUIRE(host.remaining() == 0);
    REQUIRE(host.FinishArena(201.0).ok());
    REQUIRE(host.ApplyCommand({0, 1, CommandKind::ResultsReady, 0}).status.ok());
    REQUIRE(host.ApplyCommand({1, 1, CommandKind::ResultsReady, 0}).status.ok());
    const auto guestOffers = host.SnapshotForSeat(1, 202.0)->reward_offers;
    const auto item = std::find_if(guestOffers.begin(), guestOffers.end(), [](const auto& offer) {
        return offer.kind == "item" || offer.kind == "weapon";
    });
    REQUIRE(item != guestOffers.end());
    REQUIRE(host.ApplyCommand({0, 2, CommandKind::ChooseReward, 0}).status.ok());
    REQUIRE(host.ApplyCommand({1, 2, CommandKind::ChooseReward, static_cast<std::size_t>(item - guestOffers.begin())}).status.ok());
    REQUIRE(host.phase() == Phase::Shop);
    const auto guestGrant = host.PendingGrantsForSeat(1);
    REQUIRE(guestGrant);
    const auto beforeRestock = host.SnapshotForSeat(0, 202.0);
    REQUIRE(beforeRestock);
    REQUIRE(beforeRestock->restock_price >= 0);
    REQUIRE(beforeRestock->supplies >= beforeRestock->restock_price);
    namespace intermission = rmre5::online_intermission;
    const auto initialShop = intermission::RunView(host, 0, 202.0);
    REQUIRE(initialShop);
    CHECK(initialShop->phase == intermission::Phase::Shop);
    CHECK(initialShop->supplies == static_cast<std::uint64_t>(beforeRestock->supplies));
    REQUIRE(host.ApplyCommand({0, 3, CommandKind::RerollShop, 0}).status.ok());
    const auto afterRestock = host.SnapshotForSeat(0, 202.0);
    REQUIRE(afterRestock);
    CHECK(afterRestock->supplies == beforeRestock->supplies - beforeRestock->restock_price);
    CHECK(host.ApplyCommand({0, 3, CommandKind::RerollShop, 0}).duplicate);
    CHECK(host.SnapshotForSeat(0, 202.0)->supplies == afterRestock->supplies);
    auto shop = intermission::RunView(host, 0, 202.0);
    REQUIRE(shop);
    // Solo's look online (2026-12-20, desk next-online-work): each gun for sale carries its traits, a refine its refined gun
    // and the gun as held, each row its tier; the seat's guns' tiers and its sale share ride along.
    for (std::size_t i = 0; i < shop->count; ++i) {
        const auto& row = shop->rows[i];
        if (row.kind != intermission::Kind::Purchase && row.kind != intermission::Kind::Upgrade) continue;
        REQUIRE(row.choice < afterRestock->shop_offers.size());
        const auto& offer = afterRestock->shop_offers[row.choice];
        CHECK(row.rarity == intermission::RarityCode(offer.rarity));
        if (offer.kind == "weapon") CHECK(row.gun == rmre5::online_traits::FromWeapon(offer.weapon));
        if (offer.kind == "refine") {
            CHECK(row.refined == rmre5::online_traits::FromWeapon(offer.weapon));
            if (offer.held) CHECK(row.gun == rmre5::online_traits::FromWeapon(*offer.held));
        }
    }
    CHECK(shop->salePercent == std::clamp<long>(std::lround(host.SeatSaleShare(0) * 100.0), 50L, 100L));
    const auto itemRow = std::find_if(shop->rows.begin(), shop->rows.begin() + shop->count, [](const auto& row) {
        return row.kind == intermission::Kind::Purchase && row.enabled && ShopConsumable(row.gameItem);  // not a gun (M11b B5)
    });
    REQUIRE(itemRow != shop->rows.begin() + shop->count);
    shop->epoch = 55;
    shop->revision = 2;
    const intermission::Action buy{55, 2, 1, intermission::Kind::Purchase, itemRow->choice, 0};
    CHECK(intermission::AllowsAction(*shop, buy));
    auto stale = buy;
    --stale.viewRevision;
    CHECK_FALSE(intermission::AllowsAction(*shop, stale));
    const auto hint = host.PreviewShopItem(0, itemRow->choice);
    REQUIRE(hint);
    CHECK(shop->owner == "P1 - " + afterRestock->character_name);
    CHECK(itemRow->catalogId == afterRestock->shop_offers[itemRow->choice].id);
    CHECK(itemRow->price == static_cast<std::uint64_t>(afterRestock->shop_offers[itemRow->choice].price));
    CHECK(itemRow->gameItem == hint->game_item);
    CHECK(itemRow->quantity == hint->count);
    if (const auto grant = host.PendingGrantsForSeat(0)) REQUIRE(host.AcknowledgeGrants(0, grant->revision));
    REQUIRE(host.ApplyCommand({0, 4, intermission::CommandFor(buy.kind), buy.choice}).status.ok());
    const auto purchase = host.PendingGrantsForSeat(0);
    REQUIRE(purchase);
    REQUIRE(purchase->items.size() == 1);
    CHECK(purchase->items.front().game_item == hint->game_item);
    CHECK(purchase->items.front().count == hint->count);
    CHECK_FALSE(host.SettleRewardGrants(0, purchase->revision, {})); // shop is not a reward delivery
    CHECK(host.SnapshotForSeat(1, 202.0)->supplies == afterRestock->supplies - afterRestock->shop_offers[buy.choice].price);
    // M11b A2: a delivery that cannot finish gives its price back and closes its batch; the shop stays open.
    const auto paid = afterRestock->shop_offers[buy.choice].price;
    CHECK_FALSE(host.RefundShopGrants(0, purchase->revision + 1, paid));  // not that batch
    CHECK_FALSE(host.RefundShopGrants(1, purchase->revision, paid));      // not that seat's
    REQUIRE(host.RefundShopGrants(0, purchase->revision, paid));
    CHECK(host.SnapshotForSeat(0, 202.0)->supplies == afterRestock->supplies);
    CHECK_FALSE(host.PendingGrantsForSeat(0));
    CHECK(host.RefundShopGrants(0, purchase->revision, paid));  // the same refund again: nothing more
    CHECK_FALSE(host.RefundShopGrants(0, purchase->revision, paid + 1));
    CHECK(host.SnapshotForSeat(0, 202.0)->supplies == afterRestock->supplies);
    CHECK(host.phase() == Phase::Shop);
    // Bought again, and delivered this time.
    REQUIRE(host.ApplyCommand({0, 5, intermission::CommandFor(buy.kind), buy.choice}).status.ok());
    const auto redo = host.PendingGrantsForSeat(0);
    REQUIRE(redo);
    CHECK(redo->revision != purchase->revision);
    REQUIRE(host.AcknowledgeGrants(0, redo->revision));
    const auto bought = intermission::RunView(host, 0, 202.0);
    REQUIRE(bought);
    const auto& boughtRow = bought->rows[static_cast<std::size_t>(itemRow - shop->rows.begin())];
    CHECK(boughtRow.enabled == (bought->supplies >= boughtRow.price));
    CHECK_FALSE(boughtRow.purchased);
    CHECK(boughtRow.catalogId == itemRow->catalogId);
    CHECK(boughtRow.gameItem == itemRow->gameItem);
    CHECK(boughtRow.quantity == itemRow->quantity);
    REQUIRE(host.ApplyCommand({0, 6, CommandKind::LeaveShop, 0}).status.ok());
    CHECK(host.phase() == Phase::Shop); // the guest still has their own shop
    CHECK(intermission::RunView(host, 0, 202.0)->phase == intermission::Phase::Route);
    CHECK(intermission::RunView(host, 1, 202.0)->phase == intermission::Phase::Shop);
    CHECK(host.ApplyCommand({0, 6, CommandKind::LeaveShop, 0}).duplicate);
    REQUIRE(host.ApplyCommand({1, 3, CommandKind::LeaveShop, 0}).status.ok());
    REQUIRE(host.phase() == Phase::RouteSelection);
    REQUIRE_FALSE(host.controller()->RouteChoices().empty());
    CHECK_FALSE(host.RouteVoteForSeat(1));
    CHECK_FALSE(host.ResolvedRouteVote());
    CHECK_FALSE(host.ApplyCommand({1, 4, CommandKind::VoteRoute, 999}).status.ok());
    REQUIRE(host.ApplyCommand({1, 5, CommandKind::VoteRoute, 0}).status.ok());
    CHECK(host.RouteVoteForSeat(1) == 0);
    CHECK_FALSE(host.ResolvedRouteVote());
    CHECK_FALSE(host.controller()->state().route_chosen);
    CHECK_FALSE(host.BeginNextArena(0, 205.0).ok()); // host has not voted yet
    CHECK(host.ApplyCommand({1, 5, CommandKind::VoteRoute, 0}).duplicate);
    CHECK(intermission::RunView(host, 1, 204.0)->phase == intermission::Phase::Waiting);
    CHECK(intermission::RunView(host, 0, 204.0)->phase == intermission::Phase::Route);
    REQUIRE(host.ApplyCommand({0, 7, CommandKind::VoteRoute, 0}).status.ok());
    CHECK(host.ResolvedRouteVote() == 0);
    const auto chosen = intermission::RunView(host, 0, 204.0);
    REQUIRE(chosen);
    CHECK(chosen->phase == intermission::Phase::Chosen);
    CHECK(chosen->status.find("Public Assembly") != std::string::npos);
    CHECK(chosen->status.rfind("You both voted for ", 0) == 0);  // the same pick goes
    CHECK(chosen->partnerVote == 0);
    const auto fromPrison = intermission::RunView(host, 1, 204.0, 7);
    REQUIRE(fromPrison);
    CHECK(fromPrison->destination == 0);
    const auto unavailable = intermission::RunView(host, 1, 204.0, 8);  // row 8: no Duo stage
    REQUIRE(unavailable);
    CHECK(unavailable->phase == intermission::Phase::Unavailable);
    CHECK(unavailable->status.find("Public Assembly") != std::string::npos);
    CHECK(host.ApplyCommand({0, 7, CommandKind::VoteRoute, 0}).duplicate);
    CHECK(host.NextCommandRevision(0) == 8);
    CHECK(host.NextCommandRevision(1) == 6);
    const int stage = host.controller()->PlannedMapKey();
    REQUIRE(stage == 0); // the verified pool in this test contains Public Assembly only
    CHECK_FALSE(host.BeginNextArena(stage + 1, 205.0).ok());
    CHECK_FALSE(host.BeginNextArena(stage, 200.0).ok());
    CHECK_FALSE(host.BeginNextArena(stage, 205.0).ok()); // guest reward has not been delivered
    CHECK(host.phase() == Phase::RouteSelection);
    REQUIRE(host.AcknowledgeGrants(1, guestGrant->revision));
    if (const auto grant = host.PendingGrantsForSeat(0)) REQUIRE(host.AcknowledgeGrants(0, grant->revision));
    REQUIRE(host.BeginNextArena(stage, 205.0).ok());
    CHECK(host.controller() == controller);
    CHECK(host.active());
    CHECK(host.SnapshotForSeat(0, 205.0)->run_id == runId);
    CHECK(host.SnapshotForSeat(1, 205.0)->run_id == runId);
    CHECK(host.SnapshotForSeat(0, 205.0)->arena == 2);
    CHECK(host.SnapshotForSeat(1, 205.0)->arena == 2);
    CHECK_FALSE(host.ResultsReady(0));
    CHECK_FALSE(host.ResultsReady(1));
    CHECK_FALSE(host.RouteVoteForSeat(0));
    CHECK_FALSE(host.RouteVoteForSeat(1));
    CHECK_FALSE(host.ResolvedRouteVote());
    CHECK(host.remaining() > 0);
    CHECK(host.CompensateStartup(206.0));
    CHECK_FALSE(host.CompensateStartup(207.0));
    CHECK_FALSE(host.SetObservedStartingWeapon(0, "m92f").ok());
    for (double now = 207.0; now < 400.0 && host.remaining(); ++now) {
        for (const auto& request : host.Tick(now, players)) {
            REQUIRE(request.unit_class == "uEm10");
            REQUIRE(host.Spawned(request.ticket));
            KillEvent kill; kill.now = now + 0.1; kill.by_player = true; kill.enemy_class = request.unit_class;
            REQUIRE(host.Killed(request.ticket, static_cast<int>(request.ticket % 2), kill).counted);
        }
    }
    REQUIRE(host.remaining() == 0);
    REQUIRE(host.FinishArena(401.0).ok());
    REQUIRE(host.ApplyCommand({0, 8, CommandKind::ResultsReady, 0}).status.ok());
    CHECK(host.phase() == Phase::RewardSelection);
    CHECK_FALSE(host.ResultsReady(1));
    REQUIRE(host.ApplyCommand({1, 6, CommandKind::ResultsReady, 0}).status.ok());
    CHECK(host.phase() == Phase::RewardSelection);
    CHECK(host.SnapshotForSeat(0, 402.0)->run_id == runId);
    CHECK(host.SnapshotForSeat(1, 402.0)->run_id == runId);
    CHECK(SerializeProfile(original) == profileBefore);
}

TEST_CASE("online reward overflow settles once at the core catalog price", "[online][online_run][online_reward_overflow]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    bool whole = false, one = false;  // a bundle with no room at all, one unit of one
    for (std::uint64_t seed = 1; seed <= 80 && !(whole && one); ++seed) {
        HostSession host(loaded.content, {}, Capabilities::All());
        REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
        REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, seed, 0, 1.0).ok());
        const std::vector<PlayerSpot> players{{0, {0.0, 0.0, 0.0}}, {1, {200.0, 0.0, 0.0}}};
        for (double now = 2.0; now < 200.0 && host.remaining(); ++now) {
            for (const auto& request : host.Tick(now, players)) {
                REQUIRE(host.Spawned(request.ticket));
                KillEvent kill; kill.now = now + 0.1; kill.by_player = true; kill.enemy_class = request.unit_class;
                REQUIRE(host.Killed(request.ticket, 0, kill).counted);
            }
        }
        REQUIRE(host.remaining() == 0);
        REQUIRE(host.FinishArena(201.0).ok());
        REQUIRE(host.ApplyCommand({0, 1, CommandKind::ResultsReady, 0}).status.ok());
        REQUIRE(host.ApplyCommand({1, 1, CommandKind::ResultsReady, 0}).status.ok());
        const auto offers = host.SnapshotForSeat(1, 202.0)->reward_offers;
        const auto item = std::find_if(offers.begin(), offers.end(), [](const auto& offer) { return offer.kind == "item"; });
        if (item == offers.end()) continue;
        REQUIRE(host.ApplyCommand({0, 2, CommandKind::ChooseReward, 0}).status.ok());
        REQUIRE(host.ApplyCommand({1, 2, CommandKind::ChooseReward, static_cast<std::size_t>(item - offers.begin())}).status.ok());
        REQUIRE(host.phase() == Phase::Shop);
        const auto batch = host.PendingGrantsForSeat(1);
        REQUIRE(batch);
        const auto index = std::find_if(batch->items.begin(), batch->items.end(), [](const auto& grant) { return grant.source == "reward"; });
        REQUIRE(index != batch->items.end());
        const auto catalog = std::find_if(loaded.content->loadouts().equipment.begin(), loaded.content->loadouts().equipment.end(),
            [&](const auto& entry) { return entry.game_item == index->game_item && entry.price > 0; });
        REQUIRE(catalog != loaded.content->loadouts().equipment.end());
        // The catalog's price is the bundle's (30 handgun rounds for 600), as the shop sells it: never 600 a round.
        const int left = whole ? 1 : index->count;
        const std::int64_t pays = std::max<std::int64_t>(1, catalog->price * left / std::max(1, catalog->bundle));
        if (index->count == catalog->bundle && left == index->count) CHECK(pays == catalog->price);
        // (Its storage has no room for more of the kind: with room it goes there, tests/test_online_storage.cpp.)
        REQUIRE(host.Keep(1, index->game_item, rmre5::online_inventory::kMaxCount));
        const auto before = host.SnapshotForSeat(1, 202.0)->supplies;
        std::vector<int> counts(batch->items.size(), 0);
        counts[static_cast<std::size_t>(index - batch->items.begin())] = left;
        CHECK_FALSE(host.SettleRewardGrants(1, batch->revision + 1, counts));
        CHECK_FALSE(host.SettleRewardGrants(1, batch->revision, {-1}));
        auto tooMany = counts;
        tooMany[static_cast<std::size_t>(index - batch->items.begin())] = index->count + 1;
        CHECK_FALSE(host.SettleRewardGrants(1, batch->revision, tooMany));
        CHECK(host.SnapshotForSeat(1, 202.0)->supplies == before);
        REQUIRE(host.PendingGrantsForSeat(1));
        REQUIRE(host.SettleRewardGrants(1, batch->revision, counts));
        CHECK(host.SnapshotForSeat(1, 202.0)->supplies == before + pays);
        CHECK_FALSE(host.PendingGrantsForSeat(1));
        CHECK(host.SettleRewardGrants(1, batch->revision, counts));
        CHECK_FALSE(host.SettleRewardGrants(1, batch->revision, {}));
        CHECK(host.SnapshotForSeat(1, 202.0)->supplies == before + pays);
        if (const auto other = host.PendingGrantsForSeat(0)) {
            const auto after = host.SnapshotForSeat(0, 202.0)->supplies;
            REQUIRE(host.SettleRewardGrants(0, other->revision, {}));
            CHECK(host.SettleRewardGrants(0, other->revision, std::vector<int>(other->items.size(), 0)));
            CHECK(host.SnapshotForSeat(0, 202.0)->supplies == after);
        }
        if (catalog->bundle > 1 && left == index->count && left > 1) whole = true;
        else if (catalog->bundle > 1 && left == 1) one = true;
    }
    REQUIRE(whole);
    REQUIRE(one);
}

TEST_CASE("online combat HUD uses the real team wallet, private kill credit and actual net health loss", "[online][combat_hud]") {
    auto sources = test::EditFixture([](auto&, auto&, auto&, auto&, auto& economy) {
        economy["keys"] = {{"enabled", true}, {"classes", {"uEm1"}}, {"start", 0}, {"max", 4}, {"drop_chance", 1.0}};
    });
    sources.maps = R"({"schema_version":1,"maps":[{"id":"arena","name":"Arena","stage":0,
        "points":[[1000,0,0],[0,0,1000]],"roster":[{"class":"uEm10","weight":1}]}]})";
    HostSession host(test::Load(sources), {}, Capabilities::All());
    CHECK_FALSE(host.CombatHud(0));
    REQUIRE(host.Start({"alpha", ""}, {"beta", ""}, 1234, 0, 1).ok());
    const auto initial = host.CombatHud(20);
    REQUIRE(initial);
    CHECK(initial->elapsedSeconds == 19);
    CHECK(initial->parSeconds > 0);
    CHECK(initial->keys == 0);
    host.ObserveHealth(0, 1000, 1000, 1.0);
    host.ObserveHealth(1, 600, 1200, 1.0); // already injured when re-entering an arena
    host.ObserveHealth(0, 900, 1000, 2.0);
    host.ObserveHealth(1, 800, 1200, 2.0); // healed
    host.ObserveHealth(1, 754, 1200, 3.0);
    host.ObserveHealth(1, 754, 1200, 3.1);
    host.ObserveHealth(1, 800, 800, 3.2); // changed cap establishes a new baseline
    const bool guestGetsCredit = GENERATE(true, false);
    bool counted = false;
    for (int t = 4; t < 20 && !counted; ++t) {
        for (const auto& spawn : host.Tick(t, {{0, {0, 0, 0}}, {1, {10, 0, 0}}})) {
            REQUIRE(host.Spawned(spawn.ticket));
            KillEvent death; death.now = t; death.enemy_class = spawn.unit_class;
            death.by_player = death.grant_seat_effects = guestGetsCredit;
            REQUIRE(host.Killed(spawn.ticket, guestGetsCredit ? 1 : -1, death).counted);
            counted = true;
            break;
        }
    }
    REQUIRE(counted);
    const auto hud = host.CombatHud(23);
    REQUIRE(hud);
    CHECK(hud->supplies > initial->supplies);
    CHECK(hud->keys == (guestGetsCredit ? 1 : 0));
    CHECK(hud->seats[0].creditedKills == 0);
    CHECK(hud->seats[1].creditedKills == (guestGetsCredit ? 1u : 0u));
    CHECK(hud->seats[0].damageTaken == 100);
    CHECK(hud->seats[1].damageTaken == 46);
    CHECK(host.SnapshotForSeat(1, 23)->damage_taken == 146.0);
    CHECK(hud->rating == host.SnapshotForSeat(0, 23)->rating_now);
}

TEST_CASE("the director's chest pays one owner, consumes one key and stores only unfitted units", "[online][online_chest]") {
    auto sources = test::EditFixture([](auto&, auto&, auto&, auto&, auto& economy) {
        economy["keys"] = {{"enabled", true}, {"classes", {"uEm1"}}, {"start", 0}, {"max", 4}, {"drop_chance", 1.0}};
        economy["chests"] = {{"per_arena", 2}, {"supplies_base", 10}, {"supplies_per_arena", 0},
                             {"weapon_chance", 0.0}, {"item_chance", 1.0}};
    });
    sources.maps = R"({"schema_version":1,"maps":[{"id":"arena","name":"Arena","stage":0,
        "points":[[1000,0,0],[0,0,1000]],"chests":[[0,0,1],[2,0,0],[3,0,0]],"roster":[{"class":"uEm10","weight":1}]}]})";
    sources.loadouts = R"({"schema_version":1,"budget":0,"equipment":[
        {"id":"ammo","name":"Ammo","cost":2,"max":1,"game_item":513,"price":24,"bundle":6}]})";
    using Out = rmre5::online_chest::Outcome;
    HostSession host(test::Load(sources), {}, Capabilities::All());
    REQUIRE(host.Start({"alpha", ""}, {"beta", ""}, 22, 0, 1.0).ok());
    const unsigned seat = GENERATE(0u, 1u);
    const auto sites = host.ChestSites();
    REQUIRE((sites == 3 || sites == 5 || sites == 6));
    unsigned site = 0;
    while (!(sites & (UINT64_C(1) << site))) ++site;
    CHECK(host.OpenChestSite(seat, site, 1).outcome == Out::Locked);
    CHECK(host.OpenedChests() == 0);
    CHECK(host.OpenChestSite(seat, 63, 1).outcome == Out::Refused);
    int kills = 0;
    for (int t = 2; !kills && t < 40; ++t) {
        for (const auto& spawn : host.Tick(t, {{0,{0,0,0}}, {1,{1,0,0}}})) {
            REQUIRE(host.Spawned(spawn.ticket));
            KillEvent k; k.now = t; k.by_player = true; k.enemy_class = spawn.unit_class;
            REQUIRE(host.Killed(spawn.ticket, 0, k).counted);
            ++kills;
        }
    }
    REQUIRE(kills > 0);
    const auto wallet = host.CombatHud(40);
    REQUIRE(wallet);
    const auto loot = host.OpenChestSite(seat, site, 40);
    REQUIRE(loot.outcome == Out::Opened);
    REQUIRE(loot.count == 6);
    REQUIRE(loot.item == 513);
    CHECK(host.OpenedChests() == (UINT64_C(1) << site));
    CHECK(host.OpenChestSite(1 - seat, site, 40).outcome == Out::AlreadyOpened);
    CHECK(host.OpenChestSite(seat, site, 40).outcome == Out::AlreadyOpened);
    CHECK(host.CombatHud(40)->keys == wallet->keys - 1);
    REQUIRE(host.ChestDeliveryPending(seat));
    CHECK_FALSE(host.SettleChestItem(1 - seat, site, 3));
    CHECK_FALSE(host.SettleChestItem(seat, site, 7));
    bool stored = false;
    REQUIRE(host.SettleChestItem(seat, site, 3, &stored) == 0);
    CHECK(stored);
    REQUIRE(host.Kept(static_cast<int>(seat)).size() == 1);
    CHECK(host.Kept(static_cast<int>(seat))[0].count == 3);
    CHECK_FALSE(host.ChestDeliveryPending(seat));
    CHECK_FALSE(host.SettleChestItem(seat, site, 0));
    CHECK(host.CombatHud(40)->supplies == wallet->supplies + loot.supplies);
    CHECK_FALSE(host.PendingGrantsForSeat(seat));
}

// M11b B3 (2026-11-28): the host applies each player hit, the guest's too, so each takes its attacker's seat's run
// multiplier there: one seat's trait never changes the other's hits.
TEST_CASE("online hits take their own seat's run multiplier on the host", "[online][online_run][online_combat]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    HostSession host(loaded.content, {}, Capabilities::All());
    OnlineSeatContext jill;
    jill.unlocked_characters.insert("jill");
    jill.unlocked_perks.insert("jill_finisher");
    jill.equipped[0] = "jill_finisher";  // guns deal 10 percent less
    REQUIRE(host.SetSeatContext(0, jill).ok());
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host.Start({"jill", ""}, {"sheva", ""}, 77, 0, 1.0).ok());
    HitContext hit;
    hit.now = 2.0;
    hit.base_damage = 100;
    hit.target_hp = 1000;
    hit.target_hp_max = 1000;
    const auto mine = host.Outgoing(0, hit);
    const auto theirs = host.Outgoing(1, hit);
    REQUIRE(mine);
    REQUIRE(theirs);
    CHECK(mine->multiplier == Catch::Approx(0.9));
    CHECK(theirs->multiplier == Catch::Approx(1.0));
    CHECK_FALSE(host.Outgoing(2, hit));
}

TEST_CASE("online neutral enemy deaths count without inventing a player's kill effects", "[online][online_run]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    HostSession host(loaded.content, {}, Capabilities::All());
    OnlineSeatContext context;
    context.unlocked_perks.insert("chris_pocket_grenades");
    context.unlocked_perks.insert("field_medic");
    context.equipped[0] = "chris_pocket_grenades";
    context.equipped[2] = "field_medic";
    REQUIRE(host.SetSeatContext(0, context).ok());
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, 1234, 0, 1.0).ok());
    const std::vector<PlayerSpot> players{{0, {0.0, 0.0, 0.0}}, {1, {200.0, 0.0, 0.0}}};
    int neutralCount = 0;
    bool sawAttributedHeal = false;
    for (double now = 2.0; now < 100.0 && !sawAttributedHeal; ++now) {
        for (const auto& request : host.Tick(now, players)) {
            REQUIRE(host.Spawned(request.ticket));
            KillEvent kill; kill.now = now + 0.1; kill.enemy_class = request.unit_class;
            if (neutralCount < 4) {
                kill.by_player = true;
                kill.grant_seat_effects = false;
                CHECK_FALSE(host.Killed(request.ticket, -1, kill).counted);
                kill.by_player = false;
                kill.grant_seat_effects = true;
                CHECK_FALSE(host.Killed(request.ticket, -1, kill).counted);
                kill.grant_seat_effects = false;
                const auto outcome = host.Killed(request.ticket, -1, kill);
                REQUIRE(outcome.counted);
                CHECK(outcome.heal_fraction_queued == 0.0);
                CHECK(outcome.triggered.empty());
                CHECK_FALSE(host.Killed(request.ticket, -1, kill).counted);
                ++neutralCount;
            } else {
                CHECK_FALSE(host.PendingGrantsForSeat(0)); // four neutral deaths did not trigger item-on-kill
                CHECK(host.SnapshotForSeat(0, now)->pending_heal == 0.0);
                kill.by_player = true;
                kill.grant_seat_effects = true;
                const auto outcome = host.Killed(request.ticket, 0, kill);
                REQUIRE(outcome.counted);
                CHECK(outcome.heal_fraction_queued > 0.0); // attributed kills still use the owner's perk
                sawAttributedHeal = true;
                break;
            }
        }
    }
    CHECK(neutralCount == 4);
    CHECK(sawAttributedHeal);
}

TEST_CASE("online session uses a verified map pool for core-generated later routes", "[online][online_run][online_continuation]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    HostSession host(loaded.content, {}, Capabilities::All());
    CHECK_FALSE(host.SetArenaPool({}).ok());
    CHECK_FALSE(host.SetArenaPool({0, -1}).ok());
    CHECK_FALSE(host.SetArenaPool({0, 0}).ok());
    CHECK_FALSE(host.SetArenaPool({0, 999999}).ok());
    REQUIRE(host.SetArenaPool({0, 1, 2, 3}).ok());
    CHECK_FALSE(host.Start({"chris", ""}, {"sheva", ""}, 1234, 4, 1.0).ok());
    REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, 1234, 0, 1.0).ok());
    CHECK_FALSE(host.SetArenaPool({0}).ok());
    const auto runId = host.SnapshotForSeat(0, 1.0)->run_id;
    const std::vector<PlayerSpot> players{{0, {0.0, 0.0, 0.0}}, {1, {200.0, 0.0, 0.0}}};
    for (double now = 2.0; now < 200.0 && host.remaining(); ++now) {
        for (const auto& request : host.Tick(now, players)) {
            REQUIRE(host.Spawned(request.ticket));
            KillEvent kill; kill.now = now + 0.1; kill.by_player = true; kill.enemy_class = request.unit_class;
            REQUIRE(host.Killed(request.ticket, 0, kill).counted);
        }
    }
    REQUIRE(host.remaining() == 0);
    REQUIRE(host.FinishArena(201.0).ok());
    REQUIRE(host.ApplyCommand({0, 1, CommandKind::ResultsReady, 0}).status.ok());
    REQUIRE(host.ApplyCommand({1, 1, CommandKind::ResultsReady, 0}).status.ok());
    REQUIRE(host.ApplyCommand({0, 2, CommandKind::ChooseReward, 0}).status.ok());
    REQUIRE(host.ApplyCommand({1, 2, CommandKind::ChooseReward, 0}).status.ok());
    REQUIRE(host.ApplyCommand({0, 3, CommandKind::LeaveShop, 0}).status.ok());
    REQUIRE(host.ApplyCommand({1, 3, CommandKind::LeaveShop, 0}).status.ok());
    const auto& choices = host.controller()->RouteChoices();
    const auto next = std::find_if(choices.begin(), choices.end(), [](const auto& choice) {
        return choice.map_key > 0 && choice.map_key <= 3;
    });
    REQUIRE(next != choices.end());
    const auto index = static_cast<std::size_t>(next - choices.begin());
    const int chosenStage = next->map_key;
    REQUIRE(host.ApplyCommand({0, 4, CommandKind::VoteRoute, index}).status.ok());
    CHECK_FALSE(host.controller()->state().route_chosen);
    REQUIRE(host.ApplyCommand({1, 4, CommandKind::VoteRoute, index}).status.ok());
    CHECK(host.controller()->PlannedMapKey() == chosenStage);
    for (int seat = 0; seat < 2; ++seat)
        if (const auto grant = host.PendingGrantsForSeat(seat)) REQUIRE(host.AcknowledgeGrants(seat, grant->revision));
    CHECK_FALSE(host.BeginNextArena(0, 205.0).ok());
    REQUIRE(host.BeginNextArena(chosenStage, 205.0).ok());
    CHECK(host.SnapshotForSeat(0, 205.0)->run_id == runId);
    CHECK(host.SnapshotForSeat(0, 205.0)->arena == 2);
    REQUIRE(host.controller()->director());
    CHECK(host.controller()->director()->map().stage == chosenStage);
}

TEST_CASE("online route votes are per seat, retried once and resolve a split to a player's choice", "[online][online_run][online_continuation]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    HostSession host(loaded.content, {}, Capabilities::All());
    REQUIRE(host.SetArenaPool({0, 1, 2, 3}).ok());
    REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, 1234, 0, 1.0).ok());
    CHECK_FALSE(host.ApplyCommand({0, 1, CommandKind::VoteRoute, 0}).status.ok()); // wrong phase consumes revision
    const std::vector<PlayerSpot> players{{0, {0.0, 0.0, 0.0}}, {1, {200.0, 0.0, 0.0}}};
    for (double now = 2.0; now < 200.0 && host.remaining(); ++now) {
        for (const auto& request : host.Tick(now, players)) {
            REQUIRE(host.Spawned(request.ticket));
            KillEvent kill; kill.now = now + 0.1; kill.by_player = true; kill.enemy_class = request.unit_class;
            REQUIRE(host.Killed(request.ticket, 0, kill).counted);
        }
    }
    REQUIRE(host.remaining() == 0);
    REQUIRE(host.FinishArena(201.0).ok());
    REQUIRE(host.ApplyCommand({0, 2, CommandKind::ResultsReady, 0}).status.ok());
    REQUIRE(host.ApplyCommand({1, 1, CommandKind::ResultsReady, 0}).status.ok());
    REQUIRE(host.ApplyCommand({0, 3, CommandKind::ChooseReward, 0}).status.ok());
    REQUIRE(host.ApplyCommand({1, 2, CommandKind::ChooseReward, 0}).status.ok());
    REQUIRE(host.ApplyCommand({0, 4, CommandKind::LeaveShop, 0}).status.ok());
    REQUIRE(host.ApplyCommand({1, 3, CommandKind::LeaveShop, 0}).status.ok());
    const auto choices = host.controller()->RouteChoices();
    REQUIRE(choices.size() >= 2);
    REQUIRE(host.ApplyCommand({0, 5, CommandKind::VoteRoute, 0}).status.ok());
    CHECK(host.ApplyCommand({0, 5, CommandKind::VoteRoute, 0}).duplicate);
    CHECK_FALSE(host.ApplyCommand({0, 6, CommandKind::VoteRoute, 1}).status.ok());
    CHECK(host.RouteVoteForSeat(0) == 0);
    CHECK_FALSE(host.ResolvedRouteVote());
    // 2026-11-30 (the user: "map vote online is not a vote, host always has last word"): the one still voting sees the
    // partner's pick; the one who voted waits with none to show.
    namespace oi = rmre5::online_intermission;
    const auto guestVoting = oi::RunView(host, 1, 202.0);
    REQUIRE(guestVoting);
    CHECK(guestVoting->phase == oi::Phase::Route);
    CHECK(guestVoting->partnerVote == 0);
    const auto hostWaiting = oi::RunView(host, 0, 202.0);
    REQUIRE(hostWaiting);
    CHECK(hostWaiting->phase == oi::Phase::Waiting);
    CHECK(hostWaiting->partnerVote == -1);
    REQUIRE(host.ApplyCommand({1, 4, CommandKind::VoteRoute, 1}).status.ok());
    REQUIRE(host.ResolvedRouteVote());
    const int picked = *host.ResolvedRouteVote();
    CHECK((picked == 0 || picked == 1));
    // Two picks: one drawn at random, and each seat told whose it was.
    for (int seat = 0; seat < 2; ++seat) {
        const auto chosen = oi::RunView(host, seat, 202.0);
        REQUIRE(chosen);
        CHECK(chosen->phase == oi::Phase::Chosen);
        CHECK(chosen->partnerVote == 1 - seat);
        const bool mine = picked == seat;  // seat 0 voted 0, seat 1 voted 1
        CHECK(chosen->status.rfind(mine ? "Split vote, drawn at random: your pick, " : "Split vote, drawn at random: your partner's pick, ", 0) == 0);
        // Each seat's voted map, P1's then P2's, for the loading card's draw (the user's pick C "Slant Split").
        for (std::size_t s = 0; s < 2; ++s) {
            const int key = choices[s].map_key;
            CHECK(chosen->voteStages[s] == (rmre5::online_maps::Supported(key) ? key : -1));
        }
    }
    CHECK(host.controller()->state().route_chosen);
    CHECK(host.controller()->PlannedMapKey() == choices[static_cast<std::size_t>(picked)].map_key);
    CHECK(host.ApplyCommand({1, 4, CommandKind::VoteRoute, 1}).duplicate);
    CHECK(host.ResolvedRouteVote() == picked); // retry must not reroll the tie
    CHECK_FALSE(host.ApplyCommand({1, 5, CommandKind::VoteRoute, 0}).status.ok());
    CHECK(host.ResolvedRouteVote() == picked);
}

TEST_CASE("online: B on the run map takes a player back to their own shop until their vote is in", "[online][online_run][online_continuation]") {
    // 2026-12-22, the user: "you should be able to go back from the map to the shop in case you missclicked".
    namespace oi = rmre5::online_intermission;
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    HostSession host(loaded.content, {}, Capabilities::All());
    REQUIRE(host.SetArenaPool({0, 1, 2, 3}).ok());
    REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, 1234, 0, 1.0).ok());
    const std::vector<PlayerSpot> players{{0, {0.0, 0.0, 0.0}}, {1, {200.0, 0.0, 0.0}}};
    for (double now = 2.0; now < 200.0 && host.remaining(); ++now) {
        for (const auto& request : host.Tick(now, players)) {
            REQUIRE(host.Spawned(request.ticket));
            KillEvent kill; kill.now = now + 0.1; kill.by_player = true; kill.enemy_class = request.unit_class;
            REQUIRE(host.Killed(request.ticket, 0, kill).counted);
        }
    }
    REQUIRE(host.remaining() == 0);
    REQUIRE(host.FinishArena(201.0).ok());
    REQUIRE(host.ApplyCommand({0, 1, CommandKind::ResultsReady, 0}).status.ok());
    REQUIRE(host.ApplyCommand({1, 1, CommandKind::ResultsReady, 0}).status.ok());
    REQUIRE(host.ApplyCommand({0, 2, CommandKind::ChooseReward, 0}).status.ok());
    REQUIRE(host.ApplyCommand({1, 2, CommandKind::ChooseReward, 0}).status.ok());
    const auto hasKind = [](const oi::View& v, oi::Kind kind) {
        return std::any_of(v.rows.begin(), v.rows.begin() + v.count, [&](const oi::Row& r) { return r.kind == kind; });
    };
    // In the shop: no way back to offer, and the host refuses one.
    auto shopView = oi::RunView(host, 1, 202.0);
    REQUIRE(shopView);
    REQUIRE(shopView->phase == oi::Phase::Shop);
    CHECK_FALSE(hasKind(*shopView, oi::Kind::ReturnToShop));
    CHECK(host.ApplyCommand({1, 3, CommandKind::ReturnToShop, 0}).status.code == rm::ErrorCode::WrongPhase);
    // P1 leaves first while P2 still shops: P1's way back is there already (the last row, on the map shown early or on the wait
    // while the routes wait for both), and takes P1 back.
    REQUIRE(host.ApplyCommand({0, 3, CommandKind::LeaveShop, 0}).status.ok());
    {
        const auto early = oi::RunView(host, 0, 202.0);
        REQUIRE(early);
        CHECK((early->phase == oi::Phase::Route || early->phase == oi::Phase::Waiting));
        REQUIRE(early->count > 0);
        CHECK(early->rows[early->count - 1].kind == oi::Kind::ReturnToShop);
        // The wait in its place (routes this PC can't travel to from the stage loaded): the way back is its only row.
        const auto waiting = oi::RunView(host, 0, 202.0, 999);
        REQUIRE(waiting);
        CHECK(waiting->phase == oi::Phase::Waiting);
        REQUIRE(waiting->count == 1);
        CHECK(waiting->rows[0].kind == oi::Kind::ReturnToShop);
        // P2, still shopping, has none.
        const auto p2 = oi::RunView(host, 1, 202.0);
        REQUIRE(p2);
        CHECK(p2->phase == oi::Phase::Shop);
        CHECK_FALSE(hasKind(*p2, oi::Kind::ReturnToShop));
    }
    REQUIRE(host.ApplyCommand({0, 4, CommandKind::ReturnToShop, 0}).status.ok());
    CHECK(host.phase() == rm::Phase::Shop);
    REQUIRE(oi::RunView(host, 0, 202.0)->phase == oi::Phase::Shop);
    REQUIRE(host.ApplyCommand({0, 5, CommandKind::LeaveShop, 0}).status.ok());
    REQUIRE(host.ApplyCommand({1, 4, CommandKind::LeaveShop, 0}).status.ok());
    REQUIRE(host.phase() == rm::Phase::RouteSelection);
    const auto choices = host.controller()->RouteChoices();
    REQUIRE(choices.size() >= 2);

    // On the map: each player's view has its way back as the last row, after the routes (the map made from those alone).
    std::optional<oi::View> guestRoute;
    for (int seat = 0; seat < 2; ++seat) {
        const auto view = oi::RunView(host, seat, 202.0);
        REQUIRE(view);
        REQUIRE(view->phase == oi::Phase::Route);
        REQUIRE(view->count == choices.size() + 1);
        const auto& last = view->rows[view->count - 1];
        CHECK(last.kind == oi::Kind::ReturnToShop);
        CHECK(last.enabled);
        CHECK(last.choice == 0);
        for (std::size_t i = 0; i + 1 < view->count; ++i) CHECK(view->rows[i].kind == oi::Kind::VoteRoute);
        if (seat == 1) guestRoute = view;
    }
    // The wire: the route view with its way back, and its action, both ways; never in a shop's view, never with a choice.
    {
        oi::View v = *guestRoute;
        v.epoch = 31;
        v.revision = 4;
        REQUIRE(oi::wire::ValidView(v));
        oi::wire::Body body{};
        REQUIRE(oi::wire::EncodeBody(v, body));
        CHECK(body[3] == oi::wire::kViewFormat);
        oi::View back;
        REQUIRE(oi::wire::DecodeBody(body, v.epoch, v.revision, back));
        CHECK(back == v);
        const oi::Action action{v.epoch, v.revision, 1, oi::Kind::ReturnToShop, 0, 0};
        CHECK(oi::wire::ValidAction(action));
        CHECK(oi::AllowsAction(v, action));
        CHECK(oi::CommandFor(oi::Kind::ReturnToShop) == CommandKind::ReturnToShop);
        auto withChoice = action;
        withChoice.choice = 1;
        CHECK_FALSE(oi::wire::ValidAction(withChoice));
        CHECK_FALSE(oi::AllowsAction(v, withChoice));
        oi::View shop = *shopView;
        shop.epoch = 31;
        shop.revision = 2;
        REQUIRE(oi::wire::ValidView(shop));
        REQUIRE(shop.count < shop.rows.size());
        shop.rows[shop.count++] = oi::Row{oi::Kind::ReturnToShop, 0, true, "BACK TO SHOP", ""};
        CHECK_FALSE(oi::wire::ValidView(shop));
        // The wait for the partner's shop may carry it (its only row).
        oi::View wait;
        wait.epoch = 31;
        wait.revision = 5;
        wait.phase = oi::Phase::Waiting;
        wait.status = "The other player is choosing a reward or shopping.";
        wait.count = 1;
        wait.rows[0] = oi::Row{oi::Kind::ReturnToShop, 0, true, "BACK TO SHOP", "Your shop as you left it."};
        CHECK(oi::wire::ValidView(wait));
        oi::wire::Body waitBody{};
        REQUIRE(oi::wire::EncodeBody(wait, waitBody));
        oi::View waitBack;
        REQUIRE(oi::wire::DecodeBody(waitBody, wait.epoch, wait.revision, waitBack));
        CHECK(waitBack == wait);
        CHECK(oi::AllowsAction(wait, oi::Action{wait.epoch, wait.revision, 1, oi::Kind::ReturnToShop, 0, 0}));
    }

    // P1 votes: their way back is gone (the host refuses it); P2 still has theirs.
    REQUIRE(host.ApplyCommand({0, 6, CommandKind::VoteRoute, 0}).status.ok());
    CHECK(host.ApplyCommand({0, 7, CommandKind::ReturnToShop, 0}).status.code == rm::ErrorCode::AlreadyChosen);
    CHECK(host.phase() == rm::Phase::RouteSelection);
    const auto p2Voting = oi::RunView(host, 1, 202.0);
    REQUIRE(p2Voting);
    CHECK(p2Voting->phase == oi::Phase::Route);
    CHECK(hasKind(*p2Voting, oi::Kind::ReturnToShop));
    // P2 goes back: their own shop as they left it, P1's vote kept, P1 waiting.
    REQUIRE(host.ApplyCommand({1, 5, CommandKind::ReturnToShop, 0}).status.ok());
    CHECK(host.ApplyCommand({1, 5, CommandKind::ReturnToShop, 0}).duplicate);
    CHECK(host.phase() == rm::Phase::Shop);
    CHECK(host.RouteVoteForSeat(0) == 0);
    const auto p2Shop = oi::RunView(host, 1, 203.0);
    REQUIRE(p2Shop);
    CHECK(p2Shop->phase == oi::Phase::Shop);
    CHECK(hasKind(*p2Shop, oi::Kind::LeaveShop));
    CHECK_FALSE(hasKind(*p2Shop, oi::Kind::ReturnToShop));
    const auto p1Waits = oi::RunView(host, 0, 203.0);
    REQUIRE(p1Waits);
    CHECK(p1Waits->phase == oi::Phase::Waiting);
    // P2 leaves again and votes: the route goes, and no way back after it.
    REQUIRE(host.ApplyCommand({1, 6, CommandKind::LeaveShop, 0}).status.ok());
    REQUIRE(host.ApplyCommand({1, 7, CommandKind::VoteRoute, 0}).status.ok());
    REQUIRE(host.ResolvedRouteVote() == 0);
    CHECK(host.controller()->state().route_chosen);
    CHECK_FALSE(host.ApplyCommand({1, 8, CommandKind::ReturnToShop, 0}).status.ok());
    CHECK(host.ApplyCommand({1, 9, CommandKind::ReturnToShop, 1}).status.code == rm::ErrorCode::InvalidArgument);
}

namespace {
namespace stage = rmre5::online_stage;
struct FakeResultsTransport : stage::ResultsTransport {
    bool live = true;
    std::array<stage::Delivery, 2> deliveries{stage::Delivery::Pending, stage::Delivery::Pending};
    int choiceAcks = 0;
    int resultsAcks = 0;
    std::function<bool(const rmre5::online_reward::Offer&)> filter;
    bool Live(std::uint64_t, std::uint8_t, std::uint8_t) override { return live; }
    bool Arm(std::uint64_t) override { return true; }
    bool Supports(const rmre5::online_reward::Offer& offer) override { return !filter || filter(offer); }
    bool AckResults(std::uint64_t) override { ++resultsAcks; return true; }
    bool Offer(std::uint64_t, const std::array<rmre5::online_reward::Offer, rmre5::online_reward::kMaxChoices>&, std::uint8_t, std::uint32_t) override { return true; }
    bool BeginDelivery(int seat, const rmre5::online_reward::Offer&, const RunSnapshot&, const std::optional<GrantBatch>&, std::uint32_t& rev) override {
        rev = static_cast<std::uint32_t>(seat + 2); return true;
    }
    stage::Delivery PollDelivery(int seat, std::uint32_t) override { return deliveries[seat]; }
    std::array<bool, 2> unapplied{};  // M11b A2: a Failed delivery that wrote nothing
    bool Unapplied(int seat, std::uint32_t) const override { return unapplied[static_cast<std::size_t>(seat)]; }
    bool AckChoice(std::uint64_t, std::uint64_t) override { ++choiceAcks; return true; }
};
}

TEST_CASE("online results bridge waits for confirmed owner delivery", "[online][online_results_bridge]") {
    const bool finalArena = GENERATE(false, true);
    const auto dir = test::ConfigDir();
    auto loaded = Content::LoadFromDirectory(dir);
    if (finalArena) {
        auto economy = nlohmann::json::parse(test::ReadText(dir / "economy.json"));
        economy["run"]["arena_count"] = 1;
        economy["ladder"]["enabled"] = false;
        loaded = Content::LoadFromStrings({test::ReadText(dir / "perks.json"), test::ReadText(dir / "weapons.json"),
            test::ReadText(dir / "characters.json"), test::ReadText(dir / "routes.json"), economy.dump(),
            test::ReadText(dir / "loadouts.json"), test::ReadText(dir / "maps.json")});
    }
    REQUIRE(loaded.ok());
    HostSession host(loaded.content, {}, Capabilities::All());
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, 1234, 0, 1.0).ok());
    const std::vector<PlayerSpot> players{{0, {0.0, 0.0, 0.0}}, {1, {200.0, 0.0, 0.0}}};
    for (double now = 2; now < 200 && host.remaining(); ++now) {
        for (const auto& request : host.Tick(now, players)) {
            REQUIRE(host.Spawned(request.ticket));
            KillEvent kill; kill.now = now + 0.1; kill.by_player = true; kill.enemy_class = request.unit_class;
            REQUIRE(host.Killed(request.ticket, 0, kill).counted);
        }
    }
    REQUIRE(host.remaining() == 0);
    stage::Coordinator gate(312, 2, 5);
    REQUIRE(gate.Peer({312, 1, stage::PeerKind::Ready, 0}, 2) == stage::Result::Applied);
    REQUIRE(gate.Peer({312, 1, stage::PeerKind::Ready, 1}, 5) == stage::Result::Applied);
    REQUIRE(gate.Control({312, 1, stage::ControlKind::RunCreated, -1, 0}, 2) == stage::Result::Applied);
    REQUIRE(gate.Control({312, 2, stage::ControlKind::LoadoutIssued, 0, 1}, 2) == stage::Result::Applied);
    REQUIRE(gate.Control({312, 3, stage::ControlKind::LoadoutIssued, 1, 1}, 2) == stage::Result::Applied);
    REQUIRE(gate.Peer({312, 2, stage::PeerKind::LoadoutResult, 0, 1}, 2) == stage::Result::Applied);
    REQUIRE(gate.Peer({312, 2, stage::PeerKind::LoadoutResult, 1, 1}, 5) == stage::Result::Applied);
    rmre5::online_stage_ui::HostCoordinator ui;
    FakeResultsTransport net;
    stage::ResultsBridge bridge(312, 2, 5, 990, host, gate, ui, net);
    REQUIRE(bridge.Begin(201, "Arena cleared"));
    if (!finalArena) {
        SECTION("guest can select, receive, shop and vote while host stays on results") {
            namespace im = rmre5::online_intermission;
            REQUIRE(bridge.Ready(1, 42));
            REQUIRE(bridge.PublishOffers(202));
            REQUIRE(bridge.Choose(1, 0, 72, 203));
            net.deliveries[1] = stage::Delivery::Confirmed;
            REQUIRE(bridge.ServiceDelivery());
            CHECK(net.choiceAcks == 1);
            CHECK_FALSE(host.ResultsReady(0));
            CHECK(ui.ViewModel().CurrentPhase() == rmre5::online_stage_ui::Phase::Results);
            REQUIRE(bridge.Delivered(1));
            REQUIRE_FALSE(bridge.Delivered(0));
            REQUIRE(im::RunView(host, 1, 260)->phase == im::Phase::Shop);
            REQUIRE(host.ApplyCommand({1, 3, CommandKind::LeaveShop}).status.ok());
            REQUIRE(im::RunView(host, 1, 310)->phase == im::Phase::Route);
            REQUIRE(host.ApplyCommand({1, 4, CommandKind::VoteRoute, 0}).status.ok());
            REQUIRE(im::RunView(host, 1, 311)->phase == im::Phase::Waiting);
            CHECK_FALSE(host.ResolvedRouteVote());
            CHECK(host.phase() == Phase::RewardSelection);
            ui.ViewModel().Decide(rmre5::nativemenu::ScreenId{}, 0);
            REQUIRE(bridge.Ready(0));
            REQUIRE(bridge.PublishOffers(312));
            ui.ViewModel().Decide(rmre5::nativemenu::ScreenId{}, 0);
            REQUIRE(bridge.Choose(0, 0, 0, 313));
            net.deliveries[0] = stage::Delivery::Confirmed;
            REQUIRE(bridge.ServiceDelivery());
            REQUIRE(bridge.Delivered(0));
            REQUIRE(im::RunView(host, 0, 314)->phase == im::Phase::Shop);
            REQUIRE(host.ApplyCommand({0, 3, CommandKind::LeaveShop}).status.ok());
            REQUIRE(host.ApplyCommand({0, 4, CommandKind::VoteRoute, 0}).status.ok());
            REQUIRE(host.ResolvedRouteVote() == 0);
            return;
        }
    }
    ui.ViewModel().Decide(rmre5::nativemenu::ScreenId{}, 0);
    REQUIRE(bridge.Ready(0));
    CHECK_FALSE(bridge.runFinished());
    REQUIRE(bridge.Ready(1, 42));
    CHECK(bridge.Ready(1, 42));
    CHECK_FALSE(bridge.Ready(1, 43));
    if (finalArena) {
        REQUIRE(bridge.runFinished());
        REQUIRE(host.phase() == Phase::RunComplete);
        auto finished = rmre5::online_intermission::RunView(host, 0, 201.0);
        REQUIRE(finished);
        REQUIRE(finished->phase == rmre5::online_intermission::Phase::Finished);
        REQUIRE(finished->count == 0);
        finished->epoch = 312;
        finished->revision = 1;
        REQUIRE(ui.ViewModel().EnableIntermission(312, 2));
        REQUIRE(ui.ViewModel().ShowIntermission(312, 2, *finished));
        CHECK(ui.ViewModel().Build(rmre5::nativemenu::ScreenId{}).header == "RUN COMPLETE");
        CHECK(net.choiceAcks == 0);
        return;
    }
    SECTION("guest chooses first and both verified rewards lead to the shop") {
        REQUIRE(ui.ViewModel().EnableIntermission(312, 2));
        REQUIRE(bridge.PublishOffers(202));
        REQUIRE(bridge.Choose(1, 0, 72, 203));
        CHECK(gate.phase() == stage::Phase::Rewards);
        CHECK(net.choiceAcks == 0);
        CHECK_FALSE(host.SnapshotForSeat(0, 203)->reward_chosen);
        CHECK(ui.ViewModel().Build(rmre5::nativemenu::ScreenId::MatchResults).header == "CHOOSE A REWARD");
        ui.ViewModel().Decide(rmre5::nativemenu::ScreenId{}, 0);
        REQUIRE(bridge.Choose(0, 0, 0, 204));
        net.deliveries[0] = stage::Delivery::Confirmed;
        REQUIRE(bridge.ServiceDelivery());
        CHECK(net.choiceAcks == 0);
        net.deliveries[1] = stage::Delivery::Confirmed;
        REQUIRE(bridge.ServiceDelivery());
        CHECK(net.choiceAcks == 1);
        REQUIRE(gate.phase() == stage::Phase::Complete);
        auto shop = rmre5::online_intermission::RunView(host, 0, 204.0);
        REQUIRE(shop);
        shop->epoch = 312;
        shop->revision = 1;
        REQUIRE(ui.ViewModel().ShowIntermission(312, 2, *shop));
        CHECK(ui.ViewModel().Build(rmre5::nativemenu::ScreenId::MatchResults).header.find("SHOP") != std::string::npos);
        return;
    }
    SECTION("no supported offers fails visibly without a choice") {
        net.filter = [](const auto&) { return false; };
        CHECK_FALSE(bridge.PublishOffers(202));
        CHECK(gate.phase() == stage::Phase::Aborted);
        CHECK(ui.ViewModel().CurrentPhase() == rmre5::online_stage_ui::Phase::Failed);
        CHECK(ui.ViewModel().Build(rmre5::nativemenu::ScreenId::MatchResults).items[0].help.find("NO ITEM OR SUPPLIES") != std::string::npos);
        return;
    }
    SECTION("filtered display choices map to original core indices") {
        const auto first = host.SnapshotForSeat(0, 202);
        const auto second = host.SnapshotForSeat(1, 202);
        REQUIRE(first);
        REQUIRE(second);
        REQUIRE(first->reward_offers.size() >= 2);
        REQUIRE_FALSE(second->reward_offers.empty());
        const auto id0 = first->reward_offers.back().id;
        const auto id1 = second->reward_offers.back().id;
        net.filter = [id0, id1](const auto& offer) { return offer.id == id0 || offer.id == id1; };
        auto expectedIndex = [&](const auto& offers) {
            for (std::size_t i = 0; i < offers.size(); ++i)
                if (offers[i].id == id0 || offers[i].id == id1) return i;
            return offers.size();
        };
        const auto index0 = expectedIndex(first->reward_offers);
        const auto index1 = expectedIndex(second->reward_offers);
        REQUIRE(index0 < first->reward_offers.size());
        REQUIRE(index1 < second->reward_offers.size());
        REQUIRE(bridge.PublishOffers(202));
        ui.ViewModel().Decide(rmre5::nativemenu::ScreenId{}, 0);
        REQUIRE(bridge.Choose(0, 0, 0, 203));
        REQUIRE(bridge.Choose(1, 0, 72, 203));
        CHECK(host.ApplyCommand({0, 2, CommandKind::ChooseReward, index0}).duplicate);
        CHECK(host.ApplyCommand({1, 2, CommandKind::ChooseReward, index1}).duplicate);
        return;
    }
    // M11b A2: the guest picks an item reward and its delivery fails.
    const auto chooseGuestItem = [&]() -> std::int64_t {
        REQUIRE(bridge.PublishOffers(202));
        const auto guest = host.SnapshotForSeat(1, 202);
        REQUIRE(guest);
        std::size_t item = guest->reward_offers.size();
        for (std::size_t i = 0; i < guest->reward_offers.size() && item == guest->reward_offers.size(); ++i)
            if (guest->reward_offers[i].kind == "item") item = i;
        REQUIRE(item < guest->reward_offers.size());
        REQUIRE(bridge.Choose(1, static_cast<std::uint8_t>(item), 72, 203));
        net.deliveries[1] = stage::Delivery::Failed;
        return guest->supplies;
    };
    SECTION("a reward of items that could not be written is paid as Naira and the results go on") {
        const auto before = chooseGuestItem();
        net.unapplied[1] = true;
        REQUIRE(bridge.ServiceDelivery());
        CHECK(bridge.PaidAsNaira(1));
        CHECK(bridge.Delivered(1));
        CHECK(net.choiceAcks == 1);
        CHECK_FALSE(bridge.failed());
        CHECK_FALSE(host.PendingGrantsForSeat(1));
        CHECK(host.SnapshotForSeat(1, 204)->supplies > before);
        return;
    }
    SECTION("a reward that may have arrived in part still ends the stage") {
        (void)chooseGuestItem();
        CHECK_FALSE(bridge.ServiceDelivery());
        CHECK(bridge.failed());
        CHECK_FALSE(bridge.PaidAsNaira(1));
        CHECK(net.choiceAcks == 0);
        return;
    }
    REQUIRE(bridge.PublishOffers(202));
    ui.ViewModel().Decide(rmre5::nativemenu::ScreenId{}, 0);
    REQUIRE(bridge.Choose(0, 0, 0, 203));
    REQUIRE(bridge.Choose(1, 0, 72, 203));
    CHECK(bridge.Choose(1, 0, 72, 203));
    CHECK_FALSE(bridge.Choose(1, 0, 73, 203));
    SECTION("confirmed delivery precedes acknowledgement") {
        REQUIRE(bridge.ServiceDelivery());
        CHECK(net.choiceAcks == 0);
        CHECK(gate.phase() == stage::Phase::RewardDelivery);
        CHECK(ui.ViewModel().CurrentPhase() == rmre5::online_stage_ui::Phase::WaitingForChoiceAck);
        net.deliveries[0] = stage::Delivery::Confirmed;
        REQUIRE(bridge.ServiceDelivery());
        CHECK(net.choiceAcks == 0);
        net.deliveries[1] = stage::Delivery::Confirmed;
        REQUIRE(bridge.ServiceDelivery());
        CHECK(net.choiceAcks == 1);
        CHECK(gate.phase() == stage::Phase::Complete);
    }
    SECTION("failed delivery aborts without acknowledging guest") {
        net.deliveries[1] = stage::Delivery::Failed;
        CHECK_FALSE(bridge.ServiceDelivery());
        CHECK(bridge.failed());
        CHECK(gate.phase() == stage::Phase::Aborted);
        CHECK(net.choiceAcks == 0);
        CHECK(ui.ViewModel().CurrentPhase() == rmre5::online_stage_ui::Phase::Failed);
    }
    SECTION("guest delivery opens that shop while the host still waits for its reward") {
        net.deliveries[1] = stage::Delivery::Confirmed;
        REQUIRE(bridge.ServiceDelivery());
        CHECK(net.choiceAcks == 1);
        CHECK(gate.phase() == stage::Phase::RewardDelivery);
        net.deliveries[0] = stage::Delivery::Confirmed;
        REQUIRE(bridge.ServiceDelivery());
        CHECK(net.choiceAcks == 1);
        CHECK(gate.phase() == stage::Phase::Complete);
    }
}

TEST_CASE("online host sandbox plays a real two-seat Rogue arena without changing the profile", "[online][online_run]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    Profile original;
    original.stats.runs_started = 17;
    original.active_run = ActiveRunCheckpoint{};
    original.active_run->run_id = "saved-run";
    const auto before = SerializeProfile(original);

    HostSession host(loaded.content, original, Capabilities::All());
    CHECK_FALSE(host.AllowOnlyClasses({}).ok());
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, 1234, 0, 1.0).ok());
    CHECK_FALSE(host.AllowOnlyClasses({"uEm11"}).ok());
    CHECK(SerializeProfile(original) == before);
    REQUIRE(host.active());
    REQUIRE(host.controller());
    CHECK(host.controller()->SeatCount() == 2);
    CHECK(host.controller()->profile().stats.runs_started == 18);
    REQUIRE(host.LoadoutForSeat(0));
    REQUIRE(host.LoadoutForSeat(1));
    CHECK_FALSE(host.LoadoutForSeat(2));
    REQUIRE(host.SnapshotForSeat(0, 1.0));
    REQUIRE(host.SnapshotForSeat(1, 1.0));
    CHECK(host.SnapshotForSeat(0, 1.0)->character_id == "chris");
    CHECK(host.SnapshotForSeat(1, 1.0)->character_id == "sheva");
    CHECK(host.remaining() == 40);  // shipped first route: 20 x 2.0 co-op (since 2026-12-20)
    CHECK_FALSE(host.FinishArena(2.0).ok());

    const std::vector<PlayerSpot> players{{0, {0.0, 0.0, 0.0}}, {1, {200.0, 0.0, 0.0}}};
    int total = 0;
    for (double now = 2.0; now < 200.0 && host.remaining() > 0; now += 1.0) {
        auto requests = host.Tick(now, players);
        for (const auto& request : requests) {
            CHECK(request.unit_class == "uEm10");
            // Match the adapter's first online stage guard against shipped
            // content, rather than only testing the director in isolation.
            CHECK_FALSE(request.boss);
            CHECK_FALSE(request.add);
            CHECK(request.hp == 0);
            CHECK(request.elite.empty());
            REQUIRE(host.Spawned(request.ticket));
            CHECK_FALSE(host.Spawned(request.ticket));
            KillEvent kill;
            kill.now = now + 0.1;
            kill.by_player = true;
            kill.enemy_class = request.unit_class;
            CHECK_FALSE(host.Killed(request.ticket, 2, kill).counted);
            const auto result = host.Killed(request.ticket, total % 2, kill);
            REQUIRE(result.counted);
            CHECK(result.arena_complete == (host.remaining() == 0));
            CHECK_FALSE(host.Killed(request.ticket, total % 2, kill).counted);
            ++total;
        }
    }
    CHECK(total == 40);
    CHECK(host.remaining() == 0);
    auto result = host.FinishArena(201.0);
    REQUIRE(result.ok());
    CHECK(host.phase() == Phase::ArenaResults);
    CHECK_FALSE(host.FinishArena(202.0).ok());
    REQUIRE(host.SnapshotForSeat(0, 201.0)->last_result);
    REQUIRE(host.SnapshotForSeat(1, 201.0)->last_result);
    CHECK(host.SnapshotForSeat(0, 201.0)->last_result->kills == 40);
    CHECK_FALSE(host.ResultsReady(0));
    CHECK_FALSE(host.ApplyCommand({0, 2, CommandKind::ResultsReady, 0}).status.ok());
    const auto first = host.ApplyCommand({0, 1, CommandKind::ResultsReady, 0});
    REQUIRE(first.status.ok());
    CHECK_FALSE(first.duplicate);
    CHECK(host.ResultsReady(0));
    CHECK(host.phase() == Phase::RewardSelection);
    CHECK_FALSE(host.ResultsReady(1));
    const auto firstRetry = host.ApplyCommand({0, 1, CommandKind::ResultsReady, 0});
    CHECK(firstRetry.status.ok());
    CHECK(firstRetry.duplicate);
    CHECK_FALSE(host.ApplyCommand({0, 1, CommandKind::ChooseReward, 0}).status.ok());
    REQUIRE(host.ApplyCommand({1, 1, CommandKind::ResultsReady, 0}).status.ok());
    CHECK(host.phase() == Phase::RewardSelection);
    REQUIRE_FALSE(host.SnapshotForSeat(0, 202.0)->reward_offers.empty());
    REQUIRE_FALSE(host.SnapshotForSeat(1, 202.0)->reward_offers.empty());
    CHECK_FALSE(host.ApplyCommand({0, 2, CommandKind::ChooseReward, 999}).status.ok());
    const auto failedRetry = host.ApplyCommand({0, 2, CommandKind::ChooseReward, 999});
    CHECK_FALSE(failedRetry.status.ok());
    CHECK(failedRetry.duplicate);
    const auto offers0 = host.SnapshotForSeat(0, 202.0)->reward_offers;
    const auto offers1 = host.SnapshotForSeat(1, 202.0)->reward_offers;
    const auto chooseItem = [](const std::vector<OfferView>& offers) {
        for (std::size_t i = 0; i < offers.size(); ++i) {
            if (offers[i].kind == "item" || offers[i].kind == "weapon") return i;
        }
        return std::size_t{0};
    };
    const auto choice0 = chooseItem(offers0);
    const auto choice1 = chooseItem(offers1);
    REQUIRE((offers1[choice1].kind == "item" || offers1[choice1].kind == "weapon"));
    REQUIRE(host.ApplyCommand({0, 3, CommandKind::ChooseReward, choice0}).status.ok());
    CHECK(host.SnapshotForSeat(0, 202.0)->reward_chosen);
    CHECK_FALSE(host.SnapshotForSeat(1, 202.0)->reward_chosen);
    CHECK(host.phase() == Phase::RewardSelection);
    REQUIRE(host.ApplyCommand({1, 2, CommandKind::ChooseReward, choice1}).status.ok());
    CHECK(host.phase() == Phase::Shop);
    CHECK(host.ApplyCommand({1, 2, CommandKind::ChooseReward, choice1}).duplicate);
    CHECK_FALSE(host.ApplyCommand({1, 2, CommandKind::ChooseReward, choice1 + 1}).status.ok());
    CHECK_FALSE(host.ApplyCommand({0, 1, CommandKind::ResultsReady, 0}).status.ok()); // stale
    CHECK_FALSE(host.ApplyCommand({2, 1, CommandKind::ResultsReady, 0}).status.ok());
    CHECK_FALSE(host.AcknowledgeGrants(0, 0));
    CHECK_FALSE(host.AcknowledgeGrants(2, 1));
    int batches = 0;
    for (int seat = 0; seat < 2; ++seat) {
        const auto batch = host.PendingGrantsForSeat(seat);
        if (!batch) continue;
        ++batches;
        REQUIRE_FALSE(batch->items.empty());
        REQUIRE(host.PendingGrantsForSeat(seat));
        CHECK(host.PendingGrantsForSeat(seat)->revision == batch->revision);
        CHECK_FALSE(host.AcknowledgeGrants(seat, batch->revision + 1));
        if (seat == 1) {
            // Core reward was already committed, even if delivery has not
            // succeeded. A refusal cannot roll it back; retain the batch and
            // do not confuse its existence with a delivered game item.
            const auto& item = batch->items.front();
            REQUIRE(item.game_item > 0);
            REQUIRE(item.game_item <= 0xffff);
            REQUIRE(item.count > 0);
            REQUIRE(item.count <= inv::kMaxCount);
            inv::Inventory refused{};
            refused[0] = {static_cast<std::uint16_t>(item.game_item), static_cast<std::uint16_t>(item.count), 0, 0, false};
            inv::Sender sender({0, 1, 10, 20, 30}, inv::Type::Command, 0);
            inv::Receiver receiver({1, 0, 20, 10, 30}, inv::Type::Command, 0);
            REQUIRE(sender.Begin(refused));
            inv::Message refusal;
            REQUIRE(receiver.Reject(*sender.Pending(), refusal));
            REQUIRE(sender.OnAck(refusal));
            CHECK(sender.Rejected());
            CHECK(host.phase() == Phase::Shop);
            REQUIRE(host.PendingGrantsForSeat(seat));
            CHECK(host.PendingGrantsForSeat(seat)->revision == batch->revision);
            CHECK(host.SnapshotForSeat(seat, 202.0)->reward_chosen);
            continue; // no false ACK for an item the guest refused
        }
        REQUIRE(host.AcknowledgeGrants(seat, batch->revision));
        CHECK(host.AcknowledgeGrants(seat, batch->revision)); // ack retry
    }
    CHECK(batches > 0); // the selected real item/weapon creates a delivery batch
    CHECK(SerializeProfile(original) == before);
    CHECK(original.active_run->run_id == "saved-run");
}

// 2026-12-07, the user's two-machine test: the PC as Piers (a mod in S.T.A.R.S. Barry's costume slot 16) and the Deck as
// Barry read PIERS and BARRY, then the arena stopped at its start ("Rogue run or advertised enemy budget is unsupported"):
// the host's run refused the pair as one machine's one costume file. Each machine wears that file for its own player.
TEST_CASE("online host sandbox starts two players in one costume slot, one of them a mod's", "[online][online_run]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    for (const bool piersHosts : {true, false}) {
        INFO("piers hosts " << piersHosts);
        const Player piers{"piers", "piers_retro"}, barry{"barry", "barry_stars"};
        REQUIRE(rmre5::SkinCostume(*loaded.content, piers.skin) == rmre5::SkinCostume(*loaded.content, barry.skin));
        HostSession host(loaded.content, {}, Capabilities::All());
        OnlineSeatContext seats[2];
        rmre5::ClaimCharacter(*loaded.content, piersHosts ? piers.character : barry.character, piersHosts ? piers.skin : barry.skin, seats[0]);
        rmre5::ClaimCharacter(*loaded.content, piersHosts ? barry.character : piers.character, piersHosts ? barry.skin : piers.skin, seats[1]);
        REQUIRE(host.SetSeatContext(0, seats[0]).ok());
        REQUIRE(host.SetSeatContext(1, seats[1]).ok());
        REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
        const Status started = host.Start(piersHosts ? piers : barry, piersHosts ? barry : piers, 1207, 0, 1.0);
        INFO(started.message);
        REQUIRE(started.ok());
        REQUIRE(host.SnapshotForSeat(0, 1.0));
        REQUIRE(host.SnapshotForSeat(1, 1.0));
        CHECK(host.SnapshotForSeat(piersHosts ? 0 : 1, 1.0)->character_id == "piers");
        CHECK(host.SnapshotForSeat(piersHosts ? 1 : 0, 1.0)->character_id == "barry");
    }
}

TEST_CASE("online host sandbox rejects invalid setup and stale spawn reports", "[online][online_run]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    HostSession noHooks(loaded.content, {}, {});
    CHECK_FALSE(noHooks.Start({"chris", ""}, {"sheva", ""}, 1, 0, 0.0).ok());
    HostSession host(loaded.content, {}, Capabilities::All());
    CHECK_FALSE(host.Start({"chris", ""}, {"no-such-character", ""}, 1, 0, 0.0).ok());
    CHECK_FALSE(host.Start({"chris", ""}, {"sheva", ""}, 1, -123, 0.0).ok());
    REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, 1, 0, 0.0).ok());
    CHECK_FALSE(host.Start({"chris", ""}, {"sheva", ""}, 1, 0, 0.0).ok());
    CHECK_FALSE(host.Spawned(9000));
    CHECK_FALSE(host.SpawnFailed(9000));
    const auto requests = host.Tick(1.0, std::vector<PlayerSpot>{{0, {0.0, 0.0, 0.0}}});
    REQUIRE_FALSE(requests.empty());
    REQUIRE(host.SpawnFailed(requests.front().ticket));
    CHECK_FALSE(host.Spawned(requests.front().ticket));
    CHECK_FALSE(host.SpawnFailed(requests.front().ticket));
    CHECK(host.remaining() == 40);
    HostSession unsupported(loaded.content, {}, Capabilities::All());
    REQUIRE(unsupported.AllowOnlyClasses({"no-such-enemy"}).ok());
    CHECK_FALSE(unsupported.Start({"chris", ""}, {"sheva", ""}, 1, 0, 0.0).ok());
}

namespace {
std::optional<inv::ItemRule> SimRule(void* ctx, std::uint16_t id) {
    const auto& permitted = *static_cast<const inv::Inventory*>(ctx);
    inv::ItemRule rule;
    rule.id = id;
    rule.allowed = std::any_of(permitted.begin(), permitted.end(), [id](const auto& c) { return c.item == id; });
    rule.modelAvailable = true; // simulated condition, not a game resource check
    rule.maxCount = inv::kMaxCount;
    rule.allowEmptyCount = true;
    rule.maxLevels.fill(127);
    return rule;
}

inv::Message TransmitInventory(const inv::Message& message) {
    inv::Packet bytes{};
    REQUIRE(inv::Encode(message, bytes));
    inv::Message decoded;
    REQUIRE(inv::Decode(bytes.data(), bytes.size(), decoded));
    return decoded;
}
} // namespace

TEST_CASE("online stage components cooperate across a simulated bound session", "[online][online_run][online_integration]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    Profile original;
    original.stats.runs_started = 19;
    const auto savedProfile = SerializeProfile(original);
    HostSession host(loaded.content, original, Capabilities::All());
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, 1234, 0, 1.0).ok());
    const auto guestLoadout = host.LoadoutForSeat(1);
    REQUIRE(guestLoadout);
    const auto* gun = loaded.content->FindWeapon(guestLoadout->weapon_id);
    REQUIRE(gun);
    REQUIRE(gun->game_item > 0);
    REQUIRE(gun->game_item <= 0xffff);

    // Build a *simulated* local grid using the real core's starting loadout.
    // The fake current grid starts with the desired gun equipped; no game API
    // or disk profile is touched, and no real loadout mapping is asserted.
    inv::Inventory current{};
    current[0] = {static_cast<std::uint16_t>(gun->game_item), 1, 0, 0, true};
    inv::Inventory target = current;
    std::size_t next = 1;
    for (const auto& item : guestLoadout->items) {
        if (item.game_item <= 0 || item.game_item > 0xffff || item.count <= 0) continue;
        const auto id = static_cast<std::uint16_t>(item.game_item);
        if ((id >> 8) < 1 || (id >> 8) > 4) continue;
        bool merged = false;
        for (auto& cell : target) if (cell.item == id && !cell.equipped) {
            const int count = static_cast<int>(cell.count) + item.count;
            REQUIRE(count <= inv::kMaxCount);
            cell.count = static_cast<std::uint16_t>(count);
            merged = true;
            break;
        }
        if (!merged && id != target[0].item) {
            REQUIRE(next < target.size());
            REQUIRE(item.count <= inv::kMaxCount);
            target[next++] = {id, static_cast<std::uint16_t>(item.count), 0, 0, false};
        }
    }
    // Model a native extra item that the planned Rogue loadout removes.
    const auto unused = std::find_if(target.begin() + 1, target.end(), [](const auto& cell) { return inv::Empty(cell); });
    REQUIRE(unused != target.end());
    current[static_cast<std::size_t>(unused - target.begin())] = {0x0305, 1, 0, 0, false};
    const inv::Binding hostBinding{0, 1, 101, 202, 300};
    const inv::Binding guestBinding{1, 0, 202, 101, 300};
    inv::Sender sender(hostBinding, inv::Type::Command, 0);
    inv::Receiver receiver(guestBinding, inv::Type::Command, 0);
    REQUIRE(sender.Begin(target));
    const auto command = TransmitInventory(*sender.Pending());
    REQUIRE(receiver.Inspect(command) == inv::Decision::New);

    SECTION("a stalled guest leaves the loadout unacknowledged") {
        // The application coordinator must hold arena spawns until this ACK;
        // HostSession alone does not implement that gate.
        CHECK(sender.Pending());
        CHECK(sender.Acknowledged() == 0);
        CHECK(host.remaining() == 40);
        CHECK(current != target);
        CHECK(SerializeProfile(original) == savedProfile);
    }
    SECTION("a guest's refusal gets the same answer on retransmission and the next command follows it (M11b A2)") {
        inv::Message ack;
        REQUIRE(receiver.Reject(command, ack));
        REQUIRE(sender.OnAck(TransmitInventory(ack)));
        CHECK(sender.Rejected());
        CHECK(sender.Acknowledged() == 0);
        REQUIRE(receiver.Acknowledge(command, ack));
        CHECK(ack.type == inv::Type::Rejected);
        REQUIRE(sender.Begin(target));
        CHECK(sender.Pending()->revision == 2);
        CHECK(receiver.Inspect(TransmitInventory(*sender.Pending())) == inv::Decision::New);
        CHECK(host.remaining() == 40);
        CHECK(SerializeProfile(original) == savedProfile);
    }
    SECTION("one accepted loadout, thirty tracked kills and per-seat rewards") {
        const auto plan = inv::PlanInventory(current, target, true, true, SimRule, &target);
        REQUIRE(plan.ok());
        int applyCount = 0;
        for (std::size_t i = 0; i < plan.count; ++i) {
            const auto& op = plan.operations[i];
            REQUIRE(current[op.cell] == op.expected);
            current[op.cell] = op.desired; // local in-memory simulation only
        }
        ++applyCount;
        REQUIRE(current == target);
        REQUIRE(receiver.Commit(command));
        // Lose the first ACK, retry the identical command and ACK that retry.
        inv::Message ack;
        REQUIRE(receiver.Acknowledge(command, ack));
        CHECK(receiver.Inspect(TransmitInventory(*sender.Pending())) == inv::Decision::Duplicate);
        CHECK(applyCount == 1);
        REQUIRE(receiver.Acknowledge(command, ack));
        REQUIRE(sender.OnAck(TransmitInventory(ack)));
        CHECK(sender.Acknowledged() == 1);

        // Session-bound snapshots give the guest the host's decreasing count.
        aw::ReplayWindow guestProgress;
        std::uint32_t sequence = 0;
        const std::vector<PlayerSpot> players{{0, {0, 0, 0}}, {1, {200, 0, 0}}};
        int deaths = 0;
        for (double now = 2.0; now < 200.0 && host.remaining() > 0; now += 1.0) {
            for (const auto& request : host.Tick(now, players)) {
                REQUIRE(request.unit_class == "uEm10");
                REQUIRE(host.Spawned(request.ticket));
                KillEvent kill;
                kill.now = now + 0.1;
                kill.by_player = true;
                kill.enemy_class = request.unit_class;
                REQUIRE(host.Killed(request.ticket, deaths % 2, kill).counted);
                CHECK_FALSE(host.Killed(request.ticket, deaths % 2, kill).counted);
                ++deaths;
                aw::Message update;
                update.slot = 0;
                update.senderIsHost = true;
                update.resourcesReady = true;
                update.senderChallenge = 101;
                update.recipientChallenge = 202;
                update.snapshot = {300, ++sequence, 40, static_cast<std::uint32_t>(host.remaining()),
                                   host.remaining() ? rmre5::netprobe::ArenaPhase::Active : rmre5::netprobe::ArenaPhase::Cleared};
                aw::Packet bytes{};
                REQUIRE(aw::Encode(update, bytes));
                aw::Message received;
                REQUIRE(aw::Decode(bytes.data(), bytes.size(), received));
                REQUIRE(aw::MatchesPeer(received, false, 1, 0, 202, 101));
                REQUIRE(guestProgress.Accept(received));
                CHECK_FALSE(guestProgress.Accept(received));
            }
        }
        CHECK(deaths == 40);
        CHECK(host.remaining() == 0);
        CHECK(guestProgress.lastSnapshot.remaining == 0);
        REQUIRE(host.FinishArena(201.0).ok());
        REQUIRE(host.ApplyCommand({0, 1, CommandKind::ResultsReady, 0}).status.ok());
        CHECK(host.phase() == Phase::RewardSelection);
        CHECK_FALSE(host.ResultsReady(1));
        REQUIRE(host.ApplyCommand({1, 1, CommandKind::ResultsReady, 0}).status.ok());
        CHECK(host.ApplyCommand({1, 1, CommandKind::ResultsReady, 0}).duplicate);
        REQUIRE(host.phase() == Phase::RewardSelection);
        REQUIRE_FALSE(host.SnapshotForSeat(0, 202.0)->reward_offers.empty());
        REQUIRE_FALSE(host.SnapshotForSeat(1, 202.0)->reward_offers.empty());
        REQUIRE(host.ApplyCommand({0, 2, CommandKind::ChooseReward, 0}).status.ok());
        REQUIRE(host.ApplyCommand({1, 2, CommandKind::ChooseReward, 0}).status.ok());
        CHECK(host.ApplyCommand({1, 2, CommandKind::ChooseReward, 0}).duplicate);
        CHECK(host.phase() == Phase::Shop);
        CHECK(SerializeProfile(original) == savedProfile);
    }
}

// M11b B3: incoming damage online. The host's player takes seat 0's numbers from the session; the guest's player applies
// those the host sends for seat 1 in the heartbeat, which give the session's own result.
TEST_CASE("online incoming damage: the host's seat from the session, the guest's from the heartbeat", "[online][online_run][online_combat]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    HostSession host(loaded.content, {}, Capabilities::All());
    OnlineSeatContext chris;
    chris.unlocked_perks.insert("second_wind");
    chris.equipped[2] = "second_wind";  // a cheat death an arena
    OnlineSeatContext sheva;
    sheva.unlocked_perks.insert("adrenaline_shield");
    sheva.equipped[2] = "adrenaline_shield";  // 30 percent less under 35 percent health
    REQUIRE(host.SetSeatContext(0, chris).ok());
    REQUIRE(host.SetSeatContext(1, sheva).ok());
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, 77, 0, 1.0).ok());

    const auto hud = host.CombatHud(2.0);
    REQUIRE(hud);
    REQUIRE(hud->guestIncoming);
    CHECK(hud->guestIncoming->lowHpCount == 1);
    CHECK(hud->guestIncoming->cheatDeathsLeft == 0);
    const IncomingProfile guest = IncomingFromWire(*hud->guestIncoming);
    CHECK(guest.explosion == Catch::Approx(hud->guestIncoming->explosion));  // a blast's cut counts in its killing-blow check
    CHECK(IncomingFromWire(IncomingToWire(IncomingProfile{}, 0.5)).explosion == Catch::Approx(0.5));
    const EconomyConfig& eco = loaded.content->economy();
    for (const double hp : {900.0, 300.0}) {
        IncomingContext hit;
        hit.now = 2.0;
        hit.amount = 100.0;
        hit.hp = hp;
        hit.hp_max = 1000.0;
        hit.attacker_class = "uEm10";
        const auto there = ApplyIncomingProfile(guest, hit, eco);
        const auto here = host.Incoming(1, hit);
        REQUIRE(here);
        CHECK(there.multiplier == Catch::Approx(here->multiplier).epsilon(1e-6));
    }

    // The host's own killing blow: its cheat death, counted once in the session.
    IncomingContext lethal;
    lethal.now = 3.0;
    lethal.amount = 5000.0;
    lethal.hp = 100.0;
    lethal.hp_max = 1000.0;
    const auto first = host.Incoming(0, lethal);
    REQUIRE(first);
    CHECK(first->prevent_death);
    const auto second = host.Incoming(0, lethal);
    REQUIRE(second);
    CHECK_FALSE(second->prevent_death);
    CHECK_FALSE(host.Incoming(2, lethal));
}

// M11b B3: heals online. Rebecca's Field Surgeon (heals x1.3, a big heal untouchable 4 s): the host's seat through the
// session, whose incoming damage then holds the window; the guest's numbers in the heartbeat.
TEST_CASE("online heals: the host's seat in the session, the guest's numbers in the heartbeat", "[online][online_run][online_combat]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    HostSession host(loaded.content, {}, Capabilities::All());
    OnlineSeatContext rebecca;
    rebecca.unlocked_characters.insert("rebecca");
    REQUIRE(host.SetSeatContext(0, rebecca).ok());
    REQUIRE(host.SetSeatContext(1, rebecca).ok());
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host.Start({"rebecca", "rebecca_stars"}, {"rebecca", "rebecca_stars"}, 5, 0, 1.0).ok());

    const auto hud = host.CombatHud(2.0);
    REQUIRE(hud);
    REQUIRE(hud->guestIncoming);
    CHECK(hud->guestIncoming->healMult == Catch::Approx(1.3));
    CHECK(hud->guestIncoming->healBuffFraction == Catch::Approx(0.6));
    CHECK(hud->guestIncoming->healUntouchable == Catch::Approx(4.0));

    HealContext spray;
    spray.now = 3.0;
    spray.amount = 1000.0;  // a first aid spray: a big heal
    spray.hp = 100.0;
    spray.hp_max = 1000.0;
    const auto healed = host.Healed(0, spray);
    REQUIRE(healed);
    CHECK(healed->amount == Catch::Approx(1300.0));
    CHECK(healed->high_tier);
    IncomingContext hit;
    hit.now = 5.0;
    hit.amount = 100.0;
    hit.hp = 1000.0;
    hit.hp_max = 1000.0;
    CHECK(host.Incoming(0, hit)->multiplier == 0.0);  // inside the 4 s
    CHECK(host.Incoming(1, hit)->multiplier > 0.0);   // the other seat did not heal
    hit.now = 7.5;
    CHECK(host.Incoming(0, hit)->multiplier > 0.0);
    CHECK_FALSE(host.Healed(2, spray));
}

// Desk online-3 (the 0.3.9i logs: "perks don't seem to work"): an outfit's health never reached an online run, only its
// perks' did. The share each PC puts on a player is now the outfit's, the perks' and the run's together, as a solo start's.
TEST_CASE("online max health: the outfit's own health as a solo run has it", "[online][online_run][online_health]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    int outfits = 0, changed = 0;
    for (const CharacterDef& ch : loaded.content->characters()) {
        for (const SkinDef& skin : ch.skins) {
            INFO(ch.id << " " << skin.id);
            HostSession host(loaded.content, {}, Capabilities::All());
            OnlineSeatContext seat;
            seat.unlocked_characters = {ch.id, skin.id, "chris", "chris_bsaa"};
            if (skin.mod) seat.installed_mod_skins.insert(skin.id);
            REQUIRE(host.SetSeatContext(0, seat).ok());
            REQUIRE(host.SetSeatContext(1, seat).ok());
            REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
            const auto started = host.Start({ch.id, skin.id}, {"chris", "chris_bsaa"}, 5, 0, 1.0);
            if (ch.tester_only || !ch.enabled) continue;  // never online
            INFO(started.message);
            REQUIRE(started.ok());
            ++outfits;
            double build = 0.0, run = 0.0;
            REQUIRE(host.WithSeatRun(0, [&](const RunController& rc) {
                build = rc.state().character.build.max_health_mult;
                run = rc.state().stats.max_health;
            }));
            CHECK(host.MaxHealthShare(0) == Catch::Approx(build * (1.0 + run)));
            changed += std::abs(build - 1.0) > 0.001;
            // The ONLINE CHECK card reckons the same from a run of its own.
            const auto solo = rmre5::online_check::WantOf(loaded.content, seat, Capabilities::All(), ch.id, skin.id, 0);
            REQUIRE(solo);
            CHECK(solo->health == Catch::Approx(host.MaxHealthShare(0)));
            CHECK(solo->guns.empty());  // no start gun given: none asked for
            const auto hud = host.CombatHud(2.0);
            REQUIRE(hud);
            // The wire says it only when a seat's is not the game's own.
            const bool said = hud->stop && hud->stop->maxHealth[0] != 1000;
            CHECK(said == (std::abs(host.MaxHealthShare(0) - 1.0) > 0.0005));
        }
    }
    CHECK(outfits > 40);
    CHECK(changed >= 2);  // Barry's S.T.A.R.S. armour and Midnight Wesker at least
}

// Desk online-3, S1: the ONLINE CHECK card names what differs from solo and nothing else.
TEST_CASE("online check: health, guns and perks that differ from solo are named, nothing when they agree", "[online][online_run][online_check]") {
    namespace check = rmre5::online_check;
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& content = *loaded.content;
    const auto record = [&](const char* id) { return check::RecordOf(content, id); };
    const std::uint32_t px4 = record("px4"), mp5 = record("h_and_k_mp5"), m92f = record("m92f");
    REQUIRE(px4);
    REQUIRE(mp5);
    check::Want want;
    want.health = 1.5;
    want.guns = {px4};
    want.perks = {"barry_magnum_specialist"};
    check::Have have;
    have.baseMax = 1000;
    have.max = 1500;
    have.guns = {{px4, 0x0201u, rmre5::start_items::kKnife}};
    have.perks = std::set<std::string>{"barry_magnum_specialist"};
    CHECK(check::Differences(content, want, have).empty());
    have.max = 1000;
    have.guns = {{mp5, 0x0202u}};
    have.perks->clear();
    const auto rows = check::Differences(content, want, have);
    REQUIRE(rows.size() == 3);
    CHECK(rows[0] == check::Row{"Health 1,000", "should be 1,500"});
    CHECK(rows[1].bad == content.FindWeapon("px4")->name + " missing");
    CHECK(rows[1].should == content.FindWeapon("h_and_k_mp5")->name + " instead");
    CHECK(rows[2].bad.ends_with(" missing"));
    CHECK(check::Line(rows).find("Health 1,000 (should be 1,500); ") == 0);
    // A gun too many, and the partner's rows carry their name.
    have = {};
    have.guns = {{px4, m92f}};
    const auto extra = check::Differences(content, want, have, "Sheva: ");
    REQUIRE(extra.size() == 1);
    CHECK(extra[0].bad == "Sheva: " + content.FindWeapon("m92f")->name);
    // What could not be read is not held against anybody.
    CHECK(check::Differences(content, want, {}).empty());
    CHECK(check::Thousands(12345678) == "12,345,678");
    CHECK(check::Thousands(700) == "700");
}

// An equipped perk is at work in the host's run of that seat, each one of every character's.
TEST_CASE("online check: every perk a player can equip is in the host's run of their seat", "[online][online_run][online_check]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    std::set<std::string> perks;
    for (const CharacterDef& ch : loaded.content->characters()) {
        if (ch.tester_only || !ch.enabled || ch.skins.empty()) continue;
        for (const PerkDef& perk : loaded.content->perks()) {
            const int slot = perk.category == PerkCategory::Style ? 0 : perk.category == PerkCategory::Supply ? 1 : perk.category == PerkCategory::Support ? 2 : -1;
            if (slot < 0 || !perk.enabled || perk.run_only) continue;
            if (!perk.characters.empty() && std::find(perk.characters.begin(), perk.characters.end(), ch.id) == perk.characters.end()) continue;
            INFO(ch.id << " " << perk.id);
            OnlineSeatContext seat;
            seat.unlocked_characters = {ch.id, ch.skins.front().id, "chris", "chris_bsaa"};
            if (ch.skins.front().mod) seat.installed_mod_skins.insert(ch.skins.front().id);
            seat.unlocked_perks = {perk.id};
            seat.equipped[static_cast<std::size_t>(slot)] = perk.id;
            HostSession host(loaded.content, {}, Capabilities::All());
            REQUIRE(host.SetSeatContext(0, seat).ok());
            OnlineSeatContext partner = seat;  // Chris, with no perk of his own
            partner.equipped = {};
            REQUIRE(host.SetSeatContext(1, partner).ok());
            REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
            REQUIRE(host.Start({ch.id, ch.skins.front().id}, {"chris", "chris_bsaa"}, 5, 0, 1.0).ok());
            const auto want = rmre5::online_check::WantOf(loaded.content, seat, Capabilities::All(), ch.id, ch.skins.front().id, 0);
            REQUIRE(want);
            rmre5::online_check::Have have;
            have.perks.emplace();
            REQUIRE(host.WithSeatRun(0, [&](const RunController& rc) {
                for (const auto& [id, stacks] : rc.state().perks)
                    if (stacks > 0) have.perks->insert(id);
            }));
            CHECK(want->perks.count(perk.id) == 1);
            CHECK(rmre5::online_check::Differences(*loaded.content, *want, have).empty());
            perks.insert(perk.id);
        }
    }
    for (const PerkDef& perk : loaded.content->perks()) {  // every perk there is to equip was looked at
        if (perk.enabled && !perk.run_only && (perk.category == PerkCategory::Style || perk.category == PerkCategory::Supply || perk.category == PerkCategory::Support)) {
            INFO(perk.id);
            CHECK(perks.count(perk.id) == 1);
        }
    }
}

// The four perks that pay for their good half with weaker heals (Iron Grip, Chemist, Neck Snap, Regeneration) pay it online too,
// now that the good half works there (2026-12-21; from the 20th to then the heals were left whole).
TEST_CASE("online heals: a perk that pays with weaker heals pays online as in solo", "[online][online_run][online_combat]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const struct { const char* character; const char* perk; } cases[] = {
        {"chris", "chris_iron_grip"}, {"rebecca", "rebecca_chemist"}, {"hunk", "hunk_neck_snap"}, {"sherry", "sherry_regeneration"}};
    for (const auto& c : cases) {
        INFO(c.perk);
        const PerkDef* perk = loaded.content->FindPerk(c.perk);
        REQUIRE(perk != nullptr);
        REQUIRE(perk->build);
        CHECK(perk->build->heal_mult < 1.0);
        OnlineSeatContext seat;
        const CharacterDef* character = loaded.content->FindCharacter(c.character);
        REQUIRE(character != nullptr);
        const std::string skin = character->skins.front().id;
        seat.unlocked_characters = {c.character, skin};
        if (character->skins.front().mod) seat.installed_mod_skins.insert(skin);
        seat.unlocked_perks.insert(c.perk);
        seat.equipped[0] = c.perk;
        HostSession host(loaded.content, {}, Capabilities::All());
        REQUIRE(host.SetSeatContext(0, seat).ok());
        REQUIRE(host.SetSeatContext(1, seat).ok());
        REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
        const auto started = host.Start({c.character, skin}, {c.character, skin}, 5, 0, 1.0);
        INFO(started.message);
        REQUIRE(started.ok());
        RunControllerOptions options;
        options.capabilities = Capabilities::All();
        RunController solo(loaded.content, Profile{}, options);
        REQUIRE(solo.SetOnlineSeatContext(0, seat).ok());
        REQUIRE(solo.StartRun(c.character, 5, skin).ok());
        for (const int s : {0, 1}) {
            bool worn = false;
            double heals = 0.0;
            REQUIRE(host.WithSeatRun(s, [&](const RunController& rc) {
                worn = rc.state().perks.count(c.perk) > 0;
                heals = rc.state().character.build.heal_mult;
            }));
            CHECK(worn);
            CHECK(heals == Catch::Approx(solo.state().character.build.heal_mult));
            CHECK(heals == Catch::Approx((std::string_view(c.character) == "rebecca" ? 1.3 : 1.0) * perk->build->heal_mult));  // her outfit's own heals, 30 percent more
        }
    }
}

// M11b B2: the online run opens what the host has opened (its bosses beaten), and nothing else of the host's profile.
TEST_CASE("the online run opens the host's content: its bosses beaten, not its unlocks", "[online][online_run]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const std::string exotic = loaded.content->economy().refine.exotic_unlocked_by;
    REQUIRE_FALSE(exotic.empty());
    Profile mine;
    mine.stats.bosses_beaten.insert(exotic);
    mine.unlocked_perks.insert("second_wind");
    (void)mine.credits.Credit("test", 5000);
    const Profile run = OnlineRunProfile(mine);
    CHECK(run.stats.bosses_beaten.count(exotic) == 1);
    CHECK(run.unlocked_perks.empty());
    CHECK(run.credits.balance() == 0);

    for (const bool beaten : {true, false}) {
        INFO("beaten " << beaten);
        HostSession host(loaded.content, beaten ? run : Profile{}, Capabilities::All());
        REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
        REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, 9, 0, 1.0).ok());
        REQUIRE(host.controller());
        CHECK((host.controller()->MaxRefineRarity() == Rarity::Exotic) == beaten);
    }
}

// The host's F8 map edits online (2026-12-28, desk next-things-for-online p-edits: "Your map edits in runs you host"): its spawn
// points added, taken out and marked go into its session's run, so the director spawns where the host's solo runs do; an edit's
// starts and hidden objects stay the map's own (online moves nobody to a start and sends no hidden object to the other PC).
TEST_CASE("Online map edits: the host's spawn points go into its session's run, its starts and hidden objects do not",
          "[online][map_edits]") {
    const auto content = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(content.ok());
    const MapDef* own = content.content->FindMapByStage(0);
    REQUIRE(own != nullptr);
    REQUIRE(own->points.size() >= 2);
    const std::array<double, 3> added{1234.0, 0.0, 5678.0}, removed = own->points.front();
    MapEdits edits;
    MapEdit& edit = edits[0];
    edit.added = {added};
    edit.removed = {removed};
    edit.start = std::array<double, 3>{1.0, 2.0, 3.0};
    edit.start2 = std::array<double, 3>{4.0, 5.0, 6.0};
    edit.hidden = {"om0955_ido00_u005"};
    edits[5].start = std::array<double, 3>{7.0, 8.0, 9.0};  // a start alone: nothing of it goes online
    const bool given = GENERATE(false, true);
    INFO("edits given " << given);
    HostSession session(content.content, {}, Capabilities::All());
    REQUIRE(session.AllowOnlyClasses({"uEm10"}).ok());
    if (given) session.SetMapEdits(edits);
    REQUIRE(session.Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 0, 1).ok());
    const RunController& run = *session.controller();
    CHECK(run.map_edits().size() == (given ? 1u : 0u));
    const auto map = run.ArenaMap(0);
    REQUIRE(map);
    const auto has = [](const std::vector<std::array<double, 3>>& points, const std::array<double, 3>& p) {
        return std::find(points.begin(), points.end(), p) != points.end();
    };
    CHECK(has(map->points, added) == given);
    CHECK(has(map->points, removed) == !given);
    CHECK(map->start == own->start);
    CHECK(map->start2 == own->start2);
    CHECK(map->hide_models == own->hide_models);
    // The arena being played (Start begins the first on stage 0) takes them at once.
    REQUIRE(run.director());
    CHECK(has(run.director()->map().points, added) == given);
}
