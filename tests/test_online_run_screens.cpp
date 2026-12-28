// Solo's screens online (2026-12-21, desk online-screens-as-solo-s-stage-clear-run, the "Online: the same run as solo"
// workshop's V): the host's whole run map on the vote and its run's summary at the end, sent in the intermission's view
// (format 13) and drawn on each PC by solo's own runmapview::Make and runend::Build; the stage clear's best chain, hits,
// deaths and contract in the arena packet.
#include <catch_amalgamated.hpp>

#include <algorithm>

#include "../adapters/re5/src/online_arena_codec.h"
#include "../adapters/re5/src/online_intermission_codec.h"
#include "../adapters/re5/src/online_intermission_run.h"
#include "../adapters/re5/src/online_run_screens.h"
#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_stage_ui.h"
#include "test_support.h"

using namespace rm;
using namespace rmre5;
namespace im = rmre5::online_intermission;
namespace os = rmre5::online_screens;

namespace {

std::array<online_reward::Offer, online_reward::kMaxChoices> Offers() {
    return {{{"item", "ammo", "AMMO X30", "Handgun ammunition", "Common"},
             {"perk", "speed", "SPEED", "Move faster", "Rare"},
             {"supplies", "supplies", "50 SUPPLIES", "", ""}}};
}

// A real two-seat run on the host through its first arena: every enemy killed, the arena finished, both players ready.
void PlayFirstArena(online_run::HostSession& host) {
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, 1234, 0, 1.0).ok());
    const std::vector<PlayerSpot> players{{0, {0.0, 0.0, 0.0}}, {1, {200.0, 0.0, 0.0}}};
    for (double now = 2.0; now < 200.0 && host.remaining(); ++now) {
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
    REQUIRE(host.FinishArena(201.0).ok());
    REQUIRE(host.ApplyCommand({0, 1, online_run::CommandKind::ResultsReady, 0}).status.ok());
    REQUIRE(host.ApplyCommand({1, 1, online_run::CommandKind::ResultsReady, 0}).status.ok());
}

im::View ThroughTheWire(im::View view) {
    view.epoch = 10;
    view.revision = 1;
    im::wire::Body body{};
    REQUIRE(im::wire::EncodeBody(view, body));
    CHECK(body[3] == 20);  // 20: a stop's loan (2026-12-28); 19: the Nightmare traits (2026-12-23); 18: the next arena's new enemies (2026-12-23); 17: the run map's way back to the shop (2026-12-22); 14: the run end's seats (L)
    im::View got;
    REQUIRE(im::wire::DecodeBody(body, 10, 1, got));
    CHECK(got == view);
    return got;
}

// A model on the screen after its rewards (the intermission's views go there).
void ToIntermission(online_stage_ui::Model& ui) {
    REQUIRE(ui.BeginResults(10, 1, 20, "CLEAR"));
    REQUIRE(ui.EnableIntermission(10, 1));
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.ConfirmResultsReady(10, 1, 20));
    REQUIRE(ui.SetOffers(10, 1, 30, Offers(), 3));
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchRewards, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.ResolveReward(10, 1, 30, 0, true));
}

}  // namespace

TEST_CASE("Online vote: the host's whole run map reaches the other PC and draws as solo's", "[online][online_screens]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    online_run::HostSession host(loaded.content, {}, Capabilities::All());
    PlayFirstArena(host);
    for (int seat = 0; seat < 2; ++seat) {
        REQUIRE(host.ApplyCommand({seat, 2, online_run::CommandKind::ChooseReward, 0}).status.ok());
        if (const auto grant = host.PendingGrantsForSeat(seat)) REQUIRE(host.AcknowledgeGrants(seat, grant->revision));
    }
    for (int seat = 0; seat < 2; ++seat) REQUIRE(host.ApplyCommand({seat, 3, online_run::CommandKind::LeaveShop, 0}).status.ok());
    REQUIRE(host.phase() == Phase::RouteSelection);
    const auto snapshot = host.SnapshotForSeat(0, 203.0);
    REQUIRE(snapshot);
    auto sent = im::RunView(host, 1, 203.0);
    REQUIRE(sent);
    REQUIRE(sent->phase == im::Phase::Route);
    // The whole map: every layer the host's run has, ahead of the choices too.
    REQUIRE(sent->map.layers.size() == snapshot->run_map.size());
    REQUIRE(sent->map.layers.size() > 2);
    CHECK(sent->map.here == 0);
    const im::View got = ThroughTheWire(*sent);

    // Solo's map of the host's run against the one the other PC draws from the wire, node by node.
    const auto& st = host.controller()->state();
    const nativemenu::RunMap solo = runmapview::Make(snapshot->run_map, st.results, host.controller()->RouteChoices());
    nativemenu::Screen screen = intermission::ArenaVote(true, "P2 - Sheva");
    // The way back to the shop (2026-12-22) is the last row, B's, drawn as no route (online_stage_ui's BuildIntermission).
    REQUIRE(got.count == host.controller()->RouteChoices().size() + 1);
    CHECK(got.rows[got.count - 1].kind == im::Kind::ReturnToShop);
    for (std::size_t i = 0; i < got.count; ++i) {
        if (got.rows[i].kind == im::Kind::ReturnToShop) continue;
        screen.items.push_back(intermission::ArenaOption(got.rows[i].title, got.rows[i].detail, static_cast<int>(i)));
    }
    online_stage_ui::Model::AddRunMap(screen, got, *loaded.content);
    const nativemenu::RunMap& online = screen.map;
    REQUIRE(online.layers.size() == solo.layers.size());
    bool tiers = false, ahead = false;
    for (std::size_t l = 0; l < solo.layers.size(); ++l) {
        REQUIRE(online.layers[l].size() == solo.layers[l].size());
        for (std::size_t n = 0; n < solo.layers[l].size(); ++n) {
            const auto& a = solo.layers[l][n];
            const auto& b = online.layers[l][n];
            INFO("layer " << l << " node " << n << " " << a.name);
            CHECK(b.name == a.name);
            CHECK(b.stage == a.stage);
            CHECK(b.tier == a.tier);
            CHECK(b.boss == a.boss);
            CHECK(b.nightmare == a.nightmare);
            CHECK(b.state == a.state);
            CHECK(b.rating == a.rating);
            CHECK(b.item == a.item);
            CHECK(b.next == a.next);
            CHECK(b.stop == a.stop);
            CHECK(b.look == a.look);
            CHECK(b.event == a.event);
            tiers |= a.tier > 1;
            ahead |= a.state == nativemenu::MapNode::State::Later;
        }
    }
    CHECK(tiers);  // not every node tier 1, as the road's map drew them
    CHECK(ahead);  // the layers after the choices
    CHECK(online.note == solo.note);
    CHECK(online.layers[0][0].rating == solo.layers[0][0].rating);
    CHECK_FALSE(online.layers[0][0].rating.empty());  // the first arena's letter
    // Each row as solo's names it: its tier or BOSS (or a "?" stop), warmer for harder tiers.
    for (std::size_t i = 0; i < got.count; ++i) {
        if (!got.rows[i].enabled || got.rows[i].kind == im::Kind::ReturnToShop) continue;
        const std::string& d = screen.items[i].detail;
        CHECK((d.rfind("TIER ", 0) == 0 || d.rfind("BOSS", 0) == 0 || d == "?"));
    }

    // The model draws it so once its content is set; without a map sent, the road as before.
    online_stage_ui::Model ui;
    ui.SetArenaContext(loaded.content, "P2  Sheva", 1, "Public Assembly", snapshot->run_map[0][0].map_key);
    ToIntermission(ui);
    REQUIRE(ui.ShowIntermission(10, 1, got));
    CHECK(ui.Build(nativemenu::ScreenId::MatchResults).map.layers.size() == solo.layers.size());
    auto bare = got;
    bare.map = {};
    bare.revision = 2;
    REQUIRE(ui.ShowIntermission(10, 1, bare));
    CHECK(ui.Build(nativemenu::ScreenId::MatchResults).map.layers.size() == 2);  // the road: arena 1 and the choices

    // The wire keeps it honest: a map refused outside the vote, a node leading nowhere, a choice past the rows.
    auto shop = got;
    shop.phase = im::Phase::Waiting;
    shop.count = 0;
    shop.rows = {};
    CHECK_FALSE(im::wire::ValidView(shop));
    auto broken = got;
    broken.map.layers.back().nodes[0].next = 1;
    CHECK_FALSE(im::wire::ValidView(broken));
    broken = got;
    broken.map.layers[1].nodes[0].choice = static_cast<std::uint8_t>(got.count + 1);
    CHECK_FALSE(im::wire::ValidView(broken));
    // More layers than the wire takes: refused; one too big for the room left beside the rows: left out (the road drawn).
    auto many = got;
    many.map.layers.resize(os::kMapLayers + 1, many.map.layers.back());
    CHECK_FALSE(im::wire::ValidView(many));
    auto wide = got;
    wide.map = {};
    for (std::size_t l = 0; l < os::kMapLayers; ++l) {
        os::MapLayer layer;
        layer.nodes.assign(os::kMapWidth, os::MapNode{0, 1, 0, 0, l + 1 < os::kMapLayers ? std::uint8_t{0xFF} : std::uint8_t{0}, 0});
        wide.map.layers.push_back(layer);
    }
    REQUIRE(os::ValidMap(wide.map, wide.count));
    CHECK_FALSE(im::wire::ValidView(wide));  // 1,444 bytes beside the rows' traits
    CHECK(im::wire::FitScreens(wide));
    CHECK(wide.map.layers.empty());
    CHECK(im::wire::ValidView(wide));
}

TEST_CASE("Online run end: the host's run reaches both PCs as solo's run end", "[online][online_screens]") {
    const auto dir = test::ConfigDir();
    auto economy = nlohmann::json::parse(test::ReadText(dir / "economy.json"));
    economy["run"]["arena_count"] = 1;
    economy["ladder"]["enabled"] = false;
    const auto loaded = Content::LoadFromStrings({test::ReadText(dir / "perks.json"), test::ReadText(dir / "weapons.json"),
        test::ReadText(dir / "characters.json"), test::ReadText(dir / "routes.json"), economy.dump(),
        test::ReadText(dir / "loadouts.json"), test::ReadText(dir / "maps.json")});
    REQUIRE(loaded.ok());
    online_run::HostSession host(loaded.content, {}, Capabilities::All());
    PlayFirstArena(host);
    REQUIRE(host.phase() == Phase::RunComplete);
    auto sent = im::RunView(host, 1, 202.0);
    REQUIRE(sent);
    REQUIRE(sent->phase == im::Phase::Finished);
    REQUIRE(sent->runEnd.known);
    REQUIRE(sent->runEnd.arenas.size() == 1);
    // Each player's part for their feats (L): nobody bought anything or carries a curse; the team's purse.
    CHECK(sent->runEnd.bought == 0);
    CHECK(sent->runEnd.curses == std::array<std::uint8_t, 2>{0, 0});
    CHECK(sent->runEnd.nairaLeft == static_cast<std::uint32_t>(host.controller()->state().supplies.balance()));
    const im::View got = ThroughTheWire(*sent);

    // This PC's banking: its Credits, its record before the run.
    rm::RunSummary bank;
    bank.run_id = "online-7";
    bank.credits_pending = 120;
    bank.credits_banked = 170;
    bank.previous_best_arena = 0;
    bank.arenas_cleared = 1;
    std::vector<std::string> names;
    const rm::RunSummary online = os::WithBank(os::SummaryOf(got.runEnd, *loaded.content, &names), &bank);

    // Solo's summary of the same run (EndRun's), with the same Credits.
    const auto& st = host.controller()->state();
    rm::RunSummary solo;
    solo.completed = true;
    solo.end_reason = "complete";
    solo.arenas_cleared = static_cast<int>(st.results.size());
    solo.arena_count = st.arena_count;
    solo.arenas = st.results;
    solo.supplies_earned = st.supplies_earned;
    solo.supplies_spent = st.supplies_spent;
    for (const auto& a : st.arenas) {
        solo.total_kills += a.player_kills;
        solo.time_seconds += std::max(0.0, a.end_time - a.start_time);
    }
    solo.time_seconds = std::round(solo.time_seconds);
    solo.credits_pending = bank.credits_pending;
    solo.credits_banked = bank.credits_banked;
    std::vector<std::string> soloNames;
    for (const auto& a : st.results) soloNames.push_back(a.arena_name);
    REQUIRE(names == soloNames);
    CHECK_FALSE(names[0].empty());

    const auto a = online_stage_ui::Model::RunEndOf(solo, soloNames, *loaded.content, 5000, "", 77);
    const auto b = online_stage_ui::Model::RunEndOf(online, names, *loaded.content, 5000, "", 77);
    CHECK(b.points == a.points);
    CHECK(b.par == a.par);
    CHECK(b.passed == a.passed);
    CHECK(b.rank == a.rank);
    CHECK(b.rankHead == a.rankHead);
    CHECK(b.parLine == a.parLine);
    CHECK(b.note == a.note);
    REQUIRE(b.tiles.size() == a.tiles.size());
    for (std::size_t i = 0; i < a.tiles.size(); ++i) {
        INFO(a.tiles[i].label);
        CHECK(b.tiles[i].label == a.tiles[i].label);
        CHECK(b.tiles[i].value == a.tiles[i].value);
        CHECK(b.tiles[i].number == a.tiles[i].number);
    }
    REQUIRE(b.arenas.size() == a.arenas.size());
    for (std::size_t i = 0; i < a.arenas.size(); ++i) {
        CHECK(b.arenas[i].label == a.arenas[i].label);
        CHECK(b.arenas[i].name == a.arenas[i].name);
        CHECK(b.arenas[i].letter == a.arenas[i].letter);
        CHECK(b.arenas[i].points == a.arenas[i].points);
    }
    CHECK(b.creditsTotal == a.creditsTotal);
    REQUIRE(b.credits.size() == a.credits.size());
    CHECK(b.ending == a.ending);
    REQUIRE_FALSE(b.badges.empty());
    CHECK(b.badges[0].title == "NEW BEST RUN");  // its record before it: none
    CHECK(runend::Title(online) == "RUN COMPLETE");

    // On the screen in place of RUN COMPLETE's line, the way back still A's.
    online_stage_ui::Model ui;
    REQUIRE(ui.BeginResults(10, 1, 20, "CLEAR"));
    REQUIRE(ui.EnableIntermission(10, 1));
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.ConfirmResultsReady(10, 1, 20));
    CHECK_FALSE(ui.FinishedRun());
    REQUIRE(ui.ShowIntermission(10, 1, got));
    REQUIRE(ui.FinishedRun());
    CHECK(*ui.FinishedRun() == got.runEnd);
    CHECK(ui.Build(nativemenu::ScreenId::MatchResults).runEnd.id == 0);  // until this PC has banked
    CHECK_FALSE(ui.UpdateRunEndBoards(nativemenu::BoardLanding{}, "x"));  // no run's end shown yet
    REQUIRE(ui.SetRunEnd(b, runend::Title(online)));
    CHECK_FALSE(ui.SetRunEnd(b, "AGAIN"));
    // Its CO-OP board place and BOUNTY as they come (L): changed once, the same again nothing.
    nativemenu::BoardLanding landing;
    landing.title = "SENT TO THE CO-OP BOARD";
    landing.pending = "Sending the run...";
    CHECK(ui.UpdateRunEndBoards(landing, "+1,200 Season XP"));
    CHECK_FALSE(ui.UpdateRunEndBoards(landing, "+1,200 Season XP"));
    landing.pending.clear();
    landing.place = "3RD";
    CHECK(ui.UpdateRunEndBoards(landing, "+1,200 Season XP"));
    CHECK(ui.Build(nativemenu::ScreenId::MatchResults).runEnd.landing.place == "3RD");
    CHECK(ui.Build(nativemenu::ScreenId::MatchResults).runEnd.bounty == "+1,200 Season XP");
    const nativemenu::Screen screen = ui.Build(nativemenu::ScreenId::MatchResults);
    CHECK(screen.header == "RUN COMPLETE");
    CHECK(screen.runEnd.id == b.id);
    CHECK(screen.runEnd.arenas.size() == 1);
    REQUIRE(screen.items.size() == 1);
    CHECK(screen.items[0].label == "RETURN TO ONLINE CO-OP");
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.PendingAction());
    CHECK(ui.PendingAction()->kind == online_stage_ui::ActionKind::Leave);

    // The summary only at the run's end, its arenas in bounds.
    auto early = got;
    early.phase = im::Phase::Waiting;
    CHECK_FALSE(im::wire::ValidView(early));
    auto bad = got;
    bad.runEnd.arenas[0].rating = 5;
    CHECK_FALSE(im::wire::ValidView(bad));
}

TEST_CASE("Online stage clear: the host's best chain, hits, deaths and contract on both screens", "[online][online_screens][stage_clear]") {
    auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    netprobe::ArenaClear clear{Rating::A, 46, 30, 18, 50, 4};
    clear.score = netprobe::ArenaClearScore{9000, 10000, 0, 300, 500, false};
    netprobe::ArenaClearDetail detail;
    detail.bestChain = 7;
    detail.hits = 3;
    detail.meleeKills = 19;
    detail.contract = 1;
    detail.contractDone = true;
    detail.contractPick = true;
    detail.contractTarget = 18;
    detail.contractNaira = 4000;
    detail.contractDeposit = 2000;
    detail.contractReward = static_cast<std::uint8_t>(RarityIndex(Rarity::Epic) + 1);
    clear.detail = detail;

    // Through the arena packet and back.
    netprobe::arena_wire::Message m;
    m.slot = 0;
    m.senderIsHost = true;
    m.resourcesReady = true;
    m.senderChallenge = 11;
    m.recipientChallenge = 12;
    m.snapshot.epoch = 5;
    m.snapshot.sequence = 9;
    m.snapshot.target = 30;
    m.snapshot.remaining = 0;
    m.snapshot.phase = netprobe::ArenaPhase::Cleared;
    m.snapshot.stage = 0;
    m.snapshot.result = clear;
    netprobe::arena_wire::Packet packet{};
    REQUIRE(netprobe::arena_wire::Encode(m, packet));
    netprobe::arena_wire::Message back;
    REQUIRE(netprobe::arena_wire::Decode(packet.data(), packet.size(), back));
    REQUIRE(back.snapshot.result);
    REQUIRE(back.snapshot.result->detail);
    CHECK(*back.snapshot.result->detail == detail);
    // A contract's numbers without a contract, or a kind it does not know, refused.
    auto odd = m;
    odd.snapshot.result->detail->contract = 6;
    CHECK_FALSE(netprobe::arena_wire::Encode(odd, packet));
    odd.snapshot.result->detail->contract = netprobe::kFlareDetail;  // the flare's has no Naira, deposit, tier, target past 3
    CHECK_FALSE(netprobe::arena_wire::Encode(odd, packet));
    odd.snapshot.result->detail->contract = netprobe::kRuleDetail;  // the rule's has no pick, no deposit, no target past 2
    CHECK_FALSE(netprobe::arena_wire::Encode(odd, packet));
    odd.snapshot.result->detail->contract = netprobe::kBetDetail;  // the bet's has no "done", no pick
    CHECK_FALSE(netprobe::arena_wire::Encode(odd, packet));
    REQUIRE(netprobe::arena_wire::Encode(m, packet));
    packet[netprobe::arena_wire::kClearDetailAt + 2] = 0;  // no contract, but its pay still there
    CHECK_FALSE(netprobe::arena_wire::Decode(packet.data(), packet.size(), back));
    // Without details (an older host): no rows of its own.
    auto plain = m;
    plain.snapshot.result->detail.reset();
    REQUIRE(netprobe::arena_wire::Encode(plain, packet));
    REQUIRE(netprobe::arena_wire::Decode(packet.data(), packet.size(), back));
    CHECK_FALSE(back.snapshot.result->detail);

    const auto rows = [&](const netprobe::ArenaClear& c, std::string* header = nullptr) {
        online_stage_ui::Model ui;
        ui.SetArenaContext(loaded.content, "P2  Sheva", 2, "", 0);
        REQUIRE(ui.BeginResults(70, 5, 70, "Choose a reward."));
        REQUIRE(ui.ShowClear(70, c));
        CHECK(ui.AddClearLines(70, {{"ACHIEVEMENT", "BUTCHER", "SILVER", "", -1, -1, false}}));
        const auto screen = ui.Build(nativemenu::ScreenId::MatchResults);
        if (header) *header = screen.header;
        return screen.stageClear;
    };
    std::string header;
    const auto sc = rows(clear, &header);
    const auto find = [&](const std::string& label) {
        return std::find_if(sc.did.begin(), sc.did.end(), [&](const auto& l) { return l.label == label; });
    };
    REQUIRE(find("BEST CHAIN") != sc.did.end());
    CHECK(find("BEST CHAIN")->number == 7);
    REQUIRE(find("HITS TAKEN") != sc.did.end());
    CHECK(find("HITS TAKEN")->number == 3);
    CHECK(find("DAMAGE TAKEN") == sc.did.end());
    REQUIRE(find("CONTRACT DONE") != sc.did.end());
    CHECK(find("CONTRACT DONE")->number == 4000);
    CHECK(find("CONTRACT DONE")->sub.find("19 of 18") != std::string::npos);
    CHECK(find("CONTRACT DONE")->sub.find("Epic") != std::string::npos);
    REQUIRE(find("ACHIEVEMENT") != sc.did.end());  // this PC's own, after the host's rows
    CHECK(std::distance(sc.did.begin(), find("ACHIEVEMENT")) > std::distance(sc.did.begin(), find("CONTRACT DONE")));
    const std::string map = loaded.content->FindMapByStage(0)->name;
    std::string upper = map;
    std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
    CHECK(header.find(upper) != std::string::npos);  // the map's name after the stage's number, as solo's
    // A failed contract loses its deposit; a death keeps the rank at C, as solo's note says.
    auto failed = clear;
    failed.detail->contractDone = false;
    failed.detail->meleeKills = 4;
    failed.detail->deaths = 1;
    const auto lost = rows(failed);
    const auto f = std::find_if(lost.did.begin(), lost.did.end(), [](const auto& l) { return l.label == "CONTRACT FAILED"; });
    REQUIRE(f != lost.did.end());
    CHECK(f->sub.find("deposit is lost") != std::string::npos);
    CHECK(lost.note == "A death keeps the rank at C");

    // The Quartermaster's Bet (2026-12-22, card E): THE BET line on both screens, its rounds kept by both and their pay; with own
    // wallets this player's half of each (ClearFor); an arena ended early, NO PAY.
    auto bet = clear;
    bet.detail = netprobe::ArenaClearDetail{};
    bet.detail->contract = netprobe::kBetDetail;
    bet.detail->contractTarget = 64;
    bet.detail->contractDeposit = 100;
    bet.detail->contractNaira = 6400;
    auto sentBet = m;
    sentBet.snapshot.result = bet;
    REQUIRE(netprobe::arena_wire::Encode(sentBet, packet));
    REQUIRE(netprobe::arena_wire::Decode(packet.data(), packet.size(), back));
    CHECK(*back.snapshot.result->detail == *bet.detail);
    const auto paidRows = rows(bet);
    const auto b = std::find_if(paidRows.did.begin(), paidRows.did.end(), [](const auto& l) { return l.label == "THE BET"; });
    REQUIRE(b != paidRows.did.end());
    CHECK(b->number == 6400);
    CHECK(b->sub == "64 rounds kept, 100 Naira each.");
    CHECK(std::none_of(paidRows.did.begin(), paidRows.did.end(), [](const auto& l) { return l.label.rfind("CONTRACT", 0) == 0; }));
    auto own = bet;
    own.own = std::array<std::uint32_t, 2>{3200, 3200};
    const auto half = netprobe::ClearFor(own, false);
    CHECK(half.detail->contractNaira == 3200);
    CHECK(half.detail->contractDeposit == 50);
    auto cutBet = bet;
    cutBet.cut = true;
    cutBet.rating = Rating::C;
    cutBet.detail->contractNaira = 0;
    const auto cutRows = rows(cutBet);
    const auto c = std::find_if(cutRows.did.begin(), cutRows.did.end(), [](const auto& l) { return l.label == "THE BET"; });
    REQUIRE(c != cutRows.did.end());
    CHECK(c->value == "NO PAY");
    // Its pay must be its rounds times their Naira (or none), and a Naira a round is always said.
    auto wrongPay = sentBet;
    wrongPay.snapshot.result->detail->contractNaira = 6401;
    CHECK_FALSE(netprobe::arena_wire::Encode(wrongPay, packet));
    auto noRate = sentBet;
    noRate.snapshot.result->detail->contractDeposit = 0;
    noRate.snapshot.result->detail->contractNaira = 0;
    CHECK_FALSE(netprobe::arena_wire::Encode(noRate, packet));

    // Wesker's Test (2026-12-22, card E): its PASSED line on both screens with what its clear paid (this player's half with own
    // wallets), FAILED for an arena ended early; its name and perk from this PC's stops.json.
    auto rule = clear;
    rule.detail = netprobe::ArenaClearDetail{};
    rule.detail->contract = netprobe::kRuleDetail;
    rule.detail->contractTarget = 2;  // handguns
    rule.detail->contractDone = true;
    rule.detail->contractNaira = 8000;
    auto sentRule = m;
    sentRule.snapshot.result = rule;
    REQUIRE(netprobe::arena_wire::Encode(sentRule, packet));
    REQUIRE(netprobe::arena_wire::Decode(packet.data(), packet.size(), back));
    CHECK(*back.snapshot.result->detail == *rule.detail);
    const auto ruleRows = rows(rule);
    const auto passed = std::find_if(ruleRows.did.begin(), ruleRows.did.end(), [](const auto& l) { return l.label == "WESKERS TEST PASSED"; });
    REQUIRE(passed != ruleRows.did.end());
    CHECK(passed->number == 8000);
    CHECK(passed->sub == "Handguns only.");
    CHECK(std::none_of(ruleRows.did.begin(), ruleRows.did.end(), [](const auto& l) { return l.label.rfind("CONTRACT", 0) == 0; }));
    auto ownRule = rule;
    ownRule.own = std::array<std::uint32_t, 2>{4000, 4000};
    CHECK(netprobe::ClearFor(ownRule, true).detail->contractNaira == 4000);
    auto knifeRule = rule;
    knifeRule.detail->contractTarget = 1;
    knifeRule.detail->contractNaira = 0;
    const auto knifeRows = rows(knifeRule);
    const auto k = std::find_if(knifeRows.did.begin(), knifeRows.did.end(), [](const auto& l) { return l.label == "WESKERS TEST PASSED"; });
    REQUIRE(k != knifeRows.did.end());
    CHECK(k->value == "DONE");
    CHECK(k->sub == "Knife and flash grenades only. Weskers Approval is yours.");
    auto cutRule = rule;
    cutRule.cut = true;
    cutRule.rating = Rating::C;
    cutRule.detail->contractDone = false;
    cutRule.detail->contractNaira = 0;
    const auto cutRuleRows = rows(cutRule);
    const auto fr = std::find_if(cutRuleRows.did.begin(), cutRuleRows.did.end(), [](const auto& l) { return l.label == "WESKERS TEST FAILED"; });
    REQUIRE(fr != cutRuleRows.did.end());
    CHECK(fr->value == "FAILED");
    CHECK(fr->sub == "The arena was ended early. No prize.");
    // Its Naira only when passed, and only the two rules.
    auto unpaid = sentRule;
    unpaid.snapshot.result->detail->contractDone = false;
    CHECK_FALSE(netprobe::arena_wire::Encode(unpaid, packet));
    auto noRule = sentRule;
    noRule.snapshot.result->detail->contractTarget = 0;
    CHECK_FALSE(netprobe::arena_wire::Encode(noRule, packet));
    auto thirdRule = sentRule;
    thirdRule.snapshot.result->detail->contractTarget = 3;
    CHECK_FALSE(netprobe::arena_wire::Encode(thirdRule, packet));
    auto ruleDeposit = sentRule;
    ruleDeposit.snapshot.result->detail->contractDeposit = 1;
    CHECK_FALSE(netprobe::arena_wire::Encode(ruleDeposit, packet));

    // The Signal Flare (2026-12-22, card E): RING HELD or LOST, CRATE TAKEN, LEFT or LOST on both screens, as solo's.
    const auto flareRow = [&](std::uint16_t what, bool done, bool pick, const std::string& label) {
        auto f = clear;
        f.detail = netprobe::ArenaClearDetail{};
        f.detail->contract = netprobe::kFlareDetail;
        f.detail->contractTarget = what;
        f.detail->contractDone = done;
        f.detail->contractPick = pick;
        auto sent = m;
        sent.snapshot.result = f;
        REQUIRE(netprobe::arena_wire::Encode(sent, packet));
        REQUIRE(netprobe::arena_wire::Decode(packet.data(), packet.size(), back));
        CHECK(*back.snapshot.result->detail == *f.detail);
        const auto got = rows(f);
        const auto it = std::find_if(got.did.begin(), got.did.end(), [&](const auto& l) { return l.label == label; });
        CHECK(std::none_of(got.did.begin(), got.did.end(), [](const auto& l) { return l.label.rfind("CONTRACT", 0) == 0; }));
        return it != got.did.end() ? it->value : std::string("(no row)");
    };
    CHECK(flareRow(1, true, true, "THE SIGNAL FLARE   RING HELD") == "DONE");
    CHECK(flareRow(1, false, false, "THE SIGNAL FLARE   RING LOST") == "MISSED");
    CHECK(flareRow(2, true, true, "THE SIGNAL FLARE   CRATE TAKEN") == "DONE");
    CHECK(flareRow(2, false, false, "THE SIGNAL FLARE   CRATE LEFT") == "MISSED");
    CHECK(flareRow(3, false, false, "THE SIGNAL FLARE   CRATE LOST") == "MISSED");
    const auto flareBad = [&](auto&& change) {
        auto f = clear;
        f.detail = netprobe::ArenaClearDetail{};
        f.detail->contract = netprobe::kFlareDetail;
        f.detail->contractTarget = 2;
        f.detail->contractDone = true;
        change(*f.detail);
        auto sent = m;
        sent.snapshot.result = f;
        return !netprobe::arena_wire::Encode(sent, packet);
    };
    CHECK(flareBad([](netprobe::ArenaClearDetail& d) { d.contractTarget = 0; }));
    CHECK(flareBad([](netprobe::ArenaClearDetail& d) { d.contractTarget = 4; }));
    CHECK(flareBad([](netprobe::ArenaClearDetail& d) { d.contractNaira = 1; }));
    CHECK(flareBad([](netprobe::ArenaClearDetail& d) { d.contractDeposit = 1; }));
    CHECK(flareBad([](netprobe::ArenaClearDetail& d) { d.contractReward = 1; }));
    CHECK(flareBad([](netprobe::ArenaClearDetail& d) { d.contractDone = false; d.contractPick = true; }));  // a pick needs it done
    CHECK(flareBad([](netprobe::ArenaClearDetail& d) { d.contractTarget = 3; }));                           // a lost crate taken
}
