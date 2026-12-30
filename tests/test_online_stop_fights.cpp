// The other 8 "?" stops online (2026-12-20, the Online: Next Moves workshop's o-stops: Uroboros Sample, Elite Ambush, The
// Champion, Shade in the Ruins, The Bounty Board, Josh on the Radio, Hunted and Chela's Dream). The decisions: "Fight stops
// online (Elite Ambush, The Champion, Chela's Dream) load their fight for both, at co-op's numbers"; "Uroboros Sample's strain
// and Hunted's break-in: the host applies them as solo does. Your max health changes on your own PC; the break-in comes
// through the champion's spawn"; "Shade in the Ruins' Pray: the online reward screen gets a fourth row"; E1 "easier": "Josh's
// team clears the way: the next arena is one tier easier"; E2 "team": "One contract for both: 18 melee kills between you (12
// times 1.5), or neither of you hit. The deposit and the pay are the team's; each of you gets the pick."
#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <vector>

#include "../adapters/re5/src/guards_card.h"
#include "../adapters/re5/src/online_arena_codec.h"
#include "../adapters/re5/src/online_flare.h"
#include "../adapters/re5/src/online_intermission_run.h"
#include "../adapters/re5/src/online_loan.h"
#include "../adapters/re5/src/online_round_bet.h"
#include "../adapters/re5/src/online_supply.h"
#include "../adapters/re5/src/online_weapons_rule.h"
#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_stage_results_bridge.h"
#include "rm/content.h"
#include "rm/run_resume.h"
#include "rm/stops.h"
#include "test_support.h"

using namespace rm;
using namespace rmre5::online_run;
namespace aw = rmre5::netprobe::arena_wire;
using rmre5::netprobe::ArenaStop;

namespace {

// The shipped content with the stop `id` alone, on every layer that may have one (`chance`: on that share of them), at any point
// of the run.
std::shared_ptr<const Content> OnlyStop(const std::string& id, double chance = 1.0, int roundPay = 0) {
    std::vector<std::string> errors;
    ContentSources src = ReadContentSources(test::ConfigDir(), &errors);
    REQUIRE(errors.empty());
    nlohmann::json stops = nlohmann::json::parse(src.stops);
    nlohmann::json kept = nlohmann::json::array();
    for (nlohmann::json s : stops["stops"]) {
        if (s["id"] != id) continue;
        s.erase("after_bosses");
        if (roundPay) s["choices"][0]["win"]["next"]["round_pay"] = roundPay;
        kept.push_back(std::move(s));
    }
    REQUIRE(kept.size() == 1);
    stops["stops"] = std::move(kept);
    stops["layer_chance"] = chance;
    src.stops = stops.dump();
    const ContentLoadResult loaded = Content::LoadFromStrings(src);
    for (const std::string& e : loaded.errors) UNSCOPED_INFO(e);
    REQUIRE(loaded.ok());
    return loaded.content;
}

bool HasStop(const std::vector<RunMapNode>& layer) {
    return std::any_of(layer.begin(), layer.end(), [](const RunMapNode& n) { return n.stop; });
}

const std::vector<PlayerSpot> kPlayers{{0, {0, 0, 0}}, {1, {100, 0, 0}}};

// Spawns what the director asks for from `from` on, a second at a time, until it has asked for `want` (or its arena is
// done); the tickets spawned.
std::vector<SpawnRequest> SpawnSome(HostSession& host, double& now, std::size_t want) {
    std::vector<SpawnRequest> spawned;
    for (int n = 0; n < 200 && spawned.size() < want && host.remaining(); ++n, now += 1.0) {
        for (const auto& request : host.Tick(now, kPlayers)) {
            REQUIRE(host.Spawned(request.ticket));
            spawned.push_back(request);
        }
    }
    return spawned;
}

// An online run with the stop on its second layer, played to the route vote after its first arena.
struct OnlineStopRun {
    std::shared_ptr<const Content> content;
    std::unique_ptr<HostSession> host;
    std::array<std::uint32_t, 4> revision{};
    std::size_t stopRoute = 0;
    double now = 2.0;

    // `ownWallets`: each player's own Naira (HostSession::SetOwnWallets, as every online run since 2026-12-21). `length`: the
    // run's (economy.json's ladder; the host's profile has the lengths before it beaten). A stop's arenas_after (Irving's Loan):
    // a run with that many sure arena layers after its stop's.
    explicit OnlineStopRun(std::shared_ptr<const Content> c, std::vector<int> pool = {},
                           std::pair<std::string, std::string> guest = {"sheva", "sheva_bsaa"}, bool ownWallets = false,
                           std::string length = {}, int players = 2)
        : content(std::move(c)) {
        bool found = false;
        std::string refused;  // the last start refused, for a failure's message
        Profile profile;
        if (!length.empty())
            for (const auto& l : content->economy().ladder.lengths) profile.stats.bosses_beaten.insert(l.id + ":hard");
        int after = 0;
        for (const auto& s : content->stops().stops) after = std::max(after, s.arenas_after);
        for (std::uint64_t seed = 1; seed < 400 && !found; ++seed) {
            host = std::make_unique<HostSession>(content, profile, Capabilities::All());
            if (!pool.empty()) REQUIRE(host->SetArenaPool(pool).ok());
            if (ownWallets) REQUIRE(host->SetOwnWallets(true).ok());
            if (guest.first != "sheva") {  // a skin opened by a challenge (Midnight Wesker): the guest has it
                rm::OnlineSeatContext seat;
                seat.unlocked_characters.insert(guest.first);
                seat.unlocked_characters.insert(guest.second);
                REQUIRE(host->SetSeatContext(1, std::move(seat)).ok());
            }
            const std::vector<rmre5::online_run::Player> guests(static_cast<std::size_t>(players - 1), rmre5::online_run::Player{guest.first, guest.second});
            if (const auto started = host->StartGroup({"chris", "chris_bsaa"}, guests, seed, 0, 1, length); !started.ok()) {
                refused = started.message;
                continue;
            }
            const auto& layers = host->controller()->state().run_map.layers;
            found = layers.size() > 2 && HasStop(layers[1]);
            // The sure arena layers between it and the run's last (RunController::ChooseRoute's arenasAfter).
            const int last = std::min(host->controller()->state().arena_count, static_cast<int>(layers.size())) - 1;
            int free = 0;
            for (int l = 2; l < last; ++l) free += HasStop(layers[static_cast<std::size_t>(l)]) ? 0 : 1;
            found = found && free >= after;
        }
        INFO(refused);
        REQUIRE(found);
        ClearAll();
        REQUIRE(host->FinishArena(now).ok());
        ToRoute();
        const auto& layer = host->controller()->state().run_map.layers[1];
        const auto& choices = host->controller()->RouteChoices();
        bool routed = false;
        for (std::size_t i = 0; i < choices.size() && !routed; ++i) {
            if (choices[i].node >= 0 && layer[static_cast<std::size_t>(choices[i].node)].stop) {
                stopRoute = i;
                routed = true;
            }
        }
        REQUIRE(routed);
    }
    CommandOutcome Do(int seat, CommandKind kind, std::size_t choice = 0, bool holds = false) {
        return host->ApplyCommand({seat, ++revision[static_cast<std::size_t>(seat)], kind, choice, holds});
    }
    // Every enemy of the arena killed, by the players in turn (`melee`: in a melee move).
    void ClearAll(bool melee = false) {
        auto spots = kPlayers;
        for (int s = 2; s < host->Seats(); ++s) spots.push_back({s, {100.0 * s, 0, 0}});
        for (int n = 0; n < 600 && host->remaining(); ++n, now += 1.0) {
            for (const auto& request : host->Tick(now, spots)) {
                REQUIRE(host->Spawned(request.ticket));
                KillEvent kill;
                kill.now = now + 0.1;
                kill.by_player = true;
                kill.was_melee = melee;
                kill.enemy_class = request.unit_class;
                REQUIRE(host->Killed(request.ticket, static_cast<int>(request.ticket % host->Seats()), kill).counted);
            }
        }
        REQUIRE(host->remaining() == 0);
    }
    // After a clear: both ready, both rewards taken, the shop left.
    void ToRoute() {
        now += 1.0;
        for (int s = 0; s < host->Seats(); ++s) REQUIRE(Do(s, CommandKind::ResultsReady).status.ok());
        for (int s = 0; s < host->Seats(); ++s) REQUIRE(Do(s, CommandKind::ChooseReward).status.ok());
        for (int s = 0; s < host->Seats(); ++s) {
            if (const auto rewards = host->PendingGrantsForSeat(s)) REQUIRE(host->AcknowledgeGrants(s, rewards->revision));
        }
        for (int s = 0; s < host->Seats(); ++s) REQUIRE(Do(s, CommandKind::LeaveShop).status.ok());
        REQUIRE(host->phase() == Phase::RouteSelection);
    }
    void Deliver() {
        for (int s = 0; s < host->Seats(); ++s) {
            for (int n = 0; n < 32 && host->StopGrantsPending(s); ++n) {
                const auto batch = host->NextStopGrant(s);
                REQUIRE(batch);
                REQUIRE(host->AcknowledgeGrants(s, batch->revision));
            }
        }
    }
    // Everyone votes for `choice` at the stop.
    void Choose(std::size_t choice) {
        for (int s = 0; s < host->Seats(); ++s) REQUIRE(Do(s, CommandKind::VoteRoute, stopRoute).status.ok());
        REQUIRE(host->phase() == Phase::Stop);
        REQUIRE(host->controller()->StopChoiceOpen(choice, false));
        for (int s = 0; s < host->Seats(); ++s) REQUIRE(Do(s, CommandKind::VoteStop, choice).status.ok());
        REQUIRE(host->LastStop());
        CHECK(host->LastStop()->choice == static_cast<int>(choice));
        Deliver();
    }
    // The next arena: a fight's goes on at once (its route chosen with the stop), any other after a route vote.
    void NextArena() {
        REQUIRE(host->phase() == Phase::RouteSelection);
        if (!host->controller()->state().route_chosen) {
            for (int seat = 0; seat < host->Seats(); ++seat) {
                if (host->PendingElementChoice(seat)) REQUIRE(Do(seat, CommandKind::ChooseElement, rmre5::online_run::kRandomElementChoice).status.ok());
            }
            // A route to an arena (the layer after may have stops of its own).
            const auto& state = host->controller()->state();
            const auto& next = state.run_map.layers.at(static_cast<std::size_t>(state.map_layer + 1));
            const auto& choices = host->controller()->RouteChoices();
            std::size_t route = choices.size();
            for (std::size_t i = 0; i < choices.size() && route == choices.size(); ++i) {
                if (choices[i].node < 0 || !next[static_cast<std::size_t>(choices[i].node)].stop) route = i;
            }
            REQUIRE(route < choices.size());
            for (int s = 0; s < host->Seats(); ++s) REQUIRE(Do(s, CommandKind::VoteRoute, route).status.ok());
        }
        REQUIRE(host->ResolvedRouteVote());
        now += 10.0;
        const auto begun = host->BeginNextArena(host->controller()->PlannedMapKey(), now);
        INFO(begun.message);
        REQUIRE(begun.ok());
    }
};

}  // namespace

TEST_CASE("Online stop fights: a choice's online version, and the loader's checks on it", "[online-stops][online-stop-fights]") {
    const auto content = OnlyStop("bounty");
    const StopDef* bounty = content->stops().Find("bounty");
    REQUIRE(bounty);
    const StopDef online = OnlineVersion(*bounty);
    CHECK(bounty->choices[0].win.next.contract_target == 12);  // solo's own stays
    CHECK(online.choices[0].label == "18 melee kills between you next arena - 2,000 deposit");
    CHECK(online.choices[0].win.next.contract == "melee");
    CHECK(online.choices[0].win.next.contract_target == 18);
    CHECK(online.choices[0].cost_naira == 2000);
    CHECK(online.choices[1].win.next.contract == "no_hit");
    CHECK(online.choices[2].label == bounty->choices[2].label);  // no "online": as solo
    CHECK(std::none_of(online.choices.begin(), online.choices.end(), [](const StopChoice& c) { return c.online.has_value(); }));
    // Josh on the Radio: his team clears the way; the drop at the next arena's start for each (as solo's, since 2026-12-28).
    const auto shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    const StopDef radio = OnlineVersion(*shipped.content->stops().Find("radio"));
    CHECK(radio.choices[0].win.next.easier);
    CHECK_FALSE(radio.choices[0].win.next.partner);
    CHECK(radio.choices[1].win.next.supply_drop == std::vector<std::pair<std::int64_t, int>>{{772, 1}, {262, 2}});
    CHECK(radio.choices[1].win.items.empty());
    CHECK(radio.choices[1].label.find("next arena") != std::string::npos);
    CHECK(StopOnlineGap(*shipped.content, *shipped.content->stops().Find("radio")).empty());
    StopDef soloRadio = *shipped.content->stops().Find("radio");
    for (auto& c : soloRadio.choices) c.online.reset();
    CHECK(StopOnlineGap(*shipped.content, soloRadio).find("partner") != std::string::npos);  // solo's own would not go

    const auto loads = [](const std::string& choice) {
        ContentSources src = test::FixtureSources();
        src.stops = R"({"schema_version": 1, "stops": [{"id": "x", "kind": "DEAL", "title": "X", "scene": "X.", "choices": [)" + choice +
                    R"(, {"label": "No", "win": {}}]}]})";
        return Content::LoadFromStrings(src).ok();
    };
    CHECK(loads(R"({"label": "A", "win": {"naira": 1}, "online": {"label": "B", "win": {"naira": 2}}})"));
    CHECK_FALSE(loads(R"({"label": "A", "win": {"naira": 1}, "online": 3})"));                     // not an object
    CHECK_FALSE(loads(R"({"label": "A", "win": {"naira": 1}, "online": {}})"));                    // changes nothing
    CHECK_FALSE(loads(R"({"label": "A", "win": {"naira": 1}, "online": {"lose": {"naira": 0}}})"));  // a sure choice's lose
    CHECK_FALSE(loads(R"({"label": "A", "win": {"naira": 1}, "online": {"label": "B", "pay": 3}})"));  // an unknown key
    CHECK_FALSE(loads(R"({"label": "A", "win": {"naira": 1}, "online": {"win": {"next": {"fight": "ambush", "time_limit": 30}}}})"));
    CHECK(loads(R"({"label": "A", "win": {"naira": 1}, "online": {"win": {"next": {"fight": "ambush", "time_limit": 30}},
                   "fight_win": {"naira": 5, "text": "Won."}}})"));
    CHECK_FALSE(loads(R"({"label": "A", "win": {"naira": 1}, "online": {"win": {"perk": "no_such_perk"}}})"));  // its perk checked
}

TEST_CASE("Online stop fights: a fight's swarm and map keep to what the online run may field", "[online-stops][online-stop-fights]") {
    const auto shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    const StopDef* chela = shipped.content->stops().Find("chela");
    REQUIRE(chela);
    CHECK(StopOnlineGap(*shipped.content, *chela).empty());
    const OnlineLimits majini{{"uEm10"}, {}};
    CHECK(StopOnlineGap(*shipped.content, *chela, &majini).find("uEm34") != std::string::npos);
    const OnlineLimits assembly{{}, {0}};
    CHECK(StopOnlineGap(*shipped.content, *chela, &assembly).find("stage 1") != std::string::npos);
    const OnlineLimits both{{"uEm10", "uEm34"}, {0, 1}};
    CHECK(StopOnlineGap(*shipped.content, *chela, &both).empty());
    // Wesker's Test and the Signal Flare since 2026-12-22 (card E), Irving's men since 2026-12-28 (Online: the next batch, R).
    CHECK(StopOnlineGap(*shipped.content, *shipped.content->stops().Find("flare")).empty());
    CHECK(StopOnlineGap(*shipped.content, *shipped.content->stops().Find("irving")).empty());
    // The Executioner's Promise (2026-12-22, card E): online, as its online versions say; "he follows you" as solo's since
    // 2026-12-28 (a named hunter, one of the big ones every PC loads with the stage: economy.json's break_ins.classes).
    const StopDef* promise = shipped.content->stops().Find("executioner");
    REQUIRE(promise);
    CHECK(StopOnlineGap(*shipped.content, *promise).empty());
    StopDef soloPromise = *promise;
    for (auto& c : soloPromise.choices) c.online.reset();
    CHECK(StopOnlineGap(*shipped.content, soloPromise).empty());  // solo's own would go too
    // A named hunter no online arena loads (not one of break_ins.classes): refused.
    soloPromise.choices.back().win.next.break_in_class = "uEm34";
    CHECK(StopOnlineGap(*shipped.content, soloPromise).find("uEm34") != std::string::npos);
}

TEST_CASE("Online stop fights: the stop block crosses in the heartbeat", "[online][online-stop-fights]") {
    aw::Message m;
    m.slot = 0;
    m.senderIsHost = true;
    m.resourcesReady = true;
    m.senderChallenge = 21;
    m.recipientChallenge = 42;
    m.snapshot.phase = rmre5::netprobe::ArenaPhase::Active;
    m.snapshot.sequence = 1;
    m.snapshot.epoch = 99;
    m.snapshot.target = 30;
    m.snapshot.remaining = 30;
    m.snapshot.hud = rmre5::netprobe::ArenaHud{};
    ArenaStop st;
    st.fight = ArenaStop::kAmbush;
    st.timeLimit = 90;
    st.timeLeftTenths = 655;
    st.contract = ArenaStop::kMelee;
    st.contractTarget = 18;
    st.contractCount = 7;
    st.hunterIn = true;
    st.maxHealth = {800, 1000};
    m.snapshot.hud->stop = st;
    aw::Packet packet{};
    REQUIRE(aw::Encode(m, packet));
    CHECK(aw::kPacketSize == 652);  // 640 until the Nightmare block (2026-12-23), 540 until the new enemies' units (2026-12-23), 464 until the named guns, 472 until the perks at work (o-looks)
    CHECK(packet[aw::kStopAt] == 1);
    aw::Message copy;
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    REQUIRE(copy.snapshot.hud);
    REQUIRE(copy.snapshot.hud->stop);
    CHECK(*copy.snapshot.hud->stop == st);
    // A no-hit contract lost.
    st.contract = ArenaStop::kNoHit;
    st.contractTarget = 0;
    st.contractCount = 0;
    st.contractLost = true;
    m.snapshot.hud->stop = st;
    REQUIRE(aw::Encode(m, packet));
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    CHECK(*copy.snapshot.hud->stop == st);

    // Refused: a timed fight without its time, time left past it, a melee contract without its target, a count without
    // one, a lost melee contract, a max health past the ends, an unknown fight.
    const auto refused = [&](auto&& change) {
        auto bad = m;
        change(*bad.snapshot.hud->stop);
        aw::Packet out{};
        return !aw::Encode(bad, out);
    };
    CHECK(refused([](ArenaStop& s) { s.timeLimit = 0; s.timeLeftTenths = 0; }));
    CHECK(refused([](ArenaStop& s) { s.timeLeftTenths = 901; }));
    CHECK(refused([](ArenaStop& s) { s.contract = ArenaStop::kMelee; s.contractLost = false; }));
    CHECK(refused([](ArenaStop& s) { s.contractCount = 3; }));
    CHECK(refused([](ArenaStop& s) { s.contract = ArenaStop::kMelee; s.contractTarget = 18; }));
    CHECK(refused([](ArenaStop& s) { s.maxHealth[1] = 99; }));
    CHECK(refused([](ArenaStop& s) { s.maxHealth[0] = 4001; }));
    CHECK(refused([](ArenaStop& s) { s.fight = 4; }));
    CHECK(refused([](ArenaStop& s) { s.contract = 4; s.contractLost = false; }));
    // The Executioner's Promise (2026-12-22, card E): his men left and in all, in a champion fight's block only.
    {
        ArenaStop men;
        men.fight = ArenaStop::kChampion;
        men.contract = ArenaStop::kGuards;
        men.contractTarget = 18;
        men.contractCount = 5;
        CHECK(rmre5::netprobe::ValidStop(men));
        auto sent = m;
        sent.snapshot.hud->stop = men;
        aw::Packet out{};
        REQUIRE(aw::Encode(sent, out));
        aw::Message back;
        REQUIRE(aw::Decode(out.data(), out.size(), back));
        REQUIRE(back.snapshot.hud->stop);
        CHECK(*back.snapshot.hud->stop == men);
        men.contractCount = 0;  // his men down: one hit
        CHECK(rmre5::netprobe::ValidStop(men));
        const auto bad = [&](auto&& change) {
            ArenaStop s = men;
            change(s);
            return !rmre5::netprobe::ValidStop(s);
        };
        CHECK(bad([](ArenaStop& s) { s.contractCount = 19; }));                  // more left than he had
        CHECK(bad([](ArenaStop& s) { s.contractTarget = 0; }));                  // no men in all
        CHECK(bad([](ArenaStop& s) { s.fight = ArenaStop::kNoFight; }));         // no champion fight
        CHECK(bad([](ArenaStop& s) { s.contractLost = true; }));                 // a no-hit's flag
        CHECK(bad([](ArenaStop& s) { s.contract = ArenaStop::kNoHit; }));        // a no-hit contract with a count
    }
    // The Quartermaster's Bet (2026-12-22, card E): the Naira a round and the team's rounds kept, its drops off.
    {
        ArenaStop bet;
        bet.contract = ArenaStop::kRounds;
        bet.contractTarget = 100;
        bet.contractCount = 64;
        bet.noAmmo = true;
        bet.noHerbs = true;
        CHECK(rmre5::netprobe::ValidStop(bet));
        auto sent = m;
        sent.snapshot.hud->stop = bet;
        aw::Packet out{};
        REQUIRE(aw::Encode(sent, out));
        CHECK(out[aw::kStopAt + 3] == 24);
        aw::Message back;
        REQUIRE(aw::Decode(out.data(), out.size(), back));
        REQUIRE(back.snapshot.hud->stop);
        CHECK(*back.snapshot.hud->stop == bet);
        bet.noHerbs = false;  // Take the bet: ammo alone
        sent.snapshot.hud->stop = bet;
        REQUIRE(aw::Encode(sent, out));
        REQUIRE(aw::Decode(out.data(), out.size(), back));
        CHECK(back.snapshot.hud->stop->noAmmo);
        CHECK_FALSE(back.snapshot.hud->stop->noHerbs);
        ArenaStop noPay = bet;
        noPay.contractTarget = 0;  // a bet that pays nothing a round
        CHECK_FALSE(rmre5::netprobe::ValidStop(noPay));
        for (const int rounds : {1000, 1001, 1200, 65535, 65536, 72000, 359964, ArenaStop::kMaxRounds}) {
            sent.snapshot.hud->stop->contractCount = rounds;
            REQUIRE(aw::Encode(sent, out));
            REQUIRE(aw::Decode(out.data(), out.size(), back));
            CHECK(back.snapshot.hud->stop->contractCount == rounds);
            CHECK(back.snapshot.hud->stop->contractTarget == bet.contractTarget);
        }
        sent.snapshot.hud->stop->contractCount = ArenaStop::kMaxRounds + 1;
        CHECK_FALSE(aw::Encode(sent, out));
        sent.snapshot.hud->stop->contractCount = -1;
        CHECK_FALSE(aw::Encode(sent, out));
        ArenaStop highRate = bet;
        highRate.contractTarget = 1001;
        CHECK_FALSE(rmre5::netprobe::ValidStop(highRate));
        ArenaStop melee = bet;
        melee.contract = ArenaStop::kMelee;
        melee.contractTarget = 500;
        melee.contractCount = 1000;
        CHECK(rmre5::netprobe::ValidStop(melee));
        melee.contractTarget = 501;
        CHECK_FALSE(rmre5::netprobe::ValidStop(melee));
        melee.contractTarget = 500;
        melee.contractCount = 1001;
        CHECK_FALSE(rmre5::netprobe::ValidStop(melee));
    }
    // Wesker's Test (2026-12-22, card E): what the hands may hold, the flags byte's 32 (the knife) or 64 (handguns).
    {
        ArenaStop rule;
        for (const std::uint8_t r : {std::uint8_t{1}, std::uint8_t{2}}) {
            INFO("rule " << int(r));
            rule.rule = r;
            CHECK(rmre5::netprobe::ValidStop(rule));
            auto sent = m;
            sent.snapshot.hud->stop = rule;
            aw::Packet out{};
            REQUIRE(aw::Encode(sent, out));
            CHECK(out[aw::kStopAt + 3] == (r == 1 ? 32 : 64));
            aw::Message back;
            REQUIRE(aw::Decode(out.data(), out.size(), back));
            REQUIRE(back.snapshot.hud->stop);
            CHECK(*back.snapshot.hud->stop == rule);
            CHECK(rmre5::online_rule::FromWire(back.snapshot.hud->stop->rule) ==
                  (r == 1 ? rmre5::weaponsrule::Rule::Knife : rmre5::weaponsrule::Rule::Handguns));
            out[aw::kStopAt + 3] = 96;  // both rules at once
            CHECK_FALSE(aw::Decode(out.data(), out.size(), back));
        }
        rule.rule = 3;
        CHECK_FALSE(rmre5::netprobe::ValidStop(rule));
    }
    // 128: a stop's supply drop came with the arena (Josh on the Radio online, 2026-12-28; 4 the gift, 8 and 16 the
    // Quartermaster's Bet, 32 and 64 Wesker's Test): every bit of the flags byte is one now.
    {
        ArenaStop drop;
        drop.drop = true;
        CHECK(rmre5::netprobe::ValidStop(drop));
        auto sent = m;
        sent.snapshot.hud->stop = drop;
        aw::Packet out{};
        REQUIRE(aw::Encode(sent, out));
        CHECK(out[aw::kStopAt + 3] == 128);
        aw::Message back;
        REQUIRE(aw::Decode(out.data(), out.size(), back));
        REQUIRE(back.snapshot.hud->stop);
        CHECK(*back.snapshot.hud->stop == drop);
    }
    auto stray = packet;
    stray[aw::kStopAt + 1] = 9;  // an unknown fight
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));
    // None sent: the block empty, and a stray byte in an empty block refused.
    m.snapshot.hud->stop.reset();
    REQUIRE(aw::Encode(m, packet));
    for (std::size_t i = aw::kStopAt; i < aw::kStopAt + aw::kStopSize; ++i) CHECK(packet[i] == 0);
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    CHECK_FALSE(copy.snapshot.hud->stop);
    packet[aw::kStopAt + 5] = 1;
    CHECK_FALSE(aw::Decode(packet.data(), packet.size(), copy));
}

TEST_CASE("Online stop fights: Elite Ambush loads its fight for both and ends on the host's time with its prize",
          "[online-stops][online-stop-fights]") {
    OnlineStopRun run(OnlyStop("ambush"));
    auto& host = *run.host;
    const int arenaBefore = host.controller()->state().arena_index;
    run.Choose(0);
    REQUIRE(host.LastStop()->fight == "ambush");
    // No route vote after it: the stop's own node is the next arena, the route voted to reach it goes on.
    CHECK(host.phase() == Phase::RouteSelection);
    CHECK(host.controller()->state().route_chosen);
    run.NextArena();
    CHECK(host.controller()->state().arena_index == arenaBefore + 1);
    const StopArenaMods* stop = host.ArenaStop();
    REQUIRE(stop);
    CHECK(stop->fight == "ambush");
    const double start = run.now;
    REQUIRE(host.TimeLeft(start + 10.0));
    CHECK(*host.TimeLeft(start + 10.0) == Catch::Approx(80.0).margin(0.5));
    CHECK_FALSE(host.EndOnTime(start + 10.0));
    // The heartbeat names the fight and its time for the partner's PC.
    const auto hud = host.CombatHud(start + 10.0);
    REQUIRE(hud);
    REQUIRE(hud->stop);
    CHECK(hud->stop->fight == ArenaStop::kAmbush);
    CHECK(hud->stop->timeLimit == 90);
    CHECK(hud->stop->timeLeftTenths == Catch::Approx(800).margin(5));
    CHECK(rmre5::netprobe::ValidStop(*hud->stop));
    // Its enemies: an online run's budget, co-op's crowd up to what the heartbeat lists.
    CHECK(host.controller()->state().arenas.back().budget == kOnlineTimedBudget);
    double t = start;
    const auto spawned = SpawnSome(host, t, 8);
    CHECK_FALSE(spawned.empty());
    CHECK(host.remaining() > 0);
    CHECK(host.FinishArena(start + 20.0).code() == ErrorCode::ArenaNotComplete);
    // Its time up: cleared with the enemies left standing, its prize paid.
    const std::int64_t before = host.controller()->state().supplies.balance();
    REQUIRE(host.EndOnTime(start + 91.0));
    CHECK(host.endingOnTime());
    const auto done = host.FinishArena(start + 91.0);
    REQUIRE(done.ok());
    CHECK_FALSE(host.endingOnTime());
    CHECK(host.controller()->state().supplies.balance() >= before + 4000);
    CHECK(host.phase() == Phase::ArenaResults);
    // The next arena is an ordinary one.
    run.now = start + 92.0;
    run.ToRoute();
    run.NextArena();
    CHECK(host.ArenaStop()->fight.empty());
    CHECK_FALSE(host.TimeLeft(run.now + 1.0));
    CHECK_FALSE(host.EndOnTime(run.now + 1000.0));
}

TEST_CASE("Online stop fights: Chela's Dream on The Mines, Reapers alone, at co-op's numbers", "[online-stops][online-stop-fights]") {
    {
        // A session without a map pool plays its one stage: no dream on The Mines (BeginNextArena could not load it).
        HostSession lone(OnlyStop("chela"), Profile{}, Capabilities::All());
        bool started = false;
        for (std::uint64_t seed = 1; seed < 20 && !started; ++seed)
            started = lone.Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, seed, 0, 1).ok();
        REQUIRE(started);
        CHECK(lone.controller()->Stops().stops.empty());
        REQUIRE(lone.controller()->StopsLeftOut().size() == 1);
        CHECK(lone.controller()->StopsLeftOut()[0].second.find("stage 1") != std::string::npos);
    }
    OnlineStopRun run(OnlyStop("chela"), {0, 1});
    auto& host = *run.host;
    run.Choose(1);  // half the dream: 30 seconds
    REQUIRE(host.LastStop()->fight == "swarm");
    CHECK(host.controller()->PlannedMapKey() == 1);
    run.NextArena();
    REQUIRE(host.ArenaStop());
    CHECK(host.ArenaStop()->fight == "swarm");
    CHECK(*host.TimeLeft(run.now) == Catch::Approx(30.0).margin(0.5));
    double t = run.now;
    const auto spawned = SpawnSome(host, t, 6);
    REQUIRE_FALSE(spawned.empty());
    for (const auto& r : spawned) CHECK(r.unit_class == "uEm34");
    const auto hud = host.CombatHud(t);
    REQUIRE(hud);
    REQUIRE(hud->stop);
    CHECK(hud->stop->fight == ArenaStop::kSwarm);
    CHECK(hud->stop->timeLimit == 30);
    REQUIRE(host.EndOnTime(run.now + 31.0));
    REQUIRE(host.FinishArena(run.now + 31.0).ok());
}

TEST_CASE("Online stop fights: Shade in the Ruins' Pray gives both players four choices, once", "[online-stops][online-stop-fights]") {
    OnlineStopRun run(OnlyStop("ruins"));
    auto& host = *run.host;
    run.Choose(1);
    CHECK(host.controller()->state().next_reward_choices == 4);
    run.NextArena();
    run.ClearAll();
    REQUIRE(host.FinishArena(run.now).ok());
    REQUIRE(run.Do(0, CommandKind::ResultsReady).status.ok());
    REQUIRE(run.Do(1, CommandKind::ResultsReady).status.ok());
    for (int seat = 0; seat < 2; ++seat) {
        INFO("seat " << seat);
        const auto snapshot = host.SnapshotForSeat(seat, run.now);
        REQUIRE(snapshot);
        CHECK(snapshot->reward_offers.size() == 4);
    }
    CHECK(host.controller()->state().next_reward_choices == 0);
    REQUIRE(run.Do(0, CommandKind::ChooseReward, 3).status.ok());  // the fourth row
    REQUIRE(run.Do(1, CommandKind::ChooseReward, 3).status.ok());
    for (int s = 0; s < 2; ++s) {
        if (const auto rewards = host.PendingGrantsForSeat(s)) REQUIRE(host.AcknowledgeGrants(s, rewards->revision));
    }
    REQUIRE(run.Do(0, CommandKind::LeaveShop).status.ok());
    REQUIRE(run.Do(1, CommandKind::LeaveShop).status.ok());
}

TEST_CASE("Online stop fights: the Bounty Board's melee contract counts both players' melee kills", "[online-stops][online-stop-fights]") {
    OnlineStopRun run(OnlyStop("bounty"));
    auto& host = *run.host;
    const std::int64_t before = host.controller()->state().supplies.balance();
    run.Choose(0);
    CHECK(host.controller()->state().supplies.balance() == before - 2000);  // the deposit, once for the team
    run.NextArena();
    REQUIRE(host.ArenaStop());
    CHECK(host.ArenaStop()->contract == "melee");
    CHECK(host.ArenaStop()->contract_target == 18);
    // The host's melee kill, then the guest's (no player credited; the kill the host saw held in a melee move).
    double t = run.now;
    auto spawned = SpawnSome(host, t, 2);
    REQUIRE(spawned.size() >= 2);
    KillEvent mine;
    mine.now = t;
    mine.by_player = true;
    mine.was_melee = true;
    mine.enemy_class = spawned[0].unit_class;
    REQUIRE(host.Killed(spawned[0].ticket, 0, mine).counted);
    CHECK(host.ContractMeleeKills() == 1);
    KillEvent theirs;
    theirs.now = t + 0.1;
    theirs.enemy_class = spawned[1].unit_class;
    theirs.grant_seat_effects = false;  // nobody's kill (OnlineStageCombat::CountDeath), its card the guest's
    theirs.card = KillEvent::CardFacts{};
    theirs.card->seat = 1;
    theirs.card->melee = true;
    REQUIRE(host.Killed(spawned[1].ticket, -1, theirs).counted);
    CHECK(host.ContractMeleeKills() == 2);
    const auto hud = host.CombatHud(t);
    REQUIRE(hud);
    REQUIRE(hud->stop);
    CHECK(hud->stop->contract == ArenaStop::kMelee);
    CHECK(hud->stop->contractCount == 2);
    CHECK(hud->stop->contractTarget == 18);
    CHECK(hud->stop->fight == ArenaStop::kNoFight);
    CHECK(hud->stop->timeLimit == 0);
    // The rest in melee: done at 18 or more, the team's pay.
    for (std::size_t i = 2; i < spawned.size(); ++i) {
        KillEvent kill;
        kill.now = t + 0.2;
        kill.by_player = true;
        kill.was_melee = true;
        kill.enemy_class = spawned[i].unit_class;
        REQUIRE(host.Killed(spawned[i].ticket, static_cast<int>(i % 2), kill).counted);
    }
    CHECK(host.ContractMeleeKills() == static_cast<int>(spawned.size()));
    run.now = t + 1.0;
    run.ClearAll(true);
    const int count = host.ContractMeleeKills();
    const std::int64_t mid = host.controller()->state().supplies.balance();
    REQUIRE(host.FinishArena(run.now).ok());
    if (count >= 18) CHECK(host.controller()->state().supplies.balance() >= mid + 8000);
    else CHECK(host.controller()->state().supplies.balance() < mid + 8000);
}

TEST_CASE("Online stop fights: the Bounty Board's no-hit contract is lost when either player is hit", "[online-stops][online-stop-fights]") {
    OnlineStopRun run(OnlyStop("bounty"));
    auto& host = *run.host;
    run.Choose(1);
    run.NextArena();
    REQUIRE(host.ArenaStop());
    CHECK(host.ArenaStop()->contract == "no_hit");
    CHECK_FALSE(host.ContractLost());
    host.ObserveHealth(1, 1000, 1000, run.now);
    host.ObserveHealth(1, 1000, 1000, run.now + 0.5);
    CHECK_FALSE(host.ContractLost());
    auto hud = host.CombatHud(run.now + 0.5);
    REQUIRE(hud);
    REQUIRE(hud->stop);
    CHECK(hud->stop->contract == ArenaStop::kNoHit);
    CHECK_FALSE(hud->stop->contractLost);
    host.ObserveHealth(1, 900, 1000, run.now + 1.0);  // the guest hit
    CHECK(host.ContractLost());
    hud = host.CombatHud(run.now + 1.0);
    REQUIRE(hud);
    CHECK(hud->stop->contractLost);
}

TEST_CASE("Online stop fights: Uroboros Sample's strain sets each player's max health, its clamp no hit", "[online-stops][online-stop-fights]") {
    OnlineStopRun run(OnlyStop("sample"));
    auto& host = *run.host;
    CHECK(host.MaxHealthShare(0) == 1.0);
    run.Choose(0);
    CHECK(host.MaxHealthShare(0) == Catch::Approx(0.8));
    CHECK(host.MaxHealthShare(1) == Catch::Approx(0.8));
    run.NextArena();
    const auto hud = host.CombatHud(run.now);
    REQUIRE(hud);
    REQUIRE(hud->stop);
    CHECK(hud->stop->maxHealth == std::array<std::uint16_t, 2>{800, 800});
    CHECK(hud->stop->fight == ArenaStop::kNoFight);
    CHECK(rmre5::netprobe::ValidStop(*hud->stop));
    // The guest's PC lowers its player's health to the share: no hit on the host.
    const auto hits = [&](int seat) {
        int n = -1;
        REQUIRE(host.WithSeatRun(seat, [&](const RunController& rc) { n = rc.state().arenas.back().hits; }));
        return n;
    };
    host.ObserveHealth(1, 1000, 1000, run.now);
    host.ObserveHealth(1, 800, 1000, run.now + 0.2);
    CHECK(hits(1) == 0);
    host.ObserveHealth(1, 700, 1000, run.now + 0.4);  // then a hit is one
    CHECK(hits(1) == 1);
    // This PC makes the same change to its copy (2026-12-20): the new maximum is no hit, and a hit that lands on the share of
    // it (640 of 800) is one.
    host.ObserveHealth(1, 700, 800, run.now + 0.6, true);
    CHECK(hits(1) == 1);
    host.ObserveHealth(1, 640, 800, run.now + 0.8, true);
    CHECK(hits(1) == 2);
    // The host's own player too, changed before its first reading.
    const int before = hits(0);
    host.ObserveHealth(0, 800, 800, run.now, true);
    CHECK(hits(0) == before);
    host.ObserveHealth(0, 640, 800, run.now + 0.2, true);
    CHECK(hits(0) == before + 1);
}

// Since 2026-12-23 (desk new-enemies-online) the hunter is one of the run's big ones, as solo's (RunController::PickHunter): planned
// on the next arena's node, so both PCs load it with the stage (the intermission view's extras); until then the arena map's own
// heavyweight, which the core still falls back to.
TEST_CASE("Online stop fights: Hunted's big one breaks in at the start, one of the run's big ones", "[online-stops][online-stop-fights]") {
    OnlineStopRun run(OnlyStop("hunted"));
    auto& host = *run.host;
    run.Choose(0);
    run.NextArena();
    CHECK_FALSE(host.hunterIn());
    double t = run.now;
    bool sawHunter = false;
    for (int n = 0; n < 20 && !sawHunter; ++n, t += 1.0) {
        for (const auto& request : host.Tick(t, kPlayers)) {
            REQUIRE(host.Spawned(request.ticket));
            if (request.break_in) {
                sawHunter = true;
                CHECK(request.hp > 0);
                CHECK_FALSE(request.break_in_name.empty());
                const auto& classes = host.controller()->content().economy().break_ins.classes;
                CHECK(std::find(classes.begin(), classes.end(), request.unit_class) != classes.end());
                const auto planned = host.controller()->PlannedBreakIn();  // the node's, which the view's extras name
                REQUIRE(planned);
                CHECK(request.unit_class == planned->unit_class);
            }
        }
    }
    REQUIRE(sawHunter);
    CHECK(host.hunterIn());
    const auto hud = host.CombatHud(t);
    REQUIRE(hud);
    REQUIRE(hud->stop);
    CHECK(hud->stop->hunterIn);
}

// Josh on the Radio's drop online (2026-12-28, Online: the next batch, R): solo's, at the next arena's start (it was handed out at
// the stop until then): each player's spray and two grenades in their own bag (the host's TakeArenaGifts, the guest's in the
// heartbeat's items), the heartbeat's stop block saying it came (each PC's notice).
TEST_CASE("Online stop fights: Josh's drop is each player's, at the next arena's start", "[online-stops][online-stop-fights]") {
    OnlineStopRun run(OnlyStop("radio"), {}, {"sheva", "sheva_bsaa"}, true);
    auto& host = *run.host;
    run.Choose(1);
    CHECK(host.LastStop()->items == std::array<std::size_t, 4>{0, 0, 0, 0});  // nothing at the stop
    const std::vector<std::pair<std::int64_t, int>> drop{{772, 1}, {262, 2}};
    CHECK(host.controller()->state().stop_next.supply_drop == drop);
    for (int seat = 0; seat < 2; ++seat) CHECK(host.TakeArenaGifts(seat).empty());
    CHECK_FALSE(host.DropArena());
    run.NextArena();
    CHECK(host.DropArena());
    CHECK_FALSE(host.GiftArena());
    for (int seat = 0; seat < 2; ++seat) {
        INFO("seat " << seat);
        const auto given = host.TakeArenaGifts(seat);
        REQUIRE(given.size() == 2);
        CHECK(given[0].game_item == 772);
        CHECK(given[0].count == 1);
        CHECK(given[1].game_item == 262);
        CHECK(given[1].count == 2);
        for (const auto& g : given) CHECK(g.source == "stop_drop");
        CHECK(host.TakeArenaGifts(seat).empty());  // once
    }
    const auto hud = host.CombatHud(run.now);
    REQUIRE(hud);
    REQUIRE(hud->stop);
    CHECK(hud->stop->drop);
    CHECK_FALSE(hud->stop->gift);
    // The arena after it brings none.
    run.ClearAll();
    REQUIRE(host.FinishArena(run.now).ok());
    run.ToRoute();
    run.NextArena();
    CHECK_FALSE(host.DropArena());
    for (int seat = 0; seat < 2; ++seat) CHECK(host.TakeArenaGifts(seat).empty());
}

// Irving's Loan online (2026-12-28, Online: the next batch, R; the user: "Each player gets 10,000 and a 15,000 debt in their own
// Naira; if either leaves theirs unpaid, Irving's men break into the next two arenas for both."): each wallet gets the whole Naira
// and owes it whole (RunController::LoanEach), each player's own shop after the third arena takes theirs, the one short gives
// every Naira they have, and his men come for both, once. Both PCs see what is owed on the map and in the shop (the view's
// LoanBlock, format 20), named from their own stops.json.
TEST_CASE("Online stop fights: Irving's Loan, each player's own Naira lent and owed, one short brings his men for both",
          "[online-stops][online-stop-fights][loan]") {
    namespace im = rmre5::online_intermission;
    // A long run (8 arenas): a short one has no three arenas after its stops for the loan to fall due in.
    OnlineStopRun run(OnlyStop("irving", 0.3), {}, {"sheva", "sheva_bsaa"}, true, "long");
    auto& host = *run.host;
    const auto& st = host.controller()->state();
    const auto view = [&](int seat) {
        auto v = im::RunView(host, seat, run.now);
        REQUIRE(v);
        v->epoch = 10;
        v->revision = 1;
        // ... as the other PC reads it.
        im::wire::Body body{};
        REQUIRE(im::wire::EncodeBody(*v, body));
        im::View back;
        REQUIRE(im::wire::DecodeBody(body, 10, 1, back));
        CHECK(back.loan == v->loan);
        return back;
    };
    const auto withRun = [&](int seat, auto&& f) {
        auto& rc = const_cast<RunController&>(*host.controller());
        SeatScope scope(rc, seat);
        REQUIRE(scope.ok());
        f(rc);
    };
    const std::array<std::int64_t, 2> before{host.SeatSupplies(0), host.SeatSupplies(1)};
    REQUIRE(run.Do(0, CommandKind::VoteRoute, run.stopRoute).status.ok());
    REQUIRE(run.Do(1, CommandKind::VoteRoute, run.stopRoute).status.ok());
    REQUIRE(host.phase() == Phase::Stop);
    {
        const im::View v = view(1);
        REQUIRE(v.count == 3);
        CHECK(v.rows[0].enabled);
        CHECK(v.rows[0].detail == "each of you gets it and pays it back");
        CHECK(v.rows[1].detail == "each of you gets it and pays it back");
        CHECK_FALSE(v.loan.Any());
    }
    REQUIRE(run.Do(0, CommandKind::VoteStop, 0).status.ok());
    REQUIRE(run.Do(1, CommandKind::VoteStop, 0).status.ok());
    run.Deliver();
    REQUIRE(host.LastStop());
    CHECK(host.LastStop()->split.find("10000 Naira lent") != std::string::npos);
    // The whole 10,000 in each wallet, the whole 15,000 owed by each.
    CHECK(host.SeatSupplies(0) == before[0] + 10000);
    CHECK(host.SeatSupplies(1) == before[1] + 10000);
    CHECK(st.loan.due == 15000);
    CHECK(st.loan.arenas == 3);
    CHECK(st.loan.stop == "irving");
    CHECK(st.loan.choice == 0);
    CHECK(st.loan.unpaid.find("both") != std::string::npos);  // the online version's lines
    const std::string owed = "Irving wants " + NairaText(15000) + " each";
    for (int seat = 0; seat < 2; ++seat) {
        const im::View v = view(seat);
        CHECK(v.loan.stop == 1);
        CHECK(v.loan.choice == 1);
        CHECK(v.loan.due == 15000);
        CHECK(v.loan.arenas == 3);
        CHECK(v.loan.collectors == 0);
        CHECK(v.loan.flags == im::kLoanEach);
        CHECK(rmre5::online_loan::Line(*run.content, v.loan) == owed + " in 3 arenas");
    }
    // A save in between keeps it.
    {
        RunState back;
        REQUIRE(ParseRunResume(SerializeRunResume(st), back).ok());
        CHECK(back.loan.stop == "irving");
        CHECK(back.loan.choice == 0);
        CHECK(back.loan.due == 15000);
    }
    // Three arenas; the shops between them take nothing.
    for (int arena = 1; arena <= 3; ++arena) {
        INFO("arena " << arena);
        run.NextArena();
        // A second loan waits until this one is done (none here: one stop, never again on the next layer).
        run.ClearAll();
        REQUIRE(host.FinishArena(run.now).ok());
        CHECK(st.loan.arenas == 3 - arena);
        CHECK(st.loan.due == 15000);
        if (arena < 3) {
            run.ToRoute();
            CHECK(st.loan.due == 15000);
            CHECK(st.loan_settled == 0);
            if (arena == 2) CHECK(rmre5::online_loan::Line(*run.content, view(0).loan) == owed + " after the next arena");
        }
    }
    // The host's player has it; the guest has 300 Naira, short.
    withRun(0, [](RunController& rc) { REQUIRE(rc.DevGrantSupplies(20000).ok()); });
    withRun(1, [](RunController& rc) {
        REQUIRE(rc.AdjustSupplies(300 - rc.state().supplies.balance(), "test").ok());
    });
    REQUIRE(host.SeatSupplies(1) == 300);
    run.now += 1.0;
    REQUIRE(run.Do(0, CommandKind::ResultsReady).status.ok());
    REQUIRE(run.Do(1, CommandKind::ResultsReady).status.ok());
    // The host's player's shop: theirs taken whole, before they buy anything; the guest's still owed.
    std::int64_t hostHad = 0;
    REQUIRE(run.Do(0, CommandKind::ChooseReward).status.ok());
    if (const auto rewards = host.PendingGrantsForSeat(0)) REQUIRE(host.AcknowledgeGrants(0, rewards->revision));
    CHECK(st.loan_settled == 1);
    CHECK(st.loan_short == 0);
    CHECK(st.loan.due == 15000);  // the guest's, still
    CHECK(st.loan_collectors == 0);
    hostHad = host.SeatSupplies(0);
    CHECK(hostHad >= 20000 - 15000);
    {
        // (The guest's PC is on its reward screen, no view of the intermission's: theirs is still owed, at their shop.)
        const im::View mine = view(0);
        CHECK(mine.loan.due == 0);
        CHECK(mine.loan.flags == (im::kLoanEach | im::kLoanPaid));
        CHECK(rmre5::online_loan::Line(*run.content, mine.loan).empty());
        im::View theirs = mine;
        theirs.loan.due = 15000;
        theirs.loan.flags = im::kLoanEach;
        CHECK(rmre5::online_loan::Line(*run.content, theirs.loan) == owed + " at the next shop");
        const auto lines = rmre5::online_loan::LoanOf(*run.content, mine.loan);
        REQUIRE(lines);
        CHECK(lines->paid == "Irving's man takes the 15,000 Naira you owe before you shop. You are square.");
    }
    // The guest's shop: short, every Naira they have goes (a Naira reward's too), and his men come for both, once.
    REQUIRE(run.Do(1, CommandKind::ChooseReward).status.ok());
    if (const auto rewards = host.PendingGrantsForSeat(1)) REQUIRE(host.AcknowledgeGrants(1, rewards->revision));
    CHECK(host.SeatSupplies(1) == 0);
    CHECK(host.SeatSupplies(0) == hostHad);  // the partner's wallet untouched
    CHECK(st.loan_settled == 3);
    CHECK(st.loan_short == 2);
    CHECK_FALSE(st.loan.Any());
    CHECK(st.loan_collectors == 2);
    for (int seat = 0; seat < 2; ++seat) {
        const im::View v = view(seat);
        CHECK(v.loan.due == 0);
        CHECK(v.loan.collectors == 2);
        CHECK(v.loan.flags == (im::kLoanEach | im::kLoanShort | (seat == 0 ? im::kLoanPaid : 0)));
        CHECK(rmre5::online_loan::Line(*run.content, v.loan) == "Irving's men break into the next 2 arenas");
    }
    for (int s = 0; s < 2; ++s) REQUIRE(run.Do(s, CommandKind::LeaveShop).status.ok());
    // His men break into the next arena (a big one planned on its node, which both PCs load), for both: the route to an arena
    // with no big one of its own (one with its own makes them wait for the next).
    {
        const auto& next = st.run_map.layers.at(static_cast<std::size_t>(st.map_layer + 1));
        const auto& choices = host.controller()->RouteChoices();
        std::size_t route = choices.size();
        for (std::size_t i = 0; i < choices.size() && route == choices.size(); ++i) {
            if (choices[i].node < 0) continue;
            const RunMapNode& n = next[static_cast<std::size_t>(choices[i].node)];
            const MapDef* map = run.content->FindMapByStage(n.map_key);
            if (!n.stop && !n.champion && n.break_in.empty() && map != nullptr && !map->boss) route = i;
        }
        REQUIRE(route < choices.size());
        REQUIRE(run.Do(0, CommandKind::VoteRoute, route).status.ok());
        REQUIRE(run.Do(1, CommandKind::VoteRoute, route).status.ok());
    }
    run.NextArena();
    CHECK(st.loan_settled == 0);  // said in its intermission alone
    CHECK(st.loan_short == 0);
    REQUIRE(host.ArenaStop());
    CHECK(st.loan_collectors == 1);
    CHECK(host.ArenaStop()->collectors == "Irving");
    const auto& taken = st.run_map.layers.at(static_cast<std::size_t>(st.map_layer));
    CHECK_FALSE(taken.at(static_cast<std::size_t>(st.map_node)).break_in.empty());
}

// The loan's block in the intermission's view (format 20): none at all or a whole one; refused past a run's arenas, with an
// unknown flag, each player's share without own wallets, paid with something still owed.
// ... and with one purse for both (a run saved before own wallets, 2026-12-21, and continued): the loan's online lines lend to each
// and the core would lend once to the team, so both loan choices are greyed with why and their votes refused; Refuse stays.
TEST_CASE("Online stop fights: Irving's Loan is closed in a run with one purse for both", "[online-stops][online-stop-fights][loan]") {
    namespace im = rmre5::online_intermission;
    OnlineStopRun run(OnlyStop("irving", 0.3), {}, {"sheva", "sheva_bsaa"}, false, "long");
    auto& host = *run.host;
    const auto& st = host.controller()->state();
    REQUIRE_FALSE(st.own_wallets);
    const std::int64_t before = host.controller()->TeamSupplies();
    REQUIRE(run.Do(0, CommandKind::VoteRoute, run.stopRoute).status.ok());
    REQUIRE(run.Do(1, CommandKind::VoteRoute, run.stopRoute).status.ok());
    REQUIRE(host.phase() == Phase::Stop);
    for (int seat = 0; seat < 2; ++seat) {
        INFO("seat " << seat);
        const auto v = im::RunView(host, seat, run.now);
        REQUIRE(v);
        REQUIRE(v->count == 3);
        CHECK_FALSE(v->rows[0].enabled);
        CHECK_FALSE(v->rows[1].enabled);
        CHECK(v->rows[0].detail == rmre5::online_stops::kSharedPurseLoanText);
        CHECK(v->rows[1].detail == rmre5::online_stops::kSharedPurseLoanText);
        CHECK(v->rows[2].enabled);  // Refuse
    }
    CHECK_FALSE(run.Do(0, CommandKind::VoteStop, 0).status.ok());
    CHECK_FALSE(run.Do(1, CommandKind::VoteStop, 1).status.ok());
    REQUIRE(run.Do(0, CommandKind::VoteStop, 2).status.ok());
    REQUIRE(run.Do(1, CommandKind::VoteStop, 2).status.ok());
    run.Deliver();
    CHECK_FALSE(st.loan.Any());
    CHECK(host.controller()->TeamSupplies() == before);
}

TEST_CASE("Online stop fights: the view's loan block crosses whole and only as it can be", "[online][online-stop-fights][loan]") {
    namespace im = rmre5::online_intermission;
    im::View v;
    v.epoch = 10;
    v.revision = 1;
    v.phase = im::Phase::Waiting;
    v.status = "Your partner is shopping.";
    v.ownWallets = true;
    v.loan = {3, 1, 2, 0, im::kLoanEach, 15000};
    REQUIRE(im::wire::ValidView(v));
    im::wire::Body body{};
    REQUIRE(im::wire::EncodeBody(v, body));
    CHECK(body[im::wire::kLoanOffset] == 3);
    CHECK(body[im::wire::kLoanOffset + 4] == im::kLoanEach);
    im::View back;
    REQUIRE(im::wire::DecodeBody(body, 10, 1, back));
    CHECK(back == v);
    const auto refused = [&](auto&& change) {
        im::View bad = v;
        change(bad);
        return !im::wire::ValidView(bad);
    };
    CHECK_FALSE(refused([](im::View&) {}));
    CHECK(refused([](im::View& b) { b.loan.choice = 0; }));
    CHECK(refused([](im::View& b) { b.loan.arenas = 25; }));
    CHECK(refused([](im::View& b) { b.loan.collectors = 25; }));
    CHECK(refused([](im::View& b) { b.loan.flags = 8; }));
    CHECK(refused([](im::View& b) { b.ownWallets = false; }));
    CHECK(refused([](im::View& b) { b.loan.flags |= im::kLoanPaid; }));  // paid, and 15,000 still owed
    CHECK(refused([](im::View& b) { b.loan = {}; b.loan.due = 5; }));  // no stop, something owed
    CHECK_FALSE(refused([](im::View& b) { b.loan.due = 0; b.loan.flags |= im::kLoanPaid | im::kLoanShort; }));
    // A forged reserved byte.
    im::wire::Body forged = body;
    forged[im::wire::kLoanOffset + 9] = 1;
    CHECK_FALSE(im::wire::DecodeBody(forged, 10, 1, back));
}

// The Champion's Credits online (2026-12-20): each PC banks a stop's Credits with the arena after it (its fight's prize when
// that arena is cleared), and a profile takes only the stops' own amounts.
TEST_CASE("Online stop fights: a stop's Credits bank with the arena after it, only the stops' own amounts",
          "[online-stops][online-stop-fights][persistence]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& economy = loaded.content->economy().credits;
    const auto credits = std::llround((economy.per_kill * 10.0 + economy.per_arena_clear * economy.rating_mult[3]) *
                                      loaded.content->routes().front().credit_mult);
    test::TempDir dir("online-stop-credits");
    ProfileStore store(dir.path() / "profile.json");
    constexpr std::uint64_t epoch = 5151;
    {
        test::Harness h(loaded.content, {}, Capabilities::All(), &store);
        OnlineArenaEarnings forged{10, 10, credits, Rating::C, false};
        forged.stop_credits = 31;  // no stop pays that
        CHECK_FALSE(h.rc.RecordOnlineEarnings(epoch, "chris", 1, forged).ok());
        forged.stop_credits = -15;
        CHECK_FALSE(h.rc.RecordOnlineEarnings(epoch, "chris", 1, forged).ok());
        REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", 1, OnlineArenaEarnings{10, 10, credits, Rating::C, false}).ok());
        OnlineArenaEarnings lair{10, 10, credits, Rating::C, false};
        lair.stop_credits = 15;  // The Champion's lair marked for the BSAA
        REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", 2, lair).ok());
        OnlineArenaEarnings fight{10, 10, credits, Rating::C, false};
        fight.stop_credits = 30;  // its fight won
        REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", 3, fight).ok());
    }
    const auto reloaded = store.Load();
    REQUIRE(reloaded.profile.online_run);
    const auto& arenas = reloaded.profile.online_run->arenas;
    REQUIRE(arenas.size() == 3);
    CHECK(arenas[0].stop_credits == 0);
    CHECK(arenas[1].stop_credits == 15);
    CHECK(arenas[2].stop_credits == 30);
    test::Harness h(loaded.content, reloaded.profile, Capabilities::All(), &store);
    const auto receipt = h.rc.BankOnlineEarnings(epoch, false);
    REQUIRE(receipt.ok());
    CHECK(receipt->credits_pending == 3 * credits + 45);
}

// A fight-less stop online (2026-12-21): the core's run counts it as its layer's arena (ChooseStop), so each PC records its
// place, the arena after it goes in under its own number, the run banks as complete at its full length, and the stop counts
// toward the run's arenas as solo's result does. Saved as a zero C clear an older build still loads.
TEST_CASE("Online stops: a fight-less stop keeps its arena's place, so the arenas after it are recorded",
          "[online-stops][online-stop-fights][persistence]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& economy = loaded.content->economy().credits;
    const auto credits = std::llround((economy.per_kill * 10.0 + economy.per_arena_clear * economy.rating_mult[3]) *
                                      loaded.content->routes().front().credit_mult);
    const OnlineArenaEarnings clear{10, 10, credits, Rating::C, false};
    test::TempDir dir("online-stop-place");
    ProfileStore store(dir.path() / "profile.json");
    constexpr std::uint64_t epoch = 5252;
    {
        test::Harness h(loaded.content, {}, Capabilities::All(), &store);
        REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", 1, clear).ok());
        // Without the stop's place, arena 3 is out of order.
        CHECK_FALSE(h.rc.RecordOnlineEarnings(epoch, "chris", 3, clear).ok());
        // A stop's place is nothing but a place.
        OnlineArenaEarnings forged = OnlineArenaEarnings::Stop();
        forged.credits = credits;
        CHECK_FALSE(h.rc.RecordOnlineEarnings(epoch, "chris", 2, forged).ok());
        forged = OnlineArenaEarnings::Stop();
        forged.stop_credits = 15;
        CHECK_FALSE(h.rc.RecordOnlineEarnings(epoch, "chris", 2, forged).ok());
        REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", 2, OnlineArenaEarnings::Stop()).ok());
        REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", 2, OnlineArenaEarnings::Stop()).ok());  // a retry: the same
        // The run went back to arena 1's won save and met layer 2 again, a fight this time: it takes the stop's place.
        OnlineArenaEarnings fight = clear;
        fight.stop_credits = 30;
        REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", 2, fight).ok());
        REQUIRE(h.rc.profile().online_run.has_value());
        CHECK(h.rc.profile().online_run->arenas.size() == 2);
        CHECK_FALSE(h.rc.profile().online_run->arenas[1].stop);
        // ...and once more a stop at 3, so 4 follows it.
        REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", 3, OnlineArenaEarnings::Stop()).ok());
        REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", 4, clear).ok());
    }
    // Saved as a zero C clear (an older build loads it as one), read back as the stop.
    const auto text = test::ReadText(dir.path() / "profile.json");
    const auto json = nlohmann::json::parse(text);
    const auto& row = json.at("online_run").at("arenas").at(2);
    CHECK(row.at("stop") == true);
    CHECK(row.at("rating") == "C");
    CHECK(row.at("target") == 1);
    CHECK(row.at("credits") == 0);
    const auto reloaded = store.Load();
    REQUIRE(reloaded.profile.online_run);
    const auto& arenas = reloaded.profile.online_run->arenas;
    REQUIRE(arenas.size() == 4);
    CHECK(arenas[2] == OnlineArenaEarnings::Stop());
    CHECK_FALSE(arenas[3].stop);
    // The banking counts the stop as one of the run's arenas (BEST RUN, an Ascension climb's length), as solo's result does.
    test::Harness h(loaded.content, reloaded.profile, Capabilities::All(), &store);
    const auto receipt = h.rc.BankOnlineEarnings(epoch, false);
    REQUIRE(receipt.ok());
    CHECK(receipt->arenas_cleared == 4);
    CHECK(receipt->credits_pending == 3 * credits + 30);
    CHECK(h.rc.profile().stats.best_arena == 4);
}

// The Executioner's Promise online (2026-12-22, card E, "Online: the rest of the run": the user's "whatever is left from the
// solo so it is more like it"). Take the bet: 18 men between you (12 times 1.5, as the Bounty Board's melee kills), counted by
// the host's run and sent in the heartbeat's stop block (its kGuards count) for the guest's card and its guard on its copy of
// him; the last one down, he falls to one hit (the adapter's) and his prize is solo's.
TEST_CASE("Online stop fights: The Executioner's Promise, his 18 men guard him on both PCs, then one hit and solo's prize",
          "[online-stops][online-stop-fights][promise]") {
    OnlineStopRun run(OnlyStop("executioner"));
    auto& host = *run.host;
    const StopDef online = OnlineVersion(*run.content->stops().Find("executioner"));
    CHECK(online.choices[0].label == "Take the bet - kill his 18 men between you, then he falls to one hit");
    CHECK(online.choices[0].fight_win.naira == 9000);
    CHECK(online.choices[0].fight_win.reward == "epic");
    run.Choose(0);
    REQUIRE(host.LastStop()->fight == "champion");
    run.NextArena();
    const StopArenaMods* stop = host.ArenaStop();
    REQUIRE(stop);
    CHECK(stop->guards == 18);
    REQUIRE(host.Champion() != nullptr);
    CHECK(host.ChampionGuardsLeft() == 18);
    CHECK(host.ChampionDamageScale() == 1.0);
    double now = run.now;
    auto hud = host.CombatHud(now);
    REQUIRE(hud);
    REQUIRE(hud->stop);
    CHECK(hud->stop->fight == ArenaStop::kChampion);
    CHECK(hud->stop->contract == ArenaStop::kGuards);
    CHECK(hud->stop->contractTarget == 18);
    CHECK(hud->stop->contractCount == 18);
    CHECK(rmre5::netprobe::ValidStop(*hud->stop));
    // His men as they come, killed by the players in turn; him never while one stands. The count falls with each.
    std::uint64_t champion = 0;
    int killed = 0;
    for (int n = 0; n < 600 && host.ChampionGuardsLeft() > 0; ++n, now += 1.0) {
        for (const auto& request : host.Tick(now, kPlayers)) {
            REQUIRE(host.Spawned(request.ticket));
            if (request.boss) {
                champion = request.ticket;
                continue;
            }
            CHECK(request.add);
            KillEvent kill;
            kill.now = now + 0.1;
            kill.by_player = true;
            kill.enemy_class = request.unit_class;
            REQUIRE(host.Killed(request.ticket, killed % 2, kill).counted);
            ++killed;
            const auto beat = host.CombatHud(now + 0.2);
            REQUIRE(beat);
            REQUIRE(beat->stop);
            CHECK(beat->stop->contract == ArenaStop::kGuards);
            CHECK(static_cast<int>(beat->stop->contractCount) == std::max(0, host.ChampionGuardsLeft()));
        }
    }
    CHECK(killed == 18);
    REQUIRE(champion != 0);
    CHECK(host.ChampionGuardsLeft() == 0);
    hud = host.CombatHud(now);
    REQUIRE(hud);
    REQUIRE(hud->stop);
    CHECK(hud->stop->contract == ArenaStop::kGuards);
    CHECK(hud->stop->contractCount == 0);  // his men down: the guest's guard lifts, its card says ONE HIT LEFT
    CHECK(rmre5::netprobe::ValidStop(*hud->stop));
    CHECK(host.remaining() == 1);  // him alone
    // The card's prize on both PCs: the online version of the choice with that many men.
    const rmre5::guards::Terms terms = rmre5::guards::OnlineTerms(run.content->stops(), 18);
    CHECK(terms.naira == 9000);
    CHECK(terms.reward == "epic");
    CHECK(rmre5::guards::OnlineTerms(run.content->stops(), 12).naira == 0);  // solo's 12 are no online choice's
    // His one hit: the arena is done and the stop's prize is paid.
    const std::int64_t before = host.controller()->state().supplies.balance();
    KillEvent kill;
    kill.now = now + 0.5;
    kill.by_player = true;
    kill.enemy_class = host.Champion()->unit_class;
    REQUIRE(host.Killed(champion, 1, kill).counted);
    REQUIRE(host.FinishArena(now + 1.0).ok());
    CHECK(host.controller()->state().supplies.balance() >= before + 9000);
}

TEST_CASE("Online stop fights: The Executioner alone at double health, and one of his kind breaking in if you slip away",
          "[online-stops][online-stop-fights][promise]") {
    {
        OnlineStopRun run(OnlyStop("executioner"));
        auto& host = *run.host;
        run.Choose(1);
        run.NextArena();
        REQUIRE(host.Champion() != nullptr);
        CHECK(host.ArenaStop()->no_adds);
        CHECK(host.ArenaStop()->champion_hp_mult == 2.0);
        CHECK(host.ChampionGuardsLeft() == -1);  // no men: he can be hurt from the start
        CHECK(host.ChampionDamageScale() <= 1.0);
        const auto hud = host.CombatHud(run.now);
        REQUIRE(hud);
        REQUIRE(hud->stop);
        CHECK(hud->stop->fight == ArenaStop::kChampion);
        CHECK(hud->stop->contract == ArenaStop::kNoContract);
        // Past his add shares nobody comes.
        double now = run.now;
        for (int n = 0; n < 5; ++n, now += 1.0)
            for (const auto& request : host.Tick(now, kPlayers)) REQUIRE(host.Spawned(request.ticket));
        CHECK(host.ObserveChampion(100, 1000, now) == 0);
        CHECK(host.ObserveChampion(10, 1000, now + 1.0) == 0);
    }
    // Slip away as solo's (2026-12-28, Online: the next batch, R; one of his kind breaking in at the start until then): the
    // Executioner himself breaks into the next arena, planned on its node so both PCs load him with the stage (the view's extras).
    OnlineStopRun run(OnlyStop("executioner"));
    auto& host = *run.host;
    run.Choose(2);
    REQUIRE(host.LastStop());
    CHECK(host.LastStop()->fight.empty());
    CHECK(host.controller()->state().stop_next.break_in_class == "uEm20");
    CHECK_FALSE(host.controller()->state().stop_next.break_in_start);
    run.NextArena();
    REQUIRE(host.ArenaStop());
    CHECK_FALSE(host.ArenaStop()->break_in_start);
    CHECK(host.Champion() == nullptr);
    const auto& taken = host.controller()->state().run_map.layers.at(static_cast<std::size_t>(host.controller()->state().map_layer));
    CHECK(std::any_of(taken.begin(), taken.end(), [](const RunMapNode& n) { return n.break_in == "uEm20"; }));
    // He comes as solo's break-in does, once his share of the arena is dead.
    std::string brokeIn;
    for (int n = 0; n < 600 && host.remaining() && brokeIn.empty(); ++n, run.now += 1.0) {
        for (const auto& request : host.Tick(run.now, kPlayers)) {
            REQUIRE(host.Spawned(request.ticket));
            if (request.break_in) {
                brokeIn = request.unit_class;
                CHECK(request.hp > 0);
                CHECK_FALSE(request.break_in_name.empty());
                continue;
            }
            KillEvent kill;
            kill.now = run.now + 0.1;
            kill.by_player = true;
            kill.enemy_class = request.unit_class;
            (void)host.Killed(request.ticket, 0, kill);
        }
    }
    CHECK(brokeIn == "uEm20");
}

// The Quartermaster's Bet online (2026-12-22, card E): the stop's choice puts the next arena's drops off and its pay on, the
// heartbeat says both to the guest's PC, each PC counts its own player's rounds and the host's run pays both together at the
// clear (online_bet::TeamRounds), the stage's end line on both screens from the clear's detail.
TEST_CASE("Online stop fights: the Quartermaster's Bet, both bags counted, the clear pays them", "[online-stops][online-stop-fights][bet]") {
    for (const std::size_t choice : {std::size_t{0}, std::size_t{1}}) {
        INFO("choice " << choice);
        OnlineStopRun run(OnlyStop("quartermaster"));
        auto& host = *run.host;
        run.Choose(choice);
        run.NextArena();
        const StopArenaMods* stop = host.ArenaStop();
        REQUIRE(stop);
        CHECK(stop->no_ammo_drops);
        CHECK(stop->no_herb_drops == (choice == 1));
        const std::int64_t pay = choice == 1 ? 100 : 40;
        CHECK(stop->round_pay == pay);
        auto hud = host.CombatHud(run.now);
        REQUIRE(hud);
        REQUIRE(hud->stop);
        CHECK(hud->stop->contract == ArenaStop::kRounds);
        CHECK(hud->stop->contractTarget == pay);
        CHECK(hud->stop->contractCount == 0);  // not counted yet
        CHECK(hud->stop->noAmmo);
        CHECK(hud->stop->noHerbs == (choice == 1));
        CHECK(rmre5::netprobe::ValidStop(*hud->stop));
        // The host's 60 and the guest's 40 (its crates' message): the team's 100.
        const auto team = rmre5::online_bet::TeamRounds(60, 40);
        CHECK(team.guestHeard);
        host.NoteRoundsKept(team.rounds);
        hud = host.CombatHud(run.now + 0.5);
        CHECK(hud->stop->contractCount == 100);
        // A count this PC could not read leaves the last one.
        host.NoteRoundsKept(rmre5::online_bet::TeamRounds(-1, 40).rounds);
        CHECK(host.CombatHud(run.now + 0.6)->stop->contractCount == 100);
        const std::int64_t before = host.controller()->state().supplies.balance();
        run.ClearAll();
        const auto done = host.FinishArena(run.now);
        REQUIRE(done.ok());
        CHECK(done->round_pay == pay);
        CHECK(done->rounds_kept == 100);
        CHECK(done->rounds_naira == 100 * pay);
        CHECK(host.controller()->state().supplies.balance() >= before + 100 * pay);
    }
}

TEST_CASE("Online stop fights: the Quartermaster's Bet's drops on each PC: armed by the choice, then the heartbeat's",
          "[online-stops][online-stop-fights][bet]") {
    using rmre5::online_bet::Watch;
    Watch w;
    // Before the stop: nothing off.
    auto b = w.Now(false, 0, false, false, false);
    CHECK_FALSE(b.ammo);
    CHECK_FALSE(b.healing);
    // Double or nothing chosen after the arena of epoch 7: off from now on, through the map change (its own items load).
    w.Arm(true, true, 7);
    b = w.Now(false, 0, false, false, false);
    CHECK(b.ammo);
    CHECK(b.healing);
    // Its arena (epoch 8) runs but no heartbeat yet: still armed.
    b = w.Now(true, 8, false, false, false);
    CHECK(b.ammo);
    // Its heartbeat came: it says the bet now; the arming is spent.
    b = w.Now(true, 8, true, true, true);
    CHECK(b.ammo);
    CHECK(b.healing);
    CHECK_FALSE(w.armed);
    // The arena over (no heartbeat): drops on again.
    b = w.Now(false, 0, false, false, false);
    CHECK_FALSE(b.ammo);
    CHECK_FALSE(b.healing);
    // The arena before the stop still running when it is armed (epoch 7 itself): the arming holds.
    w.Arm(true, false, 7);
    b = w.Now(true, 7, true, false, false);
    CHECK(b.ammo);
    CHECK_FALSE(b.healing);
    CHECK(w.armed);
    // An arena whose heartbeat says no bet spends it too.
    b = w.Now(true, 9, true, false, false);
    CHECK_FALSE(b.ammo);
    CHECK_FALSE(w.armed);
    // Nothing to keep out arms nothing.
    w.Arm(false, false, 9);
    CHECK_FALSE(w.armed);
    // The team's rounds: the guest's unheard, the host's alone; the host's unread, none.
    CHECK(rmre5::online_bet::TeamRounds(30, -1).rounds == 30);
    CHECK_FALSE(rmre5::online_bet::TeamRounds(30, -1).guestHeard);
    CHECK(rmre5::online_bet::TeamRounds(-1, 30).rounds == -1);
    CHECK(rmre5::online_bet::TeamRounds(0, 0).rounds == 0);
    CHECK(rmre5::online_bet::TeamRounds(0, 0).guestHeard);
    // The guest's count the host goes by: its last one heard this arena; a message without one keeps it; a new arena starts
    // unheard.
    rmre5::online_bet::GuestHeard heard;
    CHECK(heard.Note(8, -1) == -1);
    CHECK(heard.Note(8, 40) == 40);
    CHECK(heard.Note(8, -1) == 40);
    CHECK(heard.Note(8, 35) == 35);
    CHECK(heard.Note(8, 0) == 0);
    CHECK(heard.Note(8, -1) == 0);
    CHECK(heard.Note(9, -1) == -1);
    CHECK(heard.Note(9, 12) == 12);
    CHECK(heard.Note(10, 7) == 7);
}

// Wesker's Test online (2026-12-22, card E): the choice puts the rule on the next arena, the heartbeat says it to both PCs (each
// keeps its own hands off the rest), the host's run pays the clear as solo's (Wesker's Approval for both players, the
// handguns' Naira); an arena ended early pays nothing.
TEST_CASE("Online stop fights: Wesker's Test, its rule in the heartbeat, its clear paid as solo's", "[online-stops][online-stop-fights][wesker_test]") {
    for (const std::size_t choice : {std::size_t{0}, std::size_t{1}}) {
        for (const bool cut : {false, true}) {
            INFO("choice " << choice << (cut ? ", ended early" : ""));
            OnlineStopRun run(OnlyStop("wesker"));
            auto& host = *run.host;
            run.Choose(choice);
            run.NextArena();
            const StopArenaMods* stop = host.ArenaStop();
            REQUIRE(stop);
            const std::string weapons = stop->weapons;
            CHECK(weapons == (choice == 0 ? "knife" : "handguns"));
            const auto hud = host.CombatHud(run.now);
            REQUIRE(hud);
            REQUIRE(hud->stop);
            CHECK(hud->stop->rule == (choice == 0 ? 1 : 2));
            CHECK(rmre5::online_rule::FromWire(hud->stop->rule) == rmre5::weaponsrule::Parse(weapons));
            CHECK(hud->stop->contract == ArenaStop::kNoContract);
            CHECK(hud->stop->fight == ArenaStop::kNoFight);
            CHECK(rmre5::netprobe::ValidStop(*hud->stop));
            const std::int64_t before = host.controller()->state().supplies.balance();
            if (cut) REQUIRE(host.CutArena());
            else run.ClearAll();
            const auto done = host.FinishArena(run.now);
            REQUIRE(done.ok());
            CHECK(done->rule == weapons);
            CHECK(done->rule_done == !cut);
            for (int seat = 0; seat < 2; ++seat) {
                INFO("seat " << seat);
                CHECK(host.SeatPerks(seat).count("stop_weskers_approval") == (choice == 0 && !cut ? 1u : 0u));
            }
            if (choice == 1) {
                CHECK(done->rule_naira == (cut ? 0 : 8000));
                if (!cut) CHECK(host.controller()->state().supplies.balance() >= before + 8000);
            } else {
                CHECK(done->rule_naira == 0);
                CHECK(done->rule_perk == (cut ? "" : "stop_weskers_approval"));
            }
        }
    }
}

// Wesker's Test's flash grenades on each PC (online_rule::Arena): solo's clock, one at the start, one owed is tried again
// until given or for 5 s, a new arena from the start; each grant its own revision past the chests' and the crates'.
TEST_CASE("Online stop fights: Wesker's Test's flash grenades on each PC, on solo's clock", "[online-stops][online-stop-fights][wesker_test]") {
    rmre5::online_rule::Arena a;
    CHECK(a.At(8));
    CHECK_FALSE(a.At(8));
    CHECK(a.FlashNow(10.0, 0.0, 0, 15.0, 5));  // one at the arena's start
    CHECK(a.FlashNow(10.1, 0.1, 0, 15.0, 5));  // not given yet (busy hands): still owed
    a.Given(1);
    CHECK(a.granted == 1);
    CHECK(a.flashes == 1);
    CHECK_FALSE(a.owed);
    CHECK_FALSE(a.FlashNow(10.2, 0.1, 1, 15.0, 5));
    bool due = false;
    double t = 10.2;
    for (int i = 0; i < 200 && !due; ++i) {
        t += 0.1;
        due = a.FlashNow(t, 0.1, 1, 15.0, 5);
    }
    CHECK(due);
    CHECK(t - 10.2 == Catch::Approx(15.0).margin(0.15));  // 15 s of play
    CHECK(a.FlashNow(t + 4.9, 0.0, 1, 15.0, 5));          // owed, never given ...
    CHECK_FALSE(a.FlashNow(t + 5.0, 0.0, 1, 15.0, 5));    // ... dropped after 5 s: the clock goes on
    CHECK(a.granted == 1);
    CHECK_FALSE(a.FlashNow(t + 30.0, 20.0, 5, 15.0, 5));  // five held: none
    CHECK(a.flashes == 5);
    a.Given(0);  // no room: the next revision all the same
    CHECK(a.granted == 2);
    CHECK(a.flashes == 5);
    CHECK(a.At(9));  // the next arena: from the start
    CHECK(a.granted == 0);
    CHECK(a.FlashNow(50.0, 0.0, 2, 15.0, 5));
    CHECK_FALSE(rmre5::online_rule::Arena{}.FlashNow(1.0, 1.0, 0, 0.0, 0));  // the handguns' rule: no flash grenades
    CHECK(rmre5::online_rule::FlashRevision(0) == 0x400u);
    CHECK(rmre5::online_rule::FlashRevision(3) == 0x403u);
    // The flash grenades in the hands take one more on their own record while their stack has room.
    CHECK(rmre5::online_rule::HeldTakesOne(1, 5));
    CHECK(rmre5::online_rule::HeldTakesOne(0, 5));
    CHECK(rmre5::online_rule::HeldTakesOne(4, 5));
    CHECK_FALSE(rmre5::online_rule::HeldTakesOne(5, 5));
    CHECK_FALSE(rmre5::online_rule::HeldTakesOne(-1, 5));
    CHECK_FALSE(rmre5::online_rule::HeldTakesOne(1, 0));
}

// A game whose item maker's hook is missing cannot keep drops out: the host's online run then offers no stop that turns them
// off, as solo's (RunController::SetStopDropsWork; the session's SetStopDropsWork from the startup's engine caps).
TEST_CASE("Online stop fights: the Quartermaster's Bet needs this game's item maker, as solo's", "[online-stops][online-stop-fights][bet]") {
    const auto content = OnlyStop("quartermaster");
    const StopDef* bet = content->stops().Find("quartermaster");
    REQUIRE(bet);
    for (const bool works : {true, false}) {
        INFO("drops kept out: " << works);
        HostSession host(content, Profile{}, Capabilities::All());
        if (!works) host.SetStopDropsWork(false);
        REQUIRE(host.Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 1, 0, 1).ok());
        CHECK(host.controller()->StopAvailable(*bet) == works);
    }
}

// ---- The Signal Flare online (2026-12-22, card E; adapters/re5 online_flare.h) ----------------------------------------------

TEST_CASE("Online stop fights: the Signal Flare's spots, its crate's landing and its clock between heartbeats", "[online-stops][online-stop-fights][flare]") {
    namespace of = rmre5::online_flare;
    const auto content = OnlyStop("flare");
    // Every map's chest spots and spawn points cross as their own index and come back the same.
    std::size_t crossed = 0;
    for (const MapDef& map : content->maps()) {
        INFO(map.id);
        for (std::size_t i = 0; i < map.chests.size() && i < 200; ++i) {
            const int code = of::SpotCode(map, map.chests[i]);
            REQUIRE(code >= 1);
            REQUIRE(code < of::kPointCodes);
            CHECK(of::SpotAt(map, code) == map.chests[i]);
            ++crossed;
        }
        for (std::size_t i = 0; i < map.points.size() && of::kPointCodes + static_cast<int>(i) <= of::kMostCode; ++i) {
            const int code = of::SpotCode(map, map.points[i]);
            REQUIRE(code >= 1);
            CHECK(of::SpotAt(map, code) == map.points[i]);
        }
        CHECK_FALSE(of::SpotAt(map, 0));
        CHECK_FALSE(of::SpotAt(map, of::kMostCode + 1));
        CHECK(of::SpotCode(map, {1.5e6, 0.0, -1.5e6}) == 0);  // not one of the map's
    }
    CHECK(crossed > 0);
    // Its ring is solo's, its name the stop's.
    CHECK(of::RingRadius(content->stops()) == Catch::Approx(rmre5::flare::kRingRadius));
    CHECK(of::Title(content->stops()) == "The Signal Flare");
    // The host's crate: down 4 s after the start, tried again 2.5 s later, lost after the fifth try; once stood it stays.
    of::HostCrate c;
    CHECK(c.At(7, 100.0));
    CHECK_FALSE(c.At(7, 101.0));
    CHECK_FALSE(c.TryNow(103.9));
    REQUIRE(c.TryNow(104.0));
    for (int i = 1; i < of::kTries; ++i) {
        c.Placed(false, 104.0 + 2.5 * (i - 1));
        CHECK(c.state == of::Crate::Coming);
        CHECK_FALSE(c.TryNow(104.0 + 2.5 * i - 0.1));
        CHECK(c.TryNow(104.0 + 2.5 * i));
    }
    c.Placed(false, 120.0);
    CHECK(c.state == of::Crate::Lost);
    CHECK_FALSE(c.TryNow(1000.0));
    c.Placed(true, 121.0);  // too late: lost stays lost
    CHECK(c.state == of::Crate::Lost);
    REQUIRE(c.At(8, 200.0));
    CHECK(c.state == of::Crate::Coming);
    c.Placed(true, 204.0);
    CHECK(c.state == of::Crate::Standing);
    c.Placed(false, 205.0);
    CHECK(c.state == of::Crate::Standing);
    // The cards: none for a crate that never stood; the guest's statue only while the host's stands.
    CHECK(of::CardState(of::Crate::Coming) == rmre5::flare::Crate::Coming);
    CHECK(of::CardState(of::Crate::Standing) == rmre5::flare::Crate::Standing);
    CHECK(of::CardState(of::Crate::Taken) == rmre5::flare::Crate::Taken);
    CHECK_FALSE(of::CardState(of::Crate::Lost));
    CHECK(of::GuestStands(of::Crate::Standing));
    CHECK_FALSE(of::GuestStands(of::Crate::Coming));
    CHECK_FALSE(of::GuestStands(of::Crate::Taken));
    // The clock between heartbeats: it waits with nobody in the ring, runs on at most a second past the last one.
    CHECK(of::ShownLeft(450, false, 0.7) == Catch::Approx(45.0));
    CHECK(of::ShownLeft(450, true, 0.5) == Catch::Approx(44.5));
    CHECK(of::ShownLeft(450, true, 5.0) == Catch::Approx(44.0));
    CHECK(of::ShownLeft(5, true, 1.0) == Catch::Approx(0.0));
    CHECK(of::ShownLeft(450, true, -3.0) == Catch::Approx(45.0));
}

TEST_CASE("Online stop fights: the Signal Flare's blocks cross in the heartbeat", "[online][online-stop-fights][flare]") {
    aw::Message m;
    m.slot = 0;
    m.senderIsHost = true;
    m.resourcesReady = true;
    m.senderChallenge = 21;
    m.recipientChallenge = 42;
    m.snapshot.phase = rmre5::netprobe::ArenaPhase::Active;
    m.snapshot.sequence = 1;
    m.snapshot.epoch = 99;
    m.snapshot.target = 30;
    m.snapshot.remaining = 30;
    m.snapshot.hud = rmre5::netprobe::ArenaHud{};
    const auto crosses = [&](const ArenaStop& st) {
        auto sent = m;
        sent.snapshot.hud->stop = st;
        aw::Packet out{};
        if (!aw::Encode(sent, out)) return false;
        aw::Message back;
        return aw::Decode(out.data(), out.size(), back) && back.snapshot.hud && back.snapshot.hud->stop && *back.snapshot.hud->stop == st;
    };
    // The hold: its clock, the ring's spot, someone in it.
    ArenaStop hold;
    hold.fight = ArenaStop::kHold;
    hold.timeLimit = 45;
    hold.timeLeftTenths = 312;
    hold.contract = ArenaStop::kFlare;
    hold.contractTarget = 3;
    hold.contractCount = 1;
    CHECK(rmre5::netprobe::ValidStop(hold));
    CHECK(crosses(hold));
    for (const auto players : {3, 4}) {
        auto group = m;
        group.snapshot.players = static_cast<std::uint8_t>(players);
        group.snapshot.fallenSeats = 3;  // P1 and P2 can still have live actors in the ring
        const rmre5::flare::Ring ring{};
        for (int survivor = 2; survivor < players; ++survivor) {
            const auto inside = [&](int seat) {
                const float at[3] = {seat < 2 || seat == survivor ? 0.0f : 900.0f, 0.0f, 0.0f};
                return rmre5::flare::InRing(ring, at);
            };
            const auto fallen = group.snapshot.fallenSeats;
            const bool held = rmre5::online_flare::HeldByTeam(players, fallen, inside);
            REQUIRE(held);
            CHECK_FALSE(rmre5::online_flare::HeldByTeam(players, fallen | (1u << survivor), inside));
            double clock = 0.0;
            for (int frame = 0; frame < 60; ++frame) clock += rmre5::flare::HoldStep(0.25, held);
            REQUIRE(clock == 15.0);
            auto& stop = group.snapshot.hud->stop.emplace(hold);
            stop.contractCount = held ? 1 : 0;
            stop.timeLeftTenths = static_cast<std::uint16_t>((45.0 - clock) * 10);
            aw::GroupPacket packet{};
            REQUIRE(aw::Encode(group, packet));
            aw::Message guest;
            REQUIRE(aw::Decode(packet.data(), packet.size(), guest));
            REQUIRE(guest.snapshot.hud);
            REQUIRE(guest.snapshot.hud->stop);
            CHECK(guest.snapshot.hud->stop->contractCount == 1);
            CHECK(guest.snapshot.hud->stop->timeLeftTenths == 300);
        }
    }
    hold.contractTarget = 0;  // no ring known: its clock alone
    hold.contractCount = 0;
    CHECK(crosses(hold));
    // The crate: its spot and each state; the blinding: its count.
    ArenaStop crate;
    crate.contract = ArenaStop::kFlare;
    crate.contractTarget = 205;
    for (std::uint16_t s = 0; s <= 3; ++s) {
        crate.contractCount = s;
        CHECK(crosses(crate));
    }
    ArenaStop blind;
    blind.contract = ArenaStop::kFlare;
    blind.contractCount = 14;
    CHECK(crosses(blind));
    const auto bad = [](ArenaStop s, auto&& change) {
        change(s);
        return !rmre5::netprobe::ValidStop(s);
    };
    CHECK(bad(hold, [](ArenaStop& s) { s.contractCount = 2; }));                   // in the ring is yes or no
    CHECK(bad(hold, [](ArenaStop& s) { s.contract = ArenaStop::kNoContract; }));   // a hold says its ring
    CHECK(bad(hold, [](ArenaStop& s) { s.timeLimit = 0; s.timeLeftTenths = 0; })); // a hold has its clock
    CHECK(bad(hold, [](ArenaStop& s) { s.contractTarget = 501; }));
    CHECK(bad(hold, [](ArenaStop& s) { s.contractLost = true; }));
    CHECK(bad(crate, [](ArenaStop& s) { s.contractCount = 4; }));                  // no fifth state
    CHECK(bad(crate, [](ArenaStop& s) { s.fight = ArenaStop::kAmbush; s.timeLimit = 60; }));  // a crate in no fight
    CHECK(bad(blind, [](ArenaStop& s) { s.contractCount = 1001; }));
    CHECK(bad(blind, [](ArenaStop& s) { s.fight = ArenaStop::kChampion; }));
    ArenaStop five;
    five.fight = 5;  // past the hold
    CHECK_FALSE(rmre5::netprobe::ValidStop(five));
    ArenaStop six;
    six.contract = 6;
    six.contractTarget = 1;
    CHECK_FALSE(rmre5::netprobe::ValidStop(six));
}

TEST_CASE("Online stop fights: the guest's break of the flare's crate in its supply message", "[online][online-stop-fights][flare]") {
    namespace os = rmre5::online_supply;
    const rmre5::online_inventory::Binding guest{1, 0, 42, 21, 99};
    const rmre5::online_inventory::Binding host{0, 1, 21, 42, 99};
    os::Message m;
    m.epoch = 99;
    m.sequence = 3;
    m.flareCrate = true;
    m.rounds = 120;
    os::Packet p{};
    REQUIRE(os::Encode(guest, m, p));
    CHECK(p[52] == 3);
    os::Message back;
    REQUIRE(os::Decode(host, p, back));
    CHECK(back.flareCrate);
    CHECK(back.rounds == 120);
    m.rounds = -1;  // broken with no rounds counted
    REQUIRE(os::Encode(guest, m, p));
    CHECK(p[52] == 2);
    REQUIRE(os::Decode(host, p, back));
    CHECK(back.flareCrate);
    CHECK(back.rounds == -1);
    // The host's message never says it.
    os::Message fromHost;
    fromHost.epoch = 99;
    fromHost.sequence = 4;
    fromHost.fromHost = true;
    fromHost.guestTakePercent = 100;
    REQUIRE(os::Valid(fromHost));
    fromHost.flareCrate = true;
    CHECK_FALSE(os::Valid(fromHost));
}

TEST_CASE("Online stop fights: the Signal Flare's hold, its ring and clock in the heartbeat, the crate's pick as the reward",
          "[online-stops][online-stop-fights][flare]") {
    for (const bool cut : {false, true}) {
        INFO((cut ? "ended early" : "held to the end"));
        OnlineStopRun run(OnlyStop("flare"), {0, 5});
        auto& host = *run.host;
        run.Choose(0);
        REQUIRE(host.LastStop()->fight == "hold");
        CHECK(host.controller()->PlannedMapKey() == 5);
        run.NextArena();
        const StopArenaMods* stop = host.ArenaStop();
        REQUIRE(stop);
        CHECK(stop->fight == "hold");
        const auto ring = host.controller()->HoldRing();
        REQUIRE(ring);
        REQUIRE(host.DirectorMap());
        const MapDef* map = run.content->FindMapByStage(host.DirectorMap()->stage);
        REQUIRE(map);
        // The heartbeat: the hold, its clock in all and what is left of it, the ring's spot on the map, nobody in it.
        auto hud = host.CombatHud(run.now + 5.0);
        REQUIRE(hud);
        REQUIRE(hud->stop);
        CHECK(hud->stop->fight == ArenaStop::kHold);
        CHECK(hud->stop->timeLimit == 45);
        CHECK(hud->stop->timeLeftTenths == 450);
        CHECK(hud->stop->contract == ArenaStop::kFlare);
        CHECK(hud->stop->contractCount == 0);
        CHECK(rmre5::online_flare::SpotAt(*map, hud->stop->contractTarget) == *ring);
        CHECK(rmre5::netprobe::ValidStop(*hud->stop));
        // Someone in the ring: its clock runs and the heartbeat says so; out of it, the clock waits however long.
        for (int i = 0; i < 40; ++i) host.NoteRing(true, 0.25);
        CHECK(host.RingIn());
        hud = host.CombatHud(run.now + 6.0);
        CHECK(hud->stop->contractCount == 1);
        CHECK(hud->stop->timeLeftTenths == Catch::Approx(350).margin(1));
        host.NoteRing(false, 0.0);
        hud = host.CombatHud(run.now + 60.0);
        CHECK(hud->stop->contractCount == 0);
        CHECK(hud->stop->timeLeftTenths == Catch::Approx(350).margin(1));
        CHECK_FALSE(host.EndOnTime(run.now + 600.0));
        const double end = run.now + 61.0;
        if (cut) {
            REQUIRE(host.CutArena());
        } else {
            for (int i = 0; i < 400 && !host.EndOnTime(end); ++i) host.NoteRing(true, 0.25);
            REQUIRE(host.endingOnTime());
            CHECK(host.CombatHud(end)->stop->timeLeftTenths == 0);
        }
        const auto done = host.FinishArena(end);
        REQUIRE(done.ok());
        CHECK(done->hold_seconds == Catch::Approx(45.0));
        CHECK((done->held >= 45.0) == !cut);
        // The pick: the chopper's crate, each seat's own, in place of the reward (none for an arena ended early).
        REQUIRE(run.Do(0, CommandKind::ResultsReady).status.ok());
        REQUIRE(run.Do(1, CommandKind::ResultsReady).status.ok());
        for (int seat = 0; seat < 2; ++seat) {
            INFO("seat " << seat);
            const auto snap = host.SnapshotForSeat(seat, end + 1.0);
            REQUIRE(snap);
            CHECK(snap->crate_pick == !cut);
            REQUIRE_FALSE(snap->reward_offers.empty());
            if (!cut) CHECK(snap->reward_offers.size() <= 3);
            REQUIRE(run.Do(seat, CommandKind::ChooseReward).status.ok());
            const auto after = host.SnapshotForSeat(seat, end + 2.0);
            REQUIRE(after);
            CHECK(after->reward_chosen);
            CHECK_FALSE(after->crate_pick);
        }
        // The next arena: nobody in a ring.
        run.Deliver();
        for (int s = 0; s < 2; ++s) {
            if (const auto rewards = host.PendingGrantsForSeat(s)) REQUIRE(host.AcknowledgeGrants(s, rewards->revision));
        }
        REQUIRE(run.Do(0, CommandKind::LeaveShop).status.ok());
        REQUIRE(run.Do(1, CommandKind::LeaveShop).status.ok());
        CHECK(host.RingIn() == !cut);
        run.now = end + 5.0;
        run.NextArena();
        CHECK_FALSE(host.RingIn());
    }
}

TEST_CASE("Online stop fights: the Signal Flare's crate thrown to the next arena, taken by either PC, its pick after the reward",
          "[online-stops][online-stop-fights][flare]") {
    namespace of = rmre5::online_flare;
    namespace im = rmre5::online_intermission;
    for (const bool taken : {true, false}) {
        INFO((taken ? "taken" : "left standing"));
        OnlineStopRun run(OnlyStop("flare"), {0, 5});
        auto& host = *run.host;
        run.Choose(1);
        run.NextArena();
        const StopArenaMods* stop = host.ArenaStop();
        REQUIRE(stop);
        REQUIRE(stop->crate);
        REQUIRE(host.DirectorMap());
        const MapDef* map = run.content->FindMapByStage(host.DirectorMap()->stage);
        REQUIRE(map);
        // The heartbeat: the crate's spot on the map, coming down; then standing once the host's statue stood.
        auto hud = host.CombatHud(run.now + 1.0);
        REQUIRE(hud);
        REQUIRE(hud->stop);
        CHECK(hud->stop->fight == ArenaStop::kNoFight);
        CHECK(hud->stop->contract == ArenaStop::kFlare);
        REQUIRE(hud->stop->contractTarget > 0);
        CHECK(of::SpotAt(*map, hud->stop->contractTarget) == host.controller()->state().arenas.back().crate_spot);
        CHECK(hud->stop->contractCount == static_cast<int>(of::Crate::Coming));
        CHECK(rmre5::netprobe::ValidStop(*hud->stop));
        host.NoteFlareCrate(of::Crate::Taken);  // only the run takes it
        CHECK(host.FlareCrate() == of::Crate::Coming);
        CHECK(host.CombatHud(run.now + 5.0)->stop->contractCount == static_cast<int>(of::Crate::Coming));
        host.NoteFlareCrate(of::Crate::Standing);
        host.NoteFlareCrate(of::Crate::Coming);  // never back
        CHECK(host.FlareCrate() == of::Crate::Standing);
        CHECK(host.CombatHud(run.now + 6.0)->stop->contractCount == static_cast<int>(of::Crate::Standing));
        if (taken) {
            REQUIRE(host.TakeFlareCrate());
            CHECK_FALSE(host.TakeFlareCrate());  // the other PC's break a moment later
            CHECK(host.FlareCrate() == of::Crate::Taken);
            CHECK(host.CombatHud(run.now + 7.0)->stop->contractCount == static_cast<int>(of::Crate::Taken));
        }
        run.ClearAll();
        const auto done = host.FinishArena(run.now);
        REQUIRE(done.ok());
        CHECK(done->crate);
        CHECK(done->crate_taken == taken);
        REQUIRE(run.Do(0, CommandKind::ResultsReady).status.ok());
        REQUIRE(run.Do(1, CommandKind::ResultsReady).status.ok());
        // No pick from it before the reward.
        CHECK(run.Do(1, CommandKind::PickStop, 0).status.code == ErrorCode::WrongPhase);
        for (int seat = 0; seat < 2; ++seat) {
            INFO("seat " << seat);
            REQUIRE(run.Do(seat, CommandKind::ChooseReward).status.ok());
            const auto after = host.SnapshotForSeat(seat, run.now + 1.0);
            REQUIRE(after);
            CHECK(after->crate_pick == taken);
            CHECK(after->reward_chosen == !taken);
            if (!taken) continue;
            REQUIRE_FALSE(after->reward_offers.empty());
            CHECK(after->reward_offers.size() <= 3);
            // On the shop's screen: the crate's own pick, then the shop.
            const auto view = im::RunView(host, seat, run.now + 1.0);
            REQUIRE(view);
            CHECK(view->phase == im::Phase::Pick);
            CHECK(view->status == "Your pick from the chopper's crate.");
            REQUIRE(view->count == after->reward_offers.size());
            CHECK(view->rows[0].kind == im::Kind::PickStop);
            REQUIRE(run.Do(seat, CommandKind::PickStop, 0).status.ok());
            const auto picked = host.SnapshotForSeat(seat, run.now + 2.0);
            CHECK(picked->reward_chosen);
            CHECK_FALSE(picked->crate_pick);
            CHECK(run.Do(seat, CommandKind::PickStop, 0).status.code == ErrorCode::WrongPhase);  // once
            const auto shop = im::RunView(host, seat, run.now + 2.0);
            REQUIRE(shop);
            CHECK(shop->phase != im::Phase::Pick);
        }
        run.Deliver();
        for (int s = 0; s < 2; ++s) {
            if (const auto rewards = host.PendingGrantsForSeat(s)) REQUIRE(host.AcknowledgeGrants(s, rewards->revision));
        }
        REQUIRE(run.Do(0, CommandKind::LeaveShop).status.ok());
        REQUIRE(run.Do(1, CommandKind::LeaveShop).status.ok());
        CHECK(host.phase() == Phase::RouteSelection);
        // The next arena's crate starts over.
        run.NextArena();
        CHECK(host.FlareCrate() == of::Crate::Coming);
    }
}

TEST_CASE("Online stop fights: the crate's Field Medkit heals its player in their next arena", "[online-stops][online-stop-fights][flare]") {
    // The guest's build: its full maximum, or Midnight Wesker's 0.7 (with the medkit's 1.25, 875 of the game's 1,000 is full
    // until the share is put on).
    const bool midnight = GENERATE(false, true);
    INFO((midnight ? "Midnight Wesker" : "Sheva"));
    OnlineStopRun run(OnlyStop("flare"), {0, 5},
                      midnight ? std::pair<std::string, std::string>{"wesker", "wesker_midnight"} : std::pair<std::string, std::string>{"sheva", "sheva_bsaa"});
    auto& host = *run.host;
    run.Choose(1);
    run.NextArena();
    host.NoteFlareCrate(rmre5::online_flare::Crate::Standing);
    REQUIRE(host.TakeFlareCrate());
    host.ObserveHealth(1, 1000, 1000, run.now);
    host.ObserveHealth(1, 500, 1000, run.now + 0.1);  // hurt in this arena: no start of the next one's second
    run.ClearAll();
    REQUIRE(host.FinishArena(run.now).ok());
    REQUIRE(run.Do(0, CommandKind::ResultsReady).status.ok());
    REQUIRE(run.Do(1, CommandKind::ResultsReady).status.ok());
    for (int seat = 0; seat < 2; ++seat) REQUIRE(run.Do(seat, CommandKind::ChooseReward).status.ok());
    // The guest takes the medkit from the crate, the host something else.
    const auto offer = host.SnapshotForSeat(1, run.now)->reward_offers;
    std::size_t medkit = offer.size();
    for (std::size_t i = 0; i < offer.size(); ++i)
        if (offer[i].kind == "perk" && offer[i].id == "stop_field_medkit") medkit = i;
    REQUIRE(medkit < offer.size());
    REQUIRE(run.Do(1, CommandKind::PickStop, medkit).status.ok());
    CHECK(host.SeatPerks(1).count("stop_field_medkit") == 1);
    const auto mine = host.SnapshotForSeat(0, run.now)->reward_offers;
    std::size_t other = 0;
    while (other < mine.size() && mine[other].kind == "perk") ++other;
    REQUIRE(other < mine.size());
    REQUIRE(run.Do(0, CommandKind::PickStop, other).status.ok());
    host.ObserveHealth(1, 300, 1000, run.now);  // hurt between arenas: not paid into the arena that is over
    run.Deliver();
    for (int s = 0; s < 2; ++s) {
        if (const auto rewards = host.PendingGrantsForSeat(s)) REQUIRE(host.AcknowledgeGrants(s, rewards->revision));
    }
    REQUIRE(run.Do(0, CommandKind::LeaveShop).status.ok());
    REQUIRE(run.Do(1, CommandKind::LeaveShop).status.ok());
    run.NextArena();
    // Its heal waits for the guest hurt (RE5 starts the arena at full: a kill's heal heard at full is let go on the owner's PC,
    // this one is not sent until then), then is the whole of it; the host's player gets none.
    CHECK(host.MaxHealthShare(1) == Catch::Approx(midnight ? 0.875 : 1.25));
    CHECK(host.EarnedHealHp() == std::array<std::uint32_t, 2>{0, 0});
    // A new map's arena can start hurt (online_survivors.h RestoredHp): a second of it still.
    host.ObserveHealth(1, 700, 1000, run.now + 0.2);
    CHECK(host.EarnedHealHp() == std::array<std::uint32_t, 2>{0, 0});
    // Full, before the share is put on: the game's 1,000, or Midnight's 875 of it.
    const int full = midnight ? 875 : 1000;
    for (const double t : {0.5, 1.0, 1.7}) {
        host.ObserveHealth(0, 1000, 1000, run.now + t);
        host.ObserveHealth(1, full, 1000, run.now + t);
    }
    CHECK(host.EarnedHealHp() == std::array<std::uint32_t, 2>{0, 0});
    // The partner's PC raising its player's maximum (put on here first, its filled room heard a moment later): no hurt.
    const int top = static_cast<int>(std::lround(1000 * host.MaxHealthShare(1)));
    host.ObserveHealth(1, full, top, run.now + 2.0, true);
    host.ObserveHealth(1, full, top, run.now + 2.6, true);
    host.ObserveHealth(1, top, top, run.now + 2.8, true);
    CHECK(host.EarnedHealHp() == std::array<std::uint32_t, 2>{0, 0});
    // Hurt: paid once that lasts a second.
    host.ObserveHealth(0, 400, 1000, run.now + 3.0);
    host.ObserveHealth(1, 300, top, run.now + 3.0, true);
    host.ObserveHealth(1, 300, top, run.now + 3.5, true);
    CHECK(host.EarnedHealHp()[1] == 0);
    host.ObserveHealth(0, 400, 1000, run.now + 4.1);
    host.ObserveHealth(1, 300, top, run.now + 4.1, true);
    CHECK(host.EarnedHealHp()[0] == 0);
    CHECK(host.EarnedHealHp()[1] == static_cast<std::uint32_t>(top));
    // Once: healed, nothing more comes of it.
    host.ObserveHealth(1, top, top, run.now + 5.0, true);
    host.ObserveHealth(1, 600, top, run.now + 6.0, true);
    host.ObserveHealth(1, 600, top, run.now + 7.5, true);
    CHECK(host.EarnedHealHp()[1] == static_cast<std::uint32_t>(top));
}

TEST_CASE("Online stop fights: the Signal Flare's blinding, counted for the guest's notice", "[online-stops][online-stop-fights][flare]") {
    OnlineStopRun run(OnlyStop("flare"), {0, 5});
    auto& host = *run.host;
    run.Choose(2);
    run.NextArena();
    REQUIRE(host.ArenaStop());
    CHECK(host.ArenaStop()->blind_seconds == Catch::Approx(5.0));
    auto hud = host.CombatHud(run.now + 1.0);
    REQUIRE(hud);
    REQUIRE(hud->stop);
    CHECK(hud->stop->contract == ArenaStop::kFlare);
    CHECK(hud->stop->fight == ArenaStop::kNoFight);
    CHECK(hud->stop->contractTarget == 0);
    CHECK(hud->stop->contractCount == 0);
    host.NoteBlinded(3);
    host.NoteBlinded(1);  // never fewer
    hud = host.CombatHud(run.now + 2.0);
    CHECK(hud->stop->contractCount == 3);
    CHECK(rmre5::netprobe::ValidStop(*hud->stop));
    // The next arena has none of it.
    run.ClearAll();
    REQUIRE(host.FinishArena(run.now).ok());
    run.ToRoute();
    run.NextArena();
    const auto plain = host.CombatHud(run.now + 1.0);
    CHECK((!plain || !plain->stop || plain->stop->contract != ArenaStop::kFlare));
    CHECK(host.FlareBlinded() == 0);
}

namespace {
namespace stage = rmre5::online_stage;
// The reward screen's transport as the game's (online_stage_reward_inventory.h): its kinds, the guest's offers and deliveries kept.
struct FlareResults : stage::ResultsTransport {
    std::array<rmre5::online_reward::Offer, rmre5::online_reward::kMaxChoices> guestOffers{};
    std::uint8_t guestCount = 0;
    std::uint32_t guestTokens = 99;
    std::array<std::optional<GrantBatch>, 2> items{};
    std::array<stage::Delivery, 2> deliveries{stage::Delivery::Pending, stage::Delivery::Pending};
    std::array<std::vector<int>, 2> overflow{};
    bool Live(std::uint64_t, std::uint8_t, std::uint8_t) override { return true; }
    bool Arm(std::uint64_t) override { return true; }
    bool Supports(const rmre5::online_reward::Offer& offer) override { return rmre5::online_reward::OnRewardScreen(offer.kind); }
    bool AckResults(std::uint64_t) override { return true; }
    bool Offer(std::uint64_t, const std::array<rmre5::online_reward::Offer, rmre5::online_reward::kMaxChoices>& offers, std::uint8_t count,
               std::uint32_t tokens) override {
        guestOffers = offers;
        guestCount = count;
        guestTokens = tokens;
        return true;
    }
    bool BeginDelivery(int seat, const rmre5::online_reward::Offer&, const RunSnapshot&, const std::optional<GrantBatch>& batch,
                       std::uint32_t& rev) override {
        items[static_cast<std::size_t>(seat)] = batch;
        rev = static_cast<std::uint32_t>(seat + 2);
        return true;
    }
    stage::Delivery PollDelivery(int seat, std::uint32_t) override { return deliveries[static_cast<std::size_t>(seat)]; }
    std::vector<int> Overflow(int seat, std::uint32_t) const override { return overflow[static_cast<std::size_t>(seat)]; }
    bool AckChoice(std::uint64_t, std::uint64_t) override { return true; }
};
// The results after an arena, as the game's stage runs them (its gate through the arena, then the bridge).
struct FlareScreen {
    stage::Coordinator gate{312, 2, 5};
    rmre5::online_stage_ui::HostCoordinator ui;
    FlareResults net;
    std::optional<stage::ResultsBridge> bridge;
    explicit FlareScreen(HostSession& host) {
        REQUIRE(gate.Peer({312, 1, stage::PeerKind::Ready, 0}, 2) == stage::Result::Applied);
        REQUIRE(gate.Peer({312, 1, stage::PeerKind::Ready, 1}, 5) == stage::Result::Applied);
        REQUIRE(gate.Control({312, 1, stage::ControlKind::RunCreated, -1, 0}, 2) == stage::Result::Applied);
        REQUIRE(gate.Control({312, 2, stage::ControlKind::LoadoutIssued, 0, 1}, 2) == stage::Result::Applied);
        REQUIRE(gate.Control({312, 3, stage::ControlKind::LoadoutIssued, 1, 1}, 2) == stage::Result::Applied);
        REQUIRE(gate.Peer({312, 2, stage::PeerKind::LoadoutResult, 0, 1}, 2) == stage::Result::Applied);
        REQUIRE(gate.Peer({312, 2, stage::PeerKind::LoadoutResult, 1, 1}, 5) == stage::Result::Applied);
        bridge.emplace(312, 2, 5, 990, host, gate, ui, net);
    }
    // The guest's offer of that kind, its place on the screen.
    std::optional<std::uint8_t> Find(const std::string& kind) const {
        for (std::uint8_t i = 0; i < net.guestCount; ++i)
            if (net.guestOffers[i].kind == kind) return i;
        return std::nullopt;
    }
};
bool ItemReward(const std::optional<GrantBatch>& batch) {  // as the game's verifyEffects reads a batch
    return batch && std::any_of(batch->items.begin(), batch->items.end(), [](const ItemGrant& item) { return item.source == "reward"; });
}
}  // namespace

TEST_CASE("Online stop fights: the held ring's crate pick on the reward screen, its perk, gun and item delivered as the reward",
          "[online-stops][online-stop-fights][flare]") {
    const std::string kind = GENERATE(std::string("refine"), std::string("perk"), std::string("item"));
    INFO("the crate's " << kind);
    OnlineStopRun run(OnlyStop("flare"), {0, 5});
    auto& host = *run.host;
    run.Choose(0);
    run.NextArena();
    const double end = run.now + 61.0;
    for (int i = 0; i < 400 && !host.EndOnTime(end); ++i) host.NoteRing(true, 0.25);
    REQUIRE(host.endingOnTime());
    FlareScreen screen(host);
    auto& bridge = *screen.bridge;
    REQUIRE(bridge.Begin(end, "Ring held"));
    REQUIRE(bridge.Ready(1, 42));
    REQUIRE(bridge.PublishOffers(end + 1.0));
    // The crate's three: a gun's refine, its perk (no other online reward has one), a rare item; never rerolled.
    CHECK(screen.net.guestCount == 3);
    CHECK(screen.net.guestTokens == 0);
    const auto perk = screen.Find("perk");
    REQUIRE(perk);
    CHECK(screen.net.guestOffers[*perk].id == run.content->stops().crate.perk);
    const auto at = screen.Find(kind);
    REQUIRE(at);
    REQUIRE(bridge.Choose(1, *at, 72, end + 2.0));
    REQUIRE(bridge.ServiceDelivery());
    // What the owner's PC is given: the item as the reward's (the game's verifyEffects), nothing for the refine and the perk.
    const auto& batch = screen.net.items[1];
    CHECK(ItemReward(batch) == (kind == "item"));
    if (batch) {
        for (const auto& item : batch->items) CHECK(item.source != "stop_crate");
    }
    CHECK(rmre5::online_reward::EffectsMatch(kind, ItemReward(batch)));
    screen.net.deliveries[1] = stage::Delivery::Confirmed;
    REQUIRE(bridge.ServiceDelivery());
    CHECK(bridge.Delivered(1));
    CHECK_FALSE(bridge.failed());
    const auto after = host.SnapshotForSeat(1, end + 3.0);
    REQUIRE(after);
    CHECK(after->reward_chosen);
    CHECK_FALSE(after->crate_pick);
    if (kind == "perk") {  // the guest's run holds it
        rm::SeatScope scope(const_cast<RunController&>(*host.controller()), 1);
        REQUIRE(scope.ok());
        CHECK(host.controller()->state().perks.count(run.content->stops().crate.perk) == 1);
    }
}

TEST_CASE("Online stop fights: the thrown crate's pick after a reward that did not fit: the reward paid, then the pick",
          "[online-stops][online-stop-fights][flare]") {
    OnlineStopRun run(OnlyStop("flare"), {0, 5});
    auto& host = *run.host;
    run.Choose(1);
    run.NextArena();
    host.NoteFlareCrate(rmre5::online_flare::Crate::Standing);
    REQUIRE(host.TakeFlareCrate());
    run.ClearAll();
    FlareScreen screen(host);
    auto& bridge = *screen.bridge;
    REQUIRE(bridge.Begin(run.now, "Arena cleared"));
    REQUIRE(bridge.Ready(1, 42));
    REQUIRE(bridge.PublishOffers(run.now + 1.0));
    CHECK(screen.net.guestTokens == static_cast<std::uint32_t>(host.SnapshotForSeat(1, run.now + 1.0)->reroll_tokens));  // as ever
    // The guest's reward with something for its grid (an item, else a gun), none of which fits there.
    auto at = screen.Find("item");
    if (!at) at = screen.Find("weapon");
    REQUIRE(at);
    REQUIRE(bridge.Choose(1, *at, 72, run.now + 2.0));
    REQUIRE(bridge.ServiceDelivery());
    const auto& batch = screen.net.items[1];
    REQUIRE(batch);
    REQUIRE_FALSE(batch->items.empty());
    CHECK(ItemReward(batch));
    // The crate's pick is next (the core's NextPickOrShop): the reward still pays what did not fit.
    REQUIRE(host.SnapshotForSeat(1, run.now + 2.0)->crate_pick);
    for (const auto& item : batch->items) screen.net.overflow[1].push_back(item.count);
    screen.net.deliveries[1] = stage::Delivery::Confirmed;
    REQUIRE(bridge.ServiceDelivery());
    CHECK_FALSE(bridge.failed());
    CHECK(bridge.Delivered(1));
    // Then the crate's own pick on the shop's screen.
    const auto view = rmre5::online_intermission::RunView(host, 1, run.now + 3.0);
    REQUIRE(view);
    CHECK(view->phase == rmre5::online_intermission::Phase::Pick);
    const auto revision = host.NextCommandRevision(1);  // past the bridge's own commands
    REQUIRE(revision);
    const auto picked = host.ApplyCommand({1, *revision, CommandKind::PickStop, 0});
    INFO(picked.status.message);
    REQUIRE(picked.status.ok());
    CHECK(host.SnapshotForSeat(1, run.now + 4.0)->reward_chosen);
}

TEST_CASE("Online stop fights: the flare arena's chests stand where the director put them, numbered on the shared map",
          "[online-stops][online-stop-fights][flare]") {
    const int choice = GENERATE(0, 1);
    INFO((choice == 0 ? "the hold" : "the crate"));
    OnlineStopRun run(OnlyStop("flare"), {0, 5});
    auto& host = *run.host;
    run.Choose(static_cast<std::size_t>(choice));
    run.NextArena();
    const Director* director = host.controller()->director();
    REQUIRE(director);
    const MapDef* map = run.content->FindMapByStage(director->map().stage);
    REQUIRE(map);
    // The flare's spot is out of the director's chests (RunController::BeginArena), not out of the map both PCs index.
    CHECK(director->map().chests.size() + 1 == map->chests.size());
    const std::uint64_t sites = host.ChestSites();
    std::size_t count = 0;
    for (std::size_t i = 0; i < map->chests.size() && i < 64; ++i) {
        if (!(sites & (UINT64_C(1) << i))) continue;
        ++count;
        INFO("site " << i);
        CHECK(std::find(director->chests().begin(), director->chests().end(), map->chests[i]) != director->chests().end());
    }
    CHECK(count == director->chests().size());
    const auto& arena = host.controller()->state().arenas.back();
    const auto flareSpot = choice == 0 ? arena.ring : arena.crate_spot;
    REQUIRE(flareSpot);
    const auto flareAt = std::find(map->chests.begin(), map->chests.end(), *flareSpot);
    if (flareAt != map->chests.end()) CHECK_FALSE(sites & (UINT64_C(1) << (flareAt - map->chests.begin())));
}

TEST_CASE("Online reward screen: what each reward puts in its owner's grid", "[online][flare]") {
    namespace orw = rmre5::online_reward;
    for (const char* none : {"supplies", "refine", "perk"}) {
        INFO(none);
        CHECK(orw::EffectsMatch(none, false));
        CHECK_FALSE(orw::EffectsMatch(none, true));
    }
    for (const char* some : {"item", "weapon", "named"}) {
        INFO(some);
        CHECK(orw::EffectsMatch(some, true));
        CHECK_FALSE(orw::EffectsMatch(some, false));
    }
    CHECK_FALSE(orw::EffectsMatch("box", false));
    CHECK_FALSE(orw::EffectsMatch("box", true));
    CHECK_FALSE(orw::OnRewardScreen("perk"));
    CHECK(orw::OnRewardScreen("refine"));
}

TEST_CASE("Quartermaster counts each guest's newest rounds once for this arena only", "[online][coop]") {
    rmre5::online_bet::GuestCounts counts;
    counts.Note(0, 40, 0);
    counts.Note(1, 40, 50);
    counts.Note(1, 40, -1);
    counts.Note(2, 40, 7);
    CHECK(counts.Total(40, 2) == 0);
    CHECK(counts.Total(40, 3) == 50);
    CHECK(counts.Total(40, 4) == 57);
    CHECK(counts.Total(41, 4) == -1);
    counts.Note(2, 41, 8);
    CHECK(counts.Total(41, 4) == 8);
}

TEST_CASE("a contract receipt shows each wallet's debit and the host's actual clear payment", "[online-stops][coop]") {
    namespace np = rmre5::netprobe;
    const auto content = OnlyStop("bounty");
    for (const int players : {3, 4}) {
        CAPTURE(players);
        OnlineStopRun run(content, {}, {"sheva", "sheva_bsaa"}, true, {}, players);
        auto& host = *run.host;
        auto& rc = const_cast<RunController&>(*host.controller());
        std::array<std::int64_t, 4> balances{}, paid{};
        for (int s = 0; s < players; ++s) {
            SeatScope scope(rc, s);
            REQUIRE(scope.ok());
            balances[s] = players == 4 && !s ? 0 : 5000;
            REQUIRE(rc.AdjustSupplies(balances[s] - host.SeatSupplies(s), "fund").ok());
        }
        for (int s = 0; s < players; ++s) REQUIRE(run.Do(s, CommandKind::VoteRoute, run.stopRoute).status.ok());
        REQUIRE(host.phase() == Phase::Stop);
        for (int s = players - 1; s >= 0; --s) REQUIRE(run.Do(s, CommandKind::VoteStop, 0).status.ok());
        for (int s = 0; s < players; ++s) paid[s] = balances[s] - host.SeatSupplies(s);
        if (players == 3) CHECK(paid == std::array<std::int64_t, 4>{668, 666, 666, 0});
        else CHECK(paid == std::array<std::int64_t, 4>{0, 1000, 500, 500});
        CHECK(rc.state().stop_next.seat_deposits == paid);
        run.Deliver();
        run.NextArena();
        REQUIRE(host.ArenaStop());
        CHECK(host.ArenaStop()->seat_deposits == paid);
        std::array<std::int64_t, 4> promised{};
        for (int guest = 1; guest < players; ++guest) {
            const auto st = host.StopHud(run.now, guest);
            REQUIRE(st);
            REQUIRE(st->deposits);
            const auto shares = np::WalletShares(true, players);
            for (const int seat : {0, guest}) {
                CHECK(np::ContractDeposit(2000, shares, seat == 0, st->deposits) == paid[seat]);
                promised[seat] = np::ClearPayment(std::int64_t{8000}, shares, seat == 0);
            }
        }
        run.ClearAll(true);
        REQUIRE(host.ContractMeleeKills() >= 18);
        const auto result = host.FinishArena(run.now);
        REQUIRE(result.ok());
        REQUIRE(result->contract_done);
        CHECK(result->seat_deposits == paid);
        for (int s = 0; s < players; ++s) {
            SeatScope scope(rc, s);
            REQUIRE(scope.ok());
            std::int64_t credit = 0;
            for (const auto& [id, delta] : rc.state().supplies.transactions())
                if (id.find(":stop_contract:") != std::string::npos) credit += delta;
            CHECK(credit == promised[s]);
        }
        RunState back;
        REQUIRE(ParseRunResume(SerializeRunResume(rc.state()), back).ok());
        REQUIRE_FALSE(back.results.empty());
        CHECK(back.results.back().seat_deposits == paid);
    }
}

TEST_CASE("the Quartermaster's live count, clear and wallet include all four bags", "[online-stops][coop][bet]") {
    namespace np = rmre5::netprobe;
    // Rate, rounds per stack (one handgun and one MG stack per player), combined count, Naira per wallet.
    const auto [rate, stack, total, perPlayer] = GENERATE(std::array{40, 150, 1200, 12000}, std::array{600, 150, 1200, 180000},
                                                        std::array{1000, 150, 1200, 300000}, std::array{40, 9000, 72000, 720000});
    INFO("Naira per round " << rate << ", rounds per stack " << stack);
    OnlineStopRun run(OnlyStop("quartermaster", 1.0, rate == 40 ? 0 : rate), {}, {"sheva", "sheva_bsaa"}, true, {}, 4);
    auto& host = *run.host;
    run.Choose(0);
    run.NextArena();
    rmre5::online_bet::GuestCounts counts;
    const int bag = rmre5::roundbet::Rounds({{0x0201, stack}, {0x0202, stack}});
    for (int peer = 0; peer < 3; ++peer) counts.Note(peer, 99, bag);
    const auto team = rmre5::online_bet::TeamRounds(bag, counts.Total(99, 4));
    REQUIRE(team.rounds == total);
    host.NoteRoundsKept(team.rounds);
    aw::Message m;
    m.slot = 0;
    m.senderIsHost = m.resourcesReady = true;
    m.senderChallenge = 21;
    m.recipientChallenge = 42;
    m.snapshot.phase = np::ArenaPhase::Active;
    m.snapshot.players = 4;
    m.snapshot.sequence = 1;
    m.snapshot.epoch = 99;
    m.snapshot.target = m.snapshot.remaining = 30;
    std::array<std::int64_t, 4> live{}, cleared{};
    const auto checkCard = [&](int seat, const np::ArenaSnapshot& snapshot) {
        CAPTURE(seat);
        REQUIRE(snapshot.hud);
        REQUIRE(snapshot.hud->guestSupplies);
        REQUIRE(snapshot.hud->stop);
        const auto& st = *snapshot.hud->stop;
        REQUIRE(st.contract == ArenaStop::kRounds);
        REQUIRE(st.contractCount == total);
        REQUIRE(st.contractTarget == rate);
        const auto shares = np::WalletShares(snapshot.hud->guestSupplies.has_value(), snapshot.players);
        const rmre5::roundbet::Terms terms{st.contractTarget, st.noAmmo, st.noHerbs, shares, seat == 0};
        live[seat] = rmre5::roundbet::Worth(terms, st.contractCount);
        CHECK(live[seat] == perPlayer);
        const auto card = rmre5::roundbet::Live(terms, st.contractCount);
        CHECK(card.goal == std::to_string(total) + " ROUNDS KEPT");
        CHECK(card.status.starts_with("= " + rm::NairaText(perPlayer) + " AT THE END"));
    };
    for (int guest = 1; guest < 4; ++guest) {
        m.snapshot.hud = host.CombatHud(run.now, guest);
        if (guest == 1) checkCard(0, m.snapshot);
        aw::GroupPacket wire{};
        REQUIRE(aw::Encode(m, wire));
        aw::Message heard;
        REQUIRE(aw::Decode(wire.data(), wire.size(), heard));
        checkCard(guest, heard.snapshot);
    }
    run.ClearAll();
    const auto done = host.FinishArena(run.now);
    REQUIRE(done.ok());
    CHECK(done->rounds_kept == total);
    CHECK(done->rounds_naira == 4 * perPlayer);
    CHECK(done->round_pay == rate);

    // Check each clear against the card that seat saw and the amount credited by the run.
    m.snapshot.hud.reset();
    m.snapshot.phase = np::ArenaPhase::Cleared;
    ++m.snapshot.sequence;
    m.snapshot.remaining = 0;
    auto& result = m.snapshot.result.emplace();
    result.supplies = done->supplies_awarded;
    np::SetBetClear(result.detail.emplace(), done->rounds_kept, done->round_pay, done->rounds_naira);
    for (int guest = 1; guest < 4; ++guest) {
        result.own = {{static_cast<std::uint32_t>(done->seat_supplies[0]), static_cast<std::uint32_t>(done->seat_supplies[guest])}};
        aw::Packet wire{};
        REQUIRE(aw::Encode(m, wire));
        aw::Message heard;
        REQUIRE(aw::Decode(wire.data(), wire.size(), heard));
        REQUIRE(heard.snapshot.result);
        for (const int seat : {0, guest}) {
            const auto view = np::ClearFor(*heard.snapshot.result, seat == 0, heard.snapshot.players);
            REQUIRE(view.detail);
            const auto& d = *view.detail;
            CHECK(d.contractTarget == static_cast<std::uint32_t>(total));
            const auto end = rmre5::roundbet::Settle(d.contractDeposit, d.contractTarget, d.contractNaira, view.cut);
            const auto row = rmre5::roundbet::ClearLine(end);
            CHECK(row.label == "THE BET");
            CHECK(row.sub == std::to_string(total) + " rounds kept, " + std::to_string(rate / 4) + " Naira each.");
            cleared[seat] = row.number;
            CHECK(cleared[seat] == live[seat]);
        }
    }
    auto& rc = const_cast<RunController&>(*host.controller());
    for (int seat = 0; seat < 4; ++seat) {
        SeatScope scope(rc, seat);
        REQUIRE(scope.ok());
        std::int64_t credit = 0;
        for (const auto& [id, delta] : rc.state().supplies.transactions())
            if (id.find(":stop_bet:") != std::string::npos) credit += delta;
        CAPTURE(seat);
        CHECK(credit == perPlayer);
        CHECK(credit == live[seat]);
        CHECK(credit == cleared[seat]);
    }
}

TEST_CASE("group bounty stake matches each preview when the last guest closes the vote", "[online][coop][online-stop-fights]") {
    const int players = GENERATE(3, 4);
    OnlineStopRun run(OnlyStop("bounty"), {}, {"sheva", "sheva_bsaa"}, true, {}, players);
    auto& host = *run.host;
    for (int s = 0; s < players; ++s) REQUIRE(run.Do(s, CommandKind::VoteRoute, run.stopRoute).status.ok());
    REQUIRE(host.phase() == Phase::Stop);
    std::array<std::int64_t, 4> before{};
    for (int s = 0; s < players; ++s) {
        const auto view = rmre5::online_intermission::RunView(host, s, run.now);
        REQUIRE(view);
        REQUIRE(view->rows[0].enabled);
        before[s] = host.SeatSupplies(s);
        const auto price = 2000 / players + (s == 0 ? 2000 % players : 0);
        CHECK(view->rows[0].detail == "Team 2000 / You " + std::to_string(price) + " Naira");
    }
    for (int s = 0; s < players; ++s) REQUIRE(run.Do(s, CommandKind::VoteStop, 0).status.ok());
    for (int s = 0; s < players; ++s)
        CHECK(before[s] - host.SeatSupplies(s) == 2000 / players + (s == 0 ? 2000 % players : 0));
}
