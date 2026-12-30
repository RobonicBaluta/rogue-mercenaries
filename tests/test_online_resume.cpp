// Continuing an online run together after a drop (M11b B9; 2026-11-30, the user: "maybe a way to continue playing the same
// run together after someone dropped instead of playing alone"): the host's session saves the run between arenas and a new
// session goes on from it.
#include <catch_amalgamated.hpp>

#include <algorithm>

#include "../adapters/re5/src/online_arena_pool.h"
#include "../adapters/re5/src/online_fight_keep.h"
#include "../adapters/re5/src/online_intermission_codec.h"
#include "../adapters/re5/src/online_intermission_run.h"
#include "../adapters/re5/src/online_reward_codec.h"
#include "../adapters/re5/src/online_run_session.h"
#include "rm/content.h"
#include "test_support.h"

using namespace rm;
using namespace rmre5::online_run;

namespace {
std::unique_ptr<HostSession> NewSession(const std::shared_ptr<const Content>& content) {
    auto host = std::make_unique<HostSession>(content, Profile{}, Capabilities::All());
    REQUIRE(host->SetArenaPool(rmre5::online_maps::ArenaPool(*content)).ok());
    REQUIRE(host->AllowOnlyClasses({"uEm10"}).ok());
    return host;
}

void Order(HostSession& host, int seat, CommandKind kind, std::size_t choice = 0) {
    const auto revision = host.NextCommandRevision(seat);
    REQUIRE(revision);
    REQUIRE(host.ApplyCommand({seat, *revision, kind, choice}).status.ok());
}

// The arena played to its last enemy.
void FightToTheEnd(HostSession& host, double& now) {
    const std::vector<PlayerSpot> players{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    for (const double until = now + 300.0; now < until && host.remaining(); now += 1.0) {
        for (const auto& request : host.Tick(now, players)) {
            REQUIRE(host.Spawned(request.ticket));
            KillEvent kill;
            kill.now = now + 0.1;
            kill.by_player = true;
            kill.enemy_class = request.unit_class;
            REQUIRE(host.Killed(request.ticket, static_cast<int>(request.ticket % 2), kill).counted);
        }
    }
    REQUIRE(host.remaining() == 0);
}

// Its results behind it: both players through the rewards and the shop, the vote resolved: between arenas.
void ResultsToVote(HostSession& host) {
    for (int seat = 0; seat < 2; ++seat) Order(host, seat, CommandKind::ResultsReady);
    for (int seat = 0; seat < 2; ++seat) Order(host, seat, CommandKind::ChooseReward);
    for (int seat = 0; seat < 2; ++seat) {
        if (const auto grants = host.PendingGrantsForSeat(seat)) REQUIRE(host.AcknowledgeGrants(seat, grants->revision));
    }
    for (int seat = 0; seat < 2; ++seat) Order(host, seat, CommandKind::LeaveShop);
    for (int seat = 0; seat < 2; ++seat) Order(host, seat, CommandKind::VoteRoute, 0);
    REQUIRE(host.ResolvedRouteVote());
}

// The arena played to its end, both players through results, rewards and the shop, the vote resolved: between arenas.
void PlayToVote(HostSession& host, double& now) {
    FightToTheEnd(host, now);
    REQUIRE(host.FinishArena(now).ok());
    ResultsToVote(host);
}

// Each seat's reward offer as its screen shows it.
std::vector<std::string> Offers(HostSession& host, int seat, double now) {
    std::vector<std::string> out;
    const auto view = host.SnapshotForSeat(seat, now);
    REQUIRE(view);
    for (const auto& o : view->reward_offers) out.push_back(o.kind + "/" + o.id + "/" + o.title + "/" + o.detail + "/" + o.rarity);
    return out;
}
}  // namespace

// Same characters, map and seed, with Chris doing the giving in either seat. Reward cards can
// legitimately differ between seats. Compare each owner's offer and balance to what their PC gets.
TEST_CASE("Short both ways: personal rewards, GIVE, a fight rejoin and the arena four boss",
          "[online][online_resume][online_wire][own_wallets]") {
    namespace im = rmre5::online_intermission;
    namespace reward = rmre5::online_reward;
    namespace keep = rmre5::fightkeep;
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto session = [&] {
        auto s = NewSession(loaded.content);
        REQUIRE(s->SetOwnWallets(true).ok());
        REQUIRE(s->SetChampions(true).ok());
        REQUIRE(s->SetBosses({103}).ok());  // Uroboros
        return s;
    };
    const int chris = GENERATE(0, 1);
    CAPTURE(chris);
    const Player a{"chris", "chris_bsaa"}, b{"sheva", "sheva_bsaa"};
    auto host = session();
    REQUIRE(host->Start(chris ? b : a, chris ? a : b, 108, 0, 1.0, "short").ok());
    double now = 2.0;
    for (int arena = 1; arena <= 3; ++arena) {
        CAPTURE(arena);
        REQUIRE(host->controller()->state().arena_index == arena);
        FightToTheEnd(*host, now);
        const auto won = host->FinishArena(now);
        REQUIRE(won.ok());
        if (arena == 2) CHECK(won->bonus_untouched == 0);
        for (int seat : {0, 1}) Order(*host, seat, CommandKind::ResultsReady);
        const auto epoch = static_cast<std::uint64_t>(100 + arena);
        const rmre5::online_inventory::Binding sender{0, 1, 21, 42, epoch}, receiver{1, 0, 42, 21, epoch};
        const auto view = host->SnapshotForSeat(1, now);
        REQUIRE(view);
        REQUIRE(view->reward_offers.size() >= 2);
        REQUIRE(view->reward_offers.size() <= reward::kMaxChoices);
        std::array<reward::Offer, reward::kMaxChoices> offers{};
        const auto count = static_cast<std::uint8_t>(view->reward_offers.size());
        for (std::size_t n = 0; n < count; ++n) {
            const auto& o = view->reward_offers[n];
            offers[n] = reward::Fit(reward::OfferOf(o.kind, o.id, o.title, o.detail, o.rarity, o.named_id, o.base_id), count);
        }
        reward::Host send(sender, 0);
        reward::Guest receive(receiver, 0);
        REQUIRE(send.Begin(epoch, offers, count));
        reward::Packet packet{};
        REQUIRE(send.PendingOffer());
        REQUIRE(reward::Encode(*send.PendingOffer(), packet));
        reward::Message cards;
        REQUIRE(reward::Decode(packet.data(), packet.size(), cards));
        REQUIRE(receive.Observe(cards) == reward::Decision::New);
        CHECK(cards.offers == offers);
        REQUIRE(receive.Choose(1, 1));  // Guest takes the second card, host the first.
        REQUIRE(receive.PendingChoice());
        REQUIRE(reward::Encode(*receive.PendingChoice(), packet));
        reward::Message pick;
        REQUIRE(reward::Decode(packet.data(), packet.size(), pick));
        REQUIRE(send.Inspect(pick) == reward::Decision::New);
        REQUIRE(pick.choice == 1);
        for (int seat : {chris, 1 - chris}) {
            const auto rev = host->NextCommandRevision(seat);
            REQUIRE(rev);
            const Command take{seat, *rev, CommandKind::ChooseReward, seat ? pick.choice : std::size_t{0}};
            const auto before = host->SnapshotForSeat(seat, now);
            REQUIRE(before);
            REQUIRE(before->reward_offers.size() > static_cast<std::size_t>(seat));
            const auto& card = before->reward_offers[seat];
            CAPTURE(seat, card.kind, card.id);
            const auto own = host->SeatSupplies(seat), other = host->SeatSupplies(1 - seat);
            REQUIRE(host->ApplyCommand(take).status.ok());
            CHECK(host->ApplyCommand(take).duplicate);
            CHECK(host->SeatSupplies(1 - seat) == other);
            const auto items = host->PendingGrantsForSeat(seat);
            if (card.kind == "supplies") {
                CHECK(host->SeatSupplies(seat) == own + card.amount);
            } else if (card.kind == "weapon") {
                REQUIRE(items);
                CHECK(std::count_if(items->items.begin(), items->items.end(), [&](const ItemGrant& grant) {
                    return grant.weapon_instance == card.weapon.instance_id;
                }) == 1);
            } else if (card.kind == "item") {
                const auto* item = loaded.content->loadouts().FindEquipment(card.id);
                REQUIRE(item);
                REQUIRE(items);
                CHECK(std::count_if(items->items.begin(), items->items.end(), [&](const ItemGrant& grant) {
                    return grant.game_item == item->game_item;
                }) == 1);
            } else {
                FAIL("Expected a weapon, item or Naira for this seed");
            }
            if (items) REQUIRE(host->AcknowledgeGrants(seat, items->revision));
        }
        REQUIRE(send.Commit(pick, true));
        CHECK(send.Inspect(pick) == reward::Decision::Duplicate);
        reward::Message ack;
        REQUIRE(send.Acknowledge(pick, ack));
        REQUIRE(receive.OnResponse(ack));
        CHECK_FALSE(receive.OnResponse(ack));

        const auto giver = host->SeatSupplies(chris), recipient = host->SeatSupplies(1 - chris);
        REQUIRE(giver >= kGiveNaira);
        const auto rev = host->NextCommandRevision(chris);
        REQUIRE(rev);
        const Command give{chris, *rev, CommandKind::GiveNaira};
        REQUIRE(host->ApplyCommand(give).status.ok());
        CHECK(host->ApplyCommand(give).duplicate);
        CHECK(host->SeatSupplies(chris) == giver - kGiveNaira);
        CHECK(host->SeatSupplies(1 - chris) == recipient + kGiveNaira);
        const auto local = im::RunView(*host, 0, now);
        auto remote = im::RunView(*host, 1, now);
        REQUIRE(local);
        REQUIRE(remote);
        remote->epoch = epoch;
        remote->revision = 2;
        im::wire::ViewPackets chunks{};
        REQUIRE(im::wire::EncodeView(sender, *remote, chunks));
        im::wire::ViewInbox inbox;
        for (const auto& chunk : chunks) REQUIRE(inbox.Accept(receiver, chunk));
        REQUIRE(inbox.Latest());
        CHECK(inbox.Latest()->supplies == local->partnerSupplies);
        CHECK(inbox.Latest()->partnerSupplies == local->supplies);
        CHECK(inbox.Latest()->supplies == static_cast<std::uint64_t>(host->SeatSupplies(1)));
        CHECK(local->supplies == static_cast<std::uint64_t>(host->SeatSupplies(0)));
        remote->revision = 1;
        REQUIRE(im::wire::EncodeView(sender, *remote, chunks));
        CHECK_FALSE(inbox.Accept(receiver, chunks.front()));
        for (int seat : {0, 1}) Order(*host, seat, CommandKind::LeaveShop);
        for (int seat : {0, 1}) Order(*host, seat, CommandKind::VoteRoute);
        REQUIRE(host->ResolvedRouteVote());
        const int stage = host->controller()->PlannedMapKey();
        now += 10;
        if (arena == 1) {
            const auto saved = host->SaveResume();
            REQUIRE(saved);
            REQUIRE(host->BeginNextArena(stage, now).ok());
            const std::string own = nlohmann::json{{"stage", stage}, {"arena", 2}}.dump();
            const auto fight = keep::Marked(own);
            const auto redo = keep::RedoResume(*saved, own, fight);
            REQUIRE(redo != *saved);
            auto back = session();
            now += 60;
            REQUIRE(back->Resume(redo, now, stage).ok());
            for (int seat : {0, 1}) {
                CHECK(back->SeatSupplies(seat) == host->SeatSupplies(seat));
                CHECK(back->Gifts(seat) == 0);
            }
            host = std::move(back);
        } else {
            REQUIRE(host->BeginNextArena(stage, now).ok());
        }
        const auto hud = host->CombatHud(now);
        REQUIRE(hud);
        CHECK(hud->Naira(true) == host->SeatSupplies(0));
        CHECK(hud->Naira(false) == host->SeatSupplies(1));
        now += 1;
    }
    REQUIRE(host->controller()->state().arena_index == 4);
    REQUIRE(host->Boss());
    CHECK(host->Boss()->unit_class == "uEm40");
    CHECK_FALSE(host->Champion());
    FightToTheEnd(*host, now);
    REQUIRE(host->FinishArena(now).ok());
    CHECK_FALSE(host->SaveCleared(1));
}

// The Online: what broke workshop (2026-12-20, the user's run lost on the results 4 s after arena 1's clear): the run is saved
// the moment an arena is won, and comes back to that same reward.
TEST_CASE("An online run saved as its arena is won comes back to that arena's reward", "[online][online_resume]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    auto host = NewSession(loaded.content);
    REQUIRE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 0, 1.0, "short").ok());
    const auto budget = static_cast<std::uint32_t>(host->remaining());
    REQUIRE(budget > 0);
    CHECK(host->OpeningBudget() == budget);
    CHECK_FALSE(host->ResumedCleared());
    double now = 2.0;
    FightToTheEnd(*host, now);
    CHECK_FALSE(host->SaveCleared(budget));  // not before the arena's end is counted
    const auto won = host->FinishArena(now);
    REQUIRE(won.ok());
    CHECK_FALSE(host->SaveCleared(0));
    const auto saved = host->SaveCleared(budget);
    REQUIRE(saved);
    const int stage = host->controller()->PlannedMapKey();
    const auto supplies = host->controller()->state().supplies.balance();
    const std::array<std::vector<std::string>, 2> offers{Offers(*host, 0, now), Offers(*host, 1, now)};
    REQUIRE_FALSE(offers[0].empty());
    REQUIRE_FALSE(offers[1].empty());

    // The budget both PCs open with is the won arena's own, and the host knows there is nothing left to fight.
    bool cleared = false;
    const auto opens = ResumedArenaBudget(loaded.content, Profile{}, Capabilities::All(), rmre5::online_maps::ArenaPool(*loaded.content),
                                          {"uEm10"}, false, *saved, stage, 500.0, false, std::nullopt, {}, &cleared);
    REQUIRE(opens);
    CHECK(*opens == budget);
    CHECK(cleared);

    auto elsewhere = NewSession(loaded.content);
    CHECK_FALSE(elsewhere->Resume(*saved, 500.0, stage == 0 ? 1 : 0).ok());  // the won arena's own map
    auto again = NewSession(loaded.content);
    REQUIRE(again->Resume(*saved, 500.0, stage).ok());
    CHECK(again->ResumedCleared());
    CHECK_FALSE(again->active());  // nothing spawns and nothing counts
    CHECK(again->OpeningBudget() == budget);
    CHECK(again->Tick(501.0, {{0, {0, 0, 0}}, {1, {100, 0, 0}}}).empty());
    CHECK(again->CompensateStartup(502.0));
    CHECK_FALSE(again->CompensateStartup(503.0));
    const auto& after = again->controller()->state();
    CHECK(after.arena_index == 1);
    CHECK(after.supplies.balance() == supplies);  // the clear is not paid twice

    const auto back = again->FinishArena(504.0);
    REQUIRE(back.ok());
    CHECK(back->arena == won->arena);
    CHECK(back->kills == won->kills);
    CHECK(back->rating == won->rating);
    CHECK(back->score == won->score);
    CHECK(back->supplies_awarded == won->supplies_awarded);
    CHECK(back->credits_accrued == won->credits_accrued);
    REQUIRE(again->FinishedArenaResult() != nullptr);  // what the clear's heartbeats send the guest
    CHECK(again->FinishedArenaResult()->arena == won->arena);
    CHECK_FALSE(again->ResumedCleared());
    CHECK_FALSE(again->FinishArena(505.0).ok());  // once
    CHECK(Offers(*again, 0, 505.0) == offers[0]);  // the same cards, each player's own
    CHECK(Offers(*again, 1, 505.0) == offers[1]);

    // On from there as from any clear: rewards, shop, vote, arena 2.
    ResultsToVote(*again);
    const int next = again->controller()->PlannedMapKey();
    REQUIRE(again->BeginNextArena(next, 600.0).ok());
    CHECK(again->active());
    CHECK(again->controller()->state().arena_index == 2);
    CHECK(again->OpeningBudget() == static_cast<std::uint32_t>(again->remaining()));
    double later = 601.0;
    FightToTheEnd(*again, later);
    const auto second = again->FinishArena(later);
    REQUIRE(second.ok());
    CHECK(second->arena == 2);
}

TEST_CASE("No save at the clear once a player has gone on from the results, nor for the run's last arena", "[online][online_resume]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    auto host = NewSession(loaded.content);
    REQUIRE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 0, 1.0, "short").ok());
    double now = 2.0;
    for (int arena = 1;; ++arena) {
        const auto budget = static_cast<std::uint32_t>(host->remaining());
        FightToTheEnd(*host, now);
        REQUIRE(host->FinishArena(now).ok());
        if (arena == host->controller()->state().arena_count) {
            CHECK_FALSE(host->SaveCleared(budget));  // the last: nothing to come back to
            break;
        }
        REQUIRE(host->SaveCleared(budget));
        Order(*host, 1, CommandKind::ResultsReady);
        CHECK_FALSE(host->SaveCleared(budget));  // the partner is at its cards: its reward may be in its bag
        Order(*host, 0, CommandKind::ResultsReady);
        for (int seat = 0; seat < 2; ++seat) Order(*host, seat, CommandKind::ChooseReward);
        for (int seat = 0; seat < 2; ++seat)
            if (const auto grants = host->PendingGrantsForSeat(seat)) REQUIRE(host->AcknowledgeGrants(seat, grants->revision));
        for (int seat = 0; seat < 2; ++seat) Order(*host, seat, CommandKind::LeaveShop);
        for (int seat = 0; seat < 2; ++seat) Order(*host, seat, CommandKind::VoteRoute, 0);
        now += 5.0;
        REQUIRE(host->BeginNextArena(host->controller()->PlannedMapKey(), now).ok());
        REQUIRE(arena < 12);
    }
    // A save that names a won arena the run does not hold is refused.
    auto first = NewSession(loaded.content);
    REQUIRE(first->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 0, 1.0, "short").ok());
    now = 2.0;
    FightToTheEnd(*first, now);
    REQUIRE(first->FinishArena(now).ok());
    auto saved = first->SaveCleared(20);
    REQUIRE(saved);
    const auto at = saved->find("\"cleared\":1");
    REQUIRE(at != std::string::npos);
    saved->replace(at, 11, "\"cleared\":3");
    CHECK_FALSE(NewSession(loaded.content)->Resume(*saved, 5.0).ok());
}

TEST_CASE("An online run saved between arenas goes on from there in a new session, both players and the team box with it",
          "[online][online_resume]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    auto host = NewSession(loaded.content);
    REQUIRE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 0, 1.0, "short").ok());
    CHECK_FALSE(host->SaveResume());  // in the arena: no save point
    double now = 2.0;
    PlayToVote(*host, now);
    // The team box holds something (the vote ended the shop; it was stored while shopping in play, here directly).
    const auto& before = host->controller()->state();
    const int nextStage = host->controller()->PlannedMapKey();
    const auto supplies = before.supplies.balance();
    const auto runId = before.run_id;
    const auto saved = host->SaveResume();
    REQUIRE(saved);
    CHECK(saved->find("\"run\"") != std::string::npos);

    // The partner dropped; later both choose CONTINUE: a new session from the save, at arena 2 on the voted map.
    auto again = NewSession(loaded.content);
    REQUIRE(again->Resume(*saved, 500.0).ok());
    REQUIRE(again->active());
    const auto& after = again->controller()->state();
    CHECK(after.run_id == runId);
    CHECK(after.arena_index == 2);
    CHECK(again->controller()->SeatCount() == 2);
    CHECK(again->controller()->PlannedMapKey() == nextStage);
    CHECK(after.supplies.balance() == supplies);
    CHECK(after.character_id == "chris");
    REQUIRE(after.seats.size() >= 2);
    CHECK(after.seats[1].character_id == "sheva");
    CHECK(after.seats[1].skin_id == "sheva_bsaa");
    CHECK(again->remaining() > 0);
    // The arena plays as any other.
    const std::vector<PlayerSpot> players{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    std::vector<SpawnRequest> spawns;
    for (double t = 501.0; t < 540.0 && spawns.empty(); t += 1.0) spawns = again->Tick(t, players);
    CHECK_FALSE(spawns.empty());
    // A second Resume on a running session, and a save that cannot be read, are refused.
    CHECK_FALSE(again->Resume(*saved, 600.0).ok());
    auto broken = NewSession(loaded.content);
    CHECK_FALSE(broken->Resume("{\"run\": 3}", 1.0).ok());
}

TEST_CASE("The team box comes back with a resumed online run", "[online][online_resume][online_box]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    auto host = NewSession(loaded.content);
    REQUIRE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 0, 1.0, "short").ok());
    double now = 2.0;
    // To the shop: results and rewards, then two things in the box, then the vote.
    const std::vector<PlayerSpot> players{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    for (const double until = now + 300.0; now < until && host->remaining(); now += 1.0) {
        for (const auto& request : host->Tick(now, players)) {
            REQUIRE(host->Spawned(request.ticket));
            KillEvent kill;
            kill.now = now + 0.1;
            kill.by_player = true;
            kill.enemy_class = request.unit_class;
            REQUIRE(host->Killed(request.ticket, 0, kill).counted);
        }
    }
    REQUIRE(host->FinishArena(now).ok());
    for (int seat = 0; seat < 2; ++seat) Order(*host, seat, CommandKind::ResultsReady);
    for (int seat = 0; seat < 2; ++seat) Order(*host, seat, CommandKind::ChooseReward);
    for (int seat = 0; seat < 2; ++seat) {
        if (const auto grants = host->PendingGrantsForSeat(seat)) REQUIRE(host->AcknowledgeGrants(seat, grants->revision));
    }
    REQUIRE(host->StoreInBox(0, 0x0201, 30));
    REQUIRE(host->StoreInBox(1, 0x0301, 1));
    for (int seat = 0; seat < 2; ++seat) Order(*host, seat, CommandKind::LeaveShop);
    for (int seat = 0; seat < 2; ++seat) Order(*host, seat, CommandKind::VoteRoute, 0);
    const auto saved = host->SaveResume();
    REQUIRE(saved);
    auto again = NewSession(loaded.content);
    REQUIRE(again->Resume(*saved, 500.0).ok());
    REQUIRE(again->TeamBox().size() == 2);
    CHECK(again->TeamBox()[0].item == 0x0201);
    CHECK(again->TeamBox()[0].count == 30);
    CHECK(again->TeamBox()[1].item == 0x0301);
    CHECK(again->TeamBox()[0].id != again->TeamBox()[1].id);
}

TEST_CASE("A resumed online run goes on only on the arena it was saved before", "[online][online_resume]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    auto host = NewSession(loaded.content);
    REQUIRE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 0, 1.0, "short").ok());
    double now = 2.0;
    PlayToVote(*host, now);
    const int next = host->controller()->PlannedMapKey();
    const auto saved = host->SaveResume();
    REQUIRE(saved);
    auto elsewhere = NewSession(loaded.content);
    CHECK_FALSE(elsewhere->Resume(*saved, 500.0, next == 0 ? 1 : 0).ok());
    auto there = NewSession(loaded.content);
    REQUIRE(there->Resume(*saved, 500.0, next).ok());
    // The budget helper agrees with the session it stands for.
    const auto budget = ResumedArenaBudget(loaded.content, Profile{}, Capabilities::All(), rmre5::online_maps::ArenaPool(*loaded.content),
                                           {"uEm10"}, false, *saved, next, 500.0);
    REQUIRE(budget);
    CHECK(static_cast<int>(*budget) == there->remaining());
}

// The online run's profile carries the host's bosses beaten: Uroboros Wesker beaten opens elites from arena 2. A session
// makes them only when its arena plays them (HostSession::SetElites, M11b B6 2026-11-30: the adapter's online_elites);
// without it none, as before.
TEST_CASE("Online runs have elites only when the session plays them", "[online][online_resume]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& el = loaded.content->economy().elites;
    REQUIRE(el.chance > 0.0);
    Profile beaten;
    beaten.stats.bosses_beaten.insert(el.unlock);
    HostSession host(loaded.content, OnlineRunProfile(beaten), Capabilities::All());
    REQUIRE(host.SetArenaPool(rmre5::online_maps::ArenaPool(*loaded.content)).ok());
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host.Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 0, 1.0, "short").ok());
    double now = 2.0;
    PlayToVote(host, now);
    const auto saved = host.SaveResume();
    REQUIRE(saved);
    const int next = host.controller()->PlannedMapKey();
    REQUIRE(host.BeginNextArena(next, now + 1.0).ok());
    REQUIRE(host.controller()->state().arena_index >= el.from_arena);
    REQUIRE(host.controller()->director());
    CHECK(host.controller()->director()->elite_chance() == 0.0);
    // A resumed one neither.
    HostSession again(loaded.content, OnlineRunProfile(beaten), Capabilities::All());
    REQUIRE(again.SetArenaPool(rmre5::online_maps::ArenaPool(*loaded.content)).ok());
    REQUIRE(again.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(again.Resume(*saved, 600.0).ok());
    REQUIRE(again.controller()->director());
    CHECK(again.controller()->director()->elite_chance() == 0.0);
    // With them on: the same profile, the same arena, elites by its chance; resumed too, and the budget's scratch session.
    HostSession on(loaded.content, OnlineRunProfile(beaten), Capabilities::All());
    REQUIRE(on.SetArenaPool(rmre5::online_maps::ArenaPool(*loaded.content)).ok());
    REQUIRE(on.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(on.SetElites(true).ok());
    REQUIRE(on.Resume(*saved, 600.0).ok());
    REQUIRE(on.controller()->director());
    CHECK(on.controller()->director()->elite_chance() > 0.0);
    CHECK_FALSE(on.SetElites(false).ok());  // not once started
    CHECK(ResumedArenaBudget(loaded.content, OnlineRunProfile(beaten), Capabilities::All(),
                             rmre5::online_maps::ArenaPool(*loaded.content), {"uEm10"}, false, *saved, -1, 600.0, true)
              .has_value());
    HostSession fresh(loaded.content, OnlineRunProfile(beaten), Capabilities::All());
    REQUIRE(fresh.SetArenaPool(rmre5::online_maps::ArenaPool(*loaded.content)).ok());
    REQUIRE(fresh.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(fresh.SetElites(true).ok());
    REQUIRE(fresh.Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 0, 1.0, "short").ok());
    double later = 2.0;
    PlayToVote(fresh, later);
    REQUIRE(fresh.BeginNextArena(fresh.controller()->PlannedMapKey(), later + 1.0).ok());
    REQUIRE(fresh.controller()->director());
    CHECK(fresh.controller()->director()->elite_chance() > 0.0);
    // The same profile offline: elites at that arena.
    test::Harness offline(loaded.content, beaten);
    REQUIRE(offline.rc.StartRun("chris", 5).ok());
    double t = 0.0;
    for (int arena = 1; arena < el.from_arena; ++arena) {
        offline.rc.SetMapStage(-1);  // a plain arena to get through (no director)
        test::ClearArena(offline.rc, t);
        REQUIRE(offline.rc.ContinueToRewards().ok());
        REQUIRE(offline.rc.ChooseReward(0).ok());
        REQUIRE(offline.rc.LeaveShop().ok());
        REQUIRE(offline.rc.ChooseRoute(0).ok());
        t += 100.0;
    }
    offline.rc.SetMapStage(loaded.content->maps().front().stage);  // a Mercenaries map: its director
    REQUIRE(offline.rc.BeginArena(t).ok());
    REQUIRE(offline.rc.director());
    CHECK(offline.rc.director()->elite_chance() > 0.0);
}
