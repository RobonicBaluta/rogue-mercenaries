#pragma once

// A single local player's online intermission model. The host/transport supplies
// session-validated results and offers; this model never mutates the run, touches
// another player's inventory, sends packets, pauses the world, or invokes callbacks
// while the native match UI holds its lock. The coordinator polls PendingAction()
// and is responsible for reliable delivery and for verifying each acknowledgement.
//
// Wire-up: keep the model alive until matchui::Close(), temporarily install it with
// matchui::SetModel(), open MatchResults using Presentation::LiveWorld, and call
// matchui::RequestRefresh() after coordinator-driven state changes. Suppress the
// normal model's per-tick SetModel while it is active, restore it after close, and
// prevent the normal run's idle-screen cleanup from closing this online screen.
// Native matchui supplies keyboard, controller and mouse navigation and latches.
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "contract_card.h"
#include "native_menu.h"
#include "round_bet.h"
#include "online_flare.h"
#include "online_weapons_rule.h"
#include "online_arena_codec.h"
#include "intermission_item_icons.h"
#include "rm/economy.h"
#include "intermission_screens.h"
#include "online_intermission_codec.h"
#include "online_loan.h"
#include "online_maps.h"
#include "online_shop_heals.h"
#include "online_shop_organizer.h"
#include "run_map_view.h"
#include "stage_clear.h"
#include "online_reward_codec.h"
#include "online_run_screens.h"
#include "online_stand_in.h"
#include "run_end.h"
#include "run_shop.h"

namespace rmre5::online_stage_ui {

enum class Phase { Hidden, Results, WaitingForResultsAck, Rewards, WaitingForChoiceAck, Done, Failed };
enum class ActionKind { ResultsReady, ChooseReward, Leave };
struct Action {
    ActionKind kind = ActionKind::ResultsReady;
    std::uint64_t epoch = 0;
    std::uint64_t resultsId = 0;
    std::uint64_t offerId = 0;
    std::uint8_t ownerSlot = 0xFF;
    std::uint8_t choice = 0xFF;
};

class Model final : public nativemenu::Model {
public:
    // Both devices receive the cleared arena's objective and retain their own
    // chosen character. Resolve reward art against their matching local catalog.
    // `stage`: the arena's map (online_maps), for the vote's map of the road so far; arena 1 starts a new road. `look`: what it
    // was fought in, by name ("Night"; "" its map as it is).
    void SetArenaContext(std::shared_ptr<const rm::Content> content, std::string owner, int arena, std::string objective,
                         int stage = -1, const std::string& look = {}, std::uint64_t sittingEpoch = 0) {
        std::lock_guard lock(mutex_);
        content_ = std::move(content);
        owner_ = std::move(owner);
        arena_ = arena;
        objective_ = std::move(objective);
        if (arena <= 1) road_.clear();
        // A rejoin creates a fresh HostSession even halfway through the run. Its first GIVE can arrive
        // before this shop opens, with exactly the same count we last saw in the previous session.
        if (arena <= 1 || giftSession_ != sittingEpoch) giftsSeen_ = 0;
        giftSession_ = sittingEpoch;
        if (arena >= 1 && arena <= 64) {
            if (road_.size() < static_cast<std::size_t>(arena)) road_.resize(static_cast<std::size_t>(arena));
            road_[static_cast<std::size_t>(arena - 1)].stage = stage;
            road_[static_cast<std::size_t>(arena - 1)].look = look;
        }
    }
    // An online upgrade's lines (the Shop Upgrade workshop, 2026-12-07: "now -> after"): the adapter's, from this player's own
    // gun record (its item) and the level the upgrade reaches; none set (the tests), its text alone.
    using UpgradeLines = std::function<std::vector<nativemenu::StatSection>(std::uint16_t gun, int toLevel, std::uint64_t epoch)>;
    void SetUpgradeLines(UpgradeLines lines) {
        std::lock_guard lock(mutex_);
        upgradeLines_ = std::move(lines);
    }
    // This PC's player's health (health_bar.h; the QoL Ideas workshop, 2026-12-14): beside the shared Naira, on the heal's
    // square and panel; the heal not asked for at full health. None set (the tests): no bar.
    using Health = std::function<healthbar::Reading()>;
    void SetHealth(Health health) {
        std::lock_guard lock(mutex_);
        health_ = std::move(health);
    }
    // This PC's player's guns for the shop's strip (run_shop.h; the Refine shop answers, 2026-12-25): each in its grid, the
    // rounds held for it and its magazine. None set (the tests): no guns across the top.
    struct ShopGun {
        std::uint16_t item = 0;  // its record's item
        std::string name;
        std::uint32_t ammo = 0;  // the rounds it takes (0 none)
        int rounds = -1;         // loaded and in the grid (-1: not counted)
        int magazine = 0;        // full (0: none)
    };
    using ShopGuns = std::function<std::vector<ShopGun>()>;
    void SetShopGuns(ShopGuns guns) {
        std::lock_guard lock(mutex_);
        shopGuns_ = std::move(guns);
    }
    // A shop row pressed that the team's Naira cannot pay (the Merchant's "you're short", voice_out.h); none set (the tests):
    // nothing said.
    using Short = std::function<void()>;
    void SetShort(Short shortOf) {
        std::lock_guard lock(mutex_);
        short_ = std::move(shortOf);
    }
    using NewMaps = std::function<bool(int)>;
    void SetNewMaps(NewMaps isNew) {
        std::lock_guard lock(mutex_);
        newMaps_ = std::move(isNew);
    }
    // The online road so far: each arena's map and letter (kept between arenas; the vote's map).
    struct Played {
        int stage = -1;
        std::string rating;
        std::string look;  // rm/map_looks.h, its name
    };
    std::vector<Played> Road() const {
        std::lock_guard lock(mutex_);
        return road_;
    }
    // The vote as the run's map (Route C online): the road so far, where the players are, the choices (each row its map).
    // `isNew`: a map pack's map this PC's player has not won on yet (RunController::MapIsNew): its NEW tag, each player's own.
    static void AddRoadMap(nativemenu::Screen& screen, const online_intermission::View& view, const std::vector<Played>& road,
                           const std::function<bool(int)>& isNew = {}) {
        using State = nativemenu::MapNode::State;
        // A row's map by its name: a Duo stage's or (2026-12-06) a campaign area's.
        const auto stageOf = [](const std::string& title) { return online_maps::FromName(title); };
        nativemenu::RunMap map;
        for (std::size_t i = 0; i < road.size(); ++i) {
            nativemenu::MapNode node;
            node.stage = road[i].stage;
            node.name = road[i].stage >= 0 ? online_maps::Name(road[i].stage) : "Arena " + std::to_string(i + 1);
            // A layer passed with no arena of its own is a "?" stop (2026-12-09: online stops count as their layer's arena).
            if (road[i].stage < 0 && i + 1 < road.size()) {
                node.stop = true;
                node.name = "?";
            }
            node.tier = 1;
            node.state = i + 1 == road.size() ? State::Here : State::Done;
            node.rating = road[i].rating;
            node.look = Upper(road[i].look);
            node.next = {0};
            map.layers.push_back({node});
        }
        std::vector<nativemenu::MapNode> choices;
        for (std::size_t i = 0; i < view.count && i < screen.items.size(); ++i) {
            nativemenu::MapNode node;
            node.name = view.rows[i].title;
            node.stage = stageOf(view.rows[i].title);
            node.tier = 1;
            node.state = State::Choice;
            node.item = static_cast<int>(i);
            node.stop = view.rows[i].catalogId == online_intermission::kStopRouteId;  // a "?" stop on both machines' maps
            screen.items[i].stage = node.stage;
            if (const std::string look(online_intermission::LookOfRoute(view.rows[i].catalogId)); !look.empty()) {
                node.look = Upper(look);
                screen.items[i].detail = runmapview::LookDetail(screen.items[i].detail, node.look);
            }
            node.fresh = isNew && runmapview::TagsNew(node) && isNew(node.stage);
            if (node.fresh) screen.items[i].detail = runmapview::NewDetail(screen.items[i].detail);
            choices.push_back(std::move(node));
        }
        if (choices.empty() || map.layers.empty()) return;
        map.layers.back().back().next.clear();
        for (std::size_t i = 0; i < choices.size(); ++i) map.layers.back().back().next.push_back(static_cast<int>(i));
        map.layers.push_back(std::move(choices));
        // The partner's vote under its arena in the partner's colour (the owner line says this player's seat: "P1 - ...").
        if (view.players > 2) {
            map.voters = view.players;
            for (int seat = 0; seat < view.players; ++seat)
                if (view.routeVotes[seat] <= view.count) map.votes[seat] = static_cast<int>(view.routeVotes[seat]) - 1;
        } else if (view.partnerVote >= 0 && static_cast<std::size_t>(view.partnerVote) < view.count) {
            const int local = view.owner.size() > 1 && view.owner[0] == 'P' && view.owner[1] == '2' ? 1 : 0;
            map.votes[1 - local] = view.partnerVote;
        }
        screen.map = std::move(map);
    }
    // The vote as solo's run map (2026-12-21, the "Online: the same run as solo" workshop's V; view format 13): the host's whole
    // map, named from this PC's own content and drawn by solo's runmapview::Make (every layer ahead, the tiers, the bosses and
    // the bosses' arenas, the stops met, each arena's letter), its Ascension under it; each row as solo's names it (BOSS, its
    // tier, a "?" stop, its look, NEW) in solo's colours, a vote's word after it. Without a map sent: the road (AddRoadMap).
    static void AddRunMap(nativemenu::Screen& screen, const online_intermission::View& view, const rm::Content& content,
                          const std::function<bool(int)>& isNew = {}) {
        const online_screens::MapInputs in = online_screens::InputsOf(view.map, content);
        nativemenu::RunMap map = runmapview::Make(in.layers, in.results, in.choices, isNew);
        if (view.map.ascension > 0)
            map.note = "Ascension " + std::to_string(view.map.ascension) + (map.note.empty() ? "" : "   " + map.note);
        const std::size_t at = view.map.here == online_screens::kNone ? 0 : static_cast<std::size_t>(view.map.here) + 1;
        for (std::size_t i = 0; i < view.count && i < screen.items.size() && at < map.layers.size(); ++i) {
            const nativemenu::MapNode* node = nullptr;
            for (const nativemenu::MapNode& n : map.layers[at]) {
                if (n.item == static_cast<int>(i)) node = &n;
            }
            if (node == nullptr) continue;
            auto& item = screen.items[i];
            item.stage = node->stop ? -1 : node->stage;
            if (!view.rows[i].enabled) continue;  // its reason stays ("Outside the online test map pool.")
            // A boss arena of a run with Nightmares (NIGHTMARE online, 2026-12-23): NIGHTMARE in solo's red, and as solo's row's help
            // what makes it one (this PC's content, from the node's traits) and what it pays (the host's row).
            if (node->boss && view.map.layers.size() > at && in.layers.size() > at) {
                const rm::RunMapNodeView* v = nullptr;
                if (i < in.choices.size() && in.choices[i].node >= 0 && static_cast<std::size_t>(in.choices[i].node) < in.layers[at].size())
                    v = &in.layers[at][static_cast<std::size_t>(in.choices[i].node)];
                const rm::MapDef* m = v ? content.FindMapByStage(v->map_key) : nullptr;
                std::string help;
                if (v && v->nightmare && m && m->boss) {
                    const auto& cfg = content.economy().nightmare;
                    help = rm::nightmare::Text(cfg, m->boss->unit_class, v->nightmare_traits);
                    std::string chips;
                    for (const std::string& name : rm::nightmare::MutatorNames(cfg, v->nightmare_traits)) chips += (chips.empty() ? "" : ", ") + name;
                    if (!chips.empty()) help = chips + ". " + help;
                }
                if (!item.detail.empty() && item.detail != "VOTE SENT" && item.detail != "PARTNER VOTED")
                    help += (help.empty() ? "" : "\n") + item.detail;
                if (!help.empty()) item.help = intermission::PlainText(help);
            }
            std::string detail = node->stop ? std::string("?") : node->nightmare ? std::string("NIGHTMARE") : node->boss ? std::string("BOSS")
                                 : node->tier > 0 ? "TIER " + std::to_string(node->tier) : std::string();
            if (!node->stop && !node->look.empty()) detail = runmapview::LookDetail(detail, node->look);
            if (node->fresh) detail = runmapview::NewDetail(detail);
            const bool vote = item.detail == "VOTE SENT" || item.detail == "PARTNER VOTED";
            item.detail = vote ? (detail.empty() ? item.detail : detail + "   " + item.detail) : detail;
            if (node->stop) item.icon = "star";
            if (node->tier == 2) item.color = 0xFFFFD27Fu;
            if (node->tier >= 3 || node->boss) item.color = 0xFFFF7A5Cu;
            if (node->nightmare) item.color = 0xFFC41C3Au;  // solo's Nightmare red
        }
        if (view.players > 2) {
            map.voters = view.players;
            for (int seat = 0; seat < view.players; ++seat)
                if (view.routeVotes[seat] <= view.count) map.votes[seat] = static_cast<int>(view.routeVotes[seat]) - 1;
        } else if (view.partnerVote >= 0 && static_cast<std::size_t>(view.partnerVote) < view.count) {
            const int local = view.owner.size() > 1 && view.owner[0] == 'P' && view.owner[1] == '2' ? 1 : 0;
            map.votes[1 - local] = view.partnerVote;
        }
        screen.map = std::move(map);
    }
    // A stop's contract on the stage's end (2026-12-21): CONTRACT DONE and its Naira, or CONTRACT FAILED and the deposit lost, as
    // solo's AddContractLine writes it, from the host's clear.
    static nativemenu::StageClear::Line ContractLine(const netprobe::ArenaClearDetail& d, bool cut) {
        contract::Terms t;
        t.kind = d.contract == 1 ? "melee" : "no_hit";
        t.target = d.contractTarget;
        t.naira = d.contractNaira;
        t.deposit = d.contractDeposit;
        if (d.contractReward > 0 && d.contractReward <= rm::kRarityCount)
            t.reward = std::string(rm::RarityName(rm::kAllRarities[d.contractReward - 1u]));
        return contract::ClearLine(contract::Settle(t, d.contractDone, d.meleeKills, d.hits, cut, d.contractPick));
    }
    // Wesker's Test on the stage's end (2026-12-22, card E): PASSED and what its clear paid, or FAILED, as solo's AddRuleLine
    // writes it, from the host's clear; its name and perk from this PC's own stops.json (online_rule::OnlineTerms).
    static nativemenu::StageClear::Line RuleLine(const netprobe::ArenaClearDetail& d, const rm::Content* content) {
        const auto rule = online_rule::FromWire(static_cast<std::uint8_t>(d.contractTarget));
        weaponsrule::Terms t;
        if (content != nullptr) {
            t = online_rule::OnlineTerms(content->stops(), rule, [content](const std::string& id) {
                const rm::PerkDef* p = content->FindPerk(id);
                return p != nullptr ? p->name : id;
            });
        } else {
            t.rule = rule;
            t.kept = true;
        }
        t.naira = d.contractNaira;
        return weaponsrule::ClearLine(weaponsrule::Settle(t, d.contractDone));
    }
    // The Signal Flare's line as solo's (2026-12-22, card E; signal_flare.h HoldLine, CrateLine): the ring held or lost, the
    // crate taken, left or never down; its title from this PC's stops.json.
    static nativemenu::StageClear::Line FlareLine(const netprobe::ArenaClearDetail& d, const rm::Content* content) {
        const std::string title = content != nullptr ? online_flare::Title(content->stops()) : std::string();
        if (d.contractTarget == 1) return flare::HoldLine(title, d.contractDone ? 1.0 : 0.0, 1.0);
        return flare::CrateLine("", d.contractDone, d.contractTarget != 3);
    }
    // The run's end as solo's (2026-12-21): runend::Build on the host's run and this PC's banking (online_screens::WithBank),
    // each arena named from this PC's content. `id`: the screen's, non-zero.
    static nativemenu::RunEnd RunEndOf(const rm::RunSummary& s, const std::vector<std::string>& names, const rm::Content& content,
                                       std::int64_t balance, const std::string& dailyNext, std::uint32_t id) {
        const rm::EconomyConfig& eco = content.economy();
        runend::Inputs in;
        in.id = id | 1u;
        for (std::size_t i = 0; i < in.marks.size() && i < eco.rating.score.marks.size(); ++i) in.marks[i] = eco.rating.score.marks[i];
        for (const std::string& name : names) in.arenaNames.push_back(intermission::PlainText(name));
        in.deathRate = eco.credits.death_rate;
        in.balance = balance;
        in.dailyNext = dailyNext;
        return runend::Build(s, in);
    }
    // The host's run's summary once the run is over (the finished view's), for the adapter's RunEndOf; none before or without.
    std::optional<online_screens::RunEnd> FinishedRun() const {
        std::lock_guard lock(mutex_);
        if (!intermissionView_ || intermissionView_->phase != online_intermission::Phase::Finished || !intermissionView_->runEnd.known)
            return std::nullopt;
        return intermissionView_->runEnd;
    }
    // The run's end shown in place of RUN COMPLETE (once, on the finished view); `header` solo's title (runend::Title).
    bool SetRunEnd(nativemenu::RunEnd end, std::string header) {
        std::lock_guard lock(mutex_);
        if (!intermissionView_ || intermissionView_->phase != online_intermission::Phase::Finished || runEnd_.id != 0 || !end.id)
            return false;
        runEnd_ = std::move(end);
        runEndHeader_ = std::move(header);
        return true;
    }
    bool ShowsRunEnd() const {
        std::lock_guard lock(mutex_);
        return runEnd_.id != 0;
    }
    // The run's end's boards as they change (2026-12-21, the workshop's L): its place on the CO-OP board while it is sent and
    // once it lands, and the BOUNTY it paid. False: no run's end shown, or nothing changed.
    bool UpdateRunEndBoards(const nativemenu::BoardLanding& landing, const std::string& bounty) {
        std::lock_guard lock(mutex_);
        if (!runEnd_.id || (runEnd_.landing == landing && runEnd_.bounty == bounty)) return false;
        runEnd_.landing = landing;
        runEnd_.bounty = bounty;
        return true;
    }
    // Lines this PC adds to the stage's end once it is shown (2026-12-21: its own achievements, as solo's AddAchievementLines).
    bool AddClearLines(std::uint64_t epoch, const std::vector<nativemenu::StageClear::Line>& lines) {
        std::lock_guard lock(mutex_);
        if (epoch_ != epoch || phase_ != Phase::Results || !stageClear_.id || lines.empty()) return false;
        stageClear_.did.insert(stageClear_.did.end(), lines.begin(), lines.end());
        return true;
    }
    bool ShowClear(std::uint64_t epoch, const netprobe::ArenaClear& result) {
        std::lock_guard lock(mutex_);
        if (epoch_ != epoch || phase_ != Phase::Results || clear_) return false;
        clear_ = result;
        const bool plus = result.score && result.score->plus;
        if (arena_ >= 1 && static_cast<std::size_t>(arena_) <= road_.size())
            road_[static_cast<std::size_t>(arena_ - 1)].rating = std::string(rm::RatingName(result.rating)) + (plus ? "+" : "");
        summary_ = intermission::ClearSummary(result.rating, result.seconds, result.kills, result.damage,
                                               result.supplies, result.credits, plus);
        if (result.score && result.score->score > 0) {
            summary_ = intermission::ScoreTally(result.score->score, result.score->untouched, result.score->quick,
                                                result.score->finisher) + "\n" + summary_;
        }
        // The stage's end, played as offline (stage_clear.h): its points and the rank bar on its par.
        stageClear_ = {};
        if (result.score && result.score->par > 0) {
            stageclear::ArenaInputs in;
            in.seconds = result.seconds;
            in.kills = static_cast<int>(result.kills);
            in.damage = result.damage;
            in.naira = result.supplies;
            in.credits = result.credits;
            in.score = result.score->score;
            in.par = result.score->par;
            in.untouched = result.score->untouched;
            in.quick = result.score->quick;
            in.finisher = result.score->finisher;
            in.rating = result.rating;
            in.plus = result.score->plus;
            if (result.detail) {  // solo's rows (2026-12-21): best chain and hits taken, and a death's note on the rank
                in.bestChain = result.detail->bestChain;
                in.hits = result.detail->hits;
                in.deaths = result.detail->deaths;
            }
            if (result.bonus) {  // BONUS TIME's row (the Hourglasses online workshop, 2026-12-17), as offline
                in.bonusGiven = result.bonus->given;
                in.bonusDone = result.bonus->done;
                in.bonusMissed = result.bonus->missed;
                in.bonusPoints = result.bonus->points;
                in.bonusNaira = result.bonus->naira;
            }
            if (content_) {
                in.marks = content_->economy().rating.score.marks;
                in.chainSeconds = content_->economy().rating.score.chain_seconds;
            }
            const auto id = static_cast<std::uint32_t>(((epoch ^ (epoch >> 32)) * 2654435761u + static_cast<std::uint64_t>(arena_)) | 1u);
            stageClear_ = stageclear::Arena(in, id);
            if (result.detail && result.detail->contract == netprobe::kBetDetail)  // the Quartermaster's Bet (2026-12-22)
                stageClear_.did.push_back(roundbet::ClearLine(roundbet::Settle(result.detail->contractDeposit, result.detail->contractTarget,
                                                                               result.detail->contractNaira, result.cut)));
            else if (result.detail && result.detail->contract == netprobe::kRuleDetail)  // Wesker's Test (2026-12-22)
                stageClear_.did.push_back(RuleLine(*result.detail, content_.get()));
            else if (result.detail && result.detail->contract == netprobe::kFlareDetail)  // the Signal Flare (2026-12-22)
                stageClear_.did.push_back(FlareLine(*result.detail, content_.get()));
            else if (result.detail && result.detail->contract) stageClear_.did.push_back(ContractLine(*result.detail, result.cut));
        }
        return true;
    }
    // The coordinator supplies host-authored, locally validated result text.
    bool BeginResults(std::uint64_t epoch, std::uint8_t ownerSlot, std::uint64_t resultsId,
                      const std::string& summary) {
        if (!epoch || ownerSlot >= 16 || !resultsId || !online_reward::Text(summary, 128, true)) return false;
        std::lock_guard lock(mutex_);
        if (phase_ != Phase::Hidden) return false;
        epoch_ = epoch; ownerSlot_ = ownerSlot; resultsId_ = resultsId;
        summary_ = summary; phase_ = Phase::Results;
        return true;
    }
    void Reset() {
        std::lock_guard lock(mutex_);
        phase_ = Phase::Hidden; epoch_ = resultsId_ = offerId_ = 0; ownerSlot_ = 0xFF;
        offerCount_ = 0; rerollTokens_ = 0; offers_ = {}; pending_.reset(); resultsAcked_ = false; finishAllowed_ = false; summary_.clear(); error_.clear();
        intermissionEnabled_ = false; voteMap_.reset(); intermissionView_.reset(); intermissionPending_.reset(); gifts_ = 0;
        reviveHealth_.reset();
        again_ = false;
        intermissionRequest_ = 0; intermissionRefused_ = false;
        declinedPurchase_.reset();
        displayedIntermissionRevision_ = 0;
        pickingRecipient_ = false;
        standInKey_ = standInVoteKey_ = 0;
        standInTries_ = {};
        standInSends_ = 0;
        standInGaveUp_ = false;
        standInSentRequest_ = 0;
        standInShown_ = false;
        content_.reset(); clear_.reset(); owner_.clear(); objective_.clear(); arena_ = 0;
        stageClear_ = {};
        runEnd_ = {};
        runEndHeader_.clear();
        organizer_ = {};
        offeredRefines_.clear();
        refineReveal_ = {};
        refineNote_.reset();
    }
    // The REFINED card's line for the log, once a card is queued (2026-12-20): taken once.
    std::optional<std::string> TakeRefineNote() {
        std::lock_guard lock(mutex_);
        auto note = std::move(refineNote_);
        refineNote_.reset();
        return note;
    }
    // The tier the latest view gives one of this player's guns (its item), for ORGANIZE's sale price; none when it does not.
    std::optional<rm::Rarity> GunTier(std::uint32_t item) const {
        std::lock_guard lock(mutex_);
        if (!intermissionView_ || (item >> 8) != 1) return std::nullopt;
        for (std::size_t i = 0; i < intermissionView_->gunTierCount && i < intermissionView_->gunTiers.size(); ++i) {
            const auto& t = intermissionView_->gunTiers[i];
            if (t.gun == (item & 0xFF) && t.rarity < rm::kRarityCount) return rm::kAllRarities[t.rarity];
        }
        return std::nullopt;
    }
    // The share of a price this player's sales pay, as the latest view says (the half when it does not).
    double SaleShare() const {
        std::lock_guard lock(mutex_);
        return intermissionView_ && intermissionView_->salePercent ? intermissionView_->salePercent / 100.0 : 0.5;
    }
    Phase CurrentPhase() const { std::lock_guard lock(mutex_); return phase_; }
    /// The online SHOP (or the ORGANIZE opened from it) is this player's screen: the shop songs play (the user's Shop Songs
    /// answers, 2026-12-07; each player hears their own).
    bool ShowingShop() const {
        std::lock_guard lock(mutex_);
        return phase_ != Phase::Hidden && phase_ != Phase::Failed && intermissionView_.has_value() && intermissionView_->phase == online_intermission::Phase::Shop;
    }
    /// The online map after the SHOP is this player's screen: the vote, the wait for the partner, the route chosen (the
    /// user's Map Music ask, 2026-12-08: the shop song plays on the map too). True for Chosen only with `chosen`.
    bool ShowingMap(bool chosen) const {
        std::lock_guard lock(mutex_);
        if (phase_ == Phase::Hidden || phase_ == Phase::Failed || !intermissionView_.has_value()) return false;
        const auto p = intermissionView_->phase;
        return p == online_intermission::Phase::Route || p == online_intermission::Phase::Waiting ||
               p == online_intermission::Phase::Stop || p == online_intermission::Phase::Pick ||
               (chosen && p == online_intermission::Phase::Chosen);
    }
    // AGAIN TOGETHER at the run's end: offered (the game says, each arena), and chosen by this player.
    void SetAgainOffered(bool offered, int players = 2) {
        std::lock_guard lock(mutex_);
        againOffered_ = offered;
        againPlayers_ = players;
    }
    void SetGroupFaces(std::array<int, 4> faces) {
        std::lock_guard lock(mutex_);
        groupFaces_ = faces;
    }
    bool AgainChosen() const { std::lock_guard lock(mutex_); return again_; }
    bool AtSessionEnd() const {
        std::lock_guard lock(mutex_);
        return phase_ == Phase::Failed || (phase_ == Phase::Done &&
            (intermissionEnabled_ ? intermissionView_ && online_intermission::EndsSession(intermissionView_->phase) : finishAllowed_));
    }
    std::optional<Action> PendingAction() const { std::lock_guard lock(mutex_); return pending_; }

    // Enable before the reward completes, so the old one-stage exit never
    // appears while the host is preparing the first continuation view.
    bool EnableIntermission(std::uint64_t epoch, std::uint8_t ownerSlot) {
        std::lock_guard lock(mutex_);
        if (phase_ == Phase::Hidden || phase_ == Phase::Failed || epoch != epoch_ || ownerSlot != ownerSlot_)
            return false;
        intermissionEnabled_ = true;
        return true;
    }
    std::optional<online_intermission::Action> PendingIntermissionAction() const {
        std::lock_guard lock(mutex_);
        return intermissionPending_;
    }
    // The online stand-in's turn (online_stand_in.h; dev "online_stand_in", the "Online: the next steps" workshop's T1): this
    // machine answers the screen it shows as a press of its player's would (Decide's own actions, sent the same way), once the
    // screen has been open (`shown`: the menu is this model's) for kDelay. An answer that did not go through is tried again, a
    // choice that failed twice is passed over, and after kMostSends on one screen it is the player's. What it did, for the log
    // (empty: nothing this time).
    std::string StandInTurn(double now, bool shown) {
        std::lock_guard lock(mutex_);
        const online_intermission::View* view =
            phase_ == Phase::Done && intermissionEnabled_ && intermissionView_ ? &*intermissionView_ : nullptr;
        const std::uint64_t key = (epoch_ * 0x9E3779B97F4A7C15ull) ^ (static_cast<std::uint64_t>(phase_) << 48) ^
                                  (view ? (static_cast<std::uint64_t>(view->phase) << 40) ^ (static_cast<std::uint64_t>(view->revision) + 1) : 0);
        // The delay counts from the screen being open (the clear pose holds it closed a few seconds).
        const bool fresh = key != standInKey_ || !standInShown_;
        standInShown_ = shown;
        if (fresh || !shown) {
            standInKey_ = key;
            standInSince_ = now;
        }
        // One screen's answers: from when it (this arena's shop, its route, this stop) first showed; its tries and sends.
        const std::uint64_t voteKey = view ? (epoch_ * 0x9E3779B97F4A7C15ull) ^ (static_cast<std::uint64_t>(view->phase) << 40) ^
                                                 (static_cast<std::uint64_t>(view->stop.index) << 32) ^ 1u
                                           : 0;
        if (voteKey != standInVoteKey_) {
            standInVoteKey_ = voteKey;
            standInVoteSince_ = now;
            standInTries_ = {};
            standInSends_ = 0;
            standInSentRequest_ = 0;
            standInGaveUp_ = false;
        }
        if (!shown || now - standInSince_ < stand_in::kDelay || pending_ || intermissionPending_ || organizer_.open) return {};
        if (phase_ == Phase::Results) {
            pending_ = Action{ActionKind::ResultsReady, epoch_, resultsId_, 0, ownerSlot_, 0xFF};
            phase_ = Phase::WaitingForResultsAck;
            return "went on from the stage clear";
        }
        if (phase_ == Phase::Rewards && offerCount_ > 0) {
            pending_ = Action{ActionKind::ChooseReward, epoch_, resultsId_, offerId_, ownerSlot_, 0};
            phase_ = Phase::WaitingForChoiceAck;
            return "took the first of " + std::to_string(offerCount_) + " rewards: " + offers_[0].title;
        }
        if (!view || intermissionRequest_ == std::numeric_limits<std::uint32_t>::max()) return {};
        const int local = LocalSeat(*view);
        if (standInSentRequest_) {
            // The last answer's fate: taken (the host acknowledged it), or not (held back here, or refused) with its row still
            // offered, which is then tried again after kDelay.
            const bool took = view->acknowledged == standInSentRequest_ && view->receipt == online_intermission::Receipt::Accepted;
            const bool refused = view->acknowledged == standInSentRequest_ && view->receipt == online_intermission::Receipt::Refused;
            standInSentRequest_ = 0;
            const int again = took ? -1 : stand_in::Row(*view, local, now - standInVoteSince_, standInTries_);
            if (again >= 0 && view->rows[static_cast<std::size_t>(again)].kind == standInSentKind_ &&
                view->rows[static_cast<std::size_t>(again)].choice == standInSentChoice_) {
                standInTries_.Fail(standInSentKind_, standInSentChoice_);
                standInSince_ = now;
                return std::string("the last answer did not go through (") + (refused ? "the host refused it" : "held back on this machine") +
                       (standInTries_.Skips(standInSentKind_, standInSentChoice_) ? "); passing that choice over" : "); trying it again");
            }
        }
        if (standInSends_ >= stand_in::kMostSends) {
            if (standInGaveUp_) return {};
            standInGaveUp_ = true;
            return "left this screen to the player after " + std::to_string(standInSends_) + " answers that did not go through";
        }
        const int index = stand_in::Row(*view, local, now - standInVoteSince_, standInTries_);
        if (index < 0) return {};
        const auto& row = view->rows[static_cast<std::size_t>(index)];
        intermissionPending_ = online_intermission::Action{epoch_, view->revision, ++intermissionRequest_, row.kind, row.choice, 0};
        intermissionRefused_ = false;
        declinedPurchase_.reset();
        standInSentRequest_ = intermissionRequest_;
        standInSentKind_ = row.kind;
        standInSentChoice_ = row.choice;
        ++standInSends_;
        return stand_in::Said(*view, local, index);
    }
    bool DeclineUnsentPurchase(std::uint32_t request, bool doesNotFit = false) {
        std::lock_guard lock(mutex_);
        if (!intermissionPending_ || intermissionPending_->kind != online_intermission::Kind::Purchase ||
            intermissionPending_->request != request) return false;
        declinedPurchase_ = {intermissionPending_->choice, doesNotFit
            ? "There is no room for it in your inventory or your storage. You kept your Naira."
            : "Your inventory could not be read. Try again or choose another action. You kept your Naira."};
        intermissionPending_.reset();
        return true;
    }
    bool ReadOrganizerRequest(std::optional<GridMove>& move) const {
        std::lock_guard lock(mutex_);
        if (!organizer_.open || phase_ != Phase::Done) return false;
        move = organizer_.move;
        return true;
    }
    void CancelOrganizerMove() {
        std::lock_guard lock(mutex_);
        if (!organizer_.open) return;
        organizer_ = {};
        organizer_.open = true;
    }
    bool UpdateOrganizer(const online_inventory::Inventory& grid, std::array<std::string, online_inventory::kCells> labels,
                         bool resolved, bool changed, std::array<std::string, online_inventory::kCells> icons = {},
                         OrganizerCellInfo info = {}) {
        std::lock_guard lock(mutex_);
        return organizer_.Update(grid, std::move(labels), resolved, changed, std::move(icons), info);
    }
    // A sale or a Store the game thread found stale before sending it (the cell changed): withdrawn, the player told (M11b B5).
    bool DeclineUnsentSale(std::uint32_t request, const std::string& why = "Your inventory changed. Select the item again.") {
        std::lock_guard lock(mutex_);
        if (!intermissionPending_ || (intermissionPending_->kind != online_intermission::Kind::Sell &&
                                      intermissionPending_->kind != online_intermission::Kind::Store &&
                                      intermissionPending_->kind != online_intermission::Kind::Keep) ||
            intermissionPending_->request != request) return false;
        const bool store = intermissionPending_->kind != online_intermission::Kind::Sell;
        intermissionPending_.reset();
        if (store) organizer_.BoxSettled(false, false, why);
        else organizer_.SaleSettled(false, why);
        return true;
    }
    // A stop's vote or pick the game thread could not send (the grid could not be read, the choice's item is not held).
    bool DeclineUnsentStop(std::uint32_t request) {
        std::lock_guard lock(mutex_);
        if (!intermissionPending_ || (intermissionPending_->kind != online_intermission::Kind::VoteStop &&
                                      intermissionPending_->kind != online_intermission::Kind::PickStop) ||
            intermissionPending_->request != request) return false;
        intermissionPending_.reset();
        return true;
    }
    // A Take the game thread could not send (the entry is gone, it does not fit, the grid could not be read): withdrawn.
    bool DeclineUnsentTake(std::uint32_t request, const std::string& why) {
        std::lock_guard lock(mutex_);
        if (!intermissionPending_ || intermissionPending_->kind != online_intermission::Kind::Take ||
            intermissionPending_->request != request) return false;
        intermissionPending_.reset();
        organizer_.BoxSettled(true, false, why);
        return true;
    }
    // How many times the partner gave this player Naira since the last call (own wallets), for the toast.
    int TakeGifts() {
        std::lock_guard lock(mutex_);
        return std::exchange(gifts_, 0);
    }
    // The player's own storage while ORGANIZE is open (K1 "own"), for the game thread to price; and the prices back.
    std::vector<online_intermission::OwnEntry> OwnStorage() const {
        std::lock_guard lock(mutex_);
        if (!organizer_.open || !intermissionView_) return {};
        return {intermissionView_->own.begin(), intermissionView_->own.begin() + std::min<std::size_t>(intermissionView_->ownCount, intermissionView_->own.size())};
    }
    bool PriceOwnStorage(const std::map<std::uint8_t, std::int64_t>& prices) {
        std::lock_guard lock(mutex_);
        return organizer_.open && organizer_.PriceOwn(prices);
    }
    // The team box's and the storage's items in the latest view, for the game thread to name; and their names (and icons) back.
    std::vector<std::uint16_t> TeamBoxItems() const {
        std::lock_guard lock(mutex_);
        std::vector<std::uint16_t> items;
        if (!organizer_.open || !intermissionView_) return items;
        for (std::size_t i = 0; i < intermissionView_->boxCount && i < intermissionView_->box.size(); ++i)
            items.push_back(intermissionView_->box[i].item);
        for (std::size_t i = 0; i < intermissionView_->ownCount && i < intermissionView_->own.size(); ++i)
            items.push_back(intermissionView_->own[i].item);
        return items;
    }
    bool NameTeamBox(const std::map<std::uint16_t, std::pair<std::string, std::string>>& names) {
        std::lock_guard lock(mutex_);
        return organizer_.open && organizer_.NameBox(names);
    }
    bool ShowIntermission(std::uint64_t epoch, std::uint8_t ownerSlot, const online_intermission::View& view,
                          std::optional<online_intermission::ReviveHealth> reviveHealth = std::nullopt) {
        using namespace online_intermission;
        if (view.epoch != epoch || !online_intermission::wire::ValidView(view)) return false;
        std::lock_guard lock(mutex_);
        if (!intermissionEnabled_ || epoch != epoch_ || ownerSlot != ownerSlot_) return false;
        if (view.phase == online_intermission::Phase::Finished && phase_ == Phase::WaitingForResultsAck &&
            resultsAcked_ && !offerId_ && !pending_ && view.count == 0) phase_ = Phase::Done;
        if (phase_ != Phase::Done) return false;
        if (intermissionView_) {
            if (view.revision < intermissionView_->revision) return false;
            if (view.revision == intermissionView_->revision) return view == *intermissionView_;
        }
        const std::optional<online_intermission::View> before = std::move(intermissionView_);
        // The partner's GIVEs since this PC last saw the count (TakeGifts): one can come before this player's own shop opens.
        if (view.gifts < giftsSeen_) giftsSeen_ = 0;  // another session's count
        gifts_ += view.gifts - giftsSeen_;
        giftsSeen_ = view.gifts;
        if (!before || before->players != view.players || before->recipient != view.recipient ||
            view.phase != online_intermission::Phase::Shop || !GiveRow(view)) pickingRecipient_ = false;
        // Keep the accepted ballot beside its original destinations until travel. This copy
        // is for drawing only. Decide always sees Waiting or Chosen and cannot vote twice.
        if (view.players > 2 && view.phase == online_intermission::Phase::Route) {
            voteMap_ = std::make_unique<online_intermission::View>(view);
        } else if (voteMap_ && view.epoch == voteMap_->epoch && view.recipient == voteMap_->recipient &&
                   view.players == voteMap_->players && view.routeVotes[view.recipient] &&
                   (view.phase == online_intermission::Phase::Waiting || view.phase == online_intermission::Phase::Chosen)) {
            voteMap_->routeVotes = view.routeVotes;
            voteMap_->status = view.status;
            for (auto& row : voteMap_->rows) row.enabled = false;
        } else voteMap_.reset();
        intermissionView_ = view;
        reviveHealth_ = reviveHealth;
        if (view.phase != online_intermission::Phase::Shop) organizer_ = {};
        if (intermissionPending_ && view.acknowledged == intermissionPending_->request && view.receipt != Receipt::None) {
            intermissionRefused_ = view.receipt == Receipt::Refused;
            // A refine bought in the shop or picked after a stop (2026-12-20): its card, from the row as it was offered.
            if (view.receipt == Receipt::Accepted && before &&
                (intermissionPending_->kind == online_intermission::Kind::Upgrade || intermissionPending_->kind == online_intermission::Kind::PickStop)) {
                for (std::size_t i = 0; i < before->count && i < before->rows.size(); ++i) {
                    const auto& row = before->rows[i];
                    if (row.kind == intermissionPending_->kind && row.choice == intermissionPending_->choice && row.refined.known)
                        QueueRefineCard(row.title, row.gameItem, OfferedHeld(row), row.refined);
                }
            }
            if (intermissionPending_->kind == online_intermission::Kind::Sell || intermissionPending_->kind == online_intermission::Kind::SellKept)
                organizer_.SaleSettled(view.receipt == Receipt::Accepted, view.status);
            else if (intermissionPending_->kind == online_intermission::Kind::Store || intermissionPending_->kind == online_intermission::Kind::Take ||
                     intermissionPending_->kind == online_intermission::Kind::Keep)
                organizer_.BoxSettled(intermissionPending_->kind == online_intermission::Kind::Take, view.receipt == Receipt::Accepted, view.status);
            intermissionPending_.reset();
        }
        NoteOfferedRefines(view);
        return true;
    }

    // An offer can arrive before the results ACK. It is retained but cannot be
    // selected until that ACK arrives. Exact duplicate retransmissions are fine.
    bool SetOffers(std::uint64_t epoch, std::uint8_t ownerSlot, std::uint64_t offerId,
                   const std::array<online_reward::Offer, online_reward::kMaxChoices>& offers, std::uint8_t count,
                   std::uint32_t tokens = 0) {
        if (!offerId || count == 0 || count > online_reward::kMaxChoices) return false;
        for (std::size_t i = 0; i < offers.size(); ++i) {
            const auto& o = offers[i];
            if (i >= count) { if (!online_reward::Empty(o)) return false; continue; }
            if (!online_reward::Text(o.kind, 16, true) || !online_reward::Text(o.id, 32, true) ||
                !online_reward::Text(o.title, 64, true) || !online_reward::Text(o.detail, 128, false) ||
                !online_reward::Text(o.rarity, 16, false)) return false;
        }
        std::lock_guard lock(mutex_);
        if (epoch != epoch_ || ownerSlot != ownerSlot_ || (phase_ != Phase::WaitingForResultsAck &&
            phase_ != Phase::Rewards && phase_ != Phase::WaitingForChoiceAck)) return false;
        if (offerId_ == offerId && offerCount_ == count && offers_ == offers && tokens == rerollTokens_) return true;
        if (offerId_) {
            if (phase_ != Phase::WaitingForChoiceAck || !pending_ || pending_->choice != online_reward::kReroll ||
                offerId != online_reward::NextOffer(offerId_) || !rerollTokens_ || tokens != rerollTokens_ - 1) return false;
            pending_.reset();
        } else if (phase_ != Phase::WaitingForResultsAck && phase_ != Phase::Rewards) return false;
        rerollTokens_ = tokens;
        offerId_ = offerId; offers_ = offers; offerCount_ = count;
        if (resultsAcked_) phase_ = Phase::Rewards;
        return true;
    }
    // The named guns among this machine's reward choices ("Longshot (Legendary) [longshot]", comma-separated; empty: none) and
    // the offer they are in, for the log (2026-12-11).
    std::pair<std::uint64_t, std::string> NamedOffers() const {
        std::lock_guard lock(mutex_);
        std::string out;
        for (std::size_t i = 0; i < offerCount_; ++i) {
            if (offers_[i].kind == "named") out += (out.empty() ? "" : ", ") + offers_[i].title + " [" + offers_[i].id + "]";
        }
        return {offerId_, out};
    }
    bool ConfirmResultsReady(std::uint64_t epoch, std::uint8_t ownerSlot, std::uint64_t resultsId) {
        std::lock_guard lock(mutex_);
        if (epoch != epoch_ || ownerSlot != ownerSlot_ || resultsId != resultsId_ ||
            phase_ != Phase::WaitingForResultsAck || !pending_ || pending_->kind != ActionKind::ResultsReady) return false;
        pending_.reset(); resultsAcked_ = true;
        if (offerId_) phase_ = Phase::Rewards;
        return true;
    }
    bool ResolveReward(std::uint64_t epoch, std::uint8_t ownerSlot, std::uint64_t offerId,
                       std::uint8_t choice, bool accepted) {
        std::lock_guard lock(mutex_);
        if (epoch != epoch_ || ownerSlot != ownerSlot_ || offerId != offerId_ ||
            phase_ != Phase::WaitingForChoiceAck || !pending_ || pending_->kind != ActionKind::ChooseReward ||
            choice == online_reward::kReroll ||
            pending_->choice != choice) return false;
        pending_.reset();
        phase_ = accepted ? Phase::Done : Phase::Failed;
        if (!accepted) error_ = "THE REWARD COULD NOT BE APPLIED";
        // A refine taken (2026-12-20): its card over the screens after it, as solo's.
        if (accepted && choice < offerCount_ && offers_[choice].kind == "refine" && offers_[choice].refined.known) {
            const auto& o = offers_[choice];
            const rm::WeaponBaseDef* gun = content_ ? content_->FindWeapon(o.id) : nullptr;
            QueueRefineCard(o.title, gun && gun->game_item > 0 ? static_cast<std::uint32_t>(gun->game_item) : 0u, o.gun, o.refined);
        }
        return true;
    }
    // The coordinator may open the exit only after the host confirms that both
    // players have finished the one-stage test.
    bool AllowFinish(std::uint64_t epoch, std::uint8_t ownerSlot) {
        std::lock_guard lock(mutex_);
        if (phase_ != Phase::Done || epoch != epoch_ || ownerSlot != ownerSlot_) return false;
        finishAllowed_ = true;
        return true;
    }
    void ConnectionLost() {
        Failure("CONNECTION LOST");
    }
    void Failure(const std::string& reason) {
        std::lock_guard lock(mutex_);
        if (phase_ == Phase::Hidden) return;
        pending_.reset(); intermissionPending_.reset(); phase_ = Phase::Failed; error_ = reason;
    }

    nativemenu::Screen Build(nativemenu::ScreenId) override {
        std::lock_guard lock(mutex_);
        displayedIntermissionRevision_ = intermissionView_ ? intermissionView_->revision : 0;
        using nativemenu::Item;
        using nativemenu::Panel;
        nativemenu::Screen screen;
        screen.owner = owner_;
        switch (phase_) {
            case Phase::Results:
                screen = intermission::ArenaResults(arena_, objective_.empty() ? summary_ : objective_ + "\n" + summary_, owner_);
                screen.stageClear = stageClear_;
                // The map's name after the stage's number, as solo's header (2026-12-21).
                if (content_ && arena_ >= 1 && static_cast<std::size_t>(arena_) <= road_.size()) {
                    const std::string name = online_screens::ArenaName(*content_, road_[static_cast<std::size_t>(arena_ - 1)].stage);
                    if (!name.empty()) screen.header += "   " + Upper(name);
                }
                break;
            case Phase::WaitingForResultsAck:
                screen.panel = Panel::Waiting;
                screen.header = "ARENA CLEARED";
                screen.empty_help = "Preparing your reward choices.";
                break;
            case Phase::Rewards:
                screen.panel = Panel::Reward;
                screen.header = "CHOOSE A REWARD";
                // The rank's floor as solo's header says it ("S: ONE RARE OR BETTER"; 2026-12-20): the host's run lifts a gun first.
                if (content_ && clear_)
                    screen.header += intermission::RankRewardNote(*content_, clear_->rating, clear_->score && clear_->score->plus);
                for (std::size_t i = 0; i < offerCount_; ++i) screen.items.push_back(RewardRow(offers_[i], i));
                if (rerollTokens_) screen.items.push_back(intermission::RewardReroll(rerollTokens_));
                break;
            case Phase::WaitingForChoiceAck:
                screen.panel = Panel::Waiting;
                screen.header = "CONFIRMING REWARD";
                screen.empty_help = "Your shop opens when your reward is delivered.";
                if (pending_ && pending_->choice == online_reward::kReroll) {
                    screen.header = "REROLLING REWARDS";
                    screen.empty_help = "Drawing your new reward choices.";
                }
                break;
            case Phase::Done:
                if (intermissionEnabled_) {
                    BuildIntermission(screen);
                    break;
                }
                screen.panel = Panel::Results;
                screen.header = "ARENA COMPLETE";
                screen.items.push_back(finishAllowed_ ? Item{"RETURN TO ONLINE CO-OP", "Both players return to Rogue Mercenaries.", false}
                                                     : Item{"WAITING FOR OTHER PLAYER", "Waiting for both players to finish.", true});
                break;
            case Phase::Failed:
                screen.panel = Panel::Results;
                screen.header = "ONLINE SESSION";
                screen.items.push_back(Item{"RETURN TO ONLINE CO-OP", error_, false});
                break;
            default:
                screen.panel = Panel::Waiting;
                screen.header = "ONLINE SESSION";
                screen.empty_help = "Waiting for the arena result.";
                break;
        }
        // A refine's card over the screens between arenas after it was bought or taken (solo's AttachRefineReveal); the next
        // arena's Reset drops it.
        if (phase_ == Phase::Done && refineReveal_.id) screen.refineReveal = refineReveal_;
        return screen;
    }
    nativemenu::Decision Decide(nativemenu::ScreenId, int index) override {
        std::lock_guard lock(mutex_);
        using nativemenu::Outcome;
        if (phase_ == Phase::Done && pickingRecipient_) {
            if (index < 0) { pickingRecipient_ = false; return {Outcome::Refresh}; }
            if (!intermissionView_ || intermissionPending_) return {Outcome::Denied};
            const auto& view = *intermissionView_;
            if (view.revision != displayedIntermissionRevision_) return {Outcome::Refresh};
            const auto* row = GiveRow(view);
            if (!row || !row->enabled || index >= view.players - 1 ||
                intermissionRequest_ == std::numeric_limits<std::uint32_t>::max()) return {Outcome::Denied};
            const auto to = static_cast<std::uint8_t>(index + 1 + (index >= view.recipient));
            if (!view.GiveTo(to)) return {Outcome::Denied};
            intermissionPending_ = online_intermission::Action{epoch_, view.revision, ++intermissionRequest_, row->kind, to, 0};
            intermissionRefused_ = pickingRecipient_ = false;
            declinedPurchase_.reset();
            return {Outcome::Refresh};
        }
        if (phase_ == Phase::Done && organizer_.open) {
            const auto decision = organizer_.Decide(index);
            if (organizer_.sellRequest) {
                // M11b B5: the picked cell's sale, as the grid was seen; the host prices it and pays the shared Naira.
                const int cell = *organizer_.sellRequest;
                organizer_.sellRequest.reset();
                if (!intermissionView_ || intermissionPending_ || intermissionView_->phase != online_intermission::Phase::Shop ||
                    intermissionRequest_ == std::numeric_limits<std::uint32_t>::max()) {
                    organizer_.SaleSettled(false, "Wait for your last choice to finish, then sell.");
                } else {
                    const std::uint32_t request = ++intermissionRequest_;
                    intermissionPending_ = online_intermission::Action{epoch_, intermissionView_->revision, request,
                                                                       online_intermission::Kind::Sell, static_cast<std::uint8_t>(cell),
                                                                       request, organizer_.grid};
                    intermissionRefused_ = false;
                }
            }
            const bool waitForShop = !intermissionView_ || intermissionPending_ || intermissionView_->phase != online_intermission::Phase::Shop ||
                                     intermissionRequest_ == std::numeric_limits<std::uint32_t>::max();
            if (organizer_.keepRequest) {
                // The player's own storage (2026-12-21, K1 "own"): the picked cell as the grid was seen, as a Store.
                const int cell = *organizer_.keepRequest;
                organizer_.keepRequest.reset();
                if (waitForShop) {
                    organizer_.BoxSettled(false, false, "Wait for your last choice to finish, then try again.");
                } else {
                    const std::uint32_t request = ++intermissionRequest_;
                    intermissionPending_ = online_intermission::Action{epoch_, intermissionView_->revision, request,
                                                                       online_intermission::Kind::Keep, static_cast<std::uint8_t>(cell),
                                                                       request, organizer_.grid};
                    intermissionRefused_ = false;
                }
            } else if (organizer_.sellKeptRequest) {
                const std::uint8_t id = *organizer_.sellKeptRequest;
                organizer_.sellKeptRequest.reset();
                if (waitForShop) {
                    organizer_.SaleSettled(false, "Wait for your last choice to finish, then sell.");
                } else {
                    intermissionPending_ = online_intermission::Action{epoch_, intermissionView_->revision, ++intermissionRequest_,
                                                                       online_intermission::Kind::SellKept, id, 0};
                    intermissionRefused_ = false;
                }
            } else if (organizer_.storeRequest) {
                // M11b B5, the team box: the picked cell as the grid was seen; the owner takes it out once the host keeps it.
                const int cell = *organizer_.storeRequest;
                organizer_.storeRequest.reset();
                if (waitForShop) {
                    organizer_.BoxSettled(false, false, "Wait for your last choice to finish, then try again.");
                } else {
                    const std::uint32_t request = ++intermissionRequest_;
                    intermissionPending_ = online_intermission::Action{epoch_, intermissionView_->revision, request,
                                                                       online_intermission::Kind::Store, static_cast<std::uint8_t>(cell),
                                                                       request, organizer_.grid};
                    intermissionRefused_ = false;
                }
            } else if (organizer_.takeRequest) {
                // An entry by its id; the game thread plans it against the grid before sending (a purchase's way).
                const std::uint8_t id = *organizer_.takeRequest;
                organizer_.takeRequest.reset();
                if (waitForShop) {
                    organizer_.BoxSettled(true, false, "Wait for your last choice to finish, then try again.");
                } else {
                    intermissionPending_ = online_intermission::Action{epoch_, intermissionView_->revision, ++intermissionRequest_,
                                                                       online_intermission::Kind::Take, id, 0};
                    intermissionRefused_ = false;
                }
            }
            return decision;
        }
        // B on the run map: back to this player's shop (2026-12-22, the user: "you should be able to go back from the map to the
        // shop in case you missclicked"), while the host's view offers it (its own row, until this player's vote is in).
        if (index < 0 && phase_ == Phase::Done && intermissionEnabled_ && intermissionView_ && !intermissionPending_ &&
            (intermissionView_->phase == online_intermission::Phase::Route || intermissionView_->phase == online_intermission::Phase::Waiting)) {
            const auto& view = *intermissionView_;
            if (view.revision != displayedIntermissionRevision_) return {Outcome::Refresh};
            const int back = ReturnToShopRow(view);
            if (back < 0 || intermissionRequest_ == std::numeric_limits<std::uint32_t>::max()) return {Outcome::Denied};
            intermissionPending_ = online_intermission::Action{epoch_, view.revision, ++intermissionRequest_,
                                                               online_intermission::Kind::ReturnToShop, 0, 0};
            intermissionRefused_ = false;
            declinedPurchase_.reset();
            return {Outcome::Refresh};
        }
        // B in the shop: LEAVE SHOP, ready for the vote (the Refine shop answers, 2026-12-25: "B leaves at once"; a B right after
        // the shop came on screen stays, match_ui's runshoplayout::BackGuard).
        if (index < 0 && phase_ == Phase::Done && intermissionEnabled_ && intermissionView_ &&
            intermissionView_->phase == online_intermission::Phase::Shop) {
            const auto& view = *intermissionView_;
            const auto items = ShopItems(view);
            const auto leave = std::find_if(items.begin(), items.end(), [&view](int row) {
                return row >= 0 && view.rows[static_cast<std::size_t>(row)].kind == online_intermission::Kind::LeaveShop;
            });
            if (leave != items.end()) index = static_cast<int>(leave - items.begin());
        }
        if (index < 0) return {Outcome::Stay};  // no unconfirmed reward cancellation
        if (phase_ == Phase::Results && index == 0) {
            pending_ = Action{ActionKind::ResultsReady, epoch_, resultsId_, 0, ownerSlot_, 0xFF};
            phase_ = Phase::WaitingForResultsAck;
            return {Outcome::Refresh};
        }
        if (phase_ == Phase::Rewards && (index < offerCount_ || (index == offerCount_ && rerollTokens_))) {
            const auto choice = index == offerCount_ ? online_reward::kReroll : static_cast<std::uint8_t>(index);
            pending_ = Action{ActionKind::ChooseReward, epoch_, resultsId_, offerId_, ownerSlot_, choice};
            phase_ = Phase::WaitingForChoiceAck;
            return {Outcome::Refresh};
        }
        if (phase_ == Phase::Done && intermissionEnabled_) {
            if (!intermissionView_ || intermissionPending_) return {Outcome::Denied};
            const auto& view = *intermissionView_;
            // A network update can land between drawing the menu and confirming a row.
            if (view.revision != displayedIntermissionRevision_) return {Outcome::Refresh};
            if (view.phase == online_intermission::Phase::Shop) {
                // The items as BuildShop lays them out: the squares by shelf, then the buttons (ShopItems).
                const auto items = ShopItems(view);
                if (index >= static_cast<int>(items.size())) return {Outcome::Denied};
                if (items[static_cast<std::size_t>(index)] == kOrganizeItem) {
                    organizer_.open = true;
                    return {Outcome::Refresh};
                }
                index = items[static_cast<std::size_t>(index)];
            }
            if (online_intermission::EndsSession(view.phase)) {
                const bool again = index == 1 && againOffered_ && view.phase == online_intermission::Phase::Finished;
                if ((index == 0 || again) && !pending_) {
                    again_ = again;  // the return is the same; the game reads this as it begins (ServiceOnlineStageReturn)
                    pending_ = Action{ActionKind::Leave, epoch_, resultsId_, offerId_, ownerSlot_, 0xFF};
                    return {Outcome::Refresh};
                }
                return {Outcome::Denied};
            }
            if (view.phase == online_intermission::Phase::Waiting || view.phase == online_intermission::Phase::Chosen) return {Outcome::Denied};
            if (index < view.count && !view.rows[index].enabled && view.phase == online_intermission::Phase::Shop && short_ &&
                !view.rows[index].purchased && view.rows[index].price > view.supplies) {
                short_();
            }
            if (index >= view.count || !view.rows[index].enabled ||
                intermissionRequest_ == std::numeric_limits<std::uint32_t>::max()) return {Outcome::Denied};
            const auto& row = view.rows[index];
            if (row.kind == online_intermission::Kind::Give && view.players > 2) {
                pickingRecipient_ = true;
                return {Outcome::Refresh};
            }
            // At full health the heal would all be lost (the QoL Ideas workshop: "Can't heal when you are full health"): this
            // PC's own health, nothing sent.
            if (row.kind == online_intermission::Kind::BuyHeal && !row.purchased && ShopHealth().share >= 1.0f) return {Outcome::Denied};
            intermissionPending_ = online_intermission::Action{epoch_, view.revision, ++intermissionRequest_, row.kind, row.choice, 0};
            intermissionRefused_ = false;
            declinedPurchase_.reset();
            return {Outcome::Refresh};
        }
        if ((phase_ == Phase::Failed || (phase_ == Phase::Done && finishAllowed_)) && index == 0 && !pending_) {
            pending_ = Action{ActionKind::Leave, epoch_, resultsId_, offerId_, ownerSlot_, 0xFF};
            return {Outcome::Refresh};
        }
        return {Outcome::Denied};
    }
private:
    // The route view's way back to the shop (Kind::ReturnToShop), open; -1 without one.
    static int ReturnToShopRow(const online_intermission::View& view) {
        for (int i = 0; i < view.count && i < static_cast<int>(view.rows.size()); ++i)
            if (view.rows[static_cast<std::size_t>(i)].kind == online_intermission::Kind::ReturnToShop && view.rows[static_cast<std::size_t>(i)].enabled)
                return i;
        return -1;
    }
    // The shop's items in the order shown (the Refine shop answers, 2026-12-25): the offers' squares by shelf (UPGRADES, GUNS,
    // SUPPLIES; runshop::Order), then the bar's buttons: RESTOCK, ORGANIZE (kOrganizeItem, this PC's own), GIVE, any other row,
    // LEAVE SHOP. Each a row of the view. An element's choice (a gun refined to Epic) keeps the rows' own order.
    static constexpr int kOrganizeItem = -1;
    static bool OnShelf(online_intermission::Kind k) {
        using online_intermission::Kind;
        return k == Kind::Purchase || k == Kind::BuyHeal || k == Kind::BuyRewardToken || k == Kind::Upgrade;
    }
    // A shelf row's kind as solo's offers name it (run_shop.h).
    static std::string OfferKind(const online_intermission::Row& row) {
        using online_intermission::Kind;
        if (row.kind == Kind::BuyHeal) return "heal";
        if (row.kind == Kind::BuyRewardToken) return "reroll";
        if (row.kind == Kind::Upgrade) {
            if (online_intermission::IsSkillUpgrade(row.catalogId)) return "skill";
            std::string name, level;
            return intermission::SplitUpgradeTitle(row.title, name, level) ? "upgrade" : "refine";
        }
        return online_intermission::GunItem(row.gameItem) ? "weapon" : "item";
    }
    static std::vector<int> ShopItems(const online_intermission::View& view) {
        using online_intermission::Kind;
        std::vector<int> out;
        const int n = std::min<int>(view.count, static_cast<int>(view.rows.size()));
        if (n > 0 && view.rows[0].kind == Kind::ChooseElement) {
            for (int i = 0; i < n; ++i) out.push_back(i);
            return out;
        }
        std::vector<runshop::Offer> offers;
        std::vector<int> rows;
        for (int i = 0; i < n; ++i) {
            if (!OnShelf(view.rows[static_cast<std::size_t>(i)].kind)) continue;
            runshop::Offer o;
            o.kind = OfferKind(view.rows[static_cast<std::size_t>(i)]);
            offers.push_back(std::move(o));
            rows.push_back(i);
        }
        for (const int k : runshop::Order(offers)) out.push_back(rows[static_cast<std::size_t>(k)]);
        const auto add = [&](auto&& wanted) {
            for (int i = 0; i < n; ++i)
                if (wanted(view.rows[static_cast<std::size_t>(i)].kind)) out.push_back(i);
        };
        add([](Kind k) { return k == Kind::Reroll; });
        out.push_back(kOrganizeItem);
        add([](Kind k) { return k == Kind::Give; });
        add([](Kind k) { return !OnShelf(k) && k != Kind::Reroll && k != Kind::Give && k != Kind::LeaveShop; });
        add([](Kind k) { return k == Kind::LeaveShop; });
        return out;
    }
    static std::string RarityWord(std::uint8_t index) {
        return index < rm::kRarityCount ? std::string(rm::RarityName(rm::kAllRarities[index])) : std::string();
    }
    // A shelf row as the shelves take it (run_shop.h): its kind and name, the change it makes, the gun it is for, the ammo it is.
    runshop::Offer ShelfOffer(const online_intermission::Row& row, const std::string& icon) const {
        using online_intermission::Kind;
        runshop::Offer o;
        o.kind = OfferKind(row);
        o.icon = icon;
        o.rarity = row.rarity ? RarityWord(static_cast<std::uint8_t>(row.rarity - 1u)) : row.gun.known ? RarityWord(row.gun.rarity) : std::string();
        o.rarityArgb = RowColour(row);
        const bool gun = o.kind == "weapon";
        o.name = runshop::SquareName(o.kind, row.title + (row.kind == Kind::Purchase && !gun && row.quantity > 1 ? " x" + std::to_string(row.quantity) : std::string()),
                                     o.rarity);
        o.price = static_cast<std::int64_t>(row.price);
        o.bought = row.purchased;
        o.restricted = row.detail.rfind("Your build cannot", 0) == 0;
        if (std::string name, level; (o.kind == "upgrade" || o.kind == "skill") && intermission::SplitUpgradeTitle(row.title, name, level))
            o.change = level;
        if (o.kind == "refine") {
            // One tier up: from the gun as it was offered to the refined one.
            const online_traits::Gun held = OfferedHeld(row);
            const int to = row.refined.known ? row.refined.rarity : row.rarity ? row.rarity - 1 : -1;
            const int from = held.known ? held.rarity : to - 1;
            if (to > 0 && from >= 0 && from != to)
                o.change = runshop::TierChange(RarityWord(static_cast<std::uint8_t>(from)), RarityWord(static_cast<std::uint8_t>(to)));
        }
        if ((o.kind == "upgrade" || o.kind == "refine") && row.gameItem) o.gun = std::to_string(row.gameItem);
        if (o.kind == "item" && row.gameItem >= 0x0201 && row.gameItem <= 0x0210) {  // ammo (mod.cpp IsAmmoItem)
            o.ammo = row.gameItem;
            o.quantity = row.quantity;
        }
        return o;
    }

    static const online_intermission::Row* GiveRow(const online_intermission::View& view) {
        for (std::size_t i = 0; i < view.count && i < view.rows.size(); ++i)
            if (view.rows[i].kind == online_intermission::Kind::Give) return &view.rows[i];
        return nullptr;
    }
    // Both the bar and a fresh offer after RESTOCK use the same local balance.
    healthbar::Reading ShopHealth() const {
        if (reviveHealth_) return {healthbar::Share(reviveHealth_->hp, reviveHealth_->maximum), reviveHealth_->maximum};
        return health_ ? health_() : healthbar::Reading{};
    }
    void BuildShop(nativemenu::Screen& screen, const online_intermission::View& view) const {
        using online_intermission::Kind;
        // A stop's loan still owed (Irving's Loan online, 2026-12-28), under each offer as solo's: the shop it is due at takes it
        // first, so what is spent now is not his.
        const std::string loanHelp = content_ ? online_loan::Line(*content_, view.loan) : std::string();
        const std::string loanLine = loanHelp.empty() ? std::string() : "\n" + intermission::PlainText(loanHelp) + ".";
        screen.panel = nativemenu::Panel::Shop;
        screen.owner = view.owner;
        screen.header = view.ownWallets ? "SHOP" : "SHOP   SHARED";
        screen.money = view.supplies;
        const auto health = ShopHealth();
        screen.health = health.share;
        screen.healthMax = health.max;
        screen.healthOnRevive = reviveHealth_.has_value();
        if (view.count && view.rows[0].kind == Kind::ChooseElement) {
            // M11b B5: a gun refined to Epic takes its element first, as solo (MatchElement): two offered and a random one (the
            // Tricell Lab Bench's three and a random one since 2026-12-28, as solo's).
            screen.panel = nativemenu::Panel::Reward;
            screen.header = "CHOOSE AN ELEMENT";
            // Its gun named, as solo's (2026-12-20): the rows carry its weapons.json id.
            if (const rm::WeaponBaseDef* gun = content_ && !view.rows[0].catalogId.empty() ? content_->FindWeapon(view.rows[0].catalogId) : nullptr)
                screen.header += "   " + Upper(intermission::PlainText(gun->name));
            for (int i = 0; i < view.count; ++i) {
                const auto& row = view.rows[i];
                const int element = online_intermission::ElementOf(row.quantity);
                nativemenu::Item item = row.choice == online_intermission::kRandomElement || element < 0
                    ? intermission::RandomElementOption()
                    : intermission::ElementOption(content_.get(), static_cast<rm::Element>(element), online_intermission::EvolvedElement(row.quantity));
                item.key = "element/" + std::to_string(row.choice);
                item.locked = !row.enabled || intermissionPending_.has_value();
                if (intermissionPending_ && intermissionPending_->kind == row.kind && intermissionPending_->choice == row.choice) {
                    item.detail = "CONFIRMING";
                    item.help = "Waiting for the host to confirm your choice.";
                } else if (intermissionRefused_ && !view.status.empty()) item.help = view.status;
                screen.items.push_back(std::move(item));
            }
            screen.empty_help = view.status;
            return;
        }
        // The Refine shop answers (2026-12-25): solo's shelves, strip and bar of buttons (run_shop.h); GIVE joins the buttons and
        // LEAVE SHOP is still the ready for the vote.
        const std::vector<int> order = ShopItems(view);
        auto shelf = std::make_shared<nativemenu::RunShop>();
        shelf->shelves = runshop::ShelfNames();
        std::vector<runshop::Carried> carried;
        if (shopGuns_) {
            for (const ShopGun& own : shopGuns_()) {
                if (shelf->guns.size() >= 5) break;
                nativemenu::RunShop::Gun gun;
                gun.key = std::to_string(own.item);
                gun.name = own.name;
                gun.gameItem = own.item;
                gun.rounds = own.rounds;
                gun.low = own.rounds >= 0 && own.magazine > 0 && own.rounds < own.magazine;
                gun.level = 1;  // its run level: one more than the SHOP steps the host counts for it
                for (std::size_t k = 0; k < view.gunStepCount && k < view.gunSteps.size(); ++k)
                    if (view.gunSteps[k].gun == (own.item & 0xFF)) gun.level = 1 + view.gunSteps[k].steps;
                for (std::size_t k = 0; k < view.gunTierCount && k < view.gunTiers.size(); ++k)
                    if (view.gunTiers[k].gun == (own.item & 0xFF) && !view.gunTiers[k].kept)
                        gun.rarity = intermission::RarityColour(RarityWord(view.gunTiers[k].rarity)) & 0x00FFFFFFu;
                carried.push_back({gun.key, own.ammo, own.rounds, own.magazine});
                shelf->guns.push_back(std::move(gun));
            }
        }
        // The reroll tokens as the rewards counted them (one more for the shop's bought); not known without rewards this time.
        if (offerCount_ > 0 && content_) {
            int tokens = static_cast<int>(rerollTokens_);
            for (int i = 0; i < view.count; ++i)
                if (view.rows[i].kind == Kind::BuyRewardToken && view.rows[i].purchased) ++tokens;
            shelf->tokenMax = content_->economy().run.max_reroll_tokens;
            shelf->tokens = std::min(tokens, shelf->tokenMax);
        }
        std::vector<runshop::Offer> offers;
        std::vector<int> identity;
        for (const int i : order) {
            if (i < 0 || !OnShelf(view.rows[static_cast<std::size_t>(i)].kind)) continue;
            const auto& row = view.rows[static_cast<std::size_t>(i)];
            const std::string icon = row.kind == Kind::Purchase ? (EquipmentIcon(row.gameItem)[0] ? std::string(EquipmentIcon(row.gameItem)) : std::string(CategoryIcon(row.gameItem)))
                                                                : std::string();
            offers.push_back(ShelfOffer(row, icon));
            identity.push_back(static_cast<int>(identity.size()));
            // The character's skill, when its upgrade is offered: its name and level (the strip's skill slot). A second move's
            // offer (the Skills Upgrade workshop, 2026-12-27) names its own move in the strip while the cursor is on it.
            if (offers.back().kind == "skill" && !shelf->skill.empty()) shelf->skillSeveral = true;
            if (offers.back().kind == "skill" && shelf->skill.empty()) {
                if (std::string name, level; intermission::SplitUpgradeTitle(row.title, name, level)) {
                    const auto to = row.title.rfind(" to Lv ");
                    const int after = to != std::string::npos ? std::atoi(row.title.c_str() + to + 7) : 0;
                    shelf->skill = runshop::Upper(name);
                    shelf->skillLevel = "LV " + std::to_string(row.purchased ? after : after - 1);
                    shelf->skillIcon = intermission::OfferIcon(content_.get(), "skill", std::string(online_intermission::SkillIconOf(row.catalogId)));
                }
            }
        }
        shelf->squares = runshop::Squares(offers, identity, static_cast<std::int64_t>(view.supplies), carried, shelf->tokens, shelf->tokenMax);
        for (const int i : order) {
            if (i == kOrganizeItem) {
                nativemenu::Item item{"ORGANIZE", "Move, combine or sell your items, keep them in your storage or share them through the team box.",
                                      intermissionPending_.has_value()};
                if (view.ownCount) item.detail = std::to_string(view.ownCount) + " IN STORAGE";
                item.key = "shop:organize";
                item.icon = "box";
                if (view.players == 2 || !GiveRow(view)) item.button = "Y";
                screen.items.push_back(std::move(item));
                continue;
            }
            const auto& row = view.rows[static_cast<std::size_t>(i)];
            nativemenu::Item item{row.title, row.detail, !row.enabled || intermissionPending_.has_value()};
            if (row.kind == Kind::Purchase || row.kind == Kind::BuyRewardToken || row.kind == Kind::BuyHeal) {
                if (row.kind != Kind::Purchase) {
                    item.key = row.kind == Kind::BuyHeal ? "offer/heal/heal" : "offer/reroll/reroll";
                    item.icon = row.kind == Kind::BuyHeal ? "heal" : "badge";
                    if (row.kind == Kind::BuyRewardToken) item.label = "REROLL TOKEN";  // its own name (the Refine shop answers)
                } else if ((row.gameItem >> 8) == 1 && !online_inventory::ShopConsumable(row.gameItem)) {
                    // M11b B5: a gun (Shop B's GUNS tab), its own icon where the content has one.
                    item.key = "offer/weapon/" + (row.catalogId.empty() ? std::to_string(row.gameItem) : row.catalogId);
                    const auto* weapon = content_ && !row.catalogId.empty() ? content_->FindWeapon(row.catalogId) : nullptr;
                    item.icon = weapon ? intermission::WeaponIconFor(*weapon) : CategoryIcon(row.gameItem);
                    item.gameItem = row.gameItem;
                    // Every trait, as solo's shop writes them (2026-12-20): from its traits on this PC's own content; a gun the
                    // build cannot use says so under them.
                    if (row.gun.known && content_) {
                        const bool restricted = row.detail.rfind("Your build cannot", 0) == 0;
                        item.help = intermission::PlainText(online_traits::Detail(row.gun, *content_)) + (restricted ? "\n" + row.detail : std::string());
                    }
                } else {
                    item.key = "offer/item/" + (row.catalogId.empty() ? std::to_string(row.gameItem) + "/" +
                        std::to_string(row.choice) : row.catalogId);
                    item.icon = EquipmentIcon(row.gameItem);
                    if (item.icon.empty()) item.icon = CategoryIcon(row.gameItem);
                    item.gameItem = row.gameItem;
                    if (row.quantity > 1) item.label += " x" + std::to_string(row.quantity);
                }
                item.detail = row.purchased ? "BOUGHT" : rm::NairaText(row.price);
                item.price = row.purchased ? -1 : row.price;
                item.color = RowColour(row);  // its tier's colour, as solo's (2026-12-20)
                item.category = runshop::ShelfNames()[static_cast<std::size_t>(runshop::ShelfOf(OfferKind(row)))];
                if (!row.purchased && row.price > view.supplies)
                    item.help += "\nShort by " + rm::NairaText(row.price - view.supplies) + ".";
                item.help += loanLine;
                if (row.kind == Kind::BuyHeal && screen.health >= 0.0f) {
                    if (!row.purchased) healthbar::OnHealSquare(item, screen.health, healthbar::HealShare(row.title), screen.healthMax);
                    if (reviveHealth_) {
                        if (row.purchased) item.help = "Shop heals add " + ownhud::Points(reviveHealth_->shopGain) + " HP on revive.";
                        else if (screen.health >= 1.0f) item.help = "You will revive at full health.";
                    }
                }
            } else if (row.kind == Kind::Upgrade) {
                // M11b B5: an upgrade or a refine of one of your guns, done in the host's run (Shop B's UPGRADES tab).
                item.key = "offer/upgrade/" + std::to_string(row.choice);
                item.icon = "star";
                const bool skill = online_intermission::IsSkillUpgrade(row.catalogId);  // the character skill's (2026-12-10)
                // The skill's own icon, as solo's (2026-12-20).
                if (skill) item.icon = intermission::OfferIcon(content_.get(), "skill", std::string(online_intermission::SkillIconOf(row.catalogId)));
                item.color = RowColour(row);
                item.gameItem = row.gameItem;  // its gun's picture, the star in its corner (the Shop Upgrade workshop)
                item.category = runshop::ShelfNames()[static_cast<std::size_t>(runshop::Shelf::Upgrades)];
                for (char& c : item.label) c = static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
                if (std::string name, level; intermission::SplitUpgradeTitle(row.title, name, level)) {
                    for (char& c : name) c = static_cast<char>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c);
                    item.label = name;
                    item.level = level;
                    item.help = skill ? row.detail : row.detail + "\nMore rounds, faster reload and fire, as levels allow.";
                    const auto to = row.title.rfind(" to Lv ");
                    if (upgradeLines_ && row.gameItem && to != std::string::npos) {
                        item.sections = upgradeLines_(row.gameItem, std::atoi(row.title.c_str() + to + 7), view.epoch);
                        if (!item.sections.empty()) item.help = row.detail;
                    }
                } else {
                    item.help = row.detail.empty() ? std::string("Raises a gun one rarity.") : row.detail;
                    // A refine as solo's shop draws it (2026-12-20, R1 "solo"): its tier before -> after, its bonuses' growth, its new
                    // bonus "? ? ?" until bought, its element; its gun as it was offered once bought (the row's gun is the refined
                    // one then). A bought one seen only after it was bought keeps its line.
                    const online_traits::Gun held = OfferedHeld(row);
                    if (row.refined.known && content_ && (held.known || !row.purchased)) {
                        const rm::RefineSummary summary = online_traits::Refine(held, row.refined, *content_);
                        item.sections = intermission::RefineSectionsOf(summary, row.purchased, "buy");
                        item.help = intermission::PlainText(rm::RefineText(summary, *content_, false, "revealed when you buy it"));
                    }
                }
                item.detail = row.purchased ? "BOUGHT" : rm::NairaText(row.price);
                item.price = row.purchased ? -1 : row.price;
                if (!row.purchased && row.price > view.supplies)
                    item.help += "\nShort by " + rm::NairaText(row.price - view.supplies) + ".";
                item.help += loanLine;
            } else if (row.kind == Kind::Reroll) {
                item.key = "shop:restock";
                item.label = "RESTOCK";  // the host's NEW STOCK, kept apart from the reroll token (the Refine shop answers)
                item.icon = "supplies";
                item.button = "X";
                item.detail = row.price ? rm::NairaText(row.price) : "FREE";
                // Solo's lines (2026-12-20): the free restocks a build has left, else that it costs more each time.
                item.help = "Replaces the offers above, a weapon upgrade among them.\n" +
                            (row.price == 0 && view.freeRestocks
                                 ? std::to_string(view.freeRestocks) + (view.freeRestocks == 1 ? " free restock" : " free restocks") + " left at this shop."
                                 : std::string("Dearer each time at this shop."));
            } else if (row.kind == Kind::Give) {
                // The partner's balance beside the gift (own wallets, 2026-12-21).
                item.key = "shop:give";
                item.icon = "supplies";
                item.detail = rm::NairaText(row.price);
                if (view.players > 2) {
                    item.button = "Y";
                    item.help = "Choose a teammate to receive " + rm::NairaText(row.price) + ".";
                } else item.help = "Gives your partner " + rm::NairaText(row.price) + " of yours each time. They have " + rm::NairaText(view.partnerSupplies) + " now.";
                if (view.supplies < row.price) item.help += "\nYou have less than that.";
            } else if (row.kind == Kind::LeaveShop) {
                item.key = "shop:leave";
                item.icon = "flag";
                if (view.players > 2) {
                    int count = 0;
                    std::string seats;
                    for (int player = 0; player < view.players; ++player) if (player != view.recipient && (view.busy & (1u << player))) {
                        ++count;
                        seats += " P" + std::to_string(player + 1);
                    }
                    item.detail = count ? std::to_string(count) + " BUSY" : "TEAM READY";
                    item.help += count ? "\nStill shopping or choosing a reward:" + seats : "\nYour teammates are ready.";
                }
            }
            if (intermissionPending_ && intermissionPending_->kind == row.kind && intermissionPending_->choice == row.choice) {
                item.detail = "CONFIRMING";
                item.help = "Waiting for the host to confirm your choice.";
            } else if (row.kind == Kind::Purchase && declinedPurchase_ && declinedPurchase_->first == row.choice) {
                item.help = declinedPurchase_->second;
            } else if (intermissionRefused_ && !view.status.empty()) item.help = view.status;
            screen.items.push_back(std::move(item));
        }
        screen.empty_help = view.status;
        // LEAVE SHOP, the bar's green button at its right (B's too).
        for (std::size_t k = shelf->squares.size(); k < screen.items.size(); ++k)
            if (screen.items[k].key == "shop:leave") shelf->leave = static_cast<int>(k - shelf->squares.size());
        screen.runShop = std::move(shelf);
    }

    void BuildIntermission(nativemenu::Screen& screen) {
        using nativemenu::Item;
        if (!intermissionView_) {
            screen.panel = nativemenu::Panel::Waiting;
            screen.header = "OPENING SHOP";
            screen.empty_help = "Getting your stock and balance.";
            return;
        }
        const bool showingVotes = voteMap_ && intermissionView_->phase != online_intermission::Phase::Route;
        const auto& view = showingVotes ? *voteMap_ : *intermissionView_;
        if (!view.owner.empty()) screen.owner = view.owner;
        if (pickingRecipient_ && GiveRow(view)) {
            const auto& row = *GiveRow(view);
            screen.panel = nativemenu::Panel::Reward;
            screen.header = "GIVE " + rm::NairaText(row.price);
            screen.money = view.supplies;
            for (int i = 0; i < view.players; ++i) {
                if (i == view.recipient) continue;
                const auto balance = view.balances[i];
                Item item{"PLAYER " + std::to_string(i + 1), "Send " + rm::NairaText(row.price) + " to P" + std::to_string(i + 1) +
                          ". You keep " + rm::NairaText(view.supplies - std::min(view.supplies, row.price)) + ".", !row.enabled};
                item.detail = rm::NairaText(balance) + "  >  " + rm::NairaText(balance + row.price);
                item.key = "give/" + std::to_string(i + 1);
                item.portrait = groupFaces_[i];
                item.icon = "supplies";
                screen.items.push_back(std::move(item));
            }
            return;
        }
        if (organizer_.open) {
            organizer_.SetBox(view);  // the box shown is the one a choice is made from
            screen = organizer_.Build(view.owner);
            return;
        }
        switch (view.phase) {
            case online_intermission::Phase::Shop: BuildShop(screen, view); return;
            case online_intermission::Phase::Stop: BuildStop(screen, view); return;
            case online_intermission::Phase::Pick:
                if (view.count && view.rows[0].kind == online_intermission::Kind::ChooseElement) BuildShop(screen, view);
                else BuildPick(screen, view);
                screen.stopReveal = StopRevealOf(view);
                return;
            case online_intermission::Phase::Route: screen = intermission::ArenaVote(true, screen.owner); break;
            case online_intermission::Phase::Waiting: screen.panel = nativemenu::Panel::Waiting; screen.header = "WAITING FOR PARTNER"; break;
            case online_intermission::Phase::Chosen: screen.panel = nativemenu::Panel::Waiting; screen.header = "NEXT ARENA SELECTED"; break;
            case online_intermission::Phase::Finished:
                screen.panel = nativemenu::Panel::Results;
                screen.header = "RUN COMPLETE";
                if (runEnd_.id) {  // solo's run end (2026-12-21) once this PC has banked the run
                    screen.runEnd = runEnd_;
                    screen.header = runEndHeader_;
                }
                break;
            case online_intermission::Phase::BossLimit: screen.panel = nativemenu::Panel::Results; screen.header = "ONLINE TEST COMPLETE"; break;
            case online_intermission::Phase::Unavailable: screen.panel = nativemenu::Panel::Results; screen.header = "ARENA UNAVAILABLE"; break;
        }
        if (view.phase == online_intermission::Phase::Chosen) {
            screen.items.push_back(Item{"STARTING NEXT ARENA", view.status, true});
        } else if (online_intermission::EndsSession(view.phase)) {
            screen.items.push_back(Item{"RETURN TO ONLINE CO-OP", view.status, false});
            if (view.phase == online_intermission::Phase::Finished && againOffered_) {
                // AGAIN TOGETHER (Y; the run's end card draws A and Y in its footer): both back into a lobby, the same host.
                Item again{"AGAIN TOGETHER", againPlayers_ > 2 ? "Everyone must agree to play again. One return ends the vote." :
                            "Both of you back into a lobby together: the same host and your last picks.", false};
                again.key = "online/again";
                again.button = "Y";
                screen.items.push_back(std::move(again));
            }
        } else {
            for (std::size_t i = 0; i < view.count; ++i) {
                const auto& offer = view.rows[i];
                if (offer.kind == online_intermission::Kind::ReturnToShop) continue;  // B's, no route (the last row)
                auto row = intermission::ArenaOption(offer.title, offer.detail, offer.choice);
                row.locked = intermissionPending_.has_value() || !offer.enabled;
                if (intermissionPending_ && intermissionPending_->kind == offer.kind && intermissionPending_->choice == offer.choice)
                    row.detail = "VOTE SENT";
                else if (view.phase == online_intermission::Phase::Route && view.partnerVote == offer.choice) row.detail = "PARTNER VOTED";
                if ((showingVotes || intermissionRefused_) && !view.status.empty()) row.help = view.status;
                screen.items.push_back(std::move(row));
            }
            if (screen.items.empty())
                screen.items.push_back(Item{"WAITING", intermissionRefused_ ? "The host could not accept that choice." : view.status, true});
            if (view.phase == online_intermission::Phase::Route) {
                if (content_ && !view.map.layers.empty()) AddRunMap(screen, view, *content_, newMaps_);
                else AddRoadMap(screen, view, road_, newMaps_);
                // A stop's loan on the map's top line (Irving's Loan online, 2026-12-28), as solo's: what each of you owes and when,
                // or his men still to come.
                if (content_) screen.map.debt = intermission::UpperText(intermission::PlainText(online_loan::Line(*content_, view.loan)));
            }
            if ((view.phase == online_intermission::Phase::Route || view.phase == online_intermission::Phase::Waiting) &&
                !showingVotes && ReturnToShopRow(view) >= 0 && !intermissionPending_)
                screen.backWord = "Shop";
        }
        if (intermissionRefused_) screen.empty_help = "The host could not accept that choice. Please try again.";
        else if (!view.status.empty()) screen.empty_help = view.status;
        screen.stopReveal = StopRevealOf(view);
    }

    // ---- "?" stops online (2026-12-09, the Online: What's Next workshop, q-stops "next", N3 "vote") -----------------------
    // The stop's screen as solo's (MatchStop): its title, scene and choices from this player's own content (the same on both
    // machines: stops.json is a gameplay file), each choice's odds and cost, and who voted for it. Its online version
    // (rm::OnlineVersion, 2026-12-20): what an online run's choice says and does in place of solo's (Josh's team, the
    // contracts for two).
    std::optional<rm::StopDef> ViewStop(const online_intermission::View& view) const {
        if (!content_ || !view.stop.index) return std::nullopt;
        const auto& stops = content_->stops().stops;
        if (view.stop.index > stops.size()) return std::nullopt;
        return rm::OnlineVersion(stops[view.stop.index - 1u]);
    }
    int LocalSeat(const online_intermission::View& view) const {
        if (view.players > 2) return view.recipient;
        return view.owner.size() > 1 && view.owner[0] == 'P' && view.owner[1] == '2' ? 1 : 0;
    }
    void BuildStop(nativemenu::Screen& screen, const online_intermission::View& view) const {
        screen.panel = nativemenu::Panel::Reward;
        screen.owner = view.owner;
        screen.money = view.supplies;
        const auto stop = ViewStop(view);
        screen.header = stop ? Upper(stop->title) : std::string("?");
        if (!road_.empty()) screen.stage = road_.back().stage;
        screen.stopScene.id = static_cast<std::uint32_t>((epoch_ * 2654435761u) ^ (view.stop.index * 40503u)) | 1u;
        const int local = LocalSeat(view);
        for (std::size_t i = 0; i < view.count; ++i) {
            const auto& row = view.rows[i];
            const rm::StopChoice* c = stop && row.choice < stop->choices.size() ? &stop->choices[row.choice] : nullptr;
            screen.stopScene.chances.push_back(c ? static_cast<float>(c->chance) : 1.0f);
            nativemenu::Item item;
            item.label = Upper(c ? c->label : row.title);
            item.key = "stop/" + std::to_string(view.stop.index) + "/" + std::to_string(row.choice);
            item.locked = !row.enabled || intermissionPending_.has_value();
            item.detail = Upper(row.detail);
            for (int seat = 0; seat < view.players; ++seat) {
                if (view.stop.votes[static_cast<std::size_t>(seat)] == row.choice + 1)
                    item.detail += std::string(item.detail.empty() ? "" : "   ") + (seat == local ? "YOUR VOTE" : "P" + std::to_string(seat + 1) + " VOTED");
            }
            if (intermissionPending_ && intermissionPending_->kind == row.kind && intermissionPending_->choice == row.choice) item.detail = "VOTE SENT";
            item.help = (stop ? stop->scene : view.status) + (row.detail.empty() ? std::string() : "\n" + row.detail);
            if (intermissionRefused_ && !view.status.empty()) item.help = view.status;
            item.icon = c && !c->win.next.fight.empty() ? "explosion" : row.price ? "supplies" : c && c->chance < 1.0 ? "star" : "flag";
            screen.items.push_back(std::move(item));
        }
        screen.empty_help = stop ? stop->scene : view.status;
        if (!view.status.empty()) screen.empty_help += "\n" + view.status;
    }
    // A reward choice's row as solo's reward screen draws it. A named gun (kind "named", its id the named gun's; 2026-12-11, the
    // Online: Next Moves workshop: "the guest's screen show it like solo's"): its base gun's row (item, picture, WEAPON) under
    // its own name, its own picture while its mod is found.
    nativemenu::Item RewardRow(const online_reward::Offer& offer, std::size_t choice) const {
        if (offer.kind == "refine") {  // the refine card (2026-12-19): its gun's own picture (the offer's id is its base gun)
            auto row = intermission::Reward(content_.get(), offer.kind, offer.id, offer.title, offer.detail, offer.rarity, choice);
            if (const rm::WeaponBaseDef* gun = content_ ? content_->FindWeapon(offer.id) : nullptr; gun && gun->game_item > 0)
                row.gameItem = static_cast<std::uint32_t>(gun->game_item);
            // Its lines as solo's reward draws them (2026-12-20, R1 "solo"): its new bonus "? ? ?" until it is taken.
            if (offer.refined.known && content_)
                row.sections = intermission::RefineSectionsOf(online_traits::Refine(offer.gun, offer.refined, *content_), false, "take");
            return row;
        }
        if ((offer.kind == "weapon" || offer.kind == "named") && offer.gun.known && content_) {
            // Every trait (2026-12-20), past the wire's cut detail: from its traits on this PC's own content.
            online_reward::Offer whole = offer;
            whole.detail = online_traits::Detail(offer.gun, *content_);
            whole.gun = {};
            return RewardRow(whole, choice);
        }
        if (offer.kind == "perk" && offerCount_ > 3 && offer.detail.size() > 3 && offer.detail.ends_with("...")) {
            // A perk's detail cut to the wire's four-row layout (Shade in the Ruins' Pray, 2026-12-20): its whole description
            // from this PC's own perks.json (the same on both: a gameplay file).
            if (const rm::PerkDef* perk = content_ ? content_->FindPerk(offer.id) : nullptr; perk && !perk->description.empty())
                return intermission::Reward(content_.get(), offer.kind, offer.id, offer.title, perk->description, offer.rarity, choice);
        }
        if (offer.kind != "named")
            return intermission::Reward(content_.get(), offer.kind, offer.id, offer.title, offer.detail, offer.rarity, choice);
        const rm::NamedWeaponDef* named = content_ ? content_->FindNamedWeapon(offer.id) : nullptr;
        auto row = intermission::Reward(content_.get(), "weapon", named ? named->base : std::string(), offer.title, offer.detail,
                                        offer.rarity, choice);
        row.key = "reward/named/" + offer.id + "/" + std::to_string(choice);
        row.namedGun = offer.id;
        return row;
    }
    // The seat's own pick after the stop.
    void BuildPick(nativemenu::Screen& screen, const online_intermission::View& view) const {
        screen.panel = nativemenu::Panel::Reward;
        screen.owner = view.owner;
        screen.money = view.supplies;
        screen.header = "YOUR PICK";
        for (std::size_t i = 0; i < view.count; ++i) {
            const auto& row = view.rows[i];
            nativemenu::Item item;
            item.label = Upper(row.title);
            item.detail = row.quantity > 1 ? "x" + std::to_string(row.quantity) : row.price ? std::to_string(row.price) + " NAIRA" : std::string();
            item.help = row.detail;
            item.key = "stoppick/" + std::to_string(row.choice);
            item.locked = !row.enabled || intermissionPending_.has_value();
            // Solo's look (2026-12-20): its tier's colour, its picture, a gun's traits, a refine's lines.
            item.color = RowColour(row);
            if (row.gameItem) item.gameItem = row.gameItem;
            if (row.refined.known && content_)
                item.sections = intermission::RefineSectionsOf(online_traits::Refine(row.gun, row.refined, *content_), false, "take");
            else if (row.gun.known && content_)
                item.help = intermission::PlainText(online_traits::Detail(row.gun, *content_));
            if (intermissionPending_ && intermissionPending_->kind == row.kind && intermissionPending_->choice == row.choice) item.detail = "CONFIRMING";
            screen.items.push_back(std::move(item));
        }
        screen.empty_help = view.status;
    }
    // The settled stop's reveal over the screens after it (a gamble's needle, LUCKY or NO LUCK, then what came of it).
    nativemenu::StopReveal StopRevealOf(const online_intermission::View& view) const {
        nativemenu::StopReveal r;
        const auto stop = ViewStop(view);
        if (!stop || !view.stop.chosen || view.stop.chosen > stop->choices.size()) return r;
        const rm::StopChoice& c = stop->choices[view.stop.chosen - 1u];
        const bool won = (view.stop.flags & online_intermission::kStopWon) != 0;
        r.id = static_cast<std::uint32_t>((epoch_ * 2246822519u) ^ (view.stop.serial * 3266489917u)) | 1u;
        r.label = Upper(c.label);
        r.text = (won ? c.win.text : c.lose.text);
        // A loan's Naira is each player's whole (Irving's Loan online, 2026-12-28: its online text says so); any other's is split.
        if (const rm::StopOutcome& o = won ? c.win : c.lose; view.ownWallets && o.naira > 0 && !o.loan.Any()) r.text += " Split between you.";
        if (view.stop.flags & online_intermission::kStopDrawn) r.text = "Split vote, drawn at random. " + r.text;
        r.chance = static_cast<float>(c.chance);
        r.won = won;
        return r;
    }
    static std::string Upper(std::string s) {
        for (char& ch : s) ch = static_cast<char>(ch >= 'a' && ch <= 'z' ? ch - 32 : ch);
        return s;
    }
    // ---- solo's look online (2026-12-20, the "Online: the same run as solo" workshop, R1 "solo") ----
    static std::uint32_t RowColour(const online_intermission::Row& row) {
        if (!row.rarity || row.rarity > rm::kRarityCount) return 0;
        return intermission::RarityColour(rm::RarityName(rm::kAllRarities[row.rarity - 1u]));
    }
    // The gun as it was held when the refine was offered (kept by its refined gun): the row's own until it is bought, the kept
    // one after (the row's gun is the refined gun then); none when it was bought before this PC saw it.
    online_traits::Gun OfferedHeld(const online_intermission::Row& row) const {
        for (const auto& [after, held] : offeredRefines_)
            if (after == row.refined) return held;
        return row.purchased ? online_traits::Gun{} : row.gun;
    }
    void NoteOfferedRefines(const online_intermission::View& view) {
        for (std::size_t i = 0; i < view.count && i < view.rows.size(); ++i) {
            const auto& row = view.rows[i];
            if (!row.refined.known || row.purchased) continue;
            const auto it = std::find_if(offeredRefines_.begin(), offeredRefines_.end(), [&](const auto& kept) { return kept.first == row.refined; });
            if (it != offeredRefines_.end()) {
                it->second = row.gun;
                continue;
            }
            if (offeredRefines_.size() >= 16) offeredRefines_.erase(offeredRefines_.begin());
            offeredRefines_.emplace_back(row.refined, row.gun);
        }
    }
    // The REFINED card over the next screens (solo's QueueRefineReveal): `title` the offer's ("Refine H&K P8").
    void QueueRefineCard(const std::string& title, std::uint32_t gameItem, const online_traits::Gun& held, const online_traits::Gun& refined) {
        if (!content_ || !refined.known) return;
        const rm::RefineSummary summary = online_traits::Refine(held, refined, *content_);
        const std::string gun = Upper(title.rfind("Refine ", 0) == 0 ? title.substr(7) : title);
        refineReveal_.id = static_cast<std::uint32_t>(((epoch_ * 2654435761u) ^ (++refineSerial_ * 2246822519u) ^ 0x5EF1u) | 1u);
        refineReveal_.cards = {intermission::RefineCardOf(summary, gun, gameItem, {})};
        std::string gains;
        for (const auto& gain : summary.gains) gains += (gains.empty() ? "" : "; ") + gain.text;
        refineNote_ = "the card for " + gun + ", " + std::string(rm::RarityName(summary.from)) + " -> " + std::string(rm::RarityName(summary.to)) +
                      ", revealing " + (gains.empty() ? std::string("nothing new") : gains) + (held.known ? "" : " (its gun as held unknown)");
    }
    std::vector<Played> road_;
    mutable std::mutex mutex_;
    std::shared_ptr<const rm::Content> content_;
    UpgradeLines upgradeLines_;
    Health health_;
    std::optional<online_intermission::ReviveHealth> reviveHealth_;
    ShopGuns shopGuns_;
    Short short_;
    NewMaps newMaps_;
    std::string owner_, objective_;
    std::optional<netprobe::ArenaClear> clear_;
    nativemenu::StageClear stageClear_;  // the stage's end, played on the results (id 0: none yet)
    nativemenu::RunEnd runEnd_;          // the run's end, on the finished view (id 0: none yet)
    std::string runEndHeader_;
    int arena_ = 0;
    Phase phase_ = Phase::Hidden;
    std::uint64_t epoch_ = 0, resultsId_ = 0, offerId_ = 0;
    std::uint8_t ownerSlot_ = 0xFF, offerCount_ = 0;
    int gifts_ = 0;       // TakeGifts
    int giftsSeen_ = 0;   // the host's count this PC has told already, kept from shop to shop
    std::uint64_t giftSession_ = 0;
    std::uint32_t rerollTokens_ = 0;
    std::string summary_, error_;
    std::array<online_reward::Offer, online_reward::kMaxChoices> offers_{};
    std::optional<Action> pending_;
    bool resultsAcked_ = false;
    bool finishAllowed_ = false;
    // AGAIN TOGETHER (the Online view workshop's q-again, 2026-12-24): offered at a run's end (not a day's run, which is one
    // try), and whether this player chose it (Y) over RETURN TO ONLINE CO-OP.
    int againPlayers_ = 2;
    bool againOffered_ = false;
    bool again_ = false;
    std::array<int, 4> groupFaces_{-1, -1, -1, -1};
    bool intermissionEnabled_ = false, intermissionRefused_ = false;
    std::uint32_t intermissionRequest_ = 0;
    std::optional<std::pair<std::uint8_t, std::string>> declinedPurchase_;
    bool pickingRecipient_ = false;
    std::uint32_t displayedIntermissionRevision_ = 0;
    // The online stand-in (StandInTurn): the screen it last saw and since when; the vote it waits on and since when.
    std::uint64_t standInKey_ = 0, standInVoteKey_ = 0;
    double standInSince_ = 0, standInVoteSince_ = 0;
    stand_in::Tries standInTries_;
    int standInSends_ = 0;
    bool standInGaveUp_ = false;
    bool standInShown_ = false;
    std::uint32_t standInSentRequest_ = 0;  // the last answer sent on this screen, until its fate is read (0: none)
    online_intermission::Kind standInSentKind_ = online_intermission::Kind::Purchase;
    std::uint8_t standInSentChoice_ = 0;
    std::optional<online_intermission::View> intermissionView_;
    std::unique_ptr<online_intermission::View> voteMap_;
    std::optional<online_intermission::Action> intermissionPending_;
    ShopOrganizer organizer_;
    std::vector<std::pair<online_traits::Gun, online_traits::Gun>> offeredRefines_;  // (refined, as held when offered)
    nativemenu::RefineReveal refineReveal_;  // the REFINED card over the screens between arenas (id 0: none)
    std::uint32_t refineSerial_ = 0;
    std::optional<std::string> refineNote_;  // its log line, once
};
}  // namespace rmre5::online_stage_ui
