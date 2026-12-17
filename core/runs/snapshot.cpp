// RunController::Snapshot: flattens run state into plain UI data.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "rm/map_looks.h"
#include "rm/rosters.h"
#include "rm/run_controller.h"
#include "rm/score.h"
#include "rm/style.h"
#include "rm/upgrade_stats.h"

namespace rm {
namespace {

std::string Percent(double fraction) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.0f%%", fraction * 100.0);
    return buf;
}

// "Incendiary or Toxic" (an element offer's names).
std::string OfferNames(const std::vector<Element>& offer, const Content& content) {
    std::string out;
    for (std::size_t i = 0; i < offer.size(); ++i) {
        const ElementDef* d = content.FindElement(offer[i]);
        out += (i == 0 ? "" : i + 1 == offer.size() ? " or " : ", ") + (d != nullptr ? d->name : std::string(ElementName(offer[i])));
    }
    return out;
}

// A gun's lines: its element first (evolved on a Legendary gun, or the choice it waits for), then
// its legendary effects, then its bonuses.
std::vector<std::string> WeaponLines(const WeaponInstance& w, const Content& content) {
    std::vector<std::string> out;
    for (Element e : w.elements) out.push_back(DescribeElement(e, &content, w.element_evolved));
    if (w.elements.empty() && !w.element_offer.empty()) {
        out.push_back("Element to choose: " + OfferNames(w.element_offer, content) + ", or a random one");
    }
    for (const Affix& a : w.affixes) {
        if (IsUniqueAffix(a.kind)) out.push_back(DescribeAffix(a, &content));
    }
    for (const Affix& a : w.affixes) {
        if (!IsUniqueAffix(a.kind)) out.push_back(DescribeAffix(a, &content));
    }
    return out;
}

std::string JoinAffixes(const WeaponInstance& w, const Content& content) {
    std::string out;
    for (const std::string& line : WeaponLines(w, content)) {
        if (!out.empty()) out += "; ";
        out += line;
    }
    return out.empty() ? std::string("no affixes") : out;
}

// A refine offer's parts (rm::DescribeRefine) and its line: what it adds by chance stays secret until it is bought or picked
// (the user's Shop Upgrade workshop, 2026-12-07: "Secret: ? ? ?"); the rest shows.
void FillRefine(OfferView& v, const WeaponInstance* held, const WeaponInstance& refined, const Content& content, const char* secret) {
    v.refine = DescribeRefine(held, refined, content);
    v.stats = v.refine.grow;
    v.base_id = refined.base_id;
    v.detail = RefineText(v.refine, content, false, secret);
}

// The maps.json name of an arena's map key; empty when unknown.
std::string ArenaName(const Content& content, int map_key) {
    const MapDef* map = map_key >= 0 ? content.FindMapByStage(map_key) : nullptr;
    return map != nullptr ? map->name : std::string();
}

// The boss of a boss arena's map key; empty otherwise.
std::string BossName(const Content& content, int map_key) {
    const MapDef* map = map_key >= 0 ? content.FindMapByStage(map_key) : nullptr;
    return map != nullptr && map->boss ? map->boss->name : std::string();
}

std::string WeaponName(const WeaponInstance& w, const Content& content) { return WeaponDisplayName(content, w); }

// A style stage's length as a route's line says it: "2 min", "90 s".
std::string StyleStageLength(double seconds) {
    const long s = std::lround(seconds);
    return s % 60 == 0 ? std::to_string(s / 60) + " min" : std::to_string(s) + " s";
}

}  // namespace

RunSnapshot RunController::Snapshot(double now) const {
    RunSnapshot s;
    const Content& c = *content_;
    s.run_active = run_.active;
    s.phase = run_.phase;
    s.phase_name = std::string(PhaseName(run_.phase));
    s.run_id = run_.run_id;
    s.character_id = run_.character_id;
    s.character_name = run_.character.name;
    s.skin_id = run_.skin_id;
    s.seat = run_.active_seat;
    s.seat_count = std::max(1, SeatCount());
    if (static_cast<std::size_t>(run_.active_seat) < run_.seat_status.size()) {
        s.seat_down = run_.seat_status[static_cast<std::size_t>(run_.active_seat)].down;
        s.shop_done = run_.seat_status[static_cast<std::size_t>(run_.active_seat)].shop_done;
    }
    if (run_.active) s.loadout = FormatLoadout(run_.loadout, c);
    s.route_id = run_.route_id;
    if (const RouteDef* r = Route()) s.route_name = r->name;
    s.arena = run_.arena_index;
    s.arena_count = run_.arena_count;
    s.endless = EndlessRun();
    if (const ArenaMetrics* a = CurrentArena()) {
        s.kills = a->player_kills;
        s.budget = a->budget;
        if (run_.phase == Phase::ArenaActive) {
            s.arena_seconds = std::max(0.0, now - a->start_time);
            s.damage_taken = a->damage_taken;
            if (const RouteDef* r = Route()) {
                s.par_seconds = r->modifiers.par_time_seconds;
                const double hp_max = a->hp_max_seen > 0.0 ? a->hp_max_seen : run_.player_hp_max.value_or(0.0);
                s.rating_now = ComputeRating(c.economy().rating, s.arena_seconds, s.par_seconds, a->JudgedDamage(), hp_max, a->deaths);
            }
            if (run_.style) {
                // The style mode: the stage's points on its par, its time left, the gauge now.
                const auto& st = c.economy().style;
                const auto& rules = c.economy().rating.score;
                const auto grade = style::GradeOf(st, a->score, a->style_par);
                s.score_enabled = true;
                s.score = a->score;
                s.score_par = grade.par;
                s.score_next = grade.next;
                s.score_marks = grade.passed;
                s.score_plus = grade.passed == 5;
                s.rating_now = style::RatingOf(grade.passed);
                const bool chained = now - a->last_kill_time <= a->ChainWindow(rules.chain_seconds);
                s.score_chain = chained ? a->chain : 0;
                s.score_last_gain = a->last_gain;
                s.score_gain_serial = a->gain_serial;
                s.par_seconds = a->style_seconds;
                s.style_seconds = a->style_seconds;
                s.style_seconds_left = std::max(0.0, a->start_time + a->style_seconds - now);
                s.clock_change = a->clock_change;
                s.clock_serial = a->clock_serial;
                const StyleGaugeView gauge = StyleGauge(now);
                s.style_letter = gauge.letter;
                s.style_fill = gauge.fill;
                s.style_mult = gauge.mult;
            } else if (const auto& rules = c.economy().rating.score; rules.enabled) {
                // Score climb: the letter so far on the arena's worth to come (the kills' average for the enemies left).
                s.score_enabled = true;
                s.score = a->score;
                const auto grade = score::GradeOf(rules, a->score, score::WorthEstimate(rules, a->worth, a->scored_kills, RemainingEnemies()));
                s.score_par = grade.par;
                s.score_next = grade.next;
                s.score_marks = grade.passed;
                s.score_plus = grade.plus;
                s.rating_now = a->deaths > 0 ? std::optional<Rating>(Rating::C) : grade.letter;
                const bool chained = now - a->last_kill_time <= a->ChainWindow(rules.chain_seconds);
                s.score_chain = chained ? a->chain : 0;
                s.score_chain_mult = score::ChainMult(rules, s.score_chain);
                s.score_clean_seconds = std::max(0.0, now - a->seat_last_hit[static_cast<std::size_t>(run_.active_seat)]);
                s.score_clean = score::CleanBonus(rules, s.score_clean_seconds);
                s.score_last_gain = a->last_gain;
                s.score_gain_serial = a->gain_serial;
            }
        }
    }
    s.remaining = RemainingEnemies();
    s.supplies = run_.supplies.balance();
    s.credits = profile_.credits.balance();
    s.credits_pending = run_.credits_pending;
    s.reroll_tokens = run_.reroll_tokens;
    s.crate_pick = run_.phase == Phase::RewardSelection && ((run_.crate_picking >> std::clamp(run_.active_seat, 0, 3)) & 1) != 0;
    s.nightmare_pick = run_.phase == Phase::RewardSelection && ((run_.nightmare_picking >> std::clamp(run_.active_seat, 0, 3)) & 1) != 0;
    s.free_shop_rerolls = run_.phase == Phase::Shop ? run_.free_shop_rerolls : 0;
    s.restock_price = ShopRestockPrice();
    s.keys_enabled = c.economy().keys.enabled;
    s.keys_needed = s.keys_enabled && !run_.character.build.chest_keys_exempt;
    s.keys = run_.keys;
    if (run_.arena_element >= 0) {
        const ElementDef* e = c.FindElement(static_cast<Element>(run_.arena_element));
        s.arena_element = e != nullptr ? e->name : std::string(ElementName(static_cast<Element>(run_.arena_element)));
    }
    s.stats = run_.stats;
    s.invulnerable_left = std::max(0.0, run_.invulnerable_until - now);
    s.damage_buff_left = std::max(0.0, run_.damage_buff_until - now);
    s.damage_buff = s.damage_buff_left > 0.0 ? run_.damage_buff : 0.0;
    const int charges = CheatDeathCharges();
    const ArenaMetrics* current = CurrentArena();
    const int used = (run_.phase == Phase::ArenaActive && current != nullptr) ? current->cheat_death_used : 0;
    s.cheat_death_remaining = std::max(0, charges - used);
    s.kill_streak_bonus = run_.phase == Phase::ArenaActive ? KillStreakBonus(now, &s.kill_streak_kills) : 0.0;
    s.pending_heal = PendingHeal();
    if (!run_.results.empty()) s.last_result = run_.results.back();
    s.reward_chosen = run_.reward_chosen;

    for (const auto& [id, stacks] : run_.perks) {
        PerkView v;
        v.id = id;
        v.stacks = stacks;
        if (const PerkDef* p = c.FindPerk(id)) {
            v.name = p->name;
            v.category = std::string(PerkCategoryName(p->category));
            v.rarity = std::string(RarityName(p->rarity));
        }
        s.perks.push_back(std::move(v));
    }
    for (const WeaponInstance& w : run_.weapons) {
        WeaponView v;
        v.instance_id = w.instance_id;
        v.base_id = w.base_id;
        v.name = WeaponName(w, c);
        v.rarity = std::string(RarityName(w.rarity));
        v.level = w.level;
        v.affixes = WeaponLines(w, c);
        v.level_bonus = LevelDamageBonus(c.economy(), w.level);
        if (const WeaponBaseDef* base = c.FindWeapon(w.base_id)) v.base_mult = base->base_damage_mult;
        v.named_id = w.named_id;
        s.weapons.push_back(std::move(v));
    }
    const auto offerOf = [&](const RewardChoice& r) {
        OfferView v;
        v.kind = std::string(RewardKindName(r.kind));
        v.rarity = std::string(RarityName(r.rarity));
        switch (r.kind) {
            case RewardKind::Perk:
                v.id = r.perk_id;
                if (const PerkDef* p = c.FindPerk(r.perk_id)) {
                    v.title = p->name;
                    v.detail = p->description;
                }
                break;
            case RewardKind::Weapon:
                v.id = r.weapon.base_id;
                v.title = WeaponName(r.weapon, c) + " (" + v.rarity + ")";
                v.named = !r.weapon.named_id.empty();
                v.named_id = r.weapon.named_id;
                v.detail = JoinAffixes(r.weapon, c);
                break;
            case RewardKind::Supplies:
                v.id = "supplies";
                v.title = "+" + NairaText(r.supplies);
                v.amount = r.supplies;
                break;
            case RewardKind::Refine: {
                v.id = r.target_instance_id;
                const WeaponInstance* held = nullptr;
                for (const WeaponInstance& w : run_.weapons) {
                    if (w.instance_id == r.target_instance_id) held = &w;
                }
                v.title = "Refine " + WeaponName(r.weapon, c);
                FillRefine(v, held, r.weapon, c, "revealed when you take it");
                v.named_id = held != nullptr ? held->named_id : r.weapon.named_id;
                break;
            }
            case RewardKind::Item:
                v.id = r.item_id;
                if (const EquipmentDef* e = c.loadouts().FindEquipment(r.item_id)) {
                    v.title = e->name + (r.item_count > 1 ? " x" + std::to_string(r.item_count) : std::string());
                } else {
                    v.title = r.item_id;
                }
                v.detail = "Goes straight into your inventory";
                break;
        }
        return v;
    };
    for (const RewardChoice& r : run_.reward_offer) s.reward_offers.push_back(offerOf(r));
    // A style run (rm/style.h): the boxes the last stage gave and its roulette.
    s.style = run_.style;
    if (run_.style) {
        for (const StyleBox& b : run_.style_boxes) {
            RunSnapshot::BoxView box;
            box.tier = b.tier;
            box.rarity = std::string(RarityName(b.rarity));
            for (const RewardChoice& r : b.loot) box.loot.push_back(offerOf(r));
            s.style_boxes.push_back(std::move(box));
        }
        s.style_wheel = run_.style_wheel;
        s.style_spins = run_.style_spins;
        for (const Rarity t : c.economy().style.tiers) s.style_tiers.emplace_back(RarityName(t));
        if (!run_.results.empty()) s.style_rank = run_.results.back().style_marks;
    }
    for (const ShopOffer& o : run_.shop_offers) {
        OfferView v;
        v.kind = std::string(ShopOfferKindName(o.kind));
        v.rarity = std::string(RarityName(o.rarity));
        v.price = o.price;
        v.purchased = o.purchased;
        v.restricted = o.restricted;
        switch (o.kind) {
            case ShopOfferKind::Heal:
                v.id = "heal";
                v.title = "Heal " + Percent(o.heal_fraction);
                break;
            case ShopOfferKind::RerollToken:
                v.id = "reroll";
                v.title = "Reward reroll";
                v.detail = "A token to draw three other rewards after an arena (not this shop: NEW STOCK does that)";
                break;
            case ShopOfferKind::WeaponUpgrade: {
                v.id = o.target_instance_id;
                // The gun's name, never its instance id (the user, 2026-11-28: "the shop says I can upgrade W1 and W8").
                std::string name = o.weapon.base_id.empty() ? std::string("a gun") : WeaponName(o.weapon, c);
                for (const WeaponInstance& w : run_.weapons) {
                    if (w.instance_id != o.target_instance_id) continue;
                    name = WeaponName(w, c);
                    v.named_id = w.named_id;
                }
                v.title = "Upgrade " + name + " to Lv " + std::to_string(o.target_level + 1);
                const double atLevel = LevelDamageBonus(c.economy(), o.target_level);
                const double afterUpgrade = LevelDamageBonus(c.economy(), o.target_level + 1);
                v.detail = "Damage from its level " + Percent(atLevel) + " now, " + Percent(afterUpgrade) + " after";
                // A gun with more than damage by level (weapons.json per_level: the special guns'), at the
                // levels above 1 it has after the upgrade (o.target_level).
                v.level = o.target_level;
                for (const WeaponInstance& w : run_.weapons) {
                    if (w.instance_id != o.target_instance_id) continue;
                    v.base_id = w.base_id;
                    // Each line it moves, now -> after (the Shop Upgrade workshop, 2026-12-07: "only what changes").
                    v.stats = UpgradeStats(c, w, o.target_level);
                    const WeaponBaseDef* base = c.FindWeapon(w.base_id);
                    if (base == nullptr || !base->per_level.Any()) break;
                    v.detail += ", after: " + DescribeLevelPerks(base->per_level, o.target_level);
                    break;
                }
                break;
            }
            case ShopOfferKind::Weapon:
                v.id = o.weapon.base_id;
                v.title = WeaponName(o.weapon, c) + " (" + v.rarity + ")";
                v.named = !o.weapon.named_id.empty();
                v.named_id = o.weapon.named_id;
                v.detail = JoinAffixes(o.weapon, c);
                break;
            case ShopOfferKind::Refine: {
                v.id = o.target_instance_id;
                const WeaponInstance* held = nullptr;
                for (const WeaponInstance& w : run_.weapons) {
                    if (w.instance_id == o.target_instance_id) held = &w;
                }
                v.title = "Refine " + WeaponName(o.weapon, c);
                FillRefine(v, held, o.weapon, c, "revealed when you buy it");
                v.named_id = held != nullptr ? held->named_id : o.weapon.named_id;
                break;
            }
            case ShopOfferKind::Perk:
                v.id = o.perk_id;
                if (const PerkDef* p = c.FindPerk(o.perk_id)) {
                    v.title = p->name;
                    v.detail = p->description;
                }
                break;
            case ShopOfferKind::SkillUpgrade: {
                // The character's skill one level up (shown as Lv 1 to 3): first it charges faster, then it hits harder.
                const int slot = run_.character.build.skill_slot;
                const SkinSpecial& sp = run_.character.build.Special(std::max(0, slot));
                v.id = sp.icon.empty() ? std::string("star") : sp.icon;
                v.level = o.target_level;
                v.title = sp.name + " to Lv " + std::to_string(o.target_level + 2);
                const SkillsConfig& sk = c.skills();
                v.detail = o.target_level == 0 ? "Your skill charges " + Percent(sk.faster) + " faster"
                                               : "Your skill hits " + Percent(sk.harder) + " harder";
                break;
            }
            case ShopOfferKind::Item:
                v.id = o.item_id;
                if (const EquipmentDef* e = c.loadouts().FindEquipment(o.item_id)) {
                    OfferContext context;
                    context.content = &c;
                    context.build = &run_.character.build;
                    const auto* given = ItemAs(context, e);
                    v.id = given->id;
                    v.game_item = given->game_item;
                    v.quantity = std::max(1, e->bundle);
                    v.title = given->name + (v.quantity > 1 ? " x" + std::to_string(v.quantity) : std::string());
                } else {
                    v.title = o.item_id;
                }
                v.detail = "Goes straight into your inventory";
                break;
        }
        s.shop_offers.push_back(std::move(v));
    }
    const auto& layers = run_.run_map.layers;
    for (std::size_t l = 0; l < layers.size(); ++l) {
        std::vector<RunMapNodeView> views;
        for (std::size_t n = 0; n < layers[l].size(); ++n) {
            const RunMapNode& node = layers[l][n];
            RunMapNodeView v;
            v.map_key = node.map_key;
            v.arena_name = ArenaName(c, node.map_key);
            v.boss_name = BossName(c, node.map_key);
            v.nightmare = !node.nightmare.empty();
            if (node.champion) {
                if (const MapDef* m = c.FindMapByStage(node.map_key)) {
                    if (const auto* champion = ChampionFor(*m)) v.champion_name = champion->name;
                }
            }
            v.route_id = node.route_id;
            if (const RouteDef* r = c.FindRoute(node.route_id)) {
                v.route_name = r->name;
                v.tier = r->difficulty_tier;
            }
            v.next = node.next;
            v.guests = node.guests;
            v.guests_from = GuestHomes(c, node.guests);
            v.stop = node.stop;
            if (node.bingo == bingo::kCult && BingoHas(bingo::kCult)) v.cult_name = c.economy().project_bingo.cult.name;
            if (const auto* look = LookOf(c, node)) v.look = look->name;
            v.current = static_cast<int>(l) == run_.map_layer && static_cast<int>(n) == run_.map_node;
            if (v.current) s.arena_name = v.arena_name;
            views.push_back(std::move(v));
        }
        s.run_map.push_back(std::move(views));
    }
    for (const RouteChoice& rc : run_.route_choices) {
        OfferView v;
        v.kind = "route";
        v.id = rc.route_id;
        const RouteDef* r = c.FindRoute(rc.route_id);
        const std::string arena = ArenaName(c, rc.map_key);
        const std::string boss = BossName(c, rc.map_key);
        v.boss = !boss.empty();
        v.map_key = rc.map_key;
        v.title = v.boss ? boss : !arena.empty() ? arena : (r != nullptr ? r->name : rc.route_id);
        // Two short lines for the game's help box, whose font has no ':' or apostrophe: the route
        // and its rewards (the curse in place of the credits when it carries one), then where the
        // choice leads.
        // A champion fight (online, where a boss would be): its champion named.
        std::string champion;
        if (const std::size_t at = static_cast<std::size_t>(run_.map_layer) + 1;
            rc.node >= 0 && at < layers.size() && static_cast<std::size_t>(rc.node) < layers[at].size() &&
            layers[at][static_cast<std::size_t>(rc.node)].champion) {
            if (const MapDef* m = c.FindMapByStage(rc.map_key)) {
                if (const auto* found = ChampionFor(*m)) champion = found->name;
            }
        }
        // A "?" stop (rm/stops.h): what waits there is a surprise (the user's answer: the map shows just "?").
        const std::size_t stopLayer = static_cast<std::size_t>(run_.map_layer) + 1;
        const bool stopNode = rc.node >= 0 && stopLayer < layers.size() && static_cast<std::size_t>(rc.node) < layers[stopLayer].size() &&
                              layers[stopLayer][static_cast<std::size_t>(rc.node)].stop;
        // Los Iluminados' arena (EconomyConfig::ProjectBingo::Cult): named, with its pay.
        const bool cultNode = BingoHas(bingo::kCult) && rc.node >= 0 && stopLayer < layers.size() &&
                              static_cast<std::size_t>(rc.node) < layers[stopLayer].size() &&
                              layers[stopLayer][static_cast<std::size_t>(rc.node)].bingo == bingo::kCult;
        const RunMapNode* ahead = rc.node >= 0 && stopLayer < layers.size() && static_cast<std::size_t>(rc.node) < layers[stopLayer].size()
                                      ? &layers[stopLayer][static_cast<std::size_t>(rc.node)] : nullptr;
        // A boss arena's two options (rm/nightmare.h): the poster's lines.
        v.nightmare = v.boss && ahead != nullptr && !ahead->nightmare.empty();
        if (v.boss) {
            v.place = arena;
            if (v.nightmare) {
                const MapDef* m = c.FindMapByStage(rc.map_key);
                const EconomyConfig::Nightmare& cfg = c.economy().nightmare;
                v.title = nightmare::Name(cfg, boss);
                v.mutators = nightmare::MutatorNames(cfg, ahead->nightmare);
                v.does = nightmare::Text(cfg, m->boss->unit_class, ahead->nightmare);
            }
            v.pays = BossPays(v.nightmare, r);
            v.leads = BossLeads(v.nightmare);
        }
        if (stopNode) {
            v.title = "?";
            v.boss = false;
            if (r != nullptr) v.tier = r->difficulty_tier;
            v.detail = "Something waits here, not an arena";
        } else if (r != nullptr) {
            v.tier = r->difficulty_tier;
            char buf[200];
            if (v.nightmare) {
                std::snprintf(buf, sizeof(buf), "Nightmare boss, rewards x%.2f", r->reward_mult * c.economy().nightmare.pay.reward_mult);
            } else if (v.boss) {
                std::snprintf(buf, sizeof(buf), "Boss fight, rewards x%.2f", r->reward_mult);
            } else if (!champion.empty() && boss_champion_) {
                // The online boss probe (RunControllerOptions::boss_champion): a boss where the run's bosses would be.
                std::snprintf(buf, sizeof(buf), "Boss fight, %s, rewards x%.2f", champion.c_str(), r->reward_mult);
            } else if (!champion.empty()) {
                // Offline a route champion's rewards are route_reward_mult times (online they stand where a boss would).
                const double mult = r->reward_mult * (bosses_ && !champions_ ? c.economy().champions.route_reward_mult : 1.0);
                std::snprintf(buf, sizeof(buf), "Champion fight, the %s, rewards x%.2f", champion.c_str(), mult);
            } else if (cultNode) {
                const auto& cult = c.economy().project_bingo.cult;
                std::snprintf(buf, sizeof(buf), "%s, %d Zealots, rewards x%.2f", cult.name.c_str(), r->enemy_budget, r->reward_mult * cult.reward_mult);
            } else if (run_.style) {
                // A style stage: enemies until its time is up, and no credits.
                std::snprintf(buf, sizeof(buf), "%s, %s, rewards x%.2f",
                              arena.empty() ? ("Tier " + std::to_string(r->difficulty_tier)).c_str() : r->name.c_str(),
                              StyleStageLength(c.economy().style.seconds).c_str(), r->reward_mult);
            } else {
                std::snprintf(buf, sizeof(buf), "%s, %d enemies, rewards x%.2f",
                              arena.empty() ? ("Tier " + std::to_string(r->difficulty_tier)).c_str() : r->name.c_str(),
                              r->enemy_budget, r->reward_mult);
            }
            v.detail = buf;
            // The credits, unless a curse or a champion's name takes their room (the help box holds 56); a style run has none.
            if (rc.curse_perk_id.empty() && champion.empty() && !cultNode && !run_.style) {
                std::snprintf(buf, sizeof(buf), ", credits x%.2f", r->credit_mult);
                v.detail += buf;
            }
        }
        if (!rc.curse_perk_id.empty()) {
            const PerkDef* curse = c.FindPerk(rc.curse_perk_id);
            v.detail += ", curse " + (curse != nullptr ? curse->name : rc.curse_perk_id);
        }
        // Where the choice leads: the arenas of the nodes after it.
        const std::size_t next_layer = static_cast<std::size_t>(run_.map_layer) + 1;
        if (rc.node >= 0 && next_layer < layers.size() && static_cast<std::size_t>(rc.node) < layers[next_layer].size()) {
            const RunMapNode& node = layers[next_layer][static_cast<std::size_t>(rc.node)];
            if (const auto* look = LookOf(c, node)) v.look = look->name;
            std::string then;
            for (std::size_t i = 0; i < node.next.size() && next_layer + 1 < layers.size(); ++i) {
                const RunMapNode& after = layers[next_layer + 1][static_cast<std::size_t>(node.next[i])];
                const std::string after_boss = after.nightmare.empty() ? BossName(c, after.map_key)
                                                                       : nightmare::Name(c.economy().nightmare, BossName(c, after.map_key));
                const std::string name = !after_boss.empty() ? after_boss : ArenaName(c, after.map_key);
                const RouteDef* ar = c.FindRoute(after.route_id);
                if (!then.empty()) then += i + 1 == node.next.size() ? " or " : ", ";
                then += !name.empty() ? name : ar != nullptr ? "tier " + std::to_string(ar->difficulty_tier) : after.route_id;
            }
            // Endless: its map grows past its last boss once that boss falls.
            v.detail += !then.empty() ? "\nThen " + then + "." : EndlessRun() ? "\nMore arenas after it." : "\nThe last arena of the run.";
            // The arena's guests (M3.3), on whichever line of the help box has room.
            const std::string from = node.stop ? std::string() : GuestHomes(c, node.guests);
            if (!from.empty()) {
                constexpr std::size_t kHelpLine = 56;
                const std::string also = " Also enemies from " + from + ".";
                const std::size_t nl = v.detail.find('\n');
                if (v.detail.size() - nl - 1 + also.size() <= kHelpLine) v.detail += also;
                else if (nl + 1 + also.size() <= kHelpLine) v.detail.insert(nl, "." + also);  // the first line has no stop
            }
        }
        s.route_offers.push_back(std::move(v));
    }
    return s;
}

}  // namespace rm
