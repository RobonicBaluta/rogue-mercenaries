#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_stage_ui.h"
#include "../adapters/re5/src/online_intermission_codec.h"
#include "../adapters/re5/src/vote_draw.h"
#include "../adapters/re5/src/online_lobby_browser.h"
#include "../adapters/re5/src/online_lobby_screen.h"
#include "../adapters/re5/src/intermission_view.h"
#include "../adapters/re5/src/online_shop_heals.h"
#include "../adapters/re5/src/online_handshake_codec.h"
#include "test_support.h"

using namespace rmre5;
using namespace rmre5::online_stage_ui;

namespace {
std::array<online_reward::Offer, online_reward::kMaxChoices> Offers() {
    return {{{"item", "ammo", "AMMO X30", "Handgun ammunition", "Common"},
             {"perk", "speed", "SPEED", "Move faster", "Rare"},
             {"supplies", "supplies", "50 SUPPLIES", "", ""}}};
}
}

TEST_CASE("Quick Join waits for a late host without repeating an in-flight search", "[online][online_lobby]") {
    online_lobby::SearchRetry retry;
    CHECK_FALSE(retry.Due(true, true, false, false, 100));
    CHECK_FALSE(retry.Due(true, true, false, false, 5099));
    CHECK(retry.Due(true, true, false, false, 5100));
    CHECK_FALSE(retry.Due(true, true, false, false, 5101));
    CHECK_FALSE(retry.Due(false, true, false, false, 5200));
    CHECK_FALSE(retry.Due(false, true, false, false, 12000));
    CHECK_FALSE(retry.Due(true, true, false, false, 12100));
    CHECK(retry.Due(true, true, false, false, 17100));
}

TEST_CASE("Browse refresh ignores held buttons and repeated clicks after a new search", "[online][online_lobby]") {
    online_lobby::SearchRetry retry;
    CHECK(retry.Due(true, false, true, false, 100));
    CHECK_FALSE(retry.Due(false, false, true, false, 120));
    CHECK_FALSE(retry.Due(true, false, true, false, 400));
    CHECK_FALSE(retry.Due(true, false, true, true, 500));
    CHECK_FALSE(retry.Due(true, false, true, false, 6000));
    CHECK_FALSE(retry.Due(true, false, false, false, 6100));
    CHECK(retry.Due(true, false, false, true, 6200));
    CHECK_FALSE(retry.Due(true, false, false, false, 20000));
}

TEST_CASE("Couch players can reach their vote while their partner is reading results", "[intermission][couch]") {
    using nativemenu::ScreenId;
    const auto current = ScreenId::MatchResults;
    const auto phase = rm::Phase::RewardSelection;
    intermission::CouchProgress first, second;
    second.read_results = true;
    CHECK(intermission::CouchScreen(current, phase, second) == ScreenId::MatchRewards);
    second.reward_chosen = second.can_shop = true;
    CHECK(intermission::CouchScreen(current, phase, second) == ScreenId::MatchShop);
    second.shop_done = second.has_routes = true;
    second.can_shop = false;
    CHECK(intermission::CouchScreen(current, phase, second) == ScreenId::MatchRoute);
    // The vote's one big map waits until both have left the shop (2026-11-29).
    second.everyone_shopped = false;
    CHECK(intermission::CouchScreen(current, phase, second) == ScreenId::MatchWait);
    second.everyone_shopped = true;
    second.voted = true;
    CHECK(intermission::CouchScreen(current, phase, second) == ScreenId::MatchWait);
    CHECK(intermission::CouchScreen(current, phase, first) == ScreenId::MatchResults);
    first.read_results = true;
    CHECK(intermission::CouchScreen(current, phase, first) == ScreenId::MatchRewards);
}

TEST_CASE("A \"?\" stop's pick shows on split screen, not the last vote's map", "[intermission][couch]") {
    // Mr.Worlds on Discord (0.3.8a, 2026-12-13, "'?' Event Soft Locks Run, Stages Won't Load"): the Tricell Lab Bench's free
    // refine (and a gun for a First Aid Spray) left both players on the last vote's map; its vote was refused ("phase is
    // reward_selection") and the pick never showed, after CONTINUE RUN too. Each player as SeatScreenLocked saw them then:
    // the shop left before the stop, that layer's routes still there, no vote yet, the stop's result nothing to read.
    using nativemenu::ScreenId;
    const auto phase = rm::Phase::RewardSelection;
    intermission::CouchProgress seat;
    seat.read_results = seat.shop_done = seat.has_routes = seat.everyone_shopped = true;
    seat.stop_pick = true;
    CHECK(intermission::CouchScreen(ScreenId::MatchRoute, phase, seat) == ScreenId::MatchRewards);
    // A gun refined to Epic: its element first.
    seat.choose_element = true;
    CHECK(intermission::CouchScreen(ScreenId::MatchRewards, phase, seat) == ScreenId::MatchElement);
    seat.choose_element = false;
    // Picked: the partner's pick to wait for, never a vote the run would refuse.
    seat.reward_chosen = true;
    CHECK(intermission::CouchScreen(ScreenId::MatchRewards, phase, seat) == ScreenId::MatchWait);
    // Both picked: the run's next vote, on its map.
    seat.stop_pick = false;
    CHECK(intermission::CouchScreen(ScreenId::MatchWait, rm::Phase::RouteSelection, seat) == ScreenId::MatchRoute);
}

TEST_CASE("Every phase with a screen between arenas keeps the match's screens up, a \"?\" stop too", "[intermission][couch]") {
    // The user on the Deck (0.3.4h, 2026-12-02): "the "?" marks just make me go back to the cleared map": the match's list
    // of phases between arenas had no Phase::Stop, so the stop's screen closed the moment it opened.
    using nativemenu::ScreenId;
    for (const rm::Phase phase : {rm::Phase::Idle, rm::Phase::ArenaActive, rm::Phase::ArenaResults, rm::Phase::RewardSelection, rm::Phase::Shop,
                                  rm::Phase::RouteSelection, rm::Phase::RunComplete, rm::Phase::RunFailed, rm::Phase::Stop}) {
        intermission::CouchProgress seat;
        const ScreenId shown = intermission::CouchScreen(ScreenId::Main, phase, seat);
        INFO("phase " << rm::PhaseName(phase));
        if (shown != ScreenId::Main) CHECK(intermission::BetweenArenas(phase));
    }
    CHECK(intermission::BetweenArenas(rm::Phase::Stop));
    CHECK(intermission::BetweenArenas(rm::Phase::RouteSelection));
    CHECK_FALSE(intermission::BetweenArenas(rm::Phase::ArenaActive));
    CHECK_FALSE(intermission::BetweenArenas(rm::Phase::Idle));
    CHECK_FALSE(intermission::BetweenArenas(rm::Phase::RunFailed));
}

TEST_CASE("A guest sees the same reward and arena layout as a local player at every menu size", "[online][online_stage_ui]") {
    auto loaded = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(loaded.ok());
    Model ui;
    const std::string owner = "P2  Sheva";
    ui.SetArenaContext(loaded.content, owner, 2, "The Mines   30 enemies defeated.");
    REQUIRE(ui.BeginResults(70, 5, 70, "Choose a reward."));
    auto result = ui.Build(nativemenu::ScreenId::MatchResults);
    CHECK(result.header == "ARENA 2 CLEARED");
    CHECK(result.owner == owner);
    REQUIRE(result.items.size() == 1);
    CHECK(result.items.front().help.find("The Mines") != std::string::npos);
    const netprobe::ArenaClear clear{rm::Rating::A, 46, 30, 18, 50, 4};
    CHECK_FALSE(ui.ShowClear(69, clear));
    REQUIRE(ui.ShowClear(70, clear));
    CHECK_FALSE(ui.ShowClear(70, clear));
    CHECK(ui.Build(nativemenu::ScreenId::MatchResults).items[0].help.find(
        intermission::ClearSummary(rm::Rating::A, 46, 30, 18, 50, 4)) != std::string::npos);
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.ConfirmResultsReady(70, 5, 70));
    auto choices = Offers();
    choices[0] = {"item", "green_herb", "Green Herb", "Goes straight into your inventory", "common"};
    REQUIRE(ui.SetOffers(70, 5, 71, choices, 3));
    const auto online = ui.Build(nativemenu::ScreenId::MatchResults);
    const auto local = intermission::Reward(loaded.content.get(), "item", "green_herb", "Green Herb",
                                            "Goes straight into your inventory", "common", 0);
    REQUIRE(online.panel == nativemenu::Panel::Reward);
    REQUIRE(online.items.size() == 3);
    CHECK(online.items.front().key == local.key);
    CHECK(online.items.front().icon == "herb");
    for (int size : {0, 1, 2}) {
        for (bool compact : {true, false}) {
            int offset = 0;
            const auto view = matchui::MenuView(online, 0, offset, compact, size);
            REQUIRE(view.rows.size() >= 1);
            CHECK(view.owner == owner);
            CHECK(view.rows.front().icon == local.icon);
            CHECK(view.help == local.help);
            CHECK(view.textSize == size);
        }
    }
}

TEST_CASE("The lobby uses the same scaled rows for selection, retry and the voted arena", "[online][online_lobby]") {
    using Phase = autopilot::OnlineEntryPhase;
    online_lobby::Browser browser;
    browser.state = online_lobby::State::Browsing;
    auto empty = online_lobby::LobbyScreen(Phase::Connecting, 2, false, 0, -1, browser);
    REQUIRE(empty.items.size() == 2);  // q-empty (2026-12-10): HOST PUBLIC, SEARCH NOW
    CHECK(empty.items[0].key == "hostpublic");
    CHECK(empty.items[1].key == "refresh");
    browser.count = 10;
    browser.cursor = 9;
    const auto list = online_lobby::LobbyScreen(Phase::Connecting, 2, false, 0, -1, browser);
    int offset = 0;
    const auto view = matchui::MenuView(list, browser.cursor, offset, false, 2);  // no pings: RE5's own order
    REQUIRE(view.rows.back().selected);
    const auto rows = browselayout::Make(intermissionlayout::Make(false, 2, false));
    const auto rect = rows.Row(browser.cursor - view.firstListed);
    CHECK(matchui::MenuHit(view, list, rect.left + 20, rect.top + 1) == 9);
    const auto reload = online_lobby::LobbyScreen(Phase::WaitingForPartner, 4, true, 0, 1, browser);
    CHECK(reload.items.empty());
    CHECK(reload.panel == nativemenu::Panel::Waiting);
    CHECK(reload.empty_help.find("The Mines") != std::string::npos);
}

TEST_CASE("Rogue Quick Join waits for a filtered selectable native row", "[online][online_lobby]") {
    using namespace online_lobby;
    CHECK_FALSE(CanSelect(2, true, 1, 0));   // Steam replied before the native list became interactive
    CHECK_FALSE(CanSelect(3, false, 1, 0));  // a failed filter cannot join an ordinary RE5 host
    CHECK_FALSE(CanSelect(3, true, -1, 0));
    CHECK_FALSE(CanSelect(3, true, 0, 0));
    CHECK_FALSE(CanSelect(3, true, 1, 1));   // callback and sorted native indices can differ
    CHECK(CanSelect(3, true, 1, 0));
    CHECK(CanSelect(3, true, kMaxRows, kMaxRows - 1));
    CHECK_FALSE(CanSelect(3, true, kMaxRows + 1, 0));
    CHECK_FALSE(CanSelect(4, true, 1, 0));   // already joining
    CHECK(ErrorDialog(5, 0));
    CHECK(ErrorDialog(10, 10));
    CHECK(ErrorDialog(10, 20));
    CHECK_FALSE(ErrorDialog(10, 1));          // native join still pending
    CHECK_FALSE(ErrorDialog(10, 2));          // native join acknowledged
}

TEST_CASE("Private parties offer the Steam invite action until the native join starts", "[online][online_lobby]") {
    using Phase = autopilot::OnlineEntryPhase;
    online_lobby::Browser browser;
    const auto waiting = online_lobby::LobbyScreen(Phase::Connecting, 6, false, 0, -1, browser);
    REQUIRE(waiting.items.size() == 1);
    CHECK(waiting.items.front().key == "friends");
    browser.state = online_lobby::State::Joining;
    const auto joining = online_lobby::LobbyScreen(Phase::Connecting, 6, false, 0, -1, browser);
    CHECK(joining.header == "JOINING PRIVATE PARTY");
    CHECK(joining.items.empty());
    const auto failed = online_lobby::LobbyScreen(Phase::Failed, 6, false, 0, -1, browser);
    REQUIRE(failed.items.size() == 1);
    CHECK(failed.items.front().key == "back");
    using online_sessions::InviteStatus;
    CHECK(online_lobby::LobbyScreen(Phase::Failed, 6, false, 0, -1, browser, InviteStatus::Incompatible).header == "ROGUE BUILD MISMATCH");
    CHECK(online_lobby::LobbyScreen(Phase::Failed, 6, false, 0, -1, browser, InviteStatus::Unavailable).header == "INVITED LOBBY UNAVAILABLE");
    browser.timedOut = true;
    CHECK(online_lobby::LobbyScreen(Phase::Failed, 2, false, 0, -1, browser).header == "HOST SEARCH TIMED OUT");
}

TEST_CASE("The menu reserves portrait space while focus or the visible rows change", "[menu_art]") {
    nativemenu::Screen screen;
    screen.items.resize(14, nativemenu::Item{"A MENU ITEM", "Short help."});
    screen.items[12].portrait = 3;
    int offset = 0;
    auto view = matchui::MenuView(screen, 0, offset, false, 2);
    CHECK(view.portraitSlot);
    CHECK(view.portrait == -1);
    view = matchui::MenuView(screen, 12, offset, false, 2);
    CHECK(view.portraitSlot);
    CHECK(view.portrait == 3);
    screen.items[12].portrait = -1;
    CHECK_FALSE(matchui::MenuView(screen, 12, offset, false, 2).portraitSlot);
}

TEST_CASE("Rogue browser reads bounded native host names", "[online][online_lobby]") {
    online_lobby::Row row;
    CHECK(row.DisplayName(2) == "Rogue lobby 3");
    row.name.fill('X');
    CHECK(row.DisplayName(0) == std::string(32, 'X'));
    row.name[1] = '\n';
    row.name[3] = 0;
    CHECK(row.DisplayName(0) == "X X");
}

TEST_CASE("A browser click only selects the row the player saw", "[online][online_lobby]") {
    using namespace online_lobby;
    Browser view;
    view.state = State::Browsing;
    view.count = 2;
    view.revision = 7;
    PointerRequest click{7, PointerAction::Choose, 1};
    REQUIRE(click.Matches(view));
    ++view.revision; // the list refreshed and another host now occupies that row
    CHECK_FALSE(click.Matches(view));
    click.revision = view.revision;
    view.state = State::Joining;
    CHECK_FALSE(click.Matches(view));
    view.state = State::Browsing;
    view.count = 0;
    CHECK_FALSE(click.Matches(view));
    click = {view.revision, PointerAction::Refresh};
    CHECK(click.Matches(view));
    view.count = 1;
    CHECK_FALSE(click.Matches(view));
}

TEST_CASE("Online stage screen exposes results and one acknowledged reward choice", "[online][online_stage_ui]") {
    Model ui;
    REQUIRE(ui.BeginResults(10, 1, 20, "20 ENEMIES DEFEATED"));
    CHECK_FALSE(ui.BeginResults(10, 1, 20, "duplicate"));
    auto screen = ui.Build(nativemenu::ScreenId::MatchResults);
    REQUIRE(screen.items.size() == 1);
    CHECK(screen.panel == nativemenu::Panel::Results);
    CHECK(screen.header == "ARENA CLEARED");
    CHECK(screen.items[0].help == "20 ENEMIES DEFEATED");
    CHECK_FALSE(ui.PendingAction());
    CHECK(ui.Decide(nativemenu::ScreenId::MatchResults, -1).outcome == nativemenu::Outcome::Stay);
    CHECK(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.PendingAction());
    CHECK(ui.PendingAction()->kind == ActionKind::ResultsReady);
    CHECK(ui.PendingAction()->ownerSlot == 1);
    CHECK(ui.CurrentPhase() == Phase::WaitingForResultsAck);
    CHECK(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Denied);
    CHECK_FALSE(ui.ConfirmResultsReady(10, 0, 20));
    CHECK_FALSE(ui.ConfirmResultsReady(11, 1, 20));
    REQUIRE(ui.ConfirmResultsReady(10, 1, 20));
    CHECK_FALSE(ui.PendingAction());
    REQUIRE(ui.SetOffers(10, 1, 30, Offers(), 3));
    CHECK(ui.CurrentPhase() == Phase::Rewards);
    screen = ui.Build(nativemenu::ScreenId::MatchResults); // phase drives content, even on the same native screen
    REQUIRE(screen.items.size() == 3);
    CHECK(screen.panel == nativemenu::Panel::Reward);
    CHECK(screen.items[1].label == "SPEED");
    CHECK(screen.items[1].help == "Move faster");
    CHECK(ui.Decide(nativemenu::ScreenId::MatchRewards, 9).outcome == nativemenu::Outcome::Denied);
    CHECK(ui.Decide(nativemenu::ScreenId::MatchRewards, 1).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.PendingAction());
    CHECK(ui.PendingAction()->kind == ActionKind::ChooseReward);
    CHECK(ui.PendingAction()->offerId == 30);
    CHECK(ui.PendingAction()->choice == 1);
    CHECK(ui.Decide(nativemenu::ScreenId::MatchRewards, 2).outcome == nativemenu::Outcome::Denied);
    CHECK_FALSE(ui.ResolveReward(10, 1, 30, 2, true));
    CHECK_FALSE(ui.ResolveReward(10, 1, 31, 1, true));
    REQUIRE(ui.ResolveReward(10, 1, 30, 1, true));
    CHECK(ui.CurrentPhase() == Phase::Done);
    CHECK_FALSE(ui.PendingAction());
    CHECK_FALSE(ui.ResolveReward(10, 1, 30, 1, true));
    CHECK(ui.Build(nativemenu::ScreenId::MatchResults).items[0].label == "WAITING FOR OTHER PLAYER");
    CHECK_FALSE(ui.AllowFinish(10, 0));
    REQUIRE(ui.AllowFinish(10, 1));
    CHECK(ui.AtSessionEnd());
    CHECK(ui.Build(nativemenu::ScreenId::MatchResults).items[0].label == "RETURN TO ONLINE CO-OP");
    CHECK(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Refresh);
    CHECK(ui.PendingAction()->kind == ActionKind::Leave);
}

TEST_CASE("Online stage screen holds reordered offers until results ACK", "[online][online_stage_ui]") {
    Model ui;
    REQUIRE(ui.BeginResults(1, 0, 2, "VICTORY"));
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Refresh);
    CHECK_FALSE(ui.SetOffers(2, 0, 3, Offers(), 3));
    CHECK_FALSE(ui.SetOffers(1, 1, 3, Offers(), 3));
    CHECK_FALSE(ui.SetOffers(1, 0, 0, Offers(), 3));
    CHECK_FALSE(ui.SetOffers(1, 0, 3, Offers(), 4));
    REQUIRE(ui.SetOffers(1, 0, 3, Offers(), 3));
    CHECK(ui.SetOffers(1, 0, 3, Offers(), 3));
    auto changed = Offers();
    changed[0].title += "X";
    CHECK_FALSE(ui.SetOffers(1, 0, 3, changed, 3));
    CHECK(ui.CurrentPhase() == Phase::WaitingForResultsAck);
    CHECK(ui.Decide(nativemenu::ScreenId::MatchRewards, 0).outcome == nativemenu::Outcome::Denied);
    REQUIRE(ui.ConfirmResultsReady(1, 0, 2));
    CHECK(ui.CurrentPhase() == Phase::Rewards);
}

TEST_CASE("Online reward reroll has the same control as couch and waits for its new hand", "[online][online_stage_ui]") {
    Model ui;
    const auto id = nativemenu::ScreenId::MatchResults;
    REQUIRE(ui.BeginResults(1, 1, 2, "Clear"));
    ui.Decide(id, 0);
    REQUIRE(ui.ConfirmResultsReady(1, 1, 2));
    REQUIRE(ui.SetOffers(1, 1, 9, Offers(), 3, 1));
    const auto menu = ui.Build(id);
    REQUIRE(menu.items.size() == 4);
    CHECK(menu.items.back().key == intermission::RewardReroll(1).key);
    ui.Decide(id, 3);
    REQUIRE(ui.PendingAction());
    CHECK(ui.PendingAction()->choice == online_reward::kReroll);
    REQUIRE(ui.SetOffers(1, 1, 9, Offers(), 3, 1)); // repeated old announcement
    CHECK(ui.Build(id).header == "REROLLING REWARDS");
    REQUIRE_FALSE(ui.SetOffers(1, 1, 11, Offers(), 3, 0)); // cannot skip a hand
    REQUIRE(ui.SetOffers(1, 1, 10, Offers(), 3, 0));
    REQUIRE_FALSE(ui.PendingAction());
    REQUIRE(ui.Build(id).items.size() == 3);
    ui.Decide(id, 1);
    REQUIRE(ui.ResolveReward(1, 1, 10, 1, true));
}

TEST_CASE("A purchased shop heal follows its owner through travel and retransmission", "[online][online_shop_heals]") {
    namespace im = online_intermission;
    im::OwnerHeals heals;
    im::View receipt;
    receipt.epoch = 42; receipt.revision = 5; receipt.acknowledged = 2;
    receipt.receipt = im::Receipt::Accepted;
    receipt.healFraction = 0.5;
    im::wire::Body bytes{};
    REQUIRE(im::wire::EncodeBody(receipt, bytes));
    im::View arrived;
    REQUIRE(im::wire::DecodeBody(bytes, 42, 5, arrived));
    CHECK(arrived == receipt);
    im::Action action{42, 4, 2, im::Kind::BuyHeal};
    REQUIRE(im::wire::ValidAction(action));
    REQUIRE_FALSE(heals.Observe(arrived, std::nullopt, 0.5));
    REQUIRE_FALSE(heals.Observe(arrived, action, 0.25));
    REQUIRE(heals.Observe(arrived, action, 0.5));
    // What the log tells of it (Discord "+50%/+30% Health Pickup on Shop Doesn't Always Work", 2026-12-29).
    CHECK(heals.ShopHeals() == 1);
    CHECK(heals.ShopFraction() == 0.5);
    REQUIRE(heals.Observe(arrived, std::nullopt, 0.5)); // receipt repeated after closing the shop
    CHECK(heals.ShopHeals() == 1); // counted once
    CHECK_FALSE(heals.Target(1000, 1000)); // held at full health
    CHECK_FALSE(heals.Target(0, 1000)); // a downed player waits until alive
    CHECK(heals.Target(120, 1000) == 620);
    // A map change can give this character a new actor with a different maximum.
    REQUIRE(heals.Target(120, 1200) == 720);
    heals.Applied();
    CHECK(heals.ShopHeals() == 0);
    REQUIRE(heals.Observe(arrived, std::nullopt, 0.5));
    CHECK_FALSE(heals.Pending());
    CHECK(heals.ShopHeals() == 0);
    receipt.receipt = im::Receipt::Refused;
    CHECK_FALSE(im::wire::ValidView(receipt));
    CHECK_FALSE(heals.Observe(receipt, action, 0.5));
}

// Discord "jill battlesuit no animation online" (2026-12-21): the guest's Field Medic (+20 a kill) piled up while she stood at
// full health, and the first hit (196, 1000 -> 804) was put back at once: "online: owner healed 804 -> 1000/1000". A kill's
// heal is now or never; a bought heal still waits for a hurt owner.
TEST_CASE("Kill heals seen at full health are let go, a bought heal still waits", "[online][online_shop_heals]") {
    namespace im = online_intermission;
    im::OwnerHeals heals;
    const std::uint64_t epoch = 7;
    // Fifteen kills at full health, the host's cumulative total heard in each heartbeat (twice: a repeat changes nothing).
    for (std::uint32_t kills = 1; kills <= 15; ++kills) {
        REQUIRE(heals.ObserveCombat(epoch, kills * 20));
        REQUIRE(heals.ObserveCombat(epoch, kills * 20));
        CHECK(heals.KillHp() == 20);
        CHECK(heals.ShopHeals() == 0);
        CHECK_FALSE(heals.Target(1000, 1000));
        CHECK(heals.LetGoCombatAtFull(1000, 1000) == 20);
    }
    CHECK_FALSE(heals.Pending());
    // The hit lands and stays: nothing kept to put it back.
    REQUIRE(heals.ObserveCombat(epoch, 300));
    CHECK_FALSE(heals.Target(804, 1000));
    // A kill while hurt heals at once, its own 20 only.
    REQUIRE(heals.ObserveCombat(epoch, 320));
    CHECK(heals.LetGoCombatAtFull(804, 1000) == 0);
    CHECK(heals.Target(804, 1000) == 824);
    heals.Applied();
    // A downed owner lets nothing go (it waits until alive and hurt, as before).
    REQUIRE(heals.ObserveCombat(epoch, 340));
    CHECK(heals.LetGoCombatAtFull(0, 1000) == 0);
    CHECK(heals.Target(500, 1000) == 520);
    heals.Applied();
    // A bought heal at full health stays; the kills' HP beside it goes.
    im::View receipt;
    receipt.epoch = 42; receipt.revision = 5; receipt.acknowledged = 2;
    receipt.receipt = im::Receipt::Accepted;
    receipt.healFraction = 0.5;
    const im::Action action{42, 4, 2, im::Kind::BuyHeal};
    REQUIRE(heals.Observe(receipt, action, 0.5));
    REQUIRE(heals.ObserveCombat(epoch, 400));
    CHECK(heals.LetGoCombatAtFull(1000, 1000) == 60);
    CHECK(heals.Pending());
    CHECK(heals.ShopHeals() == 1); // the log's "1 bought heal(s) wait: ... at full health"
    CHECK(heals.KillHp() == 0);
    CHECK(heals.Target(300, 1000) == 800);
}

TEST_CASE("Online stage screen reports failure without applying or retrying choice", "[online][online_stage_ui]") {
    Model ui;
    REQUIRE(ui.BeginResults(1, 1, 2, "VICTORY"));
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.ConfirmResultsReady(1, 1, 2));
    REQUIRE(ui.SetOffers(1, 1, 3, Offers(), 3));
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchRewards, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.ResolveReward(1, 1, 3, 0, false));
    CHECK(ui.CurrentPhase() == Phase::Failed);
    CHECK_FALSE(ui.PendingAction());
    CHECK(ui.AtSessionEnd());
    CHECK(ui.Build(nativemenu::ScreenId::MatchResults).items[0].label == "RETURN TO ONLINE CO-OP");
    CHECK(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.PendingAction());
    CHECK(ui.PendingAction()->kind == ActionKind::Leave);
    CHECK(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Denied);
    ui.Reset();
    CHECK(ui.CurrentPhase() == Phase::Hidden);
    CHECK_FALSE(ui.PendingAction());
}

TEST_CASE("Online stage screen discards pending action on disconnect", "[online][online_stage_ui]") {
    Model ui;
    CHECK_FALSE(ui.BeginResults(0, 0, 1, "OK"));
    CHECK_FALSE(ui.BeginResults(1, 16, 1, "OK"));
    CHECK_FALSE(ui.BeginResults(1, 0, 1, ""));
    REQUIRE(ui.BeginResults(1, 0, 1, "CLEAR"));
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Refresh);
    ui.ConnectionLost();
    CHECK(ui.CurrentPhase() == Phase::Failed);
    CHECK_FALSE(ui.PendingAction());
    CHECK_FALSE(ui.ConfirmResultsReady(1, 0, 1));
    CHECK(ui.AtSessionEnd());
    CHECK(ui.Build(nativemenu::ScreenId::MatchResults).items[0].help == "CONNECTION LOST");
}

TEST_CASE("Online intermission preserves a choice through retransmissions and shows receipts", "[online][online_stage_ui]") {
    namespace oi = rmre5::online_intermission;
    Model ui;
    REQUIRE(ui.BeginResults(10, 1, 20, "CLEAR"));
    REQUIRE(ui.EnableIntermission(10, 1));
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.ConfirmResultsReady(10, 1, 20));
    REQUIRE(ui.SetOffers(10, 1, 30, Offers(), 3));
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchRewards, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.ResolveReward(10, 1, 30, 0, true));
    const auto opening = ui.Build(nativemenu::ScreenId::MatchResults);
    CHECK(opening.panel == nativemenu::Panel::Waiting);
    CHECK(opening.items.empty());
    CHECK_FALSE(opening.empty_help.empty());
    CHECK(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Denied);

    oi::View view;
    view.epoch = 10; view.revision = 1; view.phase = oi::Phase::Shop; view.supplies = 125;
    view.count = 3; view.owner = "P2 - Sheva";
    view.rows[0] = {oi::Kind::Purchase, 7, true, "AMMO", "Goes straight into your inventory", "handgun_ammo", 40, 0x0201, 30};
    view.rows[1] = {oi::Kind::Reroll, 0, false, "NEW STOCK", "Replaces your current offers.", "", 100};
    view.rows[2] = {oi::Kind::LeaveShop, 0, true, "LEAVE SHOP", "Continue"};
    CHECK_FALSE(ui.ShowIntermission(10, 0, view));
    REQUIRE(ui.ShowIntermission(10, 1, view));
    auto screen = ui.Build(nativemenu::ScreenId::MatchResults);
    CHECK(screen.header == "SHOP   SHARED");
    CHECK(screen.money == 125);  // beside the title, with its sign (2026-11-29)
    // The Refine shop answers (2026-12-25): solo's shelves, the squares then the bar's buttons; no grid of tiles.
    CHECK(screen.grid == 0);
    REQUIRE(screen.runShop);
    REQUIRE(screen.runShop->squares.size() == 1);
    CHECK(screen.runShop->squares[0].kind == "AMMO");
    CHECK(screen.runShop->leave == 2);  // RESTOCK, ORGANIZE, LEAVE SHOP
    CHECK(screen.owner == view.owner);
    CHECK(screen.panel == nativemenu::Panel::Shop);
    CHECK(screen.items[0].icon == "ammo");
    CHECK(screen.items[0].key == "offer/item/handgun_ammo");
    CHECK(screen.items[0].detail == std::string(rm::kNairaSign) + "40");
    CHECK(screen.items[0].price == 40);
    CHECK(screen.items[0].category == "SUPPLIES");
    CHECK(screen.items[1].button == "X");  // RESTOCK
    CHECK(screen.items[1].label == "RESTOCK");
    CHECK(screen.items[2].button == "Y");  // ORGANIZE
    REQUIRE(screen.items.size() == 4);
    CHECK(screen.items[2].label == "ORGANIZE");
    CHECK(screen.items.back().label == "LEAVE SHOP");
    SECTION("an unseen stock revision cannot take the click meant for the previous item") {
        ++view.revision;
        view.rows[0].choice = 8;
        REQUIRE(ui.ShowIntermission(10, 1, view));
        CHECK(ui.Decide(nativemenu::ScreenId::MatchShop, 0).outcome == nativemenu::Outcome::Refresh);
        CHECK_FALSE(ui.PendingIntermissionAction());
        ui.Build(nativemenu::ScreenId::MatchShop);
        REQUIRE(ui.Decide(nativemenu::ScreenId::MatchShop, 0).outcome == nativemenu::Outcome::Refresh);
        REQUIRE(ui.PendingIntermissionAction());
        CHECK(ui.PendingIntermissionAction()->choice == 8);
        return;
    }
    SECTION("a picked item sells through the host: one sale with the grid as seen, over at the host's receipt") {
        // M11b B5 (2026-11-29): selling in the online shop's ORGANIZE.
        namespace im = rmre5::online_intermission;
        const auto id = nativemenu::ScreenId::MatchResults;
        REQUIRE(ui.Decide(id, 2).outcome == nativemenu::Outcome::Refresh);  // ORGANIZE
        rmre5::online_inventory::Inventory grid{};
        grid[0] = {0x0102, 4, 0, 0, true};
        grid[3] = {0x0201, 30, 0, 0, false};
        std::array<std::string, rmre5::online_inventory::kCells> names{};
        names[0] = "M92F"; names[3] = "Handgun Ammo";
        rmre5::online_stage_ui::OrganizerCellInfo info;
        info.prices[0] = 500;
        info.atLeast[0] = true;
        info.prices[3] = 60;
        info.combos[3] = 1u << 0;  // the rounds load the gun
        REQUIRE(ui.UpdateOrganizer(grid, names, false, false, {}, info));
        ui.Build(id);
        REQUIRE(ui.Decide(id, 3).outcome == nativemenu::Outcome::Refresh);  // the rounds picked
        auto inventory = ui.Build(id);
        REQUIRE(inventory.items.size() == 11);  // nine cells, SELL, BACK
        CHECK(inventory.items[9].label == "SELL   Handgun Ammo");
        CHECK(inventory.items[9].detail == std::string(rm::kNairaSign) + "60");
        CHECK(inventory.items.back().label == "BACK TO SHOP");
        // The gun: worth at least its Common price (the host pays its rarity's).
        REQUIRE(ui.Decide(id, 3).outcome == nativemenu::Outcome::Refresh);  // put back
        ui.Build(id);
        REQUIRE(ui.Decide(id, 0).outcome == nativemenu::Outcome::Refresh);
        inventory = ui.Build(id);
        CHECK(inventory.items[9].detail == std::string(rm::kNairaSign) + "500+");
        REQUIRE(ui.Decide(id, 0).outcome == nativemenu::Outcome::Refresh);  // put back
        ui.Build(id);
        REQUIRE(ui.Decide(id, 3).outcome == nativemenu::Outcome::Refresh);
        ui.Build(id);
        REQUIRE(ui.Decide(id, 9).outcome == nativemenu::Outcome::Refresh);  // SELL
        const auto sale = ui.PendingIntermissionAction();
        REQUIRE(sale);
        CHECK(sale->kind == im::Kind::Sell);
        CHECK(sale->choice == 3);
        CHECK(sale->inventoryRevision == sale->request);
        CHECK(sale->buyerGrid == grid);
        CHECK(im::wire::ValidAction(*sale));
        CHECK(ui.Build(id).header == "SELLING ITEM");
        CHECK(ui.Decide(id, 0).outcome == nativemenu::Outcome::Denied);  // nothing else while it waits
        // The host accepts: the sale is over and the organizer free again.
        auto paid = view;
        ++paid.revision;
        paid.acknowledged = sale->request;
        paid.receipt = im::Receipt::Accepted;
        paid.supplies = view.supplies + 60;
        REQUIRE(ui.ShowIntermission(10, 1, paid));
        CHECK_FALSE(ui.PendingIntermissionAction());
        CHECK(ui.Build(id).header == "ORGANIZE INVENTORY");
        return;
    }
    SECTION("the owner can inspect and rearrange their grid without sending a shop purchase") {
        const auto id = nativemenu::ScreenId::MatchResults;
        REQUIRE(ui.Decide(id, 2).outcome == nativemenu::Outcome::Refresh);
        rmre5::online_inventory::Inventory grid{};
        grid[0] = {0x0102, 4, 0, 0, true};
        grid[3] = {0x0201, 30, 0, 0, false};
        std::array<std::string, rmre5::online_inventory::kCells> names{};
        names[0] = "M92F"; names[3] = "Handgun Ammo";
        REQUIRE(ui.UpdateOrganizer(grid, names, false, false));
        auto inventory = ui.Build(id);
        CHECK(inventory.panel == nativemenu::Panel::Inventory);
        CHECK(inventory.owner == view.owner);
        CHECK(inventory.grid == 9);
        REQUIRE(inventory.items.size() == 10);
        CHECK(inventory.items[0].detail == "EQUIPPED  x4");
        CHECK(inventory.items[3].detail == "x30");
        CHECK(inventory.items[1].locked);
        REQUIRE(ui.Decide(id, 3).outcome == nativemenu::Outcome::Refresh);
        CHECK_FALSE(ui.Build(id).items[1].locked);
        CHECK(ui.Build(id).items[3].detail.find("SELECTED") != std::string::npos);
        REQUIRE(ui.Decide(id, 0).outcome == nativemenu::Outcome::Refresh);
        std::optional<GridMove> move;
        REQUIRE(ui.ReadOrganizerRequest(move));
        REQUIRE(move);
        CHECK(move->before == grid);
        CHECK(move->from == 3);
        CHECK(move->to == 0);
        inventory = ui.Build(id);
        CHECK(inventory.grid == 9);
        CHECK(inventory.items[3].key == "cell:3");
        CHECK(inventory.items[3].locked);
        CHECK_FALSE(ui.PendingIntermissionAction());
        std::swap(grid[0], grid[3]);
        std::swap(names[0], names[3]);
        REQUIRE(ui.UpdateOrganizer(grid, names, true, false));
        CHECK(ui.Build(id).items.front().label.find("Handgun Ammo") != std::string::npos);
        CHECK(ui.Build(id).items.front().help == "Select an item to move, combine or sell.");
        REQUIRE(ui.Decide(id, 0).outcome == nativemenu::Outcome::Refresh);
        grid[0].count--;
        REQUIRE(ui.UpdateOrganizer(grid, names, false, false));
        CHECK(ui.Build(id).header == "ORGANIZE INVENTORY");
        CHECK(ui.Build(id).items.front().help == "Your inventory changed. Select the item again.");
        CHECK(ui.Decide(id, -1).outcome == nativemenu::Outcome::Refresh);
        CHECK(ui.Build(id).header == "SHOP   125 NAIRA, SHARED");
        return;
    }
    CHECK(screen.items[0].label == "AMMO x30");
    CHECK(ui.Decide(nativemenu::ScreenId::MatchResults, 1).outcome == nativemenu::Outcome::Denied);
    CHECK(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.PendingIntermissionAction());
    auto confirming = ui.Build(nativemenu::ScreenId::MatchShop);
    CHECK(confirming.items[0].key == screen.items[0].key);
    CHECK(confirming.items[0].detail == "CONFIRMING");
    CHECK(confirming.items[0].locked);
    CHECK(confirming.items.size() == screen.items.size());
    const auto first = *ui.PendingIntermissionAction();
    CHECK(first.epoch == 10);
    CHECK(first.viewRevision == 1);
    CHECK(first.request == 1);
    CHECK(first.kind == oi::Kind::Purchase);
    CHECK(first.choice == 7);
    CHECK(first.inventoryRevision == 0);
    SECTION("an unreadable owner grid only declines that attempt") {
        CHECK_FALSE(ui.DeclineUnsentPurchase(2));
        REQUIRE(ui.DeclineUnsentPurchase(1));
        REQUIRE_FALSE(ui.PendingIntermissionAction());
        const auto declined = ui.Build(nativemenu::ScreenId::MatchShop);
        CHECK(declined.items[0].help.find("inventory could not be read") != std::string::npos);
        REQUIRE(ui.Decide(nativemenu::ScreenId::MatchShop, 0).outcome == nativemenu::Outcome::Refresh);
        REQUIRE(ui.PendingIntermissionAction()->request == 2);
        REQUIRE(ui.DeclineUnsentPurchase(2, true));
        CHECK(ui.Build(nativemenu::ScreenId::MatchShop).items[0].help.find("does not fit") != std::string::npos);
        REQUIRE(ui.Decide(nativemenu::ScreenId::MatchShop, 3).outcome == nativemenu::Outcome::Refresh);
        REQUIRE(ui.PendingIntermissionAction()->kind == oi::Kind::LeaveShop);
        return;
    }
    CHECK(ui.ShowIntermission(10, 1, view));
    CHECK(ui.PendingIntermissionAction() == first);
    CHECK(ui.Decide(nativemenu::ScreenId::MatchResults, 2).outcome == nativemenu::Outcome::Denied);
    auto conflict = view; conflict.supplies = 10;
    CHECK_FALSE(ui.ShowIntermission(10, 1, conflict));
    auto unrelated = view; unrelated.revision = 2; unrelated.status = "Other player is shopping";
    REQUIRE(ui.ShowIntermission(10, 1, unrelated));
    CHECK(ui.PendingIntermissionAction() == first);
    CHECK_FALSE(ui.ShowIntermission(10, 1, view));
    auto refusal = unrelated; refusal.revision = 3; refusal.acknowledged = 1; refusal.receipt = oi::Receipt::Refused;
    refusal.status = "The item could not fit in your current inventory.";
    REQUIRE(ui.ShowIntermission(10, 1, refusal));
    CHECK_FALSE(ui.PendingIntermissionAction());
    screen = ui.Build(nativemenu::ScreenId::MatchResults);
    CHECK(screen.items[0].help == refusal.status);
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchResults, 3).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.PendingIntermissionAction());
    CHECK(ui.PendingIntermissionAction()->request == 2);
    CHECK(ui.PendingIntermissionAction()->viewRevision == 3);
    auto route = refusal; route.revision = 4; route.acknowledged = 2; route.receipt = oi::Receipt::Accepted;
    route.phase = oi::Phase::Route; route.count = 1; route.rows = {};
    route.rows[0] = {oi::Kind::VoteRoute, 3, true, "ANCIENT RUINS", "Choose this arena"};
    REQUIRE(ui.ShowIntermission(10, 1, route));
    CHECK_FALSE(ui.PendingIntermissionAction());
    screen = ui.Build(nativemenu::ScreenId::MatchResults);
    CHECK(screen.header == intermission::ArenaVote(true, view.owner).header);
    CHECK(screen.panel == nativemenu::Panel::Route);
    CHECK(screen.items[0].label == "ANCIENT RUINS");
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Refresh);
    CHECK(ui.PendingIntermissionAction()->kind == oi::Kind::VoteRoute);
    auto chosen = route; chosen.revision = 5; chosen.acknowledged = 3; chosen.phase = oi::Phase::Chosen;
    chosen.count = 0; chosen.rows = {}; chosen.status = "ANCIENT RUINS";
    REQUIRE(ui.ShowIntermission(10, 1, chosen));
    CHECK_FALSE(ui.PendingIntermissionAction());
    screen = ui.Build(nativemenu::ScreenId::MatchResults);
    CHECK(screen.header == "NEXT ARENA SELECTED");
    CHECK(screen.items[0].help == "ANCIENT RUINS");
    CHECK(screen.items[0].label == "STARTING NEXT ARENA");
    CHECK(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Denied);
    CHECK_FALSE(ui.PendingAction());
    auto finished = chosen;
    finished.phase = oi::Phase::Finished;
    ++finished.revision;
    REQUIRE(ui.ShowIntermission(10, 1, finished));
    CHECK(ui.Build(nativemenu::ScreenId::MatchResults).header == "RUN COMPLETE");
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.PendingAction());
    CHECK(ui.PendingAction()->kind == ActionKind::Leave);
    CHECK(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Denied);
}

// AGAIN TOGETHER (the Online view workshop's q-again, 2026-12-24): Y beside RETURN at a run's end (not a day's run), the same
// return either way, the choice kept for the game to say in the Steam lobby.
TEST_CASE("A run's end offers AGAIN TOGETHER on Y, the same return with the choice kept", "[online][online_stage_ui][online_view]") {
    namespace oi = rmre5::online_intermission;
    const auto finishedModel = [](Model& ui, bool offered) {
        REQUIRE(ui.BeginResults(10, 1, 20, "CLEAR"));
        REQUIRE(ui.EnableIntermission(10, 1));
        REQUIRE(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Refresh);
        REQUIRE(ui.ConfirmResultsReady(10, 1, 20));
        REQUIRE(ui.SetOffers(10, 1, 30, Offers(), 3));
        REQUIRE(ui.Decide(nativemenu::ScreenId::MatchRewards, 0).outcome == nativemenu::Outcome::Refresh);
        REQUIRE(ui.ResolveReward(10, 1, 30, 0, true));
        ui.SetAgainOffered(offered);
        oi::View view;
        view.epoch = 10; view.revision = 1; view.phase = oi::Phase::Finished; view.owner = "P1 - Chris"; view.status = "Run over";
        REQUIRE(ui.ShowIntermission(10, 1, view));
    };
    SECTION("offered: RETURN on A, AGAIN TOGETHER on Y") {
        Model ui;
        finishedModel(ui, true);
        const auto screen = ui.Build(nativemenu::ScreenId::MatchResults);
        REQUIRE(screen.items.size() == 2);
        CHECK(screen.items[0].label == "RETURN TO ONLINE CO-OP");
        CHECK(screen.items[1].label == "AGAIN TOGETHER");
        CHECK(screen.items[1].button == "Y");
        CHECK(screen.items[1].key == "online/again");
        REQUIRE(ui.Decide(nativemenu::ScreenId::MatchResults, 1).outcome == nativemenu::Outcome::Refresh);
        REQUIRE(ui.PendingAction());
        CHECK(ui.PendingAction()->kind == ActionKind::Leave);  // the same return
        CHECK(ui.AgainChosen());
        CHECK(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Denied);  // one choice
        CHECK(ui.AgainChosen());
        ui.Reset();
        CHECK_FALSE(ui.AgainChosen());
    }
    SECTION("RETURN is not AGAIN TOGETHER") {
        Model ui;
        finishedModel(ui, true);
        REQUIRE(ui.Build(nativemenu::ScreenId::MatchResults).items.size() == 2);  // drawn as the player sees it
        REQUIRE(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Refresh);
        REQUIRE(ui.PendingAction());
        CHECK(ui.PendingAction()->kind == ActionKind::Leave);
        CHECK_FALSE(ui.AgainChosen());
    }
    SECTION("not offered (a day's run): RETURN alone") {
        Model ui;
        finishedModel(ui, false);
        const auto screen = ui.Build(nativemenu::ScreenId::MatchResults);
        REQUIRE(screen.items.size() == 1);
        CHECK(screen.items[0].label == "RETURN TO ONLINE CO-OP");
        CHECK(ui.Decide(nativemenu::ScreenId::MatchResults, 1).outcome == nativemenu::Outcome::Denied);
        CHECK_FALSE(ui.PendingAction());
    }
}

// The online vote as a map (2026-11-29, the user: "online map selection is the old one"): the road so far with its
// letters, where the players are, the choices with their pictures.
TEST_CASE("The online vote's map shows the partner's pick in the partner's colour", "[intermission][online_vote]") {
    using Model = rmre5::online_stage_ui::Model;
    namespace oi = rmre5::online_intermission;
    std::vector<Model::Played> road(1);
    road[0].stage = 0;
    oi::View view;
    view.phase = oi::Phase::Route;
    view.count = 2;
    view.rows[0] = {oi::Kind::VoteRoute, 0, true, "Ship Deck", "Choose this arena"};
    view.rows[1] = {oi::Kind::VoteRoute, 1, true, "Prison", "Choose this arena"};
    const auto mapFor = [&](const std::string& owner, int partner) {
        view.owner = owner;
        view.partnerVote = partner;
        nativemenu::Screen screen = intermission::ArenaVote(true, owner);
        for (std::size_t i = 0; i < 2; ++i) screen.items.push_back(intermission::ArenaOption(view.rows[i].title, view.rows[i].detail, static_cast<int>(i)));
        Model::AddRoadMap(screen, view, road);
        return screen.map;
    };
    const auto none = mapFor("P1 - Chris", -1);
    CHECK(none.votes[0] == -1);
    CHECK(none.votes[1] == -1);
    const auto onHost = mapFor("P1 - Chris", 1);  // the guest (P2) voted Prison
    CHECK(onHost.votes[0] == -1);
    CHECK(onHost.votes[1] == 1);
    const auto onGuest = mapFor("P2 - Sheva", 0);  // the host (P1) voted Ship Deck
    CHECK(onGuest.votes[0] == 0);
    CHECK(onGuest.votes[1] == -1);
    const auto outOfRange = mapFor("P1 - Chris", 5);  // no such row: nothing marked
    CHECK(outOfRange.votes[1] == -1);
}

TEST_CASE("The partner's vote rides in the view while the route is voted on or chosen", "[online][online_vote]") {
    namespace oi = rmre5::online_intermission;
    oi::View view;
    view.epoch = 10;
    view.revision = 3;
    view.phase = oi::Phase::Route;
    view.count = 2;
    view.rows[0] = {oi::Kind::VoteRoute, 0, true, "Ship Deck", "Choose this arena"};
    view.rows[1] = {oi::Kind::VoteRoute, 1, true, "Prison", "Choose this arena"};
    view.partnerVote = 1;
    REQUIRE(oi::wire::ValidView(view));
    oi::wire::Body body{};
    REQUIRE(oi::wire::EncodeBody(view, body));
    CHECK(body[3] == 20);  // 20: a stop's loan (2026-12-28); 19: the Nightmare traits (2026-12-23); 18: the next arena's new enemies (2026-12-23); 17: the run map's way back to the shop (2026-12-22); format 14: the run end's seats (2026-12-21, L); 13: the run map and the run's end (2026-12-21); 12 the rows' tiers and guns (2026-12-20); 11 a "?" stop's block (2026-12-09; 10 the maps as wire codes)
    CHECK(body[oi::wire::kPartnerVoteOffset] == 2);
    oi::View back;
    REQUIRE(oi::wire::DecodeBody(body, view.epoch, view.revision, back));
    CHECK(back == view);
    // Formats 7, 8 and 9 (without it, without the voted maps, the maps' keys themselves) are refused, not misread.
    auto old = body;
    old[3] = 9;
    CHECK_FALSE(oi::wire::DecodeBody(old, view.epoch, view.revision, back));
    old[3] = 8;
    CHECK_FALSE(oi::wire::DecodeBody(old, view.epoch, view.revision, back));
    old[3] = 7;
    CHECK_FALSE(oi::wire::DecodeBody(old, view.epoch, view.revision, back));
    // The settled view: each seat's voted map, then the destination; voted maps are for that view only.
    oi::View settled;
    settled.epoch = 10;
    settled.revision = 4;
    settled.phase = oi::Phase::Chosen;
    settled.destination = 7;
    settled.partnerVote = 1;
    settled.voteStages = {6, 7};
    REQUIRE(oi::wire::ValidView(settled));
    REQUIRE(oi::wire::EncodeBody(settled, body));
    CHECK(body[oi::wire::kVoteStagesOffset] == 7);
    CHECK(body[oi::wire::kVoteStagesOffset + 1] == 8);
    REQUIRE(oi::wire::DecodeBody(body, settled.epoch, settled.revision, back));
    CHECK(back == settled);
    CHECK(back.voteStages[0] == 6);
    CHECK(back.voteStages[1] == 7);
    auto voting = view;
    voting.voteStages = {6, 7};
    CHECK_FALSE(oi::wire::ValidView(voting));
    auto unknown = settled;
    unknown.voteStages[0] = 430;  // a Mercenaries stage number, not a map key
    CHECK_FALSE(oi::wire::ValidView(unknown));
    unknown.voteStages[0] = 8;  // row 8: no Duo stage (Village's row 2 is one since 2026-12-22)
    CHECK_FALSE(oi::wire::ValidView(unknown));
    auto campaign = settled;  // a campaign area (2026-12-06): its stage number
    campaign.voteStages[0] = 200;
    CHECK(oi::wire::ValidView(campaign));
    // Only while voting or chosen; never past the byte's range.
    auto shop = view;
    shop.phase = oi::Phase::Shop;
    shop.count = 0;
    shop.rows = {};
    CHECK_FALSE(oi::wire::ValidView(shop));
    shop.partnerVote = -1;
    CHECK(oi::wire::ValidView(shop));
    auto wild = view;
    wild.partnerVote = -2;
    CHECK_FALSE(oi::wire::ValidView(wild));
}

// The loading card's draw (the user's pick C "Slant Split", 2026-11-30): the divider starts in the middle, swings to either
// side, and sweeps past the loser's edge; the winner then fills the card and the stamp pops in.
TEST_CASE("The vote draw swings the divider and sweeps it over the loser's side", "[intermission][online_vote]") {
    namespace vd = rmre5::votedraw;
    bool done = true;
    CHECK(vd::Divider(0.0f, true, done) == Catch::Approx(0.5f));
    CHECK_FALSE(done);
    CHECK(vd::Divider(vd::kHold * 0.5f, false, done) == Catch::Approx(0.5f));
    // Each swing ends on its own side of the middle, in turn, each nearer to it.
    float at = vd::kHold;
    float last = 0.5f;
    int sides = 0;
    for (const auto& s : vd::kSwings) {
        at += s.seconds;
        const float x = vd::Divider(at - 0.0001f, true, done);
        CHECK_FALSE(done);
        CHECK(x == Catch::Approx(s.x).margin(0.01f));
        if ((x - 0.5f) * (last - 0.5f) < 0.0f) ++sides;
        last = x;
    }
    CHECK(sides >= 5);
    CHECK(std::fabs(vd::kSwings[sizeof(vd::kSwings) / sizeof(vd::kSwings[0]) - 1].x - 0.5f) < std::fabs(vd::kSwings[0].x - 0.5f));
    // The sweep: past the left edge when P2's map won (it covers the card), past the right when P1's did.
    CHECK(vd::Divider(vd::Length() - 0.001f, true, done) < 0.05f);
    CHECK_FALSE(done);
    CHECK(vd::Divider(vd::Length() + 0.01f, true, done) == Catch::Approx(-vd::kPastEdge));
    CHECK(done);
    CHECK(vd::Divider(vd::Length() + 5.0f, false, done) == Catch::Approx(1.0f + vd::kPastEdge));
    CHECK(done);
    CHECK(vd::Length() < 3.5f);  // over while the next map loads
    // The stamp: big at first, its own size once popped.
    CHECK(vd::StampScale(0.0f) == Catch::Approx(1.4f));
    CHECK(vd::StampScale(vd::kStampPop) == Catch::Approx(1.0f));
    CHECK(vd::StampScale(10.0f) == Catch::Approx(1.0f));
}

TEST_CASE("The online vote shows the road so far and the choices as a map", "[intermission][couch]") {
    using Model = rmre5::online_stage_ui::Model;
    using State = nativemenu::MapNode::State;
    namespace oi = rmre5::online_intermission;
    Model model;
    model.SetArenaContext(nullptr, "P1", 1, "Public Assembly", 0);
    model.SetArenaContext(nullptr, "P1", 2, "The Mines", 1);
    auto road = model.Road();
    REQUIRE(road.size() == 2);
    CHECK(road[0].stage == 0);
    CHECK(road[1].stage == 1);
    road[0].rating = "A";
    oi::View view;
    view.phase = oi::Phase::Route;
    view.count = 2;
    view.rows[0] = {oi::Kind::VoteRoute, 0, true, "Ship Deck", "Choose this arena"};
    view.rows[1] = {oi::Kind::VoteRoute, 1, true, "Prison", "Choose this arena"};
    nativemenu::Screen screen = intermission::ArenaVote(true, "P1");
    for (std::size_t i = 0; i < 2; ++i) screen.items.push_back(intermission::ArenaOption(view.rows[i].title, view.rows[i].detail, static_cast<int>(i)));
    Model::AddRoadMap(screen, view, road);
    REQUIRE(screen.map.layers.size() == 3);
    CHECK(screen.map.layers[0][0].state == State::Done);
    CHECK(screen.map.layers[0][0].rating == "A");
    CHECK(screen.map.layers[1][0].state == State::Here);
    CHECK(screen.map.layers[1][0].name == "The Mines");
    CHECK(screen.map.layers[1][0].next == std::vector<int>{0, 1});
    REQUIRE(screen.map.layers[2].size() == 2);
    CHECK(screen.map.layers[2][0].state == State::Choice);
    CHECK(screen.map.layers[2][0].item == 0);
    CHECK(screen.map.layers[2][0].stage == 6);
    CHECK(screen.map.layers[2][1].stage == 7);
    CHECK(screen.items[1].stage == 7);  // the row's picture too
    // A new online run starts a new road.
    model.SetArenaContext(nullptr, "P1", 1, "Prison", 7);
    REQUIRE(model.Road().size() == 1);
    CHECK(model.Road()[0].stage == 7);
}

// M11b C3 (2026-12-06): Browse Hosts' rows carry what each host's Steam lobby published; Quick Join picks by ping.
TEST_CASE("A host row takes the listing of its own name", "[online][online_lobby]") {
    using namespace online_lobby;
    const std::vector<Listing> listed{{"SUPER HOT", 0, "hunk/hunk_death", 23}, {"roboDECK", 2, "leon/leon_dsc", 140}};
    CHECK(ListingForRow("SUPER HOT", 2, listed) == 0);
    CHECK(ListingForRow("roboDECK", 2, listed) == 1);
    CHECK(ListingForRow("someone else", 2, listed) == -1);
    // One row and one listing go together whatever their names (a name RE5 shortened).
    CHECK(ListingForRow("SUPER H", 1, {listed[0]}) == 0);
    CHECK(ListingForRow("SUPER H", 2, {listed[0]}) == -1);
    // Two hosts of one name: their listing only when both say the same.
    CHECK(ListingForRow("Twin", 2, {{"Twin", 1, "chris/chris_bsaa", 30}, {"Twin", 1, "chris/chris_bsaa", 30}}) == 0);
    CHECK(ListingForRow("Twin", 2, {{"Twin", 1, "chris/chris_bsaa", 30}, {"Twin", 3, "sheva/sheva_bsaa", 90}}) == -1);
    CHECK(ListingForRow("x", 0, {}) == -1);
}

TEST_CASE("Quick Join picks the host with the lowest ping, waiting while pings are still measured", "[online][online_lobby]") {
    using namespace online_lobby;
    std::array<Row, kMaxRows> rows{};
    rows[0].ping = 120;
    rows[1].ping = 35;
    rows[2].ping = 35;
    CHECK(QuickJoinRow(rows, 3, false) == 1);  // the first of equals
    CHECK(QuickJoinRow(rows, 3, true) == 1);   // all known: no wait
    rows[2].ping = -1;
    CHECK(QuickJoinRow(rows, 3, true) == -1);  // one still unknown while measuring
    CHECK(QuickJoinRow(rows, 3, false) == 1);  // measuring over: the lowest known
    for (auto& row : rows) row.ping = -1;
    CHECK(QuickJoinRow(rows, 3, true) == -1);
    CHECK(QuickJoinRow(rows, 3, false) == 0);  // nothing known: the first row, as before
    CHECK(QuickJoinRow(rows, 0, false) == -1);
}

TEST_CASE("Browse Hosts shows each host's character, arena and ping", "[online][online_lobby]") {
    using namespace online_lobby;
    Browser browser;
    browser.state = State::Browsing;
    browser.count = 2;
    browser.rows[0].name = {'S', 'U', 'P', 'E', 'R', ' ', 'H', 'O', 'T'};
    browser.rows[0].stage = 0;
    browser.rows[0].ping = 23;
    browser.rows[0].arenas = 4;
    browser.rows[0].ascension = 2;
    browser.rows[0].savedArena = 3;
    browser.rows[1].name = {'D', 'e', 'c', 'k'};
    browser.rows[1].capacity = 2;
    browser.rows[1].members = 1;
    HostLooks looks;
    looks.rows[0].character = "HUNK";
    looks.rows[0].skin = "Mr. Death";
    looks.rows[0].portrait = 115;
    looks.rows[0].perks.push_back({"Pocket Grenades", "grenade", "RARE", 0xFF3A7BD5});
    looks.rows[0].missing = "HUNK (Mr. Death) needs its mod on this PC";
    const auto screen = LobbyScreen(autopilot::OnlineEntryPhase::Connecting, 2, false, 0, -1, browser,
                                    online_sessions::InviteStatus::Waiting, -1, nullptr, &looks);
    REQUIRE(screen.browse);
    REQUIRE(screen.items.size() == 2);
    REQUIRE(screen.browse->hosts.size() == 2);
    CHECK(screen.owner == "2 HOSTS   BEST PING FIRST");
    CHECK(screen.items[0].label == "SUPER HOT");
    CHECK(screen.items[0].key == "host/0");
    CHECK(screen.items[0].detail == "23 ms");
    CHECK(screen.items[0].stage == 0);
    CHECK(screen.items[0].portrait == 115);
    CHECK_FALSE(screen.items[0].locked);
    const auto& h = screen.browse->hosts[0];
    CHECK(h.character == "HUNK");
    CHECK(h.skin == "Mr. Death");
    CHECK(h.arena == online_maps::Name(0));
    CHECK(h.run == "SHORT   4 ARENAS");
    CHECK(h.ascension == 2);
    CHECK(h.savedArena == 3);
    CHECK(h.ping == 23);
    CHECK(h.missing == "HUNK (Mr. Death) needs its mod on this PC");
    REQUIRE(h.perks.size() == 1);
    CHECK(h.perks[0].name == "Pocket Grenades");
    // A host whose lobby published nothing: its name, no ping, last.
    CHECK(screen.items[1].key == "host/1");
    CHECK(screen.browse->hosts[1].name == "Deck");
    CHECK(screen.browse->hosts[1].ping == -1);
    CHECK(screen.browse->hosts[1].run.empty());
}

// Browse Hosts as the workshop drew it (the user's answers, 2026-12-10): B4 best connection first, B5 other versions greyed.
TEST_CASE("Browse Hosts lists the best connection first and other versions last, greyed", "[online][online_lobby]") {
    using namespace online_lobby;
    Browser browser;
    browser.state = State::Browsing;
    browser.count = 4;
    for (int i = 0; i < 4; ++i) browser.rows[static_cast<std::size_t>(i)].name = {static_cast<char>('A' + i)};
    browser.rows[0].ping = 120;
    browser.rows[1].ping = 35;
    browser.rows[2].ping = -1;  // not measured yet
    browser.rows[3].ping = 10;  // the best ping, but another version
    browser.rows[3].fit = Fit::OtherVersion;
    browser.rows[3].version = "0.3.7d";
    const auto order = DisplayOrder(browser.rows, browser.count);
    CHECK(order == std::vector<int>{1, 0, 2, 3});
    CHECK(DisplayPosition(order, 2) == 2);
    CHECK(DisplayPosition(order, 9) == 0);
    // Equal pings keep RE5's order.
    std::array<Row, kMaxRows> same{};
    same[0].ping = same[1].ping = 40;
    CHECK(DisplayOrder(same, 2) == std::vector<int>{0, 1});
    const auto screen = LobbyScreen(autopilot::OnlineEntryPhase::Connecting, 2, false, 0, -1, browser);
    REQUIRE(screen.items.size() == 4);
    CHECK(screen.items[0].key == "host/1");
    CHECK(screen.items[1].key == "host/0");
    CHECK(screen.items[2].key == "host/2");
    CHECK(screen.items[3].key == "host/3");
    CHECK(screen.items[3].locked);
    CHECK(screen.browse->hosts[3].blocked == "VERSION 0.3.7d   CAN'T JOIN");
    CHECK(screen.browse->hosts[0].blocked.empty());
    // RE5's list steps in its own order; the cursor goes the same way through the order shown, wrapping like it.
    CHECK(StepInOrder(order, 1, 2) == 0);  // down from the first shown: the second shown
    CHECK(StepInOrder(order, 1, 0) == 3);  // up from the first shown: the last shown
    CHECK(StepInOrder(order, 3, 0) == 1);  // down from the last shown: the first shown
    CHECK(StepInOrder(order, 2, 2) == 2);  // no step
    CHECK(StepInOrder({1, 0}, 1, 0) == 0);
    CHECK(StepInOrder({1, 0}, 0, 1) == 1);
    // Quick Join never picks a greyed host; with only greyed hosts it picks none.
    CHECK(QuickJoinRow(browser.rows, browser.count, false) == 1);
    std::array<Row, kMaxRows> greyed{};
    greyed[0].fit = Fit::OtherFiles;
    greyed[0].ping = 5;
    CHECK(QuickJoinRow(greyed, 1, false) == -1);
    greyed[1].ping = -1;
    CHECK(QuickJoinRow(greyed, 2, false) == 1);  // a joinable host with no ping, once the measuring is over
}

TEST_CASE("A listed host's build value says whether it can be joined", "[online][online_lobby]") {
    using namespace online_lobby;
    const online::Identity mine{"0.3.8", "0.3.8", std::string(64, 'A'), ""};
    const online::Identity older{"0.3.7d", "0.3.7d", std::string(64, 'B'), ""};
    const online::Identity files{"0.3.8", "0.3.8", std::string(64, 'C'), ""};
    const auto tag = netprobe::wire::LobbyCompatibilityTag(mine);
    REQUIRE_FALSE(tag.empty());
    CHECK(TagVersion(tag) == "0.3.8");
    CHECK(TagVersion(netprobe::wire::LobbyCompatibilityTag(older)) == "0.3.7d");
    CHECK(TagVersion("").empty());
    CHECK(TagVersion("zz-1").empty());
    CHECK(TagVersion("302-").empty());  // an odd count of digits
    CHECK(FitOf(tag, tag) == Fit::Joinable);
    CHECK(FitOf(netprobe::wire::LobbyCompatibilityTag(older), tag) == Fit::OtherVersion);
    CHECK(FitOf(netprobe::wire::LobbyCompatibilityTag(files), tag) == Fit::OtherFiles);
    CHECK(FitOf("", tag) == Fit::Joinable);  // published none: the lobby's own check stands
    // A rejoin's search asks for its run's own value: the run's lobby is the one to join, a plain one of the same build is not.
    const auto rejoin = online_rejoin::RejoinTag(tag, 0x1234);
    CHECK(FitOf(rejoin, rejoin) == Fit::Joinable);
    CHECK(FitOf(tag, rejoin) == Fit::OtherFiles);
    CHECK(FitLabel(Fit::OtherVersion, "0.3.7d") == "VERSION 0.3.7d   CAN'T JOIN");
    CHECK(FitLabel(Fit::OtherVersion, "") == "OTHER VERSION   CAN'T JOIN");
    CHECK(FitLabel(Fit::OtherFiles, "") == "OTHER FILES   CAN'T JOIN");
    CHECK(FitLabel(Fit::Joinable, "x").empty());
    // The logs' 8 digits of the files' hash (a greyed host's line beside this PC's).
    CHECK(TagFiles(tag) == "AAAAAAAA");
    CHECK(TagFiles(netprobe::wire::LobbyCompatibilityTag(files)) == "CCCCCCCC");
    CHECK(TagFiles(rejoin) == "AAAAAAAA");
    CHECK(TagFiles("").empty());
    CHECK(TagFiles("30-31-ABC").empty());  // too short to be a hash
}

TEST_CASE("Browse Hosts' ping bars and run lengths", "[online][online_lobby]") {
    using namespace online_lobby;
    CHECK(PingBars(-1) == 0);
    CHECK(PingBars(0) == 4);
    CHECK(PingBars(79) == 4);
    CHECK(PingBars(80) == 3);
    CHECK(PingBars(149) == 3);
    CHECK(PingBars(150) == 2);
    CHECK(PingBars(249) == 2);
    CHECK(PingBars(250) == 1);
    CHECK(RunLabel(-1).empty());
    CHECK(RunLabel(0) == "ENDLESS");
    CHECK(RunLabel(4) == "SHORT   4 ARENAS");
    CHECK(RunLabel(8) == "8 ARENAS");
}

TEST_CASE("The lobby shows a Steam name the menus can draw, else the seat's", "[online][online_lobby]") {
    using online_lobby::ShowableName;
    CHECK(ShowableName("SUPER HOT", "HOST") == "SUPER HOT");
    CHECK(ShowableName("  Grindin  ", "PARTNER") == "Grindin");
    CHECK(ShowableName("J\xC3\xB6hn", "HOST") == "J\xC3\xB6hn");        // Latin-1 letters are in the fonts
    CHECK(ShowableName("\xE5\x90\x8D\xE5\x89\x8D", "HOST") == "HOST");  // CJK is not
    CHECK(ShowableName("a\x01" "b", "HOST") == "HOST");                 // a control character
    CHECK(ShowableName("\xC2\x85", "HOST") == "HOST");                  // a C1 control
    CHECK(ShowableName("", "PARTNER") == "PARTNER");
    CHECK(ShowableName("   ", "PARTNER") == "PARTNER");
    CHECK(ShowableName(std::string(30, 'x'), "HOST") == std::string(24, 'x'));
    CHECK(ShowableName("\xC3\xA9" + std::string(30, 'x'), "HOST") == "\xC3\xA9" + std::string(23, 'x'));  // counted as one
}

TEST_CASE("Browse Hosts' empty list hosts a public lobby and counts down the next search", "[online][online_lobby]") {
    using namespace online_lobby;
    using Phase = autopilot::OnlineEntryPhase;
    Browser browser;
    browser.state = State::Searching;
    const auto searching = LobbyScreen(Phase::Connecting, 2, false, 0, -1, browser);
    REQUIRE(searching.browse);
    CHECK(searching.browse->searching);
    CHECK(searching.browse->status == "SEARCHING STEAM WORLDWIDE");
    CHECK(searching.items.empty());
    browser.state = State::Browsing;
    browser.searchInMs = 3200;
    const auto empty = LobbyScreen(Phase::Connecting, 2, false, 0, -1, browser);
    REQUIRE(empty.browse);
    CHECK(empty.browse->status == "NO HOSTS RIGHT NOW");
    CHECK(empty.browse->statusLine == "Searching again in 4 s");
    REQUIRE(empty.items.size() == 2);
    CHECK(empty.items[0].button == "A");
    CHECK(empty.items[1].button == "Y");
    // Quick Join with only hosts of another version: nobody to join either.
    browser.count = 1;
    browser.rows[0].fit = Fit::OtherVersion;
    const auto quick = LobbyScreen(Phase::Connecting, 1, false, 0, -1, browser);
    REQUIRE(quick.browse);
    CHECK(quick.browse->status == "NO HOSTS RIGHT NOW");
    // Browse shows them, greyed.
    const auto browse = LobbyScreen(Phase::Connecting, 2, false, 0, -1, browser);
    REQUIRE(browse.browse);
    CHECK(browse.browse->hosts.size() == 1);
    // The empty list's actions take the mouse where they are drawn.
    int offset = 0;
    const auto view = matchui::MenuView(empty, 0, offset, false, 0);
    const auto panel = intermissionlayout::Make(false, 0, false);
    const auto status = browselayout::MakeStatus(browselayout::Make(panel), panel, 2);
    REQUIRE(status.actions.size() == 2);
    CHECK(matchui::MenuHit(view, empty, status.actions[0].left + 30, status.actions[0].top + 5) == 0);
    CHECK(matchui::MenuHit(view, empty, status.actions[1].left + 30, status.actions[1].top + 5) == 1);
    CHECK(matchui::MenuHit(view, empty, status.title.left + 5, status.title.top + 5) == -1);
}

TEST_CASE("Quick Join shows its pick before it joins, and joining shows the steps", "[online][online_lobby]") {
    using namespace online_lobby;
    using Phase = autopilot::OnlineEntryPhase;
    Browser browser;
    browser.state = State::Browsing;
    browser.count = 2;
    browser.rows[0].name = {'A'};
    browser.rows[1].name = {'S', 'U', 'P', 'E', 'R'};
    browser.rows[1].ping = 20;
    const auto measuring = LobbyScreen(Phase::Connecting, 1, false, 0, -1, browser);
    REQUIRE(measuring.browse);
    CHECK(measuring.browse->status == "CHECKING CONNECTIONS");
    browser.quickRow = 1;
    browser.quickLeftMs = 1500;
    const auto picked = LobbyScreen(Phase::Connecting, 1, false, 0, -1, browser);
    REQUIRE(picked.browse);
    REQUIRE(picked.browse->hosts.size() == 1);
    CHECK(picked.browse->hosts[0].name == "SUPER");
    CHECK(picked.browse->countdown == "JOINING IN 2");
    CHECK(picked.browse->step == -1);
    int offset = 0;
    CHECK(matchui::MenuHit(matchui::MenuView(picked, 0, offset, false, 0), picked, 640, 360) == -1);  // B alone
    // Joining: the host as it was chosen, CONNECTING then CHECKING ROGUE.
    browser.state = State::Joining;
    browser.joining = browser.rows[1];
    browser.nativeState = 10;
    auto joining = LobbyScreen(Phase::Connecting, 2, false, 0, -1, browser);
    REQUIRE(joining.browse);
    CHECK(joining.header == "JOINING HOST");
    CHECK(joining.browse->step == 0);
    browser.nativeState = 81;
    CHECK(LobbyScreen(Phase::Connecting, 2, false, 0, -1, browser).browse->step == 1);
    // A join whose row is not known: the waiting card, as before.
    browser.joining = {};
    joining = LobbyScreen(Phase::Connecting, 2, false, 0, -1, browser);
    CHECK_FALSE(joining.browse);
    CHECK(joining.panel == nativemenu::Panel::Waiting);
}

TEST_CASE("Browse Hosts' rows and preview take the mouse where they are drawn", "[online][online_lobby]") {
    using namespace online_lobby;
    for (int size = 0; size <= 2; ++size) {
        const auto panel = intermissionlayout::Make(false, size, false);
        const auto l = browselayout::Make(panel);
        CHECK(l.rows >= 5);
        CHECK(l.Row(l.rows - 1).bottom <= l.list.bottom + 0.5f);
        const auto pv = browselayout::MakePreview(l, panel);
        CHECK(pv.join.bottom <= l.preview.bottom);
        CHECK(pv.body.top < pv.join.top);
        const auto card = browselayout::MakeCard(l, panel);
        CHECK(card.bust.bottom <= card.steps.top);
        CHECK(card.Step(2, 3).right <= card.steps.right + 0.5f);
    }
    CHECK(browselayout::FirstRow(0, 9, 10, 6) == 4);
    CHECK(browselayout::FirstRow(4, 0, 10, 6) == 0);
    CHECK(browselayout::FirstRow(9, 9, 10, 6) == 4);
    CHECK(browselayout::FirstRow(3, 2, 4, 6) == 0);
    // A wide picture is cropped at both sides, a tall box keeps the picture's top.
    const auto wide = browselayout::CoverUV(200, 100, 100, 100);
    CHECK(wide.left == Catch::Approx(0.25f));
    CHECK(wide.right == Catch::Approx(0.75f));
    const auto tall = browselayout::CoverUV(100, 100, 200, 100);
    CHECK(tall.top == Catch::Approx(0.0f));
    CHECK(tall.bottom == Catch::Approx(0.5f));
    // Ten hosts, the cursor on the last shown: its row and the preview's JOIN take it.
    Browser browser;
    browser.state = State::Browsing;
    browser.count = 10;
    for (int i = 0; i < 10; ++i) browser.rows[static_cast<std::size_t>(i)].ping = 10 * (10 - i);  // the last is the best
    const auto screen = LobbyScreen(autopilot::OnlineEntryPhase::Connecting, 2, false, 0, -1, browser);
    REQUIRE(screen.items.size() == 10);
    CHECK(screen.items[0].key == "host/9");
    int offset = 0;
    const auto view = matchui::MenuView(screen, 9, offset, false, 0);
    CHECK(view.firstListed > 0);
    const auto panel = intermissionlayout::Make(false, 0, false);
    const auto l = browselayout::Make(panel);
    const auto r = l.Row(9 - view.firstListed);
    CHECK(matchui::MenuHit(view, screen, r.left + 30, r.top + 5) == 9);
    const auto join = browselayout::MakePreview(l, panel).join;
    CHECK(matchui::MenuHit(view, screen, join.left + 30, join.top + 5) == 9);
    CHECK(matchui::MenuHit(view, screen, l.preview.left + 30, l.preview.top + 5) == -1);  // the picture: nothing
}


TEST_CASE("A shop row the team's Naira cannot pay calls the Merchant's \"short\" once a press", "[online][online_stage_ui][voices]") {
    // The Merchant and announcer workshop (2026-12-20): online, each PC voices its own player's shop; a press on a row the
    // shared Naira cannot pay says the Merchant's "you're short" (voice_out.h), one already bought says nothing.
    namespace oi = rmre5::online_intermission;
    Model ui;
    int shorts = 0;
    ui.SetShort([&] { ++shorts; });
    REQUIRE(ui.BeginResults(10, 1, 20, "CLEAR"));
    REQUIRE(ui.EnableIntermission(10, 1));
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.ConfirmResultsReady(10, 1, 20));
    REQUIRE(ui.SetOffers(10, 1, 30, Offers(), 3));
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchRewards, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.ResolveReward(10, 1, 30, 0, true));
    oi::View view;
    view.epoch = 10; view.revision = 1; view.phase = oi::Phase::Shop; view.supplies = 30;
    view.count = 3; view.owner = "P2 - Sheva";
    view.rows[0] = {oi::Kind::Purchase, 7, false, "AMMO", "Goes straight into your inventory", "handgun_ammo", 40, 0x0201, 30};
    view.rows[1] = {oi::Kind::Purchase, 8, false, "MORE AMMO", "Goes straight into your inventory", "handgun_ammo", 45, 0x0201, 10, true};  // bought already (dearer than the Naira too)
    view.rows[2] = {oi::Kind::LeaveShop, 0, true, "LEAVE SHOP", "Continue"};
    REQUIRE(ui.ShowIntermission(10, 1, view));
    ui.Build(nativemenu::ScreenId::MatchShop);
    CHECK(ui.Decide(nativemenu::ScreenId::MatchShop, 0).outcome == nativemenu::Outcome::Denied);
    CHECK(shorts == 1);
    CHECK(ui.Decide(nativemenu::ScreenId::MatchShop, 0).outcome == nativemenu::Outcome::Denied);
    CHECK(shorts == 2);  // each press
    CHECK(ui.Decide(nativemenu::ScreenId::MatchShop, 1).outcome == nativemenu::Outcome::Denied);
    CHECK(shorts == 2);  // bought: not short
    CHECK_FALSE(ui.PendingIntermissionAction());  // nothing sent
}

// Solo's look in the online shop (2026-12-20, the "Online: the same run as solo" workshop, desk next-online-work, R1 "solo").
namespace {
rm::WeaponInstance ShopGun(rm::Rarity rarity, double damage) {
    rm::WeaponInstance w;
    w.base_id = "m92f";
    w.rarity = rarity;
    w.affixes = {{rm::AffixKind::DamagePct, damage, 0.0, ""}};
    return w;
}
int ItemIndex(const nativemenu::Screen& screen, const std::string& key) {
    for (std::size_t i = 0; i < screen.items.size(); ++i)
        if (screen.items[i].key == key) return static_cast<int>(i);
    return -1;
}
void OpenShop(Model& ui) {
    REQUIRE(ui.BeginResults(10, 1, 20, "CLEAR"));
    REQUIRE(ui.EnableIntermission(10, 1));
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.ConfirmResultsReady(10, 1, 20));
}
}  // namespace

// MrPatriot, 2026-12-31: the guest bought Heal 50% at 0/1000, restocked and bought it again.
// Both receipts waited for the same 500/1000 revival. Only the first could add any health.
TEST_CASE("The online shop shows the fallen owner's health on revive as soon as the heal is confirmed",
          "[online][online_stage_ui][online_shop_heals]") {
    namespace oi = online_intermission;
    using nativemenu::Outcome;
    using nativemenu::ScreenId;
    Model ui;
    OpenShop(ui);
    ui.SetHealth([] { return healthbar::Reading(0, 1000); });
    REQUIRE(ui.SetOffers(10, 1, 30, Offers(), 3));
    REQUIRE(ui.Decide(ScreenId::MatchRewards, 0).outcome == Outcome::Refresh);
    REQUIRE(ui.ResolveReward(10, 1, 30, 0, true));
    oi::OwnerHeals heals;
    oi::View view;
    view.epoch = 10; view.revision = 1; view.phase = oi::Phase::Shop; view.supplies = 5000;
    view.count = 2;
    view.rows[0] = {oi::Kind::BuyHeal, 0, true, "Heal 50%", "", "", 1000};
    view.rows[1] = {oi::Kind::LeaveShop, 0, true, "LEAVE SHOP", "Continue"};
    const auto show = [&] {
        REQUIRE(ui.ShowIntermission(10, 1, view, heals.OnRevive(true, 0, 1000, 0.5)));
        return ui.Build(ScreenId::MatchShop);
    };
    auto screen = show();
    CHECK(screen.healthOnRevive);
    CHECK(screen.health == 0.5f);
    REQUIRE_FALSE(screen.items.empty());
    CHECK(healthbar::Range(screen.items[0].health) == "500 TO 1,000");
    REQUIRE(ui.Decide(ScreenId::MatchShop, 0).outcome == Outcome::Refresh);
    const auto pending = ui.PendingIntermissionAction();
    REQUIRE(pending);
    CHECK(ui.Build(ScreenId::MatchShop).health == 0.5f);
    ++view.revision;
    view.acknowledged = pending->request;
    SECTION("a refusal gives no health") {
        view.receipt = oi::Receipt::Refused;
        REQUIRE(heals.Observe(view, pending, 0.5));
        CHECK(show().health == 0.5f);
        CHECK_FALSE(heals.Pending());
    }
    SECTION("accepted, repeated and restocked") {
        view.receipt = oi::Receipt::Accepted;
        view.healFraction = 0.5;
        view.rows[0].purchased = true;
        view.rows[0].enabled = false;
        REQUIRE(heals.Observe(view, pending, 0.5));
        screen = show();
        int offset = 0;
        const auto menu = matchui::MenuView(screen, 0, offset, false, 1);
        CHECK(menu.healthOnRevive);
        CHECK(menu.health == 1.0f);
        CHECK(menu.healthMax == 1000);
        CHECK(screen.items[0].help == "Shop heals add 500 HP on revive.");
        REQUIRE(heals.Observe(view, std::nullopt, 0.5));
        CHECK(show().health == 1.0f);
        ++view.revision;
        ++view.acknowledged;
        view.healFraction = 0;
        view.rows[0].purchased = false;
        view.rows[0].enabled = true;
        screen = show();
        CHECK(screen.items[0].locked);
        CHECK(ui.Decide(ScreenId::MatchShop, 0).outcome == Outcome::Denied);
        CHECK_FALSE(ui.PendingIntermissionAction());
        CHECK(heals.ShopHeals() == 1);
        CHECK_FALSE(heals.Target(0, 1000));
        CHECK(heals.Target(500, 1000) == 1000);
        heals.Applied();
        CHECK_FALSE(heals.Target(500, 1000));
    }
}

TEST_CASE("Revive HP uses the configured recovery and the owner's actual pending heals", "[online][online_shop_heals]") {
    namespace oi = online_intermission;
    oi::OwnerHeals heals;
    CHECK_FALSE(heals.OnRevive(false, 451, 1000, 0.5));
    CHECK_FALSE(heals.OnRevive(true, 0, 0, 0.5));
    // At zero HP the clear can precede the death mark. The converse is possible on a remote copy.
    const auto zero = heals.OnRevive(false, 0, 800, 0.4);
    const auto fallen = heals.OnRevive(true, 1, 800, 0.4);
    REQUIRE(zero);
    REQUIRE(fallen);
    CHECK(zero->hp == 320);
    CHECK(fallen->hp == 320);
    // The map loads a native 1,000 HP character. A lower outfit cap leaves the 500 intact.
    const auto lower = heals.OnRevive(true, 0, 800, 0.5, 1000);
    const auto higher = heals.OnRevive(true, 0, 1200, 0.5, 1000);
    REQUIRE(lower);
    REQUIRE(higher);
    CHECK(lower->hp == 500);
    CHECK(higher->hp == 600);
    REQUIRE(heals.ObserveCombat(10, 20));
    oi::View receipt;
    receipt.epoch = 10; receipt.revision = 2; receipt.acknowledged = 1;
    receipt.receipt = oi::Receipt::Accepted;
    receipt.healFraction = 0.3;
    REQUIRE(heals.Observe(receipt, oi::Action{10, 1, 1, oi::Kind::BuyHeal}, 0.3));
    auto preview = heals.OnRevive(true, 0, 800, 0.4);
    REQUIRE(preview);
    CHECK(preview->hp == 580);
    CHECK(preview->shopGain == 240);
    CHECK(heals.KillHp() == 20);
    ++receipt.revision;
    ++receipt.acknowledged;
    REQUIRE(heals.Observe(receipt, oi::Action{10, 2, 2, oi::Kind::BuyHeal}, 0.3));
    preview = heals.OnRevive(true, 0, 800, 0.4);
    REQUIRE(preview);
    CHECK(preview->hp == 800);
    CHECK(preview->shopGain == 460);
    CHECK(heals.Target(320, 800) == preview->hp);
    CHECK_FALSE(heals.OnRevive(false, 320, 800, 0.4));
}

TEST_CASE("The online shop draws solo's refine tile, gun lines, restocks and skill icon, and the REFINED card once bought",
          "[online][online_stage_ui]") {
    namespace oi = rmre5::online_intermission;
    namespace ot = rmre5::online_traits;
    auto loaded = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(loaded.ok());
    const rm::Content& content = *loaded.content;
    const rm::WeaponBaseDef* m92f = content.FindWeapon("m92f");
    REQUIRE(m92f != nullptr);
    const auto gunItem = static_cast<std::uint16_t>(m92f->game_item);
    Model ui;
    ui.SetArenaContext(loaded.content, "P2 - Sheva", 2, "The Mines");
    OpenShop(ui);
    REQUIRE(ui.SetOffers(10, 1, 30, Offers(), 3));
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchRewards, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.ResolveReward(10, 1, 30, 0, true));

    rm::WeaponInstance refinedGun = ShopGun(rm::Rarity::Epic, 15.0);
    refinedGun.affixes.push_back({rm::AffixKind::CritChance, 0.05, 0.0, ""});
    const ot::Gun held = ot::FromWeapon(ShopGun(rm::Rarity::Rare, 10.0)), refined = ot::FromWeapon(refinedGun),
                  sale = ot::FromWeapon(ShopGun(rm::Rarity::Rare, 8.0));
    oi::View view;
    view.epoch = 10; view.revision = 1; view.phase = oi::Phase::Shop; view.supplies = 5000;
    view.count = 5; view.owner = "P2 - Sheva";
    view.rows[0] = {oi::Kind::Purchase, 0, true, "M92F", "cut short", "m92f", 900, gunItem, 1};
    view.rows[0].rarity = 3;  // Rare
    view.rows[0].gun = sale;
    view.rows[1] = {oi::Kind::Upgrade, 1, true, "Refine M92F", "Becomes Epic.", "", 1200, gunItem, 0};
    view.rows[1].rarity = 4;  // Epic
    view.rows[1].gun = held;
    view.rows[1].refined = refined;
    view.rows[2] = {oi::Kind::Upgrade, 2, true, "Bolt to Lv 2", "Stronger.", "skill/bolt", 800};
    view.rows[3] = {oi::Kind::Reroll, 0, true, "NEW STOCK", "Replace your current offers."};
    view.rows[4] = {oi::Kind::LeaveShop, 0, true, "LEAVE SHOP", "Continue"};
    view.freeRestocks = 2;
    view.gunTierCount = 1;
    view.gunTiers[0] = {static_cast<std::uint8_t>(gunItem & 0xFF), 2};
    view.salePercent = 60;
    REQUIRE(ui.ShowIntermission(10, 1, view));
    auto screen = ui.Build(nativemenu::ScreenId::MatchShop);
    // A gun for sale: its tier's colour, every trait as solo's lines.
    const int gunTile = ItemIndex(screen, "offer/weapon/m92f");
    REQUIRE(gunTile >= 0);
    CHECK(screen.items[gunTile].color == intermission::RarityColour("rare"));
    CHECK(screen.items[gunTile].help.rfind(intermission::PlainText(ot::Detail(sale, content)), 0) == 0);
    CHECK(screen.items[gunTile].help.find("cut short") == std::string::npos);
    // The refine: Rare -> Epic, its bonuses' growth, its new bonus "? ? ?" until bought.
    const rm::RefineSummary summary = ot::Refine(held, refined, content);
    REQUIRE_FALSE(summary.gains.empty());
    const int refineTile = ItemIndex(screen, "offer/upgrade/1");
    REQUIRE(refineTile >= 0);
    CHECK(screen.items[refineTile].color == intermission::RarityColour("epic"));
    CHECK(screen.items[refineTile].sections == intermission::RefineSectionsOf(summary, false, "buy"));
    CHECK_FALSE(screen.items[refineTile].sections.empty());
    CHECK(screen.items[refineTile].help == intermission::PlainText(rm::RefineText(summary, content, false, "revealed when you buy it")));
    CHECK(screen.items[refineTile].help.find(summary.gains.front().text) == std::string::npos);
    // The skill's own icon; the free restocks.
    const int skillTile = ItemIndex(screen, "offer/upgrade/2");
    REQUIRE(skillTile >= 0);
    CHECK(screen.items[skillTile].icon == "bolt");
    const int restock = ItemIndex(screen, "shop:restock");
    REQUIRE(restock >= 0);
    CHECK(screen.items[restock].detail == "FREE");
    CHECK(screen.items[restock].help.find("2 free restocks left") != std::string::npos);
    // ORGANIZE's prices: the gun's own tier, this player's share.
    CHECK(ui.GunTier(gunItem) == rm::Rarity::Rare);
    CHECK_FALSE(ui.GunTier(static_cast<std::uint32_t>(gunItem + 1)));
    CHECK(ui.SaleShare() == Catch::Approx(0.6));
    CHECK_FALSE(screen.refineReveal.id);
    CHECK_FALSE(ui.TakeRefineNote());

    // Bought: its card once the host accepts.
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchShop, refineTile).outcome == nativemenu::Outcome::Refresh);
    const auto buy = ui.PendingIntermissionAction();
    REQUIRE(buy);
    CHECK(buy->kind == oi::Kind::Upgrade);
    CHECK(buy->choice == 1);
    CHECK_FALSE(ui.Build(nativemenu::ScreenId::MatchShop).refineReveal.id);  // not before the host says so
    auto bought = view;
    bought.revision = 2;
    bought.acknowledged = buy->request;
    bought.receipt = oi::Receipt::Accepted;
    bought.supplies -= 1200;
    bought.rows[1].purchased = true;
    bought.rows[1].enabled = false;
    bought.rows[1].gun = refined;  // the gun as it is now
    REQUIRE(ui.ShowIntermission(10, 1, bought));
    screen = ui.Build(nativemenu::ScreenId::MatchShop);
    REQUIRE(screen.refineReveal.id != 0);
    REQUIRE(screen.refineReveal.cards.size() == 1);
    CHECK(screen.refineReveal.cards[0] == intermission::RefineCardOf(summary, "M92F", gunItem, {}));
    const auto note = ui.TakeRefineNote();
    REQUIRE(note);
    CHECK(note->find("the card for M92F") != std::string::npos);
    CHECK(note->find(summary.gains.front().text) != std::string::npos);
    CHECK_FALSE(ui.TakeRefineNote());
    // The bought tile shows what it revealed, from its gun as it was offered.
    const int boughtTile = ItemIndex(screen, "offer/upgrade/1");
    REQUIRE(boughtTile >= 0);
    CHECK(screen.items[boughtTile].sections == intermission::RefineSectionsOf(summary, true, "buy"));
    CHECK(screen.items[boughtTile].detail == "BOUGHT");
    // The next view: no second card.
    const auto card = screen.refineReveal.id;
    auto later = bought;
    later.revision = 3;
    REQUIRE(ui.ShowIntermission(10, 1, later));
    CHECK(ui.Build(nativemenu::ScreenId::MatchShop).refineReveal.id == card);
    CHECK_FALSE(ui.TakeRefineNote());

    // Its element next: the screen names the gun.
    oi::View element;
    element.epoch = 10; element.revision = 4; element.phase = oi::Phase::Shop; element.supplies = 3800;
    element.acknowledged = buy->request; element.receipt = oi::Receipt::Accepted;
    element.count = 3;
    element.rows[0] = {oi::Kind::ChooseElement, 0, true, "SHOCK", "", "m92f", 0, gunItem, oi::ElementCode(1, false)};
    element.rows[1] = {oi::Kind::ChooseElement, 1, true, "CRYO", "", "m92f", 0, gunItem, oi::ElementCode(2, false)};
    element.rows[2] = {oi::Kind::ChooseElement, oi::kRandomElement, true, "RANDOM", "", "m92f", 0, gunItem, 0};
    REQUIRE(ui.ShowIntermission(10, 1, element));
    CHECK(ui.Build(nativemenu::ScreenId::MatchShop).header == "CHOOSE AN ELEMENT   M92F");
}

TEST_CASE("An online refine reward draws solo's lines and its REFINED card once taken, under the rank's floor",
          "[online][online_stage_ui]") {
    namespace ot = rmre5::online_traits;
    auto loaded = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(loaded.ok());
    const rm::Content& content = *loaded.content;
    Model ui;
    ui.SetArenaContext(loaded.content, "P2 - Sheva", 2, "The Mines");
    REQUIRE(ui.BeginResults(10, 1, 20, "CLEAR"));
    REQUIRE(ui.ShowClear(10, netprobe::ArenaClear{rm::Rating::S, 46, 30, 18, 50, 4}));
    REQUIRE(ui.EnableIntermission(10, 1));
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.ConfirmResultsReady(10, 1, 20));
    rm::WeaponInstance refinedGun = ShopGun(rm::Rarity::Epic, 15.0);
    refinedGun.affixes.push_back({rm::AffixKind::CritChance, 0.05, 0.0, ""});
    const ot::Gun held = ot::FromWeapon(ShopGun(rm::Rarity::Rare, 10.0)), refined = ot::FromWeapon(refinedGun);
    auto offers = Offers();
    offers[1] = {"refine", "m92f", "Refine M92F", "Becomes Epic.", "Epic", held, refined};
    REQUIRE(ui.SetOffers(10, 1, 30, offers, 3));
    auto screen = ui.Build(nativemenu::ScreenId::MatchRewards);
    // The rank's floor on the header, as solo's (S: a gun lifted first online too).
    const std::string floor = intermission::RankRewardNote(content, rm::Rating::S, false);
    CHECK_FALSE(floor.empty());
    CHECK(screen.header == "CHOOSE A REWARD" + floor);
    REQUIRE(screen.items.size() >= 3);
    const rm::RefineSummary summary = ot::Refine(held, refined, content);
    CHECK(screen.items[1].sections == intermission::RefineSectionsOf(summary, false, "take"));
    CHECK_FALSE(screen.items[1].sections.empty());
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchRewards, 1).outcome == nativemenu::Outcome::Refresh);
    CHECK_FALSE(ui.Build(nativemenu::ScreenId::MatchRewards).refineReveal.id);
    REQUIRE(ui.ResolveReward(10, 1, 30, 1, true));
    screen = ui.Build(nativemenu::ScreenId::MatchResults);
    REQUIRE(screen.refineReveal.id != 0);
    CHECK(screen.refineReveal.cards.at(0) ==
          intermission::RefineCardOf(summary, "M92F", static_cast<std::uint32_t>(content.FindWeapon("m92f")->game_item), {}));
    const auto note = ui.TakeRefineNote();
    REQUIRE(note);
    CHECK(note->find("the card for M92F") != std::string::npos);
}

// The Refine shop answers (2026-12-25) online: solo's shelves and bar (run_shop.h), GIVE among the buttons, B leaves (the ready
// for the vote), but not the B tapped again right after closing ORGANIZE (the screen's BackGuard, as solo's).
TEST_CASE("The online shop as solo's shelves: squares by shelf, the buttons, B leaves but not right after ORGANIZE",
          "[online][online_stage_ui]") {
    namespace oi = rmre5::online_intermission;
    Model ui;
    OpenShop(ui);
    REQUIRE(ui.SetOffers(10, 1, 30, Offers(), 3));
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchRewards, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.ResolveReward(10, 1, 30, 0, true));
    oi::View view;
    view.epoch = 10; view.revision = 1; view.phase = oi::Phase::Shop; view.supplies = 5000;
    view.count = 6; view.owner = "P2 - Sheva";
    view.ownWallets = true;  // GIVE comes with each player's own Naira
    view.rows[0] = {oi::Kind::BuyHeal, 0, true, "Heal 50%", "Saves the heal until you are alive and injured.", "", 1000};
    view.rows[1] = {oi::Kind::Purchase, 3, true, "M92F", "", "m92f", 900, 0x0102, 1};
    view.rows[2] = {oi::Kind::Upgrade, 4, true, "Upgrade M92F to Lv 3", "Stronger.", "", 1500, 0x0102, 0};
    view.rows[3] = {oi::Kind::Reroll, 0, true, "NEW STOCK", "Replace your current offers.", "", 1500};
    view.rows[4] = {oi::Kind::Give, 0, true, "GIVE YOUR PARTNER", "Your Naira to theirs.", "", 500};
    view.rows[5] = {oi::Kind::LeaveShop, 0, true, "LEAVE SHOP", "Ready to vote for the next route."};
    REQUIRE(ui.ShowIntermission(10, 1, view));
    const auto screen = ui.Build(nativemenu::ScreenId::MatchShop);
    // UPGRADES, GUNS, SUPPLIES; then RESTOCK, ORGANIZE, GIVE, LEAVE SHOP.
    REQUIRE(screen.items.size() == 7);
    CHECK(screen.items[0].key == "offer/upgrade/4");
    CHECK(screen.items[1].key == "offer/weapon/m92f");
    CHECK(screen.items[2].key == "offer/heal/heal");
    CHECK(screen.items[3].key == "shop:restock");
    CHECK(screen.items[3].label == "RESTOCK");
    CHECK(screen.items[4].key == "shop:organize");
    CHECK(screen.items[5].key == "shop:give");
    CHECK(screen.items[6].key == "shop:leave");
    REQUIRE(screen.runShop);
    REQUIRE(screen.runShop->squares.size() == 3);
    CHECK(screen.runShop->leave == 3);
    CHECK(screen.runShop->squares[0].kind == "UPGRADE");
    CHECK(screen.runShop->squares[0].name == "M92F");
    CHECK(screen.runShop->squares[0].change == "LV 2 > 3");
    CHECK(screen.runShop->squares[0].guns == std::vector<std::string>{std::to_string(0x0102)});
    CHECK(screen.runShop->squares[1].shelf == 1);
    CHECK(screen.runShop->squares[2].kind == "HEALING");
    SECTION("a square sends its own row") {
        REQUIRE(ui.Decide(nativemenu::ScreenId::MatchShop, 0).outcome == nativemenu::Outcome::Refresh);
        REQUIRE(ui.PendingIntermissionAction());
        CHECK(ui.PendingIntermissionAction()->kind == oi::Kind::Upgrade);
        CHECK(ui.PendingIntermissionAction()->choice == 4);
    }
    SECTION("GIVE is among the buttons") {
        REQUIRE(ui.Decide(nativemenu::ScreenId::MatchShop, 5).outcome == nativemenu::Outcome::Refresh);
        REQUIRE(ui.PendingIntermissionAction());
        CHECK(ui.PendingIntermissionAction()->kind == oi::Kind::Give);
    }
    SECTION("B leaves: the ready for the vote") {
        REQUIRE(ui.Decide(nativemenu::ScreenId::MatchShop, -1).outcome == nativemenu::Outcome::Refresh);
        REQUIRE(ui.PendingIntermissionAction());
        CHECK(ui.PendingIntermissionAction()->kind == oi::Kind::LeaveShop);
    }
    SECTION("the B that closes ORGANIZE does not leave the shop too") {
        // The screens as match_ui builds them, each into its BackGuard: the shop, ORGANIZE over it, the shop again.
        runshoplayout::BackGuard guard;
        guard.Built(screen.runShop != nullptr, screen.owner, 10.0);
        REQUIRE(ui.Decide(nativemenu::ScreenId::MatchShop, 4).outcome == nativemenu::Outcome::Refresh);  // ORGANIZE
        const auto organizer = ui.Build(nativemenu::ScreenId::MatchShop);
        CHECK_FALSE(organizer.runShop);
        guard.Built(organizer.runShop != nullptr, organizer.owner, 11.0);
        CHECK_FALSE(guard.Holds(11.1));  // B on ORGANIZE closes it
        REQUIRE(ui.Decide(nativemenu::ScreenId::MatchShop, -1).outcome == nativemenu::Outcome::Refresh);  // closed
        CHECK_FALSE(ui.PendingIntermissionAction());  // only ORGANIZE closed
        const auto back = ui.Build(nativemenu::ScreenId::MatchShop);
        REQUIRE(back.runShop);
        guard.Built(back.runShop != nullptr, back.owner, 12.0);
        CHECK(guard.Holds(12.2));  // a second tap stays: the screen keeps it from the model
        CHECK_FALSE(guard.Holds(12.4));
        // The host's refresh (a new revision of the same shop) is not a shop coming on screen.
        guard.Built(ui.Build(nativemenu::ScreenId::MatchShop).runShop != nullptr, back.owner, 12.5);
        CHECK_FALSE(guard.Holds(12.6));
    }
}

TEST_CASE("Quick Join never chooses a full host and can wait specifically for P4", "[online][online_stage_ui]") {
    using namespace rmre5::online_lobby;
    std::array<Row, kMaxRows> rows{};
    for (int i = 0; i < 4; ++i) {
        rows[i].capacity = 4;
        rows[i].members = static_cast<std::uint8_t>(i + 1);
        rows[i].ping = 40 - i * 5;
    }
    rows[0].ping = 10;
    rows[3].ping = 1;
    CHECK(QuickJoinRow(rows, 4, false) == 0);
    CHECK(QuickJoinRow(rows, 4, false, 2, true) == 2);
    rows[2].ascension = 3;
    CHECK(QuickJoinRow(rows, 4, false, 2, true) == -1);
    rows[2].fit = Fit::OtherFiles;
    CHECK(QuickJoinRow(rows, 4, false, 4, true) == -1);
    CHECK(QuickJoinRow(rows, 4, false, 4) == 0);
    for (int cap : {2, 3}) {
        Listing full;
        full.capacity = full.members = cap;
        rows[2].Take(full);
        CHECK_FALSE(rows[2].Available());
        CHECK(QuickJoinRow(rows, 4, false, 4, true) == -1);
        full.capacity = 4;
        rows[2].Take(full);
        CHECK(rows[2].Available());
    }
}

TEST_CASE("group map outlines all tied leaders including a split P3 and P4 vote", "[online][online_stage_ui]") {
    rmre5::nativemenu::Screen screen;
    auto& map = screen.map;
    map.voters = 4;
    map.votes[0] = map.votes[3] = 2;
    map.votes[1] = map.votes[2] = 0;
    CHECK(map.TiedLeader(0));
    CHECK(map.TiedLeader(2));
    CHECK_FALSE(map.TiedLeader(1));
    map.votes[2] = 2;
    CHECK_FALSE(map.TiedLeader(2));
    map.voters = 3;
    map.votes[2] = 1;
    for (int i = 0; i < 3; ++i) CHECK(map.TiedLeader(i));
}
