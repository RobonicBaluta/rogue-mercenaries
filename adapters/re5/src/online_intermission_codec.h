#pragma once

// View format 19 (2026-12-23, NIGHTMARE online, desk nightmare-online): each run map node's Nightmare traits (online_screens::
// MapNode::traits, a byte more a node) and the destination's (View::destinationTraits, the byte before the next arena's extras).
// View format 16 (2026-12-21, the "Online: the same run as solo" workshop's K1 "own"): the player's own storage after the run's
// end, sixteen guns' steps and tiers (a tier's top bit: the gun lies in the storage), the Keep and SellKept actions, a Purchase
// without a grid for the storage. Format 15: each player's own Naira.
// View format 14 (2026-12-21, the workshop's L, desk online-runs-on-the-boards-with-bounty): the run's end carries each
// player's shopping and curses and the team's purse (online_screens::RunEnd), for each PC's run's end's feats.
// View format 13 (2026-12-21, the "Online: the same run as solo" workshop's V, desk online-screens-as-solo-s-stage-clear-run):
// after the rows' traits, the whole run map (online_screens::RunMap, the vote's) and the run's summary (RunEnd, its end's).
// View format 12 (2026-12-20, the "Online: the same run as solo" workshop, desk next-online-work: eight packets; twenty rows
// in place of thirteen; each row's tier and its gun's traits (online_gun_traits.h), the shop's free restocks and the seat's
// guns' tiers after the "?" stop's block).
// View format 11 (2026-12-09: a "?" stop's block after the voted maps, the Stop and Pick phases and the VoteStop and PickStop
// actions; the Online: What's Next workshop, q-stops "next", N3 "vote").
// View format 10 (2026-12-06: the maps as online_maps::WireCode, so a campaign area fits a byte; format 9 the key itself).
// View format 9 (2026-11-30: each seat's voted map after the partner's vote, for the loading card's draw; format 8 the
// partner's vote without them; format 7 neither; format 6 without the team box; format 4, three
// packets and ten rows, before). The original-size packets carry a complete seat-specific catalog. Each purchase carries
// the owner's inventory in the original single action packet.
#include "wire_text.h"
#include "online_intermission_messages.h"
#include "online_inventory_codec.h"
#include "online_maps.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <optional>
#include <utility>

namespace rmre5::online_intermission::wire {
using online_inventory::Binding;
using online_inventory::Read16;
using online_inventory::Read32;
using online_inventory::Read64;
using online_inventory::Write32;
using online_inventory::Write16;
using online_inventory::Write64;
constexpr std::size_t kHeader = 48, kChunk = 528, kPacketSize = kHeader + kChunk;
constexpr std::size_t kViewChunks = 8;  // 4 until format 12
constexpr std::size_t kBodySize = kChunk * kViewChunks;
constexpr std::size_t kRowsOffset = 16 + 1 + kStatusLimit + 1 + kOwnerLimit;
constexpr std::size_t kRowSize = 143;
constexpr std::size_t kHealOffset = kRowsOffset + kMaxRows * kRowSize;
constexpr std::size_t kGunStepsOffset = kHealOffset + sizeof(double);  // count, then (gun, steps) pairs
constexpr std::size_t kBoxOffset = kGunStepsOffset + 1 + kMaxGunSteps * 2;  // count, then (id, item, count) entries
constexpr std::size_t kBoxEntrySize = 5;
constexpr std::size_t kPartnerVoteOffset = kBoxOffset + 1 + kPairBoxSlots * kBoxEntrySize;  // the partner's vote plus one (0: none)
constexpr std::size_t kVoteStagesOffset = kPartnerVoteOffset + 1;  // P1's and P2's voted maps plus one (0: none)
constexpr std::size_t kStopOffset = kVoteStagesOffset + 2;  // the "?" stop's block (StopBlock)
constexpr std::size_t kStopSize = 13;
constexpr std::size_t kRarityOffset = kStopOffset + kStopSize;  // each row's tier plus one (Row::rarity)
constexpr std::size_t kFreeRestocksOffset = kRarityOffset + kMaxRows;
constexpr std::size_t kGunTiersOffset = kFreeRestocksOffset + 1;  // count, then (gun, rarity) pairs
constexpr std::size_t kSalePercentOffset = kGunTiersOffset + 1 + kMaxGunTiers * 2;
constexpr std::size_t kWalletsOffset = kSalePercentOffset + 1;  // own wallets, gifts, the partner's Naira
constexpr std::size_t kTraitsOffset = kWalletsOffset + 10;
// The rows' traits, in row order: each row's mask (1 its gun, 2 its refined gun), then those guns (online_traits::Put); then
// the run map (online_screens::PutMap: one zero byte without one), the run's end (PutEnd: one zero byte without one) and the own
// storage (its count, then its entries: kOwnItemSize a consumable, kOwnGunSize a gun); zero after them up to the destination byte.
// The next arena's extras (format 18): a flag, then online_new_enemies::Extras, just before the destination byte; before them
// the destination's Nightmare traits (format 19, View::destinationTraits); before that a stop's loan (format 20, LoanBlock: the
// stop, the choice, the arenas, the collectors, the flags, what is owed in 4 bytes, a zero byte).
constexpr std::size_t kExtrasSize = 1 + online_new_enemies::kBytes;
constexpr std::size_t kExtrasOffset = kBodySize - 1 - kExtrasSize;
constexpr std::size_t kNightmareOffset = kExtrasOffset - 1;
constexpr std::size_t kLoanSize = 10;
constexpr std::size_t kLoanOffset = kNightmareOffset - kLoanSize;
constexpr std::size_t kTraitsRoom = kLoanOffset - kTraitsOffset;
// Only a group reserves a trailer before the loan. The pair layout and the eight native chunks are unchanged.
constexpr std::uint8_t kGroupFormat = 22;
constexpr std::size_t kGroupSize = 4 + 4 * 9 + 1;
constexpr std::size_t kGroupOffset = kLoanOffset - kGroupSize - (kBoxSlots - kPairBoxSlots) * kBoxEntrySize;
inline std::size_t TraitsEnd(const View& v) { return v.players > 2 ? kGroupOffset : kLoanOffset; }
inline std::size_t BoxOffset(std::size_t i) {
    return i < kPairBoxSlots ? kBoxOffset + 1 + i * kBoxEntrySize : kGroupOffset + kGroupSize + (i - kPairBoxSlots) * kBoxEntrySize;
}
constexpr std::uint8_t kTraitGun = 1, kTraitRefined = 2;
constexpr std::size_t kOwnItemSize = 5, kOwnGunSize = 14;
constexpr std::uint8_t kKeptGun = 0x80;  // GunTier::kept, in its rarity's byte
constexpr std::uint8_t kViewFormat = 20;  // 19 until a stop's loan (LoanBlock, 2026-12-28), 18 until the destination's Nightmare traits (2026-12-23), 17 until the next arena's extras (2026-12-23), 16 until the run map's way back to the shop (Kind::ReturnToShop, 2026-12-22)
static_assert(kTraitsOffset + 512 + 1 + kOwnGuns * kOwnGunSize + (kOwnSlots - kOwnGuns) * kOwnItemSize <= kGroupOffset,
              "room for the rows' traits and a full storage before the loan, the destination's Nightmare byte, the extras and the destination byte");
static_assert(10 + online_inventory::kPacketSize <= kChunk);
using Packet = std::array<std::uint8_t, kPacketSize>;
using Body = std::array<std::uint8_t, kBodySize>;
using ViewPackets = std::array<Packet, kViewChunks>;
enum class Type : std::uint8_t { View = 1, Action = 2 };

inline bool Printable(const std::string& s, std::size_t max) { return s.size() <= max && wiretext::Allowed(s); }
inline bool ValidKind(Kind k) {
    return k == Kind::Purchase || k == Kind::Reroll || k == Kind::LeaveShop || k == Kind::VoteRoute || k == Kind::ReadyForMap ||
           k == Kind::BuyRewardToken || k == Kind::BuyHeal || k == Kind::Upgrade || k == Kind::ChooseElement || k == Kind::Sell ||
           k == Kind::Store || k == Kind::Take || k == Kind::VoteStop || k == Kind::PickStop || k == Kind::Give || k == Kind::Keep ||
           k == Kind::SellKept || k == Kind::ReturnToShop;
}
// A route row's look (kLookRoutePrefix and a name of the run map's tag).
inline bool ValidLookRoute(const std::string& catalogId) {
    const auto look = LookOfRoute(catalogId);
    return !look.empty() && look.size() <= kLookNameLimit && Printable(catalogId, kCatalogLimit);
}
// The actions ORGANIZE sends: no view row offers them.
constexpr bool OrganizerKind(Kind k) {
    return k == Kind::Sell || k == Kind::Store || k == Kind::Take || k == Kind::Keep || k == Kind::SellKept;
}
// The team box: its entries in order, each a consumable with a count and an id of its own; nothing after them.
inline bool ValidBox(const View& v) {
    if (v.boxCount > (v.players > 2 ? kBoxSlots : kPairBoxSlots)) return false;
    for (std::size_t i = 0; i < kBoxSlots; ++i) {
        const auto& e = v.box[i];
        if (i >= v.boxCount) {
            if (!(e == BoxEntry{})) return false;
            continue;
        }
        if (!e.id || !online_inventory::ShopConsumable(e.item) || !e.count || e.count > online_inventory::kMaxCount) return false;
        for (std::size_t j = 0; j < i; ++j)
            if (v.box[j].id == e.id) return false;
    }
    return true;
}
// The own storage: in the shop alone, one entry a kind, each id its own (the team box's too); a consumable has a count and no
// levels, a gun may be empty; at most kOwnGuns guns; nothing after them.
inline bool ValidOwn(const View& v) {
    if (v.ownCount > kOwnSlots || (v.ownCount && v.phase != Phase::Shop)) return false;
    std::size_t guns = 0;
    for (std::size_t i = 0; i < kOwnSlots; ++i) {
        const auto& e = v.own[i];
        if (i >= v.ownCount) {
            if (!(e == OwnEntry{})) return false;
            continue;
        }
        const bool gun = GunItem(e.item);
        guns += gun;
        if (!e.id || e.count > online_inventory::kMaxCount || e.steps > 60 ||
            (!gun && (!online_inventory::ShopConsumable(e.item) || !e.count || e.levels0 || e.levels1 || e.steps))) return false;
        for (std::size_t j = 0; j < i; ++j)
            if (v.own[j].id == e.id || v.own[j].item == e.item) return false;
        for (std::size_t j = 0; j < v.boxCount && j < kBoxSlots; ++j)
            if (v.box[j].id == e.id) return false;
    }
    return guns <= kOwnGuns;
}
inline std::size_t OwnBytes(const View& v) {
    std::size_t n = 1;
    for (std::size_t i = 0; i < v.ownCount && i < kOwnSlots; ++i) n += GunItem(v.own[i].item) ? kOwnGunSize : kOwnItemSize;
    return n;
}
constexpr int kElementKinds = 5;  // rm::Element's (kAllElements)
inline bool ValidPhase(Phase p) {
    return p == Phase::Shop || p == Phase::Route || p == Phase::Waiting || p == Phase::Chosen || p == Phase::Stop || p == Phase::Pick ||
           EndsSession(p);
}
// The "?" stop's block: nothing without a stop; votes and the choice among the rows a stop has; what this seat's machine does
// only once the stop is settled; a stop's screen always names its stop.
inline bool ValidStop(const View& v) {
    const auto& s = v.stop;
    if (!s.index) return s == StopBlock{} && v.phase != Phase::Stop;
    if (s.votes[0] > kMaxRows || s.votes[1] > kMaxRows || s.chosen > kMaxRows || (s.flags & ~(kStopDrawn | kStopWon)) ||
        s.heal > 100 || s.hurt > 100 || s.ammo > kStopAmmoInHand) return false;
    if (!s.chosen && (s.flags || s.serial || s.heal || s.hurt || s.ammo || s.takeItem)) return false;
    std::array<int, kMaxRows + 1> counts{};
    for (std::size_t i = 0; i < s.votes.size(); ++i) {
        const auto vote = s.votes[i];
        if (vote > kMaxRows || (i >= v.players && vote) || (s.chosen && i < v.players && !vote)) return false;
        if (vote) ++counts[vote];
    }
    if (s.chosen) {
        const int most = *std::max_element(counts.begin(), counts.end());
        const bool drawn = std::count(counts.begin(), counts.end(), most) > 1;
        if (!s.serial || counts[s.chosen] != most || drawn != ((s.flags & kStopDrawn) != 0)) return false;
    }
    return v.phase != Phase::Stop || !s.chosen;
}
// The bytes the rows' traits take (a mask for each row, then its guns).
inline std::size_t TraitsBytes(const View& v) {
    std::size_t n = 0;
    for (std::size_t i = 0; i < v.count && i < kMaxRows; ++i) n += 1 + online_traits::Size(v.rows[i].gun) + online_traits::Size(v.rows[i].refined);
    return n;
}
// The bytes after the rows' traits: the run map's and the run's end's (format 13; the run end's seats since 14), the storage's.
inline std::size_t ScreensBytes(const View& v) { return online_screens::MapBytes(v.map) + online_screens::EndBytes(v.runEnd) + OwnBytes(v); }
// Drops traits from the last rows that have them until they fit (those rows keep their text): the host's view always sends.
inline void FitTraits(View& v) {
    for (std::size_t i = std::min<std::size_t>(v.count, kMaxRows); i-- > 0 && TraitsBytes(v) + ScreensBytes(v) > TraitsEnd(v) - kTraitsOffset;) {
        v.rows[i].gun = {};
        v.rows[i].refined = {};
    }
}
// The run map, then the run's end, left out when they do not fit beside the rows' traits (the vote keeps the road alone, the
// end its RUN COMPLETE): the host's view always sends. Whether one was left out.
inline bool FitScreens(View& v) {
    bool dropped = false;
    if (TraitsBytes(v) + ScreensBytes(v) > TraitsEnd(v) - kTraitsOffset && !v.map.layers.empty()) { v.map = {}; dropped = true; }
    if (TraitsBytes(v) + ScreensBytes(v) > TraitsEnd(v) - kTraitsOffset && v.runEnd.known) { v.runEnd = {}; dropped = true; }
    return dropped;
}
// A row's tier and traits: a gun's on a gun for sale, a refine (or an upgrade's gun), a stop's pick; a refined gun on a refine
// or a stop's pick.
inline bool ValidTraits(const Row& row) {
    if (row.rarity > rm::kRarityCount || !online_traits::Valid(row.gun) || !online_traits::Valid(row.refined)) return false;
    if (row.gun.known && row.kind != Kind::Purchase && row.kind != Kind::Upgrade && row.kind != Kind::PickStop) return false;
    return !row.refined.known || row.kind == Kind::Upgrade || row.kind == Kind::PickStop;
}
inline bool ValidGunTiers(const View& v) {
    if (v.gunTierCount > kMaxGunTiers) return false;
    for (std::size_t i = 0; i < kMaxGunTiers; ++i) {
        const auto& t = v.gunTiers[i];
        if (i >= v.gunTierCount ? !(t == GunTier{}) : (!t.gun || t.rarity >= rm::kRarityCount)) return false;
        for (std::size_t j = 0; j < i && i < v.gunTierCount; ++j)
            if (v.gunTiers[j].gun == t.gun) return false;
    }
    return true;
}
// A stop's loan: none at all, or a stop and its choice, arenas and collectors a run can have, only the flags there are, each
// player's share only with own wallets.
inline bool ValidLoan(const View& v) {
    const LoanBlock& l = v.loan;
    if (!l.Any()) return l == LoanBlock{};
    return l.choice != 0 && l.choice <= kMaxRows && l.arenas <= kMostLoanArenas && l.collectors <= kMostLoanArenas &&
           (l.flags & ~kLoanFlags) == 0 && (!(l.flags & kLoanEach) || v.ownWallets) && (!(l.flags & kLoanPaid) || l.due == 0);
}
inline bool ValidView(const View& v) {
    if (v.players < 2 || v.players > 4 || v.recipient >= v.players || (v.players == 2 && v.recipient)) return false;
    if (v.busy >= (1u << v.players) || (v.players == 2 && v.busy)) return false;
    for (std::size_t i = 0; i < v.balances.size(); ++i) {
        if ((i >= v.players || v.players == 2) && (v.balances[i] || v.routeVotes[i])) return false;
        if ((!v.ownWallets && v.balances[i]) || v.balances[i] > INT64_MAX || v.routeVotes[i] > kMaxRows) return false;
    }
    if (v.gunStepCount > kMaxGunSteps || !ValidBox(v) || !ValidOwn(v) || !ValidStop(v) || !ValidGunTiers(v) || !ValidLoan(v)) return false;
    // The run map on the vote alone, its choices among the rows; the run's summary at the run's end alone.
    if (!online_screens::ValidMap(v.map, v.count) || (!v.map.layers.empty() && v.phase != Phase::Route)) return false;
    if (!online_screens::ValidEnd(v.runEnd) || (v.runEnd.known && v.phase != Phase::Finished)) return false;
    if (v.freeRestocks && v.phase != Phase::Shop) return false;
    if (v.salePercent && (v.salePercent < 50 || v.salePercent > 100)) return false;
    if (!v.ownWallets && (v.gifts || v.partnerSupplies)) return false;
    for (std::size_t i = 0; i < kMaxGunSteps; ++i) {
        const auto& step = v.gunSteps[i];
        if (i >= v.gunStepCount ? !(step == GunStep{}) : (!step.gun || !step.steps || step.steps > 60)) return false;
    }
    if (!std::isfinite(v.healFraction) || std::signbit(v.healFraction) || v.healFraction > 1 ||
        (v.healFraction > 0 && v.receipt != Receipt::Accepted)) return false;
    if (v.destination != -1 && (v.phase != Phase::Chosen || !online_maps::Supported(v.destination))) return false;
    if (v.extras && (v.destination == -1 || v.extras->mod > online_new_enemies::kMaxMods)) return false;  // with the destination alone
    if (v.destinationTraits && (v.destination == -1 || !online_nightmare::ValidMask(v.destinationTraits))) return false;
    // The partner's vote: one of the route's choices, only while the route is voted on or chosen.
    if (v.partnerVote < -1 || v.partnerVote >= 0xFF ||
        (v.partnerVote >= 0 && v.phase != Phase::Route && v.phase != Phase::Waiting && v.phase != Phase::Chosen)) return false;
    // Each seat's voted map: a map of the online pool, once the vote is settled.
    for (const int stage : v.voteStages) {
        if (stage != -1 && (v.phase != Phase::Chosen || !online_maps::Supported(stage))) return false;
    }
    if (!v.epoch || !v.revision || v.count > kMaxRows || !ValidPhase(v.phase) || !Printable(v.status, kStatusLimit) ||
        !Printable(v.owner, kOwnerLimit) ||
        (v.acknowledged == 0) != (v.receipt == Receipt::None) ||
        (v.receipt != Receipt::None && v.receipt != Receipt::Accepted && v.receipt != Receipt::Refused)) return false;
    for (std::size_t i = 0; i < kMaxRows; ++i) {
        const auto& row = v.rows[i];
        if (i >= v.count) { if (!(row == Row{})) return false; continue; }
        if (!ValidKind(row.kind) || row.kind == Kind::ReadyForMap || OrganizerKind(row.kind) || row.title.empty() || !Printable(row.title, kTitleLimit) || !Printable(row.detail, kDetailLimit) ||
            !ValidTraits(row)) return false;
        if (row.kind == Kind::Purchase) {
            if (!row.gameItem || !row.quantity || row.quantity > online_inventory::kMaxCount ||
                (row.purchased && row.enabled) || !Printable(row.catalogId, kCatalogLimit)) return false;
        } else if (row.kind == Kind::BuyRewardToken || row.kind == Kind::BuyHeal) {
            if (v.phase != Phase::Shop || row.gameItem || row.quantity || !row.catalogId.empty() || (row.purchased && row.enabled)) return false;
        } else if (row.kind == Kind::Upgrade) {
            // The gun it is for (its item, for its picture), no count, no catalog id.
            // A character skill's upgrade (2026-12-10) has no gun and the catalog id kSkillUpgradeId.
            if (v.phase != Phase::Shop || (row.gameItem && (row.gameItem < 0x0100 || row.gameItem > 0x01FF)) || row.quantity ||
                (!row.catalogId.empty() && (!IsSkillUpgrade(row.catalogId) || row.gameItem || !Printable(row.catalogId, kCatalogLimit))) ||
                (row.purchased && row.enabled))
                return false;
        } else if (row.kind == Kind::VoteStop) {
            // A stop's choice: its cost (price), the item it hands over (gameItem), nothing bought.
            if (v.phase != Phase::Stop || row.quantity || row.purchased || !Printable(row.catalogId, kCatalogLimit)) return false;
        } else if (row.kind == Kind::PickStop) {
            // The seat's own pick after the stop: a gun or an item (its picture and count), a perk, Naira (its amount in price).
            if (v.phase != Phase::Pick || row.quantity > online_inventory::kMaxCount || row.purchased ||
                !Printable(row.catalogId, kCatalogLimit)) return false;
        } else if (row.kind == Kind::ChooseElement) {
            // The refined gun's item, the element offered (none for the random one), never bought or priced; its catalog id the
            // gun's (weapons.json id: its screen names it, 2026-12-20). Also after a stop's element re-pick (Phase::Pick).
            const int element = ElementOf(row.quantity);
            const bool random = row.choice == kRandomElement;
            if ((v.phase != Phase::Shop && v.phase != Phase::Pick) || row.choice > kRandomElement || (row.gameItem && (row.gameItem < 0x0100 || row.gameItem > 0x01FF)) ||
                (random ? row.quantity != 0 : (element < 0 || element >= kElementKinds || (row.quantity & ~(kEvolvedElement | 0xFF)))) ||
                row.price || row.purchased || !Printable(row.catalogId, kCatalogLimit)) return false;
        } else if (row.kind == Kind::Give) {
            // What it gives in its price; only with own wallets.
            if (v.phase != Phase::Shop || !v.ownWallets || row.choice || !row.price || row.gameItem || row.quantity || row.purchased || !row.catalogId.empty())
                return false;
        } else if (row.kind == Kind::ReturnToShop) {
            // B on the run map (2026-12-22): the route view's own or the wait for the partner's shop, choice 0, nothing priced or
            // pictured.
            if ((v.phase != Phase::Route && v.phase != Phase::Waiting) || row.choice || row.price || row.gameItem || row.quantity || row.purchased || !row.catalogId.empty())
                return false;
        } else if (row.gameItem || row.quantity || row.purchased ||
                   (!row.catalogId.empty() && !(row.kind == Kind::VoteRoute && (row.catalogId == kStopRouteId || ValidLookRoute(row.catalogId)))) ||
                   (row.kind != Kind::Reroll && row.price)) return false;
    }
    return TraitsBytes(v) + ScreensBytes(v) <= TraitsEnd(v) - kTraitsOffset;
}
inline bool ValidAction(const Action& a) {
    return a.epoch && a.request && a.viewRevision && ValidKind(a.kind) &&
           // ReadyForMap's choice: the destination's wire code (online_maps::WireCode).
           (a.kind != Kind::ReadyForMap || online_maps::Supported(online_maps::FromWire(a.choice))) &&
           (a.kind != Kind::ReturnToShop || a.choice == 0) &&
           // (a Purchase for the storage has no grid)
           (CarriesGrid(a.kind) == (a.inventoryRevision != 0) || (a.kind == Kind::Purchase && !a.inventoryRevision)) &&
           (a.inventoryRevision || a.buyerGrid == online_inventory::Inventory{}) &&
           // A sale names a cell of the seller's grid with an item in it (a gun may be empty).
           (a.kind != Kind::Sell || (a.choice < online_inventory::kCells && a.buyerGrid[a.choice].item != 0)) &&
           // What goes in the team box is a cell of the owner's grid holding something the box takes.
           (a.kind != Kind::Store || (a.choice < online_inventory::kCells && a.buyerGrid[a.choice].count != 0 &&
                                      online_inventory::ShopConsumable(a.buyerGrid[a.choice].item))) &&
           // What goes in the player's own storage: that, or a gun (it may be empty).
           (a.kind != Kind::Keep || (a.choice < online_inventory::kCells &&
                                     (GunItem(a.buyerGrid[a.choice].item) ||
                                      (a.buyerGrid[a.choice].count != 0 && online_inventory::ShopConsumable(a.buyerGrid[a.choice].item))))) &&
           // What comes out of either is an entry by its id.
           (a.kind != Kind::Take || a.choice != 0) && (a.kind != Kind::SellKept || a.choice != 0) && (a.kind != Kind::Give || a.choice <= 4);
}
inline bool PutText(std::uint8_t* p, const std::string& s, std::size_t limit) {
    if (!Printable(s, limit)) return false;
    *p = static_cast<std::uint8_t>(s.size());
    std::memcpy(p + 1, s.data(), s.size());
    return true;
}
inline bool GetText(const std::uint8_t* p, std::size_t limit, std::string& out) {
    const auto size = static_cast<std::size_t>(*p);
    if (size > limit || std::any_of(p + 1 + size, p + 1 + limit, [](auto b) { return b != 0; })) return false;
    out.assign(reinterpret_cast<const char*>(p + 1), size);
    return Printable(out, limit);
}
inline bool EncodeBody(const View& v, Body& body) {
    if (!ValidView(v)) return false;
    body.fill(0);
    body[0] = static_cast<std::uint8_t>(v.phase); body[1] = static_cast<std::uint8_t>(v.receipt); body[2] = v.count;
    body[3] = v.players > 2 ? kGroupFormat : kViewFormat;
    if (v.players > 2) {
        body[kGroupOffset] = v.players;
        body[kGroupOffset + 1] = v.recipient;
        body[kGroupOffset + 2] = v.stop.votes[2];
        body[kGroupOffset + 3] = v.stop.votes[3];
        body[kGroupOffset + 4] = v.busy;
        for (std::size_t i = 0; i < v.balances.size(); ++i) {
            body[kGroupOffset + 5 + i] = v.routeVotes[i];
            Write64(body.data() + kGroupOffset + 9 + 8 * i, v.balances[i]);
        }
    }
    Write64(body.data() + kHealOffset, std::bit_cast<std::uint64_t>(v.healFraction));
    body[kGunStepsOffset] = v.gunStepCount;
    for (std::size_t i = 0; i < v.gunStepCount; ++i) {
        body[kGunStepsOffset + 1 + i * 2] = v.gunSteps[i].gun;
        body[kGunStepsOffset + 2 + i * 2] = v.gunSteps[i].steps;
    }
    body[kBoxOffset] = v.boxCount;
    for (std::size_t i = 0; i < v.boxCount; ++i) {
        auto* e = body.data() + BoxOffset(i);
        e[0] = v.box[i].id;
        Write16(e + 1, v.box[i].item);
        Write16(e + 3, v.box[i].count);
    }
    body[kPartnerVoteOffset] = static_cast<std::uint8_t>(v.partnerVote + 1);
    // A map as its wire code plus one (0: none), so a campaign area's stage number fits (2026-12-06).
    const auto code = [](int stage) { return static_cast<std::uint8_t>(stage == -1 ? 0 : online_maps::WireCode(stage) + 1); };
    for (std::size_t i = 0; i < 2; ++i) body[kVoteStagesOffset + i] = code(v.voteStages[i]);
    {
        auto* s = body.data() + kStopOffset;
        s[0] = v.stop.index; s[1] = v.stop.votes[0]; s[2] = v.stop.votes[1]; s[3] = v.stop.chosen; s[4] = v.stop.flags;
        Write16(s + 5, v.stop.serial);
        s[7] = v.stop.heal; s[8] = v.stop.hurt; s[9] = v.stop.ammo;
        Write16(s + 10, v.stop.takeItem);
    }
    // Format 12: the rows' tiers, the free restocks, the guns' tiers, the rows' traits.
    for (std::size_t i = 0; i < v.count; ++i) body[kRarityOffset + i] = v.rows[i].rarity;
    body[kFreeRestocksOffset] = v.freeRestocks;
    body[kGunTiersOffset] = v.gunTierCount;
    for (std::size_t i = 0; i < v.gunTierCount; ++i) {
        body[kGunTiersOffset + 1 + i * 2] = v.gunTiers[i].gun;
        body[kGunTiersOffset + 2 + i * 2] = static_cast<std::uint8_t>(v.gunTiers[i].rarity | (v.gunTiers[i].kept ? kKeptGun : 0));
    }
    body[kSalePercentOffset] = v.salePercent;
    body[kWalletsOffset] = v.ownWallets ? 1 : 0;
    body[kWalletsOffset + 1] = v.gifts;
    Write64(body.data() + kWalletsOffset + 2, v.partnerSupplies);
    {
        std::uint8_t* t = body.data() + kTraitsOffset;
        const std::uint8_t* end = body.data() + TraitsEnd(v);
        for (std::size_t i = 0; i < v.count; ++i) {
            const auto& row = v.rows[i];
            if (t >= end) return false;
            *t++ = static_cast<std::uint8_t>((row.gun.known ? kTraitGun : 0) | (row.refined.known ? kTraitRefined : 0));
            if (row.gun.known && !online_traits::Put(t, end, row.gun)) return false;
            if (row.refined.known && !online_traits::Put(t, end, row.refined)) return false;
        }
        if (!online_screens::PutMap(t, end, v.map) || !online_screens::PutEnd(t, end, v.runEnd)) return false;
        if (static_cast<std::size_t>(end - t) < OwnBytes(v)) return false;
        *t++ = v.ownCount;
        for (std::size_t i = 0; i < v.ownCount; ++i) {
            const auto& e = v.own[i];
            t[0] = e.id;
            Write16(t + 1, e.item);
            Write16(t + 3, e.count);
            t += kOwnItemSize;
            if (!GunItem(e.item)) continue;
            Write32(t, e.levels0);
            Write32(t + 4, e.levels1);
            t[8] = e.steps;
            t += kOwnGunSize - kOwnItemSize;
        }
    }
    if (v.extras) {
        body[kExtrasOffset] = 1;
        online_new_enemies::Put(body.data() + kExtrasOffset + 1, *v.extras);
    }
    body.back() = code(v.destination);
    body[kNightmareOffset] = v.destinationTraits;
    {
        auto* l = body.data() + kLoanOffset;
        l[0] = v.loan.stop; l[1] = v.loan.choice; l[2] = v.loan.arenas; l[3] = v.loan.collectors; l[4] = v.loan.flags;
        Write32(l + 5, v.loan.due);
    }
    Write64(body.data() + 4, v.supplies); Write32(body.data() + 12, v.acknowledged);
    PutText(body.data() + 16, v.status, kStatusLimit);
    PutText(body.data() + 17 + kStatusLimit, v.owner, kOwnerLimit);
    for (std::size_t i = 0; i < v.count; ++i) {
        auto* q = body.data() + kRowsOffset + i * kRowSize;
        q[0] = static_cast<std::uint8_t>(v.rows[i].kind); q[1] = v.rows[i].choice; q[2] = v.rows[i].enabled ? 1 : 0;
        PutText(q + 3, v.rows[i].title, kTitleLimit);
        PutText(q + 40, v.rows[i].detail, kDetailLimit);
        PutText(q + 97, v.rows[i].catalogId, kCatalogLimit);
        Write64(q + 130, v.rows[i].price);
        Write16(q + 138, v.rows[i].gameItem);
        Write16(q + 140, v.rows[i].quantity);
        q[142] = v.rows[i].purchased ? 1 : 0;
    }
    return true;
}
inline bool DecodeBody(const Body& body, std::uint64_t epoch, std::uint32_t revision, View& out) {
    View v; v.epoch = epoch; v.revision = revision; v.phase = static_cast<Phase>(body[0]);
    v.receipt = static_cast<Receipt>(body[1]); v.count = body[2];
    // -2 for a code that names no map, which ValidView refuses.
    const auto stageOf = [](std::uint8_t b) { return b == 0 ? -1 : online_maps::FromWire(b - 1) >= 0 ? online_maps::FromWire(b - 1) : -2; };
    v.destination = stageOf(body.back());
    v.destinationTraits = body[kNightmareOffset];
    {
        const auto* l = body.data() + kLoanOffset;
        v.loan = {l[0], l[1], l[2], l[3], l[4], Read32(l + 5)};
        if (l[9] != 0) return false;
    }
    v.partnerVote = static_cast<int>(body[kPartnerVoteOffset]) - 1;
    for (std::size_t i = 0; i < 2; ++i) v.voteStages[i] = stageOf(body[kVoteStagesOffset + i]);
    {
        const auto* s = body.data() + kStopOffset;
        v.stop = {s[0], {s[1], s[2]}, s[3], s[4], Read16(s + 5), s[7], s[8], s[9], Read16(s + 10)};
        if (s[12] != 0) return false;
    }
    v.healFraction = std::bit_cast<double>(Read64(body.data() + kHealOffset));
    if (body[3] == kGroupFormat) {
        v.players = body[kGroupOffset];
        v.recipient = body[kGroupOffset + 1];
        if (v.players < 3 || v.players > 4 || v.recipient >= v.players) return false;
        v.stop.votes[2] = body[kGroupOffset + 2];
        v.stop.votes[3] = body[kGroupOffset + 3];
        v.busy = body[kGroupOffset + 4];
        for (std::size_t i = 0; i < v.balances.size(); ++i) {
            v.routeVotes[i] = body[kGroupOffset + 5 + i];
            v.balances[i] = Read64(body.data() + kGroupOffset + 9 + 8 * i);
        }
    } else if (body[3] != kViewFormat) return false;
    if (v.count > kMaxRows || !GetText(body.data() + 16, kStatusLimit, v.status) ||
        !GetText(body.data() + 17 + kStatusLimit, kOwnerLimit, v.owner)) return false;
    v.supplies = Read64(body.data() + 4); v.acknowledged = Read32(body.data() + 12);
    for (std::size_t i = 0; i < kMaxRows; ++i) {
        const auto* q = body.data() + kRowsOffset + i * kRowSize;
        if (i >= v.count) {
            if (std::any_of(q, q + kRowSize, [](auto b) { return b != 0; })) return false;
            continue;
        }
        auto& row = v.rows[i];
        row.kind = static_cast<Kind>(q[0]); row.choice = q[1];
        if (q[2] > 1 || q[142] > 1 || !GetText(q + 3, kTitleLimit, row.title) ||
            !GetText(q + 40, kDetailLimit, row.detail) || !GetText(q + 97, kCatalogLimit, row.catalogId)) return false;
        row.enabled = q[2] != 0;
        row.price = Read64(q + 130);
        row.gameItem = Read16(q + 138);
        row.quantity = Read16(q + 140);
        row.purchased = q[142] != 0;
        row.rarity = body[kRarityOffset + i];
    }
    for (std::size_t i = v.count; i < kMaxRows; ++i)
        if (body[kRarityOffset + i]) return false;
    v.freeRestocks = body[kFreeRestocksOffset];
    v.gunTierCount = body[kGunTiersOffset];
    if (v.gunTierCount > kMaxGunTiers) return false;
    for (std::size_t i = 0; i < kMaxGunTiers; ++i) {
        const std::uint8_t tier = body[kGunTiersOffset + 2 + i * 2];
        v.gunTiers[i] = {body[kGunTiersOffset + 1 + i * 2], static_cast<std::uint8_t>(tier & ~kKeptGun), (tier & kKeptGun) != 0};
    }
    v.salePercent = body[kSalePercentOffset];
    if (body[kWalletsOffset] > 1) return false;
    v.ownWallets = body[kWalletsOffset] != 0;
    v.gifts = body[kWalletsOffset + 1];
    v.partnerSupplies = Read64(body.data() + kWalletsOffset + 2);
    {
        const std::uint8_t* t = body.data() + kTraitsOffset;
        const std::uint8_t* end = body.data() + TraitsEnd(v);
        for (std::size_t i = 0; i < v.count; ++i) {
            if (t >= end) return false;
            const std::uint8_t mask = *t++;
            if (mask & ~(kTraitGun | kTraitRefined)) return false;
            if ((mask & kTraitGun) && !online_traits::Get(t, end, v.rows[i].gun)) return false;
            if ((mask & kTraitRefined) && !online_traits::Get(t, end, v.rows[i].refined)) return false;
        }
        if (!online_screens::GetMap(t, end, v.map) || !online_screens::GetEnd(t, end, v.runEnd)) return false;
        if (t >= end || (v.ownCount = *t++) > kOwnSlots) return false;
        for (std::size_t i = 0; i < v.ownCount; ++i) {
            auto& e = v.own[i];
            if (static_cast<std::size_t>(end - t) < kOwnItemSize) return false;
            e.id = t[0];
            e.item = Read16(t + 1);
            e.count = Read16(t + 3);
            t += kOwnItemSize;
            if (!GunItem(e.item)) continue;
            if (static_cast<std::size_t>(end - t) < kOwnGunSize - kOwnItemSize) return false;
            e.levels0 = Read32(t);
            e.levels1 = Read32(t + 4);
            e.steps = t[8];
            t += kOwnGunSize - kOwnItemSize;
        }
        if (std::any_of(t, end, [](auto b) { return b != 0; })) return false;
    }
    if (body[kExtrasOffset] > 1) return false;
    if (body[kExtrasOffset] == 1) {
        v.extras = online_new_enemies::Get(body.data() + kExtrasOffset + 1);
        if (!v.extras) return false;
    } else if (std::any_of(body.begin() + kExtrasOffset, body.begin() + kExtrasOffset + kExtrasSize, [](auto b) { return b != 0; })) {
        return false;
    }
    v.gunStepCount = body[kGunStepsOffset];
    if (v.gunStepCount > kMaxGunSteps) return false;
    for (std::size_t i = 0; i < kMaxGunSteps; ++i) {
        v.gunSteps[i] = {body[kGunStepsOffset + 1 + i * 2], body[kGunStepsOffset + 2 + i * 2]};
    }
    v.boxCount = body[kBoxOffset];
    if (v.boxCount > (v.players > 2 ? kBoxSlots : kPairBoxSlots)) return false;
    for (std::size_t i = 0; i < (v.players > 2 ? kBoxSlots : kPairBoxSlots); ++i) {
        const auto* e = body.data() + BoxOffset(i);
        v.box[i] = {e[0], Read16(e + 1), Read16(e + 3)};
    }
    if (!ValidView(v)) return false;
    out = std::move(v); return true;
}
inline bool Header(Packet& p, const Binding& b, Type type, std::uint32_t revision, std::uint8_t chunk) {
    if (!online_inventory::Valid(b) || !revision || (type == Type::View && chunk >= kViewChunks) || (type == Type::Action && chunk)) return false;
    p.fill(0); p[0] = 15; p[1] = b.localSlot; p[2] = 8;
    p[4] = 'R'; p[5] = 'M'; p[6] = 'T'; p[7] = '1';
    Write64(p.data() + 8, b.localChallenge); Write64(p.data() + 16, b.peerChallenge); Write64(p.data() + 24, b.epoch);
    Write32(p.data() + 32, revision); p[36] = static_cast<std::uint8_t>(type); p[37] = chunk;
    p[38] = type == Type::View ? kViewChunks : 1;
    return true;
}
inline bool EncodeView(const Binding& b, const View& v, ViewPackets& packets) {
    Body body{};
    if (b.epoch != v.epoch || !EncodeBody(v, body)) return false;
    for (std::uint8_t i = 0; i < packets.size(); ++i) {
        if (!Header(packets[i], b, Type::View, v.revision, i)) return false;
        std::copy_n(body.data() + static_cast<std::size_t>(i) * kChunk, kChunk, packets[i].data() + kHeader);
    }
    return true;
}
inline bool EncodeAction(const Binding& b, const Action& a, Packet& packet) {
    if (b.epoch != a.epoch || !ValidAction(a) || !Header(packet, b, Type::Action, a.request, 0)) return false;
    Write32(packet.data() + kHeader, a.viewRevision); Write32(packet.data() + kHeader + 4, a.inventoryRevision);
    packet[kHeader + 8] = static_cast<std::uint8_t>(a.kind); packet[kHeader + 9] = a.choice;
    if (a.inventoryRevision) {
        online_inventory::Packet grid{};
        const online_inventory::Message snapshot{b.localSlot, b.localSlot, online_inventory::Type::Snapshot,
            b.localChallenge, b.peerChallenge, b.epoch, a.inventoryRevision, a.buyerGrid};
        if (!online_inventory::Encode(snapshot, grid)) return false;
        std::copy(grid.begin(), grid.end(), packet.begin() + kHeader + 10);
    }
    return true;
}
struct Envelope { Type type{}; std::uint32_t revision = 0; std::uint8_t chunk = 0; };
inline bool DecodeEnvelope(const Binding& b, const Packet& p, Envelope& out) {
    if (!online_inventory::Valid(b) || p[0] != 15 || p[1] != b.peerSlot || p[2] != 8 || p[3] ||
        p[4] != 'R' || p[5] != 'M' || p[6] != 'T' || p[7] != '1' || Read64(p.data()+8) != b.peerChallenge ||
        Read64(p.data()+16) != b.localChallenge || Read64(p.data()+24) != b.epoch ||
        std::any_of(p.begin()+39, p.begin()+48, [](auto c){return c != 0;})) return false;
    Envelope e{static_cast<Type>(p[36]), Read32(p.data()+32), p[37]};
    if (!e.revision || (e.type == Type::View ? p[38] != kViewChunks || e.chunk >= kViewChunks :
        e.type == Type::Action ? p[38] != 1 || e.chunk != 0 : true)) return false;
    out = e; return true;
}
inline bool DecodeAction(const Binding& b, const Packet& p, Action& out) {
    Envelope e;
    if (!DecodeEnvelope(b, p, e) || e.type != Type::Action) return false;
    Action a{b.epoch, Read32(p.data()+kHeader), e.revision, static_cast<Kind>(p[kHeader+8]),
             p[kHeader+9], Read32(p.data()+kHeader+4)};
    std::size_t used = kHeader + 10;
    if (a.inventoryRevision && CarriesGrid(a.kind)) {
        online_inventory::Message snapshot;
        if (!online_inventory::Decode(p.data() + used, online_inventory::kPacketSize, snapshot) ||
            snapshot.type != online_inventory::Type::Snapshot || !online_inventory::FromPeer(b, snapshot) ||
            snapshot.revision != a.inventoryRevision) return false;
        a.buyerGrid = snapshot.inventory;
        used += online_inventory::kPacketSize;
    }
    if (!ValidAction(a) || std::any_of(p.begin() + used, p.end(), [](auto c){return c != 0;})) return false;
    out = a; return true;
}

// Newer chunks replace an incomplete older view, but never expose partial
// state. A changed retry for the same revision is rejected.
class ViewInbox {
public:
    bool Accept(const Binding& b, const Packet& p) {
        Envelope e;
        if (!DecodeEnvelope(b, p, e) || e.type != Type::View) return false;
        if (complete_ && e.revision < complete_->revision) return false;
        if (complete_ && e.revision == complete_->revision) return p == completePackets_[e.chunk];
        if (e.revision < pendingRevision_) return false;
        if (e.revision > pendingRevision_) { pendingRevision_ = e.revision; have_ = {}; pending_ = {}; }
        if (have_[e.chunk]) return pending_[e.chunk] == p;
        pending_[e.chunk] = p; have_[e.chunk] = true;
        if (std::find(have_.begin(), have_.end(), false) != have_.end()) return true;
        Body body{};
        for (std::size_t i = 0; i < pending_.size(); ++i) std::copy_n(pending_[i].data()+kHeader, kChunk, body.data()+i*kChunk);
        View v;
        if (!DecodeBody(body, b.epoch, pendingRevision_, v)) return false;
        if (complete_ && v.acknowledged < complete_->acknowledged) return false;
        complete_ = std::move(v); completePackets_ = pending_; return true;
    }
    const std::optional<View>& Latest() const { return complete_; }
    // Empty again, in place: a fresh inbox built and assigned is one more inbox on the game thread's stack (format 12's eight
    // packets made the arena's reset 17 KB, over scripts/stack_frames.py's budget).
    void Clear() {
        pendingRevision_ = 0;
        have_.fill(false);
        for (auto& packet : pending_) packet.fill(0);
        for (auto& packet : completePackets_) packet.fill(0);
        complete_.reset();
    }
private:
    std::uint32_t pendingRevision_ = 0;
    std::array<bool, kViewChunks> have_{};
    ViewPackets pending_{}, completePackets_{};
    std::optional<View> complete_;
};
class ActionInbox {
public:
    bool Accept(const Binding& b, const Packet& p) {
        Action a;
        if (!DecodeAction(b, p, a)) return false;
        if (latest_ && a.request < latest_->request) return false;
        if (latest_ && a.request == latest_->request) return a == *latest_;
        latest_ = a; return true;
    }
    const std::optional<Action>& Latest() const { return latest_; }
    void Clear() { latest_.reset(); }
private:
    std::optional<Action> latest_;
};
} // namespace rmre5::online_intermission::wire
