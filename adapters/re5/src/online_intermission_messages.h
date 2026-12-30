#pragma once

#include "online_extras.h"
#include "online_gun_traits.h"
#include "online_inventory_codec.h"
#include "online_run_screens.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace rmre5::online_intermission {

// 20 since 2026-12-20 (the "Online: the same run as solo" workshop: "the 13-row shop cap goes"; a shop past 13 rows had no view
// at all); 13 since 2026-11-29 (M11b B5: guns, upgrades and refines join the stock), 10 before.
constexpr std::size_t kMaxRows = 20;
constexpr std::size_t kTitleLimit = 36;
constexpr std::size_t kDetailLimit = 56;
constexpr std::size_t kStatusLimit = 72;
constexpr std::size_t kCatalogLimit = 32;
constexpr std::size_t kOwnerLimit = 40;

// Stop and Pick ("?" stops online, 2026-12-09, the Online: What's Next workshop, q-stops "next", N3 "vote"): a stop's choices
// to vote on (each a VoteStop row), and the seat's own pick after it (PickStop rows, or ChooseElement rows for a gun whose
// element is chosen again).
enum class Phase : std::uint8_t { Shop = 1, Route, Waiting, Chosen, Finished, Unavailable, BossLimit, Stop, Pick };
inline bool EndsSession(Phase phase) {
    return phase == Phase::Finished || phase == Phase::Unavailable || phase == Phase::BossLimit;
}
// Upgrade (2026-11-29, M11b B5): a weapon upgrade or refine bought in the shop; the host's session changes the gun, nothing
// is delivered (an upgrade's levels reach the owner's gun through View::gunSteps).
// ChooseElement: a gun refined to Epic takes its element first, as offline (MatchElement): choice 0 and 1 the two offered (the
// Tricell Lab Bench's 0 to 2, its three, since 2026-12-28), kRandomElement a random one. Its row's quantity names the element
// (ElementCode), zero for the random one.
// Sell (2026-11-29, M11b B5): the item of the seller's grid cell `choice`, as its own grid had it (the action carries it, as a
// purchase does): the host pays its run value (half the shop's price) to the seller's Naira and a sold gun leaves the seat's
// run; the seller takes it out of its grid once the host accepts. No view row offers it (ORGANIZE does).
// Store and Take (2026-11-29, M11b B5, the user's pick "one team storage"): ORGANIZE's team box, one box both players share,
// as couch co-op's storage is. Store: the item of the owner's grid cell `choice`, as its grid had it (as a sale): the host
// keeps it in the box and the owner takes it out of its grid once accepted. Take: the box's entry whose id is `choice`: the
// host delivers it to the taker's grid as it delivers a purchase (the action carries the grid it is planned against). The
// box takes ammo, healing items and grenades (online_inventory::ShopConsumable): a gun's upgrades stay with its owner's run.
// VoteStop (2026-12-09): one vote for the stop's choice `choice` (the voter's grid rides along: the host checks the choice's
// item there and plans what the stop gives that player against it). PickStop: the seat's own pick `choice` after the stop.
// Give (2026-12-21, the "Online: the same run as solo" workshop's M1 "give"): online_run::kGiveNaira of the player's own Naira to
// the partner, in the shop.
// Keep and SellKept (2026-12-21, that workshop's K1 "own"): ORGANIZE's own storage, one for each player, guns too. Keep: the item
// of the owner's grid cell `choice` into it, as a Store; SellKept: the entry whose id is `choice` sold out of it. A Take names an
// entry of either (the ids are one series).
// A Purchase without a grid (its revision zero) is for the buyer's own storage: its bag has no room for it.
// ReturnToShop (2026-12-22, the user: "you should be able to go back from the map to the shop in case you missclicked"): B on
// the run map, back to the player's own shop as they left it; the route view's last row while it may (its choice 0), drawn as no
// route.
enum class Kind : std::uint8_t { Purchase = 1, Reroll, LeaveShop, VoteRoute, ReadyForMap, BuyRewardToken, BuyHeal, Upgrade, ChooseElement, Sell,
                                 Store, Take, VoteStop, PickStop, Give, Keep, SellKept, ReturnToShop };
// The actions that carry the player's grid (its revision non-zero).
constexpr bool CarriesGrid(Kind k) {
    return k == Kind::Purchase || k == Kind::Sell || k == Kind::Store || k == Kind::Take || k == Kind::VoteStop || k == Kind::PickStop || k == Kind::Keep;
}
// A firearm (what the storage keeps with its rounds and levels), by its item or its record.
constexpr bool GunItem(std::uint16_t item) { return (item >> 8) == 1 && !online_inventory::ShopConsumable(item); }
// The team box's entries in a view: both seats' views carry the same box.
constexpr std::size_t kPairBoxSlots = 16, kBoxSlots = 24;
struct BoxEntry {
    std::uint8_t id = 0;      // non-zero and its own while the entry is in the box (a Take names it)
    std::uint16_t item = 0;   // a ShopConsumable
    std::uint16_t count = 0;
    bool operator==(const BoxEntry&) const = default;
};
// The player's own storage in its shop view (format 16): each PC its own player's.
constexpr std::size_t kOwnSlots = 24, kOwnGuns = 8;
struct OwnEntry {
    std::uint8_t id = 0;     // its own among the storage and the team box (a Take or a SellKept names it)
    std::uint16_t item = 0;  // a ShopConsumable, or a gun
    std::uint16_t count = 0; // a gun's: the rounds in it (online_inventory::kMaxCount: a full magazine)
    std::uint32_t levels0 = 0, levels1 = 0;  // a gun's own level bytes, which its PC writes back into the record it makes
    std::uint8_t steps = 0;  // the SHOP steps already in them (GunStep)
    bool operator==(const OwnEntry&) const = default;
};
constexpr std::uint8_t kRandomElement = 3;  // after the three an element pick may offer; 2 until 2026-12-28, when it offered two
static_assert(std::size_t{kRandomElement} == online_traits::kMaxOffer, "the random element comes after every element a gun may be offered");
constexpr std::uint16_t kEvolvedElement = 0x100;
// An offered element on the wire: its rm::Element index plus one, kEvolvedElement when it comes evolved.
constexpr std::uint16_t ElementCode(int element, bool evolved) {
    return static_cast<std::uint16_t>((element + 1) | (evolved ? kEvolvedElement : 0));
}
constexpr int ElementOf(std::uint16_t code) { return (code & 0xFF) - 1; }
constexpr bool EvolvedElement(std::uint16_t code) { return (code & kEvolvedElement) != 0; }
enum class Receipt : std::uint8_t { None, Accepted, Refused };

struct Row {
    Kind kind = Kind::Purchase;
    std::uint8_t choice = 0;
    bool enabled = false;
    std::string title;
    std::string detail;
    std::string catalogId;
    std::uint64_t price = 0;
    std::uint16_t gameItem = 0;
    std::uint16_t quantity = 0;
    bool purchased = false;
    // Solo's look online (2026-12-20, the "Online: the same run as solo" workshop, R1 "solo"): the offer's tier plus one (0:
    // none) for its colour, and its gun's traits, from which each PC writes solo's own lines: a gun for sale (`gun`), a refine
    // (`gun` as it is now, `refined` after it; a refine row is one with `refined` known).
    std::uint8_t rarity = 0;
    online_traits::Gun gun;
    online_traits::Gun refined;
    bool operator==(const Row&) const = default;
};

// A "?" stop in a view (2026-12-09): which stop (its index in the content's stops.json list), both votes, and once settled
// what went and what this seat's machine does once (by `serial`): its share of health back or lost, the item it hands over.
constexpr std::uint8_t kStopDrawn = 1;  // a split vote, drawn at random
constexpr std::uint8_t kStopWon = 2;    // the choice's chance came up
constexpr std::uint8_t kStopAmmoAll = 1, kStopAmmoInHand = 2;
// A route row's catalog id when its node is a "?" stop (both machines' maps show it).
constexpr const char* kStopRouteId = "stop";
// A route row's catalog id when its map is fought in a look (night, fog: rm/map_looks.h): this, then the look's name, which
// both machines' maps show as a tag.
constexpr std::string_view kLookRoutePrefix = "look:";
constexpr std::size_t kLookNameLimit = 12;
inline std::string_view LookOfRoute(std::string_view catalogId) {
    return catalogId.substr(0, kLookRoutePrefix.size()) == kLookRoutePrefix ? catalogId.substr(kLookRoutePrefix.size()) : std::string_view();
}
// A shop's upgrade row's catalog id when it is the character skill's (2026-12-10): no gun, its own help line. Since 2026-12-20
// the skill's own icon after kSkillIconPrefix ("skill/bolt"), as solo's shop draws it.
constexpr const char* kSkillUpgradeId = "skill";
constexpr std::string_view kSkillIconPrefix = "skill/";
inline bool IsSkillUpgrade(std::string_view catalogId) {
    return catalogId == kSkillUpgradeId ||
           (catalogId.size() > kSkillIconPrefix.size() && catalogId.substr(0, kSkillIconPrefix.size()) == kSkillIconPrefix);
}
inline std::string_view SkillIconOf(std::string_view catalogId) {
    return IsSkillUpgrade(catalogId) && catalogId != kSkillUpgradeId ? catalogId.substr(kSkillIconPrefix.size()) : std::string_view();
}
struct StopBlock {
    std::uint8_t index = 0;               // the stop's index plus one (0: no stop)
    std::array<std::uint8_t, 4> votes{};  // each seat's vote plus one (0: none yet)
    std::uint8_t chosen = 0;              // the choice that went plus one (0: not settled)
    std::uint8_t flags = 0;               // kStopDrawn, kStopWon
    std::uint16_t serial = 0;             // the run's stop serial once settled (its effects happen once per serial)
    std::uint8_t heal = 0;                // percent of this seat's max health back
    std::uint8_t hurt = 0;                // percent of this seat's max health lost (never the last point)
    std::uint8_t ammo = 0;                // kStopAmmoAll / kStopAmmoInHand: ammo for this seat's own guns is on its way
    std::uint16_t takeItem = 0;           // the item this seat hands over (0: none)
    bool operator==(const StopBlock&) const = default;
};

// Host records and route choices are zero-based. The wire and displayed choice numbers start at one.
inline std::string VoteLine(const std::array<int, 4>& votes, int players) {
    if (players < 2 || players > 4) return "invalid group";
    std::string line;
    int most = 0, leaders = 0;
    bool pending = false;
    for (int seat = 0; seat < players; ++seat) {
        if (seat) line += ", ";
        line += "P" + std::to_string(seat + 1) + " ";
        if (votes[seat] < 0) {
            line += "-";
            pending = true;
            continue;
        }
        line += std::to_string(votes[seat] + 1);
        int support = 1;
        for (int other = 0; other < seat; ++other) support += votes[other] == votes[seat];
        if (support > most) { most = support; leaders = 1; }
        else if (support == most) ++leaders;
    }
    if (pending) return line + ": pending";
    const char* result = leaders > 1 ? "split, drawn at random" : most == players ? "agreed" :
                         most * 2 > players ? "majority" : "plurality";
    return line + ": " + result;
}

inline std::string StopVoteToast(const StopBlock& stop, int players, const std::string& choice) {
    if (stop.flags & kStopDrawn) return "Drawn at random: " + choice;
    return (players == 2 ? "Both players chose: " : "Group chose: ") + choice;
}

inline std::string StopVoteLine(const StopBlock& stop, int players) {
    std::array<int, 4> votes{};
    for (std::size_t i = 0; i < votes.size(); ++i) votes[i] = static_cast<int>(stop.votes[i]) - 1;
    return VoteLine(votes, players);
}

// A stop's loan (Irving's Loan online, 2026-12-28, Online: the next batch, R; format 20): the stop and the choice it was taken at,
// so each PC names the lender and says its lines from its own content (rm::OnlineVersion's choice: the same stops.json on both),
// what this player still owes (each player's whole share with kLoanEach: Irving wants 15,000 from each), the arenas left before
// the shop takes it, and the arenas the lender's men still break into. All zero: none.
constexpr std::uint8_t kLoanEach = 1;   // each player owes it whole (own wallets: RunController::LoanEach)
constexpr std::uint8_t kLoanPaid = 2;   // this player paid theirs at this intermission's shop
constexpr std::uint8_t kLoanShort = 4;  // a player came up short at this intermission's shop (this one or the partner): the men come
constexpr std::uint8_t kLoanFlags = kLoanEach | kLoanPaid | kLoanShort;
constexpr int kMostLoanArenas = 24;     // stops.json's loan.arenas and break_ins (rm::content's check) and a run's arenas at most
struct LoanBlock {
    std::uint8_t stop = 0;        // the stop's place in stops.json plus one (0: none)
    std::uint8_t choice = 0;      // its choice plus one
    std::uint8_t arenas = 0;      // arenas left before the shop takes it
    std::uint8_t collectors = 0;  // arenas the lender's men still break into
    std::uint8_t flags = 0;       // kLoanEach, kLoanPaid, kLoanShort
    std::uint32_t due = 0;        // what this player still owes (0: paid, or none)
    bool operator==(const LoanBlock&) const = default;
    [[nodiscard]] bool Any() const { return stop != 0; }
};

// One of the seat's guns and its SHOP upgrade steps (its run level less one): the owner raises that gun's record by the
// steps it has not applied yet. `gun` is the low byte of its item (0x01xx).
constexpr std::size_t kMaxGunSteps = 16;  // 7 until the storage kept guns beside the bag's (format 16)
struct GunStep {
    std::uint8_t gun = 0;
    std::uint8_t steps = 0;
    bool operator==(const GunStep&) const = default;
};
// One of the seat's guns and its tier (2026-12-20): ORGANIZE prices its sale at it, as the host pays (the guest's showed a
// Common gun's price with a "+"). `gun` the low byte of its item, `rarity` rm::RarityIndex.
// `kept`: it lies in the player's own storage (a gun due back each arena is not put into the bag then: online_restock.h).
constexpr std::size_t kMaxGunTiers = 16;
struct GunTier {
    std::uint8_t gun = 0;
    std::uint8_t rarity = 0;
    bool kept = false;
    bool operator==(const GunTier&) const = default;
};

struct View {
    std::uint64_t epoch = 0;
    std::uint32_t revision = 0;
    std::uint32_t acknowledged = 0;
    Receipt receipt = Receipt::None;
    Phase phase = Phase::Shop;
    std::uint64_t supplies = 0;
    std::string status;
    std::uint8_t count = 0;
    std::array<Row, kMaxRows> rows{};
    std::string owner;
    int destination = -1;  // confirmed physical map when both votes resolve
    // Its Nightmare's traits (online_nightmare::TraitMask; 0: none), so the guest's PC loads what it brings with the stage (NIGHTMARE
    // online, view format 18, 2026-12-23).
    std::uint8_t destinationTraits = 0;
    double healFraction = 0; // owner's last accepted shop heal, tied to acknowledged
    std::uint8_t gunStepCount = 0;             // the seat's guns with SHOP upgrades
    std::array<GunStep, kMaxGunSteps> gunSteps{};
    std::uint8_t boxCount = 0;                 // the team box's entries (Store, Take)
    std::array<BoxEntry, kBoxSlots> box{};
    // The other seat's route vote (its row's choice; -1: none yet), so each player sees the partner's pick on the vote's map
    // (2026-11-30, the user: "map vote online is not a vote, host always has last word").
    int partnerVote = -1;
    // Once the vote is settled (Chosen): each seat's voted map, P1's then P2's (-1: none), for the loading card's draw (the
    // user's pick C "Slant Split", 2026-11-30).
    std::array<int, 2> voteStages{-1, -1};
    StopBlock stop;  // the intermission's "?" stop (2026-12-09)
    std::uint8_t freeRestocks = 0;  // the shop's free NEW STOCKs left (a build's), as solo's NEW STOCK says (2026-12-20)
    std::uint8_t gunTierCount = 0;  // the seat's guns' tiers (2026-12-20)
    std::array<GunTier, kMaxGunTiers> gunTiers{};
    std::uint8_t salePercent = 0;   // the seat's share of a price its sales pay, in percent (The Merchant's 75; 0: not said, 50)
    // Each player's own Naira (2026-12-21, format 15): `supplies` is this seat's own then, `partnerSupplies` the other's, and
    // `gifts` how many times the partner gave it kGiveNaira (its PC says so once for each).
    bool ownWallets = false;
    std::uint8_t gifts = 0;
    std::uint64_t partnerSupplies = 0;
    std::uint8_t ownCount = 0;  // the player's own storage, in the shop (format 16)
    std::array<OwnEntry, kOwnSlots> own{};
    // Solo's screens online (2026-12-21, format 13): the whole run map on the vote (Route), the run's summary at its end
    // (Finished); each PC names them from its own content (online_run_screens.h).
    online_screens::RunMap map;
    online_screens::RunEnd runEnd;
    // With the destination (2026-12-23, format 18, desk new-enemies-online): what the host's next arena brings beside the
    // map's own enemies (its plaga forms, variants, guests, big one breaking in, mods folder enemy), which both PCs load with it.
    std::optional<online_new_enemies::Extras> extras;
    LoanBlock loan;  // a stop's loan (Irving's Loan online, format 20): on every phase's view while it is owed or its men come
    std::uint8_t players = 2, recipient = 0;  // format 22 only, pair views stay format 20
    std::array<std::uint64_t, 4> balances{};
    std::array<std::uint8_t, 4> routeVotes{};  // choice plus one, zero is no ballot
    std::uint8_t busy = 0;  // players still choosing a reward or shopping
    bool GiveTo(std::uint8_t choice) const {
        return players == 2 ? choice == 0 : choice && choice <= players && choice != recipient + 1;
    }
    bool operator==(const View&) const = default;
};

struct Action {
    std::uint64_t epoch = 0;
    std::uint32_t viewRevision = 0;
    std::uint32_t request = 0;
    Kind kind = Kind::Purchase;
    std::uint8_t choice = 0;
    std::uint32_t inventoryRevision = 0;
    online_inventory::Inventory buyerGrid{};
    bool operator==(const Action&) const = default;
};

// A fight stop resolves its destination directly. On the same map the final action is the
// stop vote itself. Require the host's matching choice so an ordinary stop cannot start a fight.
inline bool VotedForContinuation(const std::optional<Action>& vote, const std::optional<View>& view,
                                 std::uint64_t epoch, int stage) {
    if (!vote || vote->epoch != epoch) return false;
    if (vote->kind == Kind::VoteRoute) return true;
    return vote->kind == Kind::VoteStop && view && view->epoch == epoch && view->phase == Phase::Chosen &&
           view->destination == stage && view->acknowledged == vote->request && view->receipt == Receipt::Accepted;
}

// A refused send leaves the last successful receipt in place for retries and action ordering.
inline bool RecordSentView(std::optional<View>& queued, const View& view, bool sent) {
    if (sent) queued = view;
    return sent;
}

// A same-map fight guest needs its accepted Chosen view ahead of Preparing on the
// ordered queue. A view for another seat, request, map or arena cannot release it.
inline bool QueuedForContinuation(const std::optional<Action>& vote, const std::optional<View>& queued,
                                  std::uint64_t epoch, int stage, int players, int seat) {
    return seat > 0 && seat < players && queued && queued->players == players &&
           (players == 2 || queued->recipient == seat) && queued->epoch == epoch &&
           queued->phase == Phase::Chosen && queued->destination == stage &&
           VotedForContinuation(vote, queued, epoch, stage);
}

}  // namespace rmre5::online_intermission
