#include "rm/stops.h"

#include <algorithm>

#include "rm/content.h"
#include "rm/economy.h"
#include "rm/perks.h"
#include "rm/rarity.h"

namespace rm {

namespace {

bool BossNode(const Content& content, const RunMapNode& node) {
    const MapDef* map = content.FindMapByStage(node.map_key);
    return map != nullptr && map->boss.has_value();
}

}  // namespace

void MarkStops(const Content& content, const StopsConfig& config, std::uint64_t seed, RunMap& map, std::size_t from,
               std::size_t until, const std::set<int>& keep) {
    if (!config.enabled || config.stops.empty() || config.layer_chance <= 0.0) return;
    auto& layers = map.layers;
    // A stop's own fight never has a planned break-in (the planning runs again as an endless map grows).
    for (auto& layer : layers) {
        for (RunMapNode& n : layer) {
            if (n.stop) n.break_in.clear();
        }
    }
    const auto hasStop = [&](std::size_t d) {
        return std::any_of(layers[d].begin(), layers[d].end(), [](const RunMapNode& n) { return n.stop; });
    };
    for (std::size_t d = std::max<std::size_t>(1, from); d < std::min(layers.size(), until); ++d) {
        std::vector<RunMapNode>& layer = layers[d];
        if (layer.size() < 2 || hasStop(d)) continue;
        if (std::any_of(layer.begin(), layer.end(), [&](const RunMapNode& n) { return BossNode(content, n); })) continue;
        bool near = false;
        const int gap = std::max(1, config.min_gap);
        for (int k = 1; k < gap && !near; ++k) {
            if (d >= static_cast<std::size_t>(k) && hasStop(d - static_cast<std::size_t>(k))) near = true;
        }
        if (near) continue;
        Rng rng = Rng::Derive(seed, "stops_" + std::to_string(d));
        if (rng.NextDouble() >= config.layer_chance) continue;
        std::vector<std::size_t> open;
        for (std::size_t n = 0; n < layer.size(); ++n) {
            if (!layer[n].champion && keep.count(layer[n].map_key) == 0) open.push_back(n);
        }
        if (open.empty()) continue;
        RunMapNode& node = layer[open[rng.Index(open.size())]];
        node.stop = true;
        node.break_in.clear();  // a stop's own fight never has a planned break-in
    }
}

const StopDef* DrawStop(const StopsConfig& config, std::uint64_t seed, int layer, const std::vector<std::string>& met,
                        int bosses_passed, int arenas_after, const std::function<bool(const StopDef&)>& allowed) {
    if (config.stops.empty()) return nullptr;
    const auto open = [&](const StopDef& s) {
        return s.weight > 0.0 && s.after_bosses <= bosses_passed && s.arenas_after <= arenas_after && (!allowed || allowed(s));
    };
    std::vector<const StopDef*> pool;
    for (const StopDef& s : config.stops) {
        if (open(s) && std::find(met.begin(), met.end(), s.id) == met.end()) pool.push_back(&s);
    }
    if (pool.empty()) {
        for (const StopDef& s : config.stops) {
            if (open(s)) pool.push_back(&s);
        }
    }
    if (pool.empty()) return nullptr;
    std::vector<double> weights;
    for (const StopDef* s : pool) weights.push_back(s->weight);
    Rng rng = Rng::Derive(seed, "stop_" + std::to_string(layer));
    return pool[rng.WeightedIndex(weights)];
}

std::string LoanLine(const StopLoan& loan, int collectors, bool each) {
    const std::string who = loan.lender.empty() ? std::string("The lender") : loan.lender;
    if (loan.due > 0) {
        const std::string owed = who + " wants " + NairaText(loan.due) + (each ? " each" : "");
        if (loan.arenas <= 0) return owed + " at the next shop";
        if (loan.arenas == 1) return owed + " after the next arena";
        return owed + " in " + std::to_string(loan.arenas) + " arenas";
    }
    if (collectors <= 0) return {};
    const std::string men = loan.lender.empty() ? std::string("The lender's men") : loan.lender + "'s men";
    return men + (collectors == 1 ? " break into the next arena" : " break into the next " + std::to_string(collectors) + " arenas");
}

bool StopTurnsDropsOff(const StopDef& stop) {
    for (const StopChoice& c : stop.choices) {
        for (const StopOutcome* o : {&c.win, &c.lose, &c.fight_win}) {
            if (o->next.no_ammo_drops || o->next.no_herb_drops || o->next.round_pay > 0) return true;
        }
    }
    return false;
}

bool RollStopChoice(const StopChoice& choice, std::uint64_t seed, int layer) {
    if (choice.chance >= 1.0) return true;
    if (choice.chance <= 0.0) return false;
    Rng rng = Rng::Derive(seed, "stop_roll_" + std::to_string(layer));
    return rng.NextDouble() < choice.chance;
}

// ---- "?" stops online (2026-12-09, the Online: What's Next workshop, q-stops "next") --------------------------------------

bool PerkWorksOnline(const PerkDef& perk) {
    // A build's changes are partly the solo adapter's (its max health, its filters): none of the stops' perks has one.
    if (perk.build.has_value()) return false;
    for (const EffectDef& e : perk.effects) {
        // A melee kill is told apart online only for Krauser's arm: a perk that waits for one would hardly ever work there.
        if (e.condition == ConditionKind::AfterMelee || e.melee_only) return false;
        switch (e.kind) {
            // A max health change works online (2026-12-20, the Online: Next Moves workshop: "Uroboros Sample's strain: the
            // host applies it as solo does. Your max health changes on your own PC"): the host's heartbeat sends each seat's
            // share (online_run::HostSession::MaxHealthShare), each PC sets its own player's. Supply Line too: supply crates
            // are online since 31ab404c (online_supply_drive.inc reads each seat's), the workshop's "Supply Line joins the
            // online stops' perks once crates are online".
            // Frailty (HealthPerDamage) works online since its rework (2026-12-20): the host counts what each seat's guns take
            // off, each PC takes its own player's health (online_supply.h, guestToll). Empty Pockets (SuppliesPerDamage) since
            // 2026-12-22 (card E, "Online: the rest of the run"): the host's run of the seat takes its own Naira for each hit
            // (GunDamageToll in its seat's scope, each player's own wallet), the heartbeat carries the guest's balance.
            // Wesker's Approval (ReloadOnMeleeKill) since 2026-12-22 (card E, "Online: the rest of the run"): the host tells a
            // melee kill of either player apart (the adapter's NativeKillEvent: the killer in a melee move; held in a player's
            // move, 2026-12-21) and each seat's reload reaches its own PC (OnlineKillPays, the heartbeat's traits for the guest).
            // Marked (BreakInEachArena) works online since 2026-12-28 (Online: the next batch, R): big ones break in there since
            // 2026-12-23 (desk new-enemies-online), and the host's ChooseRoute plans one into every arena when either player
            // holds it.
            // MrPatriot's Lazy Killer and The Merchant (2026-12-14) work online since 2026-12-28 (Online: the next batch, R), each
            // for the player who took it: the host counts each player's chain on their own window (online_combat_stats.h,
            // HostSession::SeatChainSeconds; the heartbeat's chainLeftMs up to it) and prices each player's sales at their own
            // share (HostSession::SeatSaleShare, the intermission view's salePercent for their ORGANIZE).
            case EffectKind::ItemOnKill:         // items mid-arena reach no player online
            case EffectKind::ItemOnArenaClear:
            case EffectKind::ItemOnRunStart:
                return false;
            default:
                break;
        }
    }
    return true;
}

namespace {

template <class T>
bool Holds(const std::vector<T>& list, const T& value) {
    return list.empty() || std::find(list.begin(), list.end(), value) != list.end();
}

// Why one outcome cannot go online (empty: it can). Since 2026-12-20 (the Online: Next Moves workshop's "the other 8 '?'
// stops online"): an ambush, a champion and a swarm are an online arena for both PCs (a timed one ends on the host's clock
// on both, HostSession::EndOnTime), Hunted's big one breaking in at the start is the arena map's own heavyweight through the
// champion's spawn (RunController::BeginArena), and either player's melee kill counts for a melee contract on the host.
std::string OutcomeOnlineGap(const Content& content, const StopsConfig& config, const StopOutcome& o, const OnlineLimits* limits) {
    if (o.next.partner) return "the computer partner cannot join an online match";
    if (!o.next.fight.empty()) {
        if (o.next.fight != "ambush" && o.next.fight != "champion" && o.next.fight != "swarm" && o.next.fight != "hold")
            return "its " + o.next.fight + " fight is not wired online";
        // The Signal Flare's hold comes online since 2026-12-22 (card E): the host's run keeps the ring's clock for either
        // player in it and the heartbeat's stop block carries the ring and the clock to both PCs (adapters/re5
        // online_flare.h); it ends on the host's clock as a timed fight does.
        // A champion with his men, alone or with more health (The Executioner's Promise) comes online since 2026-12-22 (card E,
        // "Online: the rest of the run"): the host's session counts his men and refuses his hits while one stands (every hit
        // lands on the host's PC), drops him to one hit after, and the heartbeat's stop block counts them for the guest.
        if (limits != nullptr && o.next.map >= 0 && !Holds(limits->maps, o.next.map))
            return "its fight's map (stage " + std::to_string(o.next.map) + ") is not in the online map pool";
        if (limits != nullptr && o.next.fight == "swarm" && !Holds(limits->classes, o.next.swarm_class))
            return "its swarm's " + o.next.swarm_class + " is not among the enemies an online arena makes";
    }
    // Since 2026-12-28 (Online: the next batch, R): the next arena's supply drop reaches each player at its start through the
    // host (Josh on the Radio: HostSession::TakeGifts, as the soldier's gift); the big one a stop names breaks in as Hunted's
    // does (The Executioner's Promise's "Slip away": both PCs load its class with the next arena's extras,
    // online_new_enemies::Planned); a loan is each player's own (Irving's Loan: RunController::LoanEach), his men breaking into
    // both players' arenas.
    if (!o.next.break_in_class.empty()) {
        const auto& big = content.economy().break_ins.classes;
        if (std::find(big.begin(), big.end(), o.next.break_in_class) == big.end())
            return "its hunter " + o.next.break_in_class + " is not one of the big ones an online arena loads";
    }
    // The Quartermaster's Bet comes online since 2026-12-22 (card E): each PC keeps its own drops out and counts its own
    // player's rounds, the guest's reach the host with its crate, the host's run pays both (adapters/re5 online_round_bet.h).
    // Wesker's Test comes online since 2026-12-22 (card E): the guns stay in each player's bag and that PC's hands keep off what
    // the rule does not allow, the knife's flash grenades on solo's clock (adapters/re5 online_weapons_rule.h); the host's run
    // pays the clear as solo's.
    // The Signal Flare's crate and its blinding come online since 2026-12-22 (card E): the crate's spot and state go in the
    // heartbeat's stop block, each PC stands its own statue and either breaking it takes it for both, each player picks from it
    // (the hold's in place of the reward, the thrown one's after it); the host's PC blinds the Majini it makes.
    if (!o.next.clear_perk.empty()) {
        const PerkDef* p = content.FindPerk(o.next.clear_perk);
        if (p == nullptr || !PerkWorksOnline(*p)) return "the perk " + (p ? p->name : o.next.clear_perk) + " only works in a solo run";
    }
    if (o.next_reward_choices > kOnlineRewardChoices || o.reward_choices > kOnlineRewardChoices)
        return "the online reward screen shows four choices at most";
    if (!o.perk.empty() && o.perk != "random") {
        const PerkDef* p = content.FindPerk(o.perk);
        if (p == nullptr || !PerkWorksOnline(*p)) return "the perk " + (p ? p->name : o.perk) + " only works in a solo run";
    }
    if (o.perk == "random") {
        const auto floor = ParseRarity(o.perk_rarity).value_or(Rarity::Common);
        const bool any = std::any_of(content.perks().begin(), content.perks().end(), [&](const PerkDef& p) {
            return p.run_only && !p.stop_prize && RarityIndex(p.rarity) >= RarityIndex(floor) && PerkWorksOnline(p);
        });
        if (!any) return "no run-only perk of that rarity works online";
    }
    if (o.perk_offer > 0 && std::none_of(content.perks().begin(), content.perks().end(),
                                         [](const PerkDef& p) { return p.run_only && !p.stop_prize && PerkWorksOnline(p); }))
        return "no run-only perk works online";
    if (!o.curse.empty() && o.curse != "random") {
        const PerkDef* c = content.FindPerk(o.curse);
        if (c == nullptr || !PerkWorksOnline(*c)) return "the curse " + (c ? c->name : o.curse) + " only works in a solo run";
    }
    if (o.curse == "random" && std::none_of(config.curses.begin(), config.curses.end(), [&](const std::string& id) {
            const PerkDef* c = content.FindPerk(id);
            return c != nullptr && PerkWorksOnline(*c);
        }))
        return "no curse works online";
    return {};
}

}  // namespace

StopDef OnlineVersion(const StopDef& stop) {
    StopDef out = stop;
    for (StopChoice& c : out.choices) {
        if (!c.online) continue;
        const StopChoiceOnline online = *c.online;
        if (!online.label.empty()) c.label = online.label;
        if (online.win) c.win = *online.win;
        if (online.lose) c.lose = *online.lose;
        if (online.fight_win) c.fight_win = *online.fight_win;
        c.online.reset();
    }
    return out;
}

std::string StopOnlineGap(const Content& content, const StopDef& stop, const OnlineLimits* limits) {
    const StopDef online = OnlineVersion(stop);
    for (const StopChoice& c : online.choices) {
        for (const StopOutcome* o : {&c.win, &c.lose, &c.fight_win}) {
            std::string why = OutcomeOnlineGap(content, content.stops(), *o, limits);
            if (!why.empty()) return "\"" + c.label + "\": " + why;
        }
    }
    return {};
}

StopsConfig OnlineStops(const Content& content, const StopsConfig& config,
                        std::vector<std::pair<std::string, std::string>>* left_out, const OnlineLimits* limits) {
    StopsConfig online = config;
    online.stops.clear();
    for (const StopDef& s : config.stops) {
        std::string why = StopOnlineGap(content, s, limits);
        if (why.empty()) {
            online.stops.push_back(OnlineVersion(s));
        } else if (left_out != nullptr) {
            left_out->emplace_back(s.id, std::move(why));
        }
    }
    std::erase_if(online.curses, [&](const std::string& id) {
        const PerkDef* c = content.FindPerk(id);
        return c == nullptr || !PerkWorksOnline(*c);
    });
    // A gift (the soldier you helped) comes online too since 2026-12-22 (card E, "Online: the rest of the run"): its items at
    // its boss arena's start reach each player through the host (online_run::HostSession::TakeArenaGifts), its text on both PCs
    // (the heartbeat's stop block). Until then it was left out: online runs delivered an arena's items only at the first one.
    return online;
}

}  // namespace rm
