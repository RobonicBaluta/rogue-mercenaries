#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <string_view>

#include "online_intermission_codec.h"
#include "online_intermission_messages.h"
#include "online_inventory_codec.h"
#include "online_run_session.h"
#include "online_maps.h"
#include "online_new_enemies.h"
#include "rm/team_cost.h"

namespace rmre5::online_intermission {

inline std::string RouteVoteLine(const online_run::HostSession& session) {
    std::array<int, 4> votes{};
    for (int seat = 0; seat < session.Seats(); ++seat) votes[seat] = session.RouteVoteForSeat(seat).value_or(-1);
    return VoteLine(votes, session.Seats());
}

inline std::string MenuText(std::string_view value, std::size_t limit) {
    std::string text;
    for (const unsigned char c : value) {
        if (text.size() + 1 >= limit) break;
        text.push_back(c >= 32 && c <= 126 ? static_cast<char>(c) : ' ');
    }
    return text;
}

// The view's "?" stop block (2026-12-09, the Online: What's Next workshop, q-stops "next", N3 "vote"): the stop met now and
// both votes, or the one settled in this intermission and what this seat's machine does once.
inline void FillStop(View& view, online_run::HostSession& session, int seat) {
    const auto vote = [](std::optional<int> v) { return static_cast<std::uint8_t>(v && *v >= 0 && *v < static_cast<int>(kMaxRows) ? *v + 1 : 0); };
    const auto contentIndex = [&](const std::string& id) {
        const auto& stops = session.controller()->content().stops().stops;
        for (std::size_t i = 0; i < stops.size() && i < 255; ++i)
            if (stops[i].id == id) return static_cast<std::uint8_t>(i + 1);
        return std::uint8_t{0};
    };
    if (session.phase() == rm::Phase::Stop) {
        const auto* stop = session.controller()->CurrentStop();
        if (!stop) return;
        view.stop.index = contentIndex(stop->id);
        if (!view.stop.index) return;
        for (int i = 0; i < session.Seats(); ++i) view.stop.votes[i] = vote(session.StopVoteState().Vote(i));
        return;
    }
    const auto& last = session.LastStop();
    if (!last || last->choice < 0 || last->choice >= static_cast<int>(kMaxRows)) return;
    StopBlock s;
    s.index = contentIndex(last->id);
    if (!s.index) return;
    for (int i = 0; i < session.Seats(); ++i) {
        s.votes[i] = vote(last->votes[i]);
        if (!s.votes[i]) return;
    }
    s.chosen = static_cast<std::uint8_t>(last->choice + 1);
    s.flags = static_cast<std::uint8_t>((last->drawn ? kStopDrawn : 0) | (last->won ? kStopWon : 0));
    s.serial = static_cast<std::uint16_t>(last->serial & 0xFFFF);
    if (!s.serial) s.serial = 1;
    const auto percent = [](double f) { return static_cast<std::uint8_t>(std::clamp(std::lround(f * 100.0), 0L, 100L)); };
    s.heal = percent(last->heal[static_cast<std::size_t>(seat)]);
    s.hurt = percent(last->hurt);
    s.ammo = last->ammo == "ammo_all" ? kStopAmmoAll : last->ammo == "ammo_in_hand" ? kStopAmmoInHand : 0;
    if (last->giver == seat && last->takeItem > 0 && last->takeItem <= UINT16_MAX) s.takeItem = static_cast<std::uint16_t>(last->takeItem);
    view.stop = s;
}

// The view's loan (Irving's Loan online, 2026-12-28, Online: the next batch, R): owed, or taken back at this intermission's shop,
// or its men still to come. Each player's own share with own wallets (RunController::LoanEach): what this seat still owes, 0 once
// its shop took it; kLoanPaid when it paid it whole there, kLoanShort when either player came up short there.
inline void FillLoan(View& view, online_run::HostSession& session, int seat) {
    const rm::RunController& run = *session.controller();
    const rm::RunState& st = run.state();
    if (st.loan.stop.empty() || st.loan.choice < 0 || (!st.loan.Any() && st.loan_collectors <= 0 && st.loan_settled == 0)) return;
    const auto& stops = run.content().stops().stops;
    LoanBlock l;
    for (std::size_t i = 0; i < stops.size() && i < 255; ++i)
        if (stops[i].id == st.loan.stop) l.stop = static_cast<std::uint8_t>(i + 1);
    if (!l.stop || st.loan.choice >= static_cast<int>(kMaxRows)) return;
    l.choice = static_cast<std::uint8_t>(st.loan.choice + 1);
    const int bit = 1 << std::clamp(seat, 0, 3);
    const bool each = run.LoanEach() && view.ownWallets;
    const bool settled = (st.loan_settled & bit) != 0;
    l.arenas = static_cast<std::uint8_t>(std::clamp(st.loan.arenas, 0, kMostLoanArenas));
    l.collectors = static_cast<std::uint8_t>(std::clamp(st.loan_collectors, 0, kMostLoanArenas));
    l.due = settled || !st.loan.Any() ? 0u : static_cast<std::uint32_t>(std::clamp<std::int64_t>(st.loan.due, 0, UINT32_MAX));
    l.flags = static_cast<std::uint8_t>((each ? kLoanEach : 0) | (settled && (st.loan_short & bit) == 0 ? kLoanPaid : 0) |
                                        (st.loan_short != 0 ? kLoanShort : 0));
    view.loan = l;
}

// An offer's tier on the wire (Row::rarity): rm::RarityIndex plus one, 0 for none.
inline std::uint8_t RarityCode(std::string_view rarity) {
    const auto r = rm::ParseRarity(rarity);
    return r ? static_cast<std::uint8_t>(rm::RarityIndex(*r) + 1) : std::uint8_t{0};
}
// A gun or refine offer's traits on its row (solo's look online, 2026-12-20, the "Online: the same run as solo" workshop, R1
// "solo"): a gun its own; a refine its gun as held and after.
inline void PutGunTraits(Row& row, const rm::OfferView& offer) {
    row.rarity = RarityCode(offer.rarity);
    if (offer.kind == "weapon") row.gun = online_traits::FromWeapon(offer.weapon);
    if (offer.kind == "refine") {
        row.refined = online_traits::FromWeapon(offer.weapon);
        if (row.refined.known && offer.held) row.gun = online_traits::FromWeapon(*offer.held);
    }
}

// A "?" stop's choice's line: its odds, what it costs, what it needs. With own wallets what it costs and what it wins is both
// players', half each (RunController::DebitTeam, CreditTeam), and the line says so.
inline std::string StopChoiceDetail(const rm::StopChoice& c, bool ownWallets, bool pair = true,
                                    std::optional<std::int64_t> share = std::nullopt) {
    std::string detail = c.odds;
    const auto add = [&](const std::string& what) { detail += (detail.empty() ? "" : ", ") + what; };
    const auto pays = [](const rm::StopOutcome& o) { return o.naira > 0 || o.next.contract_naira > 0; };
    const bool wins = pays(c.win) || pays(c.lose) || pays(c.fight_win);
    // A loan (Irving's Loan online, 2026-12-28): each player's whole, lent and owed (RunController::LoanEach).
    const bool loan = c.win.loan.Any() || c.lose.loan.Any();
    if (share) {
        detail = "Team " + std::to_string(c.cost_naira) + " / You " + std::to_string(*share) + " Naira";
        if (!c.odds.empty()) add(c.odds);
    } else if (c.cost_naira > 0)
        add("costs " + std::to_string(c.cost_naira) + " Naira" + (!ownWallets ? "" : wins && pair ? ", paid and won in halves" : " between you"));
    else if (loan && ownWallets) add("each of you gets it and pays it back");
    else if (wins && ownWallets) add("the Naira is split between you");
    if (c.needs_item >= 0) add("needs " + c.needs_item_name);
    return detail;
}

inline std::optional<View> RunView(online_run::HostSession& session, int seat, double now,
                                   std::optional<int> loadedStage = std::nullopt) {
    const auto run = session.SnapshotForSeat(seat, now);
    if (!run) return std::nullopt;
    View view;
    const bool pair = session.Seats() == 2;
    const int partner = pair ? 1 - seat : -1;
    view.players = static_cast<std::uint8_t>(session.Seats());
    if (!pair) view.recipient = static_cast<std::uint8_t>(seat);
    view.supplies = static_cast<std::uint64_t>(std::max<std::int64_t>(0, run->supplies));
    view.ownWallets = run->own_wallets;  // each player's own Naira (2026-12-21)
    if (view.ownWallets) {
        if (pair) view.partnerSupplies = static_cast<std::uint64_t>(std::max<std::int64_t>(0, session.SeatSupplies(partner)));
        view.gifts = session.Gifts(seat);
    }
    if (!pair) {
        const auto& statuses = session.controller()->state().seat_status;
        for (int i = 0; i < session.Seats(); ++i) {
            if (view.ownWallets) view.balances[i] = static_cast<std::uint64_t>(std::max<std::int64_t>(0, session.SeatSupplies(i)));
            if (const auto vote = session.RouteVoteForSeat(i)) view.routeVotes[i] = static_cast<std::uint8_t>(*vote + 1);
            if (static_cast<std::size_t>(i) < statuses.size() && !statuses[i].shop_done) view.busy |= static_cast<std::uint8_t>(1u << i);
        }
    }
    view.owner = MenuText("P" + std::to_string(seat + 1) + " - " + run->character_name, kOwnerLimit);
    const auto add = [&](Kind kind, std::size_t choice, bool enabled, std::string_view title, std::string_view detail) {
        if (view.count >= view.rows.size() || choice > UINT8_MAX) return false;
        view.rows[view.count++] = {kind, static_cast<std::uint8_t>(choice), enabled,
                                  MenuText(title, kTitleLimit), MenuText(detail, kDetailLimit)};
        return true;
    };
    // The seat's guns' SHOP upgrade steps, whatever the phase (their owner raises its gun records by them).
    {
        std::array<int, 256> steps{};
        for (const auto& w : run->weapons) {
            const auto* base = session.controller()->content().FindWeapon(w.base_id);
            if (!base || base->game_item < 0x0100 || base->game_item > 0x01FF || w.level < 2) continue;
            auto& s = steps[static_cast<std::size_t>(base->game_item & 0xFF)];
            s = std::max(s, std::min(w.level - 1, 60));
        }
        for (std::size_t gun = 1; gun < steps.size() && view.gunStepCount < kMaxGunSteps; ++gun) {
            if (steps[gun] > 0) view.gunSteps[view.gunStepCount++] = {static_cast<std::uint8_t>(gun), static_cast<std::uint8_t>(steps[gun])};
        }
    }
    // The seat's guns' tiers (2026-12-20): its ORGANIZE prices a gun's sale at its own, as the host's Sell pays.
    {
        std::array<int, 256> tiers;
        tiers.fill(-1);
        for (const auto& w : run->weapons) {
            const auto* base = session.controller()->content().FindWeapon(w.base_id);
            const auto rarity = rm::ParseRarity(w.rarity);
            if (!base || !rarity || base->game_item < 0x0100 || base->game_item > 0x01FF) continue;
            auto& t = tiers[static_cast<std::size_t>(base->game_item & 0xFF)];
            t = std::max(t, static_cast<int>(rm::RarityIndex(*rarity)));
        }
        for (std::size_t gun = 1; gun < tiers.size() && view.gunTierCount < kMaxGunTiers; ++gun) {
            if (tiers[gun] >= 0)
                view.gunTiers[view.gunTierCount++] = {static_cast<std::uint8_t>(gun), static_cast<std::uint8_t>(tiers[gun]),
                                                      session.KeepsGun(seat, static_cast<std::int64_t>(0x0100u | gun))};
        }
        view.salePercent = static_cast<std::uint8_t>(std::clamp(std::lround(session.SeatSaleShare(seat) * 100.0), 50L, 100L));
    }
    // The team box, the same in both seats' views.
    for (const auto& entry : session.TeamBox()) {
        if (view.boxCount >= kBoxSlots) break;
        view.box[view.boxCount++] = {entry.id, static_cast<std::uint16_t>(entry.item), static_cast<std::uint16_t>(entry.count)};
    }
    // A stop's pick is no shop (2026-12-09): no shop after a stop, as offline.
    const bool stopPick = session.controller()->state().stop_pick;
    // The Signal Flare's crate broken open in the arena (2026-12-22, card E): each player's pick from it after their reward, on
    // this screen as a stop's pick is (RunState::crate_picking; the host's PickAtStop).
    // A Nightmare beaten (NIGHTMARE online, 2026-12-23): each player's pick of run-only perks after their reward, the same way
    // (RunState::nightmare_picking).
    const bool nightmarePick = run->nightmare_pick;
    const bool cratePick = run->crate_pick || nightmarePick;
    const bool hasShop = run->phase == rm::Phase::Shop || (run->phase == rm::Phase::RewardSelection && run->reward_chosen && !stopPick);
    // After a stop (its bench's element re-pick): the gun's element before the route vote.
    const bool afterStop = session.LastStop().has_value() && run->phase == rm::Phase::RouteSelection && !session.RouteVoteForSeat(seat);
    const auto element = (hasShop && !run->shop_done) || afterStop ? session.PendingElementChoice(seat) : std::nullopt;
    FillStop(view, session, seat);
    FillLoan(view, session, seat);
    if (run->phase == rm::Phase::Stop) {
        // "?" stops online (2026-12-09, N3 "vote"): each choice one vote for both; the partner's vote shows in the block.
        const auto* stop = session.controller()->CurrentStop();
        if (!stop || !view.stop.index) return std::nullopt;
        view.phase = Phase::Stop;
        const auto mine = session.StopVoteState().Vote(seat), theirs = pair ? session.StopVoteState().Vote(partner) : std::nullopt;
        const rm::RunState& st = session.controller()->state();
        for (std::size_t i = 0; i < stop->choices.size(); ++i) {
            const auto& c = stop->choices[i];
            const bool affordable = c.cost_naira <= 0 || run->team_supplies >= c.cost_naira;
            std::optional<std::int64_t> share;
            if (!pair && affordable && run->own_wallets && c.cost_naira > 0)
                share = rm::TeamCostShares(st, session.Seats(), c.cost_naira)[static_cast<std::size_t>(seat)];
            std::string detail = StopChoiceDetail(c, run->own_wallets, pair, share);
            // One loan at a time (RunController::StopChoiceOpen): not while one is owed or its men are still to come, as solo's.
            const bool loanOpen = (c.win.loan.Any() || c.lose.loan.Any()) && (st.loan.Any() || st.loan_collectors > 0);
            if (loanOpen) detail = "Not while " + (st.loan.lender.empty() ? std::string("the last") : st.loan.lender + "'s") + " loan is still open";
            // ... nor with one purse for both (a run saved before own wallets): its lines lend to each (online_stops::SharedPurseLoan).
            const bool sharedPurse = online_stops::SharedPurseLoan(c, run->own_wallets);
            if (sharedPurse && !loanOpen) detail = online_stops::kSharedPurseLoanText;
            if (!add(Kind::VoteStop, i, !mine && affordable && !loanOpen && !sharedPurse, c.label, detail)) return std::nullopt;
            auto& row = view.rows[view.count - 1];
            row.price = static_cast<std::uint64_t>(std::max<std::int64_t>(0, c.cost_naira));
            if (c.needs_item > 0 && c.needs_item <= UINT16_MAX) row.gameItem = static_cast<std::uint16_t>(c.needs_item);
            if (stop->id.size() <= kCatalogLimit) row.catalogId = MenuText(stop->id, kCatalogLimit + 1);
        }
        view.status = MenuText(!pair ? (mine ? "Your vote is in. Waiting for the team." : stop->title) : mine ? (theirs ? "Both votes are in." : "Your vote is in. Waiting for your partner.")
                                    : theirs ? "Your partner has voted. Your vote decides it or goes to a draw." : stop->title,
                               kStatusLimit);
    } else if (session.StopGrantsPending(seat)) {
        view.phase = Phase::Waiting;
        view.status = "What the stop gives you is on its way.";
    } else if ((stopPick || cratePick) && run->phase == rm::Phase::RewardSelection && !run->reward_chosen) {
        // The seat's own pick after the stop (its own offer: its perks, guns and build decide it), or from the crate.
        view.phase = Phase::Pick;
        for (std::size_t i = 0; i < run->reward_offers.size(); ++i) {
            const auto& o = run->reward_offers[i];
            if (!add(Kind::PickStop, i, true, o.title, o.detail)) return std::nullopt;
            auto& row = view.rows[view.count - 1];
            if (!o.id.empty() && o.id.size() <= kCatalogLimit) row.catalogId = MenuText(o.id, kCatalogLimit + 1);
            const std::string gun = o.kind == "weapon" ? o.id : o.kind == "refine" ? o.base_id : std::string();
            if (const auto* base = gun.empty() ? nullptr : session.controller()->content().FindWeapon(gun);
                base && base->game_item >= 0x0100 && base->game_item <= 0x01FF) row.gameItem = static_cast<std::uint16_t>(base->game_item);
            if (o.kind == "item" && o.game_item > 0 && o.game_item <= UINT16_MAX) {
                row.gameItem = static_cast<std::uint16_t>(o.game_item);
                row.quantity = static_cast<std::uint16_t>(std::clamp<int>(o.quantity, 1, online_inventory::kMaxCount));
            }
            if (o.kind == "supplies") row.price = static_cast<std::uint64_t>(std::max<std::int64_t>(0, o.amount));
            PutGunTraits(row, o);
        }
        if (!view.count) return std::nullopt;
        view.status = nightmarePick ? "NIGHTMARE BEATEN: pick a perk for this run."
                      : cratePick   ? "Your pick from the chopper's crate."
                                    : "Your own pick from the stop.";
    } else if (stopPick && run->phase == rm::Phase::RewardSelection) {
        view.phase = Phase::Waiting;
        view.status = "Your partner is making their pick.";
    } else if (element) {
        // M11b B5: a gun refined to Epic takes its element before anything else, as offline (MatchElement): the two
        // offered and a random one (the Tricell Lab Bench's three, as solo's, since 2026-12-28). The owner's screen names them
        // from its own content. After a stop: its own pick screen.
        view.phase = hasShop ? Phase::Shop : Phase::Pick;
        std::uint16_t gun = 0;
        std::string name = "your gun";
        if (const auto* base = session.controller()->content().FindWeapon(element->base_id)) {
            name = base->name;
            if (base->game_item >= 0x0100 && base->game_item <= 0x01FF) gun = static_cast<std::uint16_t>(base->game_item);
        }
        for (std::size_t option = 0; option < element->offer.size() && option < kRandomElement; ++option) {
            const auto e = element->offer[option];
            const auto* def = session.controller()->content().FindElement(e, element->evolved);
            if (!add(Kind::ChooseElement, option, true, def ? def->name : std::string(rm::ElementName(e)), def ? def->description : ""))
                return std::nullopt;
            view.rows[view.count - 1].gameItem = gun;
            view.rows[view.count - 1].quantity = ElementCode(static_cast<int>(e), element->evolved);
        }
        if (!add(Kind::ChooseElement, kRandomElement, true, "RANDOM ELEMENT", "Any element, each as likely.")) return std::nullopt;
        view.rows[view.count - 1].gameItem = gun;
        // Its screen names the gun, as solo's (2026-12-20): its weapons.json id on each row.
        if (element->base_id.size() <= kCatalogLimit && wiretext::Allowed(element->base_id))
            for (std::size_t i = 0; i < view.count; ++i) view.rows[i].catalogId = element->base_id;
        view.status = MenuText("Choose the element for " + name + ".", kStatusLimit);
    } else if (hasShop && !run->shop_done) {
        view.phase = Phase::Shop;
        view.freeRestocks = static_cast<std::uint8_t>(std::clamp(run->free_shop_rerolls, 0, 255));
        for (std::size_t i = 0; i < run->shop_offers.size(); ++i) {
            const auto& offer = run->shop_offers[i];
            if ((offer.kind == "reroll" || offer.kind == "heal") && offer.price >= 0) {
                const bool heal = offer.kind == "heal";
                if (!add(heal ? Kind::BuyHeal : Kind::BuyRewardToken, i, !offer.purchased && offer.price <= run->supplies,
                         offer.title, heal ? "Saves the heal until you are alive and injured." :
                         "Draw new reward choices after a future arena.")) return std::nullopt;
                view.rows[view.count - 1].price = static_cast<std::uint64_t>(offer.price);
                view.rows[view.count - 1].purchased = offer.purchased;
                continue;
            }
            if ((offer.kind == "upgrade" || offer.kind == "refine" || offer.kind == "skill") && offer.price >= 0) {
                // M11b B5: the gun's upgrade or refine, done in the host's session (the gun's item for its picture).
                std::uint16_t gun = 0;
                for (const auto& w : run->weapons) {
                    if (w.instance_id != offer.id) continue;
                    if (const auto* base = session.controller()->content().FindWeapon(w.base_id);
                        base && base->game_item >= 0x0100 && base->game_item <= 0x01FF) gun = static_cast<std::uint16_t>(base->game_item);
                }
                if (!add(Kind::Upgrade, i, !offer.purchased && offer.price <= run->supplies, offer.title, offer.detail)) return std::nullopt;
                view.rows[view.count - 1].price = static_cast<std::uint64_t>(offer.price);
                view.rows[view.count - 1].purchased = offer.purchased;
                view.rows[view.count - 1].gameItem = offer.kind == "skill" ? 0 : gun;
                // The character skill's (2026-12-10), with its own icon since 2026-12-20 (the offer's id is it).
                if (offer.kind == "skill") {
                    const std::string withIcon = std::string(kSkillIconPrefix) + offer.id;
                    view.rows[view.count - 1].catalogId =
                        !offer.id.empty() && withIcon.size() <= kCatalogLimit && wiretext::Allowed(withIcon) ? withIcon : std::string(kSkillUpgradeId);
                }
                PutGunTraits(view.rows[view.count - 1], offer);
                continue;
            }
            if (offer.kind == "weapon" && offer.price >= 0) {
                // M11b B5: a gun for sale (its picture from its item; the core never offers one the seat holds).
                const auto* base = session.controller()->content().FindWeapon(offer.id);
                if (!base || base->game_item < 0x0100 || base->game_item > 0x01FF || online_run::ShopConsumable(base->game_item)) continue;
                if (!add(Kind::Purchase, i, !offer.purchased && !offer.restricted && offer.price <= run->supplies, offer.title,
                         offer.restricted ? std::string_view("Your build cannot use this weapon.") : std::string_view(offer.detail)))
                    return std::nullopt;
                auto& row = view.rows[view.count - 1];
                if (offer.id.size() <= kCatalogLimit) row.catalogId = offer.id;
                row.price = static_cast<std::uint64_t>(offer.price);
                row.gameItem = static_cast<std::uint16_t>(base->game_item);
                row.quantity = 1;
                row.purchased = offer.purchased;
                PutGunTraits(row, offer);
                continue;
            }
            if (offer.kind != "item" || offer.price < 0 || offer.game_item <= 0 || offer.game_item > UINT16_MAX ||
                offer.quantity <= 0 || offer.quantity > online_inventory::kMaxCount) continue;
            const bool supported = online_run::ShopConsumable(offer.game_item);
            const auto* equipment = session.controller()->content().loadouts().FindEquipment(offer.id);
            if (!equipment) continue;
            if (!add(Kind::Purchase, i, !offer.purchased && !offer.restricted && supported && offer.price <= run->supplies,
                     equipment->name, supported ? offer.detail : "Unavailable for online purchase.")) return std::nullopt;
            auto& row = view.rows[view.count - 1];
            // Custom catalog IDs can exceed the wire limit. The native item ID
            // still identifies their art without truncating into a different ID.
            if (offer.id.size() <= kCatalogLimit) row.catalogId = offer.id;
            row.price = static_cast<std::uint64_t>(offer.price);
            row.gameItem = static_cast<std::uint16_t>(offer.game_item);
            row.quantity = static_cast<std::uint16_t>(offer.quantity);
            row.purchased = offer.purchased;
            row.rarity = RarityCode(offer.rarity);
        }
        if (run->restock_price >= 0) {
            if (!add(Kind::Reroll, 0, run->restock_price <= run->supplies, "NEW STOCK",
                     "Replace your current offers.")) return std::nullopt;
            view.rows[view.count - 1].price = static_cast<std::uint64_t>(run->restock_price);
        }
        if (view.ownWallets && view.count + 1u < view.rows.size()) {  // (LEAVE SHOP always has its row)
            if (!add(Kind::Give, 0, run->supplies >= online_run::kGiveNaira, pair ? "GIVE YOUR PARTNER" : "GIVE TO TEAMMATE", "Your Naira to theirs.")) return std::nullopt;
            view.rows[view.count - 1].price = static_cast<std::uint64_t>(online_run::kGiveNaira);
        }
        if (!add(Kind::LeaveShop, 0, true, "LEAVE SHOP", "Ready to vote for the next route.")) return std::nullopt;
    } else if (run->phase == rm::Phase::RouteSelection && session.ResolvedRouteVote()) {
        view.phase = Phase::Chosen;
        view.status = MenuText((run->arena_name.empty() ? "Next arena" : run->arena_name) +
                               " / " + run->route_name, kStatusLimit);
        // How the vote went, as couch co-op says it (2026-11-30, the user: "map vote online is not a vote, host always has
        // last word"): the same pick goes; two picks, one drawn at random.
        const auto mine = session.RouteVoteForSeat(seat), theirs = pair ? session.RouteVoteForSeat(partner) : std::nullopt;
        const int chosen = *session.ResolvedRouteVote();
        const auto title = [&](int i) {
            return i >= 0 && static_cast<std::size_t>(i) < run->route_offers.size() ? run->route_offers[static_cast<std::size_t>(i)].title
                                                                                   : std::string("the next arena");
        };
        view.partnerVote = theirs ? *theirs : -1;
        // Each seat's voted map, for the loading card's draw (both players' screens play it).
        const auto& routeChoices = session.controller()->RouteChoices();
        for (int s = 0; pair && s < 2; ++s) {
            const auto vote = session.RouteVoteForSeat(s);
            if (vote && static_cast<std::size_t>(*vote) < routeChoices.size() && online_maps::Supported(routeChoices[*vote].map_key))
                view.voteStages[static_cast<std::size_t>(s)] = routeChoices[*vote].map_key;
        }
        if (!pair && mine) {
            int votes = 0;
            for (int i = 0; i < session.Seats(); ++i) votes += session.RouteVoteForSeat(i) == chosen;
            view.status = MenuText(title(chosen) + " won with " + std::to_string(votes) + " of " + std::to_string(session.Seats()) + " votes.", kStatusLimit);
        } else if (mine && theirs && *mine == *theirs) view.status = MenuText("You both voted for " + title(chosen) + ".", kStatusLimit);
        else if (mine && theirs)
            view.status = MenuText("Split vote, drawn at random: " + std::string(chosen == *mine ? "your pick, " : "your partner's pick, ") +
                                   title(chosen) + ".", kStatusLimit);
        // A stop's fight (2026-12-20): the stop's own arena comes next, for both, with no vote of its own.
        if (const auto& last = session.LastStop(); last && !last->fight.empty() && !mine && !theirs) {
            const auto* stop = session.controller()->Stops().Find(last->id);
            view.status = MenuText((stop ? stop->title : std::string("The fight")) + ": " +
                                   (run->arena_name.empty() ? std::string("the next arena") : run->arena_name), kStatusLimit);
        }
        const int destination = session.controller()->PlannedMapKey();
        if (online_maps::Supported(destination) && (!loadedStage || online_maps::Supported(*loadedStage))) {
            view.destination = destination;
            // What the next arena brings beside its map's own enemies (2026-12-23, desk new-enemies-online): both PCs load it.
            view.extras = online_new_enemies::Planned(session.controller()->content(), *session.controller());
            // A Nightmare's traits, for what the guest's PC loads with the stage (NIGHTMARE online, 2026-12-23).
            view.destinationTraits = online_nightmare::TraitMask(session.controller()->PlannedNightmareTraits());
        } else if (loadedStage && destination != *loadedStage) {
            view.phase = Phase::Unavailable;
            view.partnerVote = -1;
            view.voteStages = {-1, -1};
            view.status = MenuText("Travel to " + run->arena_name + " is unavailable in this online session.", kStatusLimit);
        }
    } else if ((run->phase == rm::Phase::RouteSelection || (hasShop && run->shop_done && !run->route_offers.empty())) &&
               !session.RouteVoteForSeat(seat)) {
        view.phase = Phase::Route;
        if (pair) view.partnerVote = session.RouteVoteForSeat(partner).value_or(-1);
        const auto& choices = session.controller()->RouteChoices();
        bool playable = false;
        for (std::size_t i = 0; i < run->route_offers.size(); ++i) {
            const auto& offer = run->route_offers[i];
            const auto* route = session.controller()->content().FindRoute(offer.id);
            const std::string title = offer.title + (route && offer.title != route->name ? " / " + route->name : "");
            // A boss arena goes when the session fights that boss online (2026-12-09, real bosses online: HostSession::SetBosses).
            const bool enabled = !loadedStage || (online_maps::Supported(*loadedStage) && i < choices.size() &&
                online_maps::Supported(choices[i].map_key) && (!offer.boss || session.PlaysBoss(choices[i].map_key)));
            // A boss arena in a run with Nightmares: what it pays, as solo's poster says it (NIGHTMARE online, 2026-12-23).
            const std::string detail = offer.boss && session.controller()->state().nightmares && !offer.pays.empty() ? online_nightmare::ShortPays(offer.pays)
                                                                                                   : offer.detail;
            if (!add(Kind::VoteRoute, i, enabled, title, enabled ? detail : "Outside the online test map pool."))
                return std::nullopt;
            // A "?" stop's node (2026-12-09): both machines' maps show it.
            if (i < choices.size() && choices[i].node >= 0) {
                const auto& st = session.controller()->state();
                const auto layer = static_cast<std::size_t>(st.map_layer + 1);
                if (layer < st.run_map.layers.size() && static_cast<std::size_t>(choices[i].node) < st.run_map.layers[layer].size() &&
                    st.run_map.layers[layer][static_cast<std::size_t>(choices[i].node)].stop)
                    view.rows[view.count - 1].catalogId = kStopRouteId;
            }
            // A map at night or in fog (rm/map_looks.h): its tag on both machines' maps.
            if (!offer.look.empty() && view.rows[view.count - 1].catalogId.empty())
                view.rows[view.count - 1].catalogId = std::string(kLookRoutePrefix) + MenuText(offer.look, kLookNameLimit + 1);
            playable |= enabled;
        }
        if (!view.count) return std::nullopt;
        if (!playable) {
            view.count = 0;
            view.rows = {};
            const bool bossOnly = std::all_of(run->route_offers.begin(), run->route_offers.end(),
                                              [](const auto& offer) { return offer.boss; });
            view.phase = hasShop ? Phase::Waiting : (bossOnly ? Phase::BossLimit : Phase::Unavailable);
            if (view.phase != Phase::Waiting) view.partnerVote = -1;
            if (hasShop) view.status = "Your partner is finishing the shop.";
            else if (bossOnly) view.status = "You reached the boss route. Online boss arenas are still in development.";
            else view.status = "The next arena is outside the online map pool.";
        }
        // The whole run map as solo's vote draws it (2026-12-21, the "Online: the same run as solo" workshop's V; format 13):
        // each PC names it from its own content (online_screens::InputsOf).
        if (view.phase == Phase::Route) {
            const auto* host = session.controller();
            view.map = online_screens::MapOf(host->content(), run->run_map, host->state().results, choices, host->RunAscension(),
                                             view.count);
            // B: back to this player's own shop until its vote is in (2026-12-22, the user: "you should be able to go back from the
            // map to the shop in case you missclicked"), as solo's (RunController::CanReturnToShop): the last row, after the
            // routes and the map made from them, so no screen draws it as a route.
            if (run->can_return_to_shop && !add(Kind::ReturnToShop, 0, true, "BACK TO SHOP", "Your shop as you left it.")) return std::nullopt;
        }
    } else if (hasShop || run->phase == rm::Phase::RouteSelection) {
        view.phase = Phase::Waiting;
        view.status = hasShop ? (pair ? "The other player is choosing a reward or shopping." : "Teammates are choosing rewards or shopping.")
                                  : "Your route vote is in.";
        if (const auto vote = session.RouteVoteForSeat(seat); vote && static_cast<std::size_t>(*vote) < run->route_offers.size())
            view.status = MenuText("Voted for " + run->route_offers[*vote].title + (pair ? ". Waiting for your partner." : ". Waiting for the team."), kStatusLimit);
    } else if (run->phase == rm::Phase::RunComplete) {
        view.phase = Phase::Finished;
        view.status = "Run complete.";
        // The run's summary for solo's run end on both PCs (2026-12-21).
        view.runEnd = online_screens::EndOf(session.controller()->content(), session.controller()->state(), run->run_map, run->endless, seat ? seat : 1);
        online_screens::AddSeats(view.runEnd, session, seat ? seat : 1);  // each player's shopping and curses (L)
    } else return std::nullopt;
    // B back to the shop from the wait for the partner's shop too (2026-12-22): a player who left first waits here while the
    // routes wait for both (a cursed route's curse is drawn once both left) or are outside the online pool.
    if (view.phase == Phase::Waiting && run->can_return_to_shop && !session.RouteVoteForSeat(seat) &&
        !add(Kind::ReturnToShop, 0, true, "BACK TO SHOP", "Your shop as you left it.")) return std::nullopt;
    // What this player got from the stop that no screen shows (2026-12-09): its perks and curses, on the screens after it.
    if (view.stop.chosen && view.status.empty() && session.LastStop()) {
        std::string gained;
        for (const auto& name : session.LastStop()->gained[static_cast<std::size_t>(seat)]) gained += (gained.empty() ? "" : ", ") + name;
        if (!gained.empty()) view.status = MenuText("From the stop: " + gained + ".", kStatusLimit);
    }
    // The player's own storage, for its ORGANIZE (2026-12-21, K1 "own").
    if (view.phase == Phase::Shop) {
        for (const auto& k : session.Kept(seat)) {
            if (view.ownCount >= kOwnSlots) break;
            view.own[view.ownCount++] = {k.id, static_cast<std::uint16_t>(k.item), static_cast<std::uint16_t>(k.count), k.levels0, k.levels1,
                                         static_cast<std::uint8_t>(k.steps)};
        }
    }
    if (view.phase != Phase::Shop) {
        view.busy = 0;
        view.balances = {};
    }
    if (view.players > 2 && view.phase == Phase::Stop) {
        const auto& ballots = session.StopRouteVotes();
        if (std::any_of(ballots.begin(),ballots.end(),[](int vote){return vote>=0;}))
            view.status = MenuText("ROUTE " + VoteLine(ballots,session.Seats())+"  "+view.status,kStatusLimit);
    }
    if (view.phase != Phase::Route && view.phase != Phase::Waiting && view.phase != Phase::Chosen) view.routeVotes = {};
    wire::FitScreens(view);  // a map or run's end that does not fit stays out (the road, RUN COMPLETE)
    wire::FitTraits(view);  // what does not fit stays text (a row's own detail)
    return view;
}

inline bool SameShopStock(const View& a, const View& b) {
    if (a.players != b.players || a.recipient != b.recipient || a.phase != Phase::Shop || b.phase != Phase::Shop || a.count != b.count || a.count > a.rows.size()) return false;
    for (std::size_t i = 0; i < a.count; ++i) {
        const auto& x = a.rows[i];
        const auto& y = b.rows[i];
        if (x.kind != y.kind || x.choice != y.choice || x.catalogId != y.catalogId || x.title != y.title ||
            x.gameItem != y.gameItem || x.price != y.price || x.quantity != y.quantity) return false;
    }
    return true;
}

// Only seat markers may change under an in-flight vote. A different destination, disabled
// option, phase or owner still requires a new request.
inline bool SameRouteChoices(const View& a, const View& b) {
    return a.players > 2 && a.players == b.players && a.recipient == b.recipient &&
           a.phase == Phase::Route && b.phase == Phase::Route && a.count == b.count &&
           a.rows == b.rows && a.map == b.map;
}

inline bool AllowsAction(const View& view, const Action& action, std::uint32_t sameStockSince = 0) {
    if (view.epoch != action.epoch || action.request <= view.acknowledged || view.count > view.rows.size()) return false;
    const bool ballot = view.players > 2 && view.phase == Phase::Route && action.kind == Kind::VoteRoute;
    if (view.revision != action.viewRevision && ((!ballot && view.phase != Phase::Shop) || !sameStockSince ||
        action.viewRevision < sameStockSince || action.viewRevision > view.revision)) return false;
    return std::any_of(view.rows.begin(), view.rows.begin() + view.count, [&](const Row& row) {
        return row.enabled && row.kind == action.kind &&
               (row.kind == Kind::Give ? view.GiveTo(action.choice) : row.choice == action.choice);
    });
}

// A sale (M11b B5): no row offers it; the seller's own shop view must still be the one it saw (its epoch, a newer request),
// in the shop, and the cell it names must hold an item.
inline bool AllowsSell(const View& view, const Action& action) {
    return action.kind == Kind::Sell && view.epoch == action.epoch && action.request > view.acknowledged &&
           view.phase == Phase::Shop && action.choice < online_inventory::kCells && action.buyerGrid[action.choice].item != 0;
}

// The team box (M11b B5): the owner's own shop view, a request it has not answered, and a cell holding something the box
// takes (Store) or an entry the view lists (Take; the partner may have taken it since, which the session tells).
inline bool AllowsStore(const View& view, const Action& action) {
    return action.kind == Kind::Store && view.epoch == action.epoch && action.request > view.acknowledged &&
           view.phase == Phase::Shop && action.choice < online_inventory::kCells && action.buyerGrid[action.choice].count != 0 &&
           online_inventory::ShopConsumable(action.buyerGrid[action.choice].item);
}
inline bool AllowsTake(const View& view, const Action& action) {
    return action.kind == Kind::Take && view.epoch == action.epoch && action.request > view.acknowledged &&
           view.phase == Phase::Shop && action.choice != 0;
}

// The player's own storage (K1 "own"): a cell with what it keeps (Keep), an entry by its id (SellKept).
inline bool AllowsKeep(const View& view, const Action& action) {
    if (action.kind != Kind::Keep || view.epoch != action.epoch || action.request <= view.acknowledged || view.phase != Phase::Shop ||
        action.choice >= online_inventory::kCells) return false;
    const auto& cell = action.buyerGrid[action.choice];
    return GunItem(cell.item) || (cell.count != 0 && online_inventory::ShopConsumable(cell.item));
}
inline bool AllowsSellKept(const View& view, const Action& action) {
    return action.kind == Kind::SellKept && view.epoch == action.epoch && action.request > view.acknowledged &&
           view.phase == Phase::Shop && action.choice != 0;
}

// An element row's choice is the host's command's (the random one the same on both).
static_assert(std::size_t{kRandomElement} == online_run::kRandomElementChoice, "ChooseElement's random choice is one number on the wire and in the run");

inline online_run::CommandKind CommandFor(Kind kind) {
    switch (kind) {
        case Kind::Purchase: return online_run::CommandKind::Purchase;
        case Kind::BuyRewardToken: return online_run::CommandKind::Purchase;
        case Kind::BuyHeal: return online_run::CommandKind::Purchase;
        case Kind::Upgrade: return online_run::CommandKind::Purchase;
        case Kind::ChooseElement: return online_run::CommandKind::ChooseElement;
        case Kind::Reroll: return online_run::CommandKind::RerollShop;
        case Kind::LeaveShop: return online_run::CommandKind::LeaveShop;
        case Kind::VoteRoute: return online_run::CommandKind::VoteRoute;
        case Kind::VoteStop: return online_run::CommandKind::VoteStop;
        case Kind::PickStop: return online_run::CommandKind::PickStop;
        case Kind::Give: return online_run::CommandKind::GiveNaira;
        case Kind::ReturnToShop: return online_run::CommandKind::ReturnToShop;
        case Kind::ReadyForMap: break; // handled by the native map handoff
        case Kind::Sell:
        case Kind::Store:
        case Kind::Take:
        case Kind::Keep:
        case Kind::SellKept: break;  // ORGANIZE's, handled by the intermission itself
    }
    return online_run::CommandKind::Purchase;
}

// What a Take from the team box may make again in a grid that no longer holds it (2026-12-10, the 9 Dec tester logs: in
// lobby 243750444682252 the guest stored its only Flash Rounds, 020F x6, and its nine Takes of them were refused as "There is
// no room for it in your inventory." with two cells free). The box takes any ammo, healing item or grenade
// (online_inventory::ShopConsumable), but the grid's item rule knew only what the grid held and loadouts.json's equipment,
// so the launcher's other rounds and the herbs, which loadouts.json prices in its values, could go in and never come out.
// Every consumable the run's content names, in its equipment or its values, comes back out.
inline bool TeamBoxGivesBack(const rm::LoadoutConfig& loadouts, std::uint16_t id) {
    if (!online_inventory::ShopConsumable(id)) return false;
    for (const auto& item : loadouts.equipment)
        if (item.game_item == static_cast<std::int64_t>(id)) return true;
    for (const auto& value : loadouts.values)
        if (value.game_item == static_cast<std::int64_t>(id)) return true;
    return false;
}

}  // namespace rmre5::online_intermission
