// Solo's chests online (2026-12-28, the "Online: the next batch" workshop, desk next-things-for-online): a gun in a chest (solo's
// 12%) for its opener, a chest's refine to the gun in the opener's hands, the Fidelity Card's every third chest of each carrier's
// own, and the Tricell Lab Bench's three elements on both PCs. The host's session decides; the guest learns it from the chest's
// state (online_chest_codec.h) and the intermission's view.
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../adapters/re5/src/online_chest_card.h"
#include "../adapters/re5/src/online_chest_codec.h"
#include "../adapters/re5/src/online_intermission_codec.h"
#include "../adapters/re5/src/online_intermission_run.h"
#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_stage_ui.h"
#include "rm/run_resume.h"
#include "test_support.h"

#include <nlohmann/json.hpp>

using namespace rm;
using nlohmann::json;
using rmre5::online_run::HostSession;
namespace chest = rmre5::online_chest;
namespace im = rmre5::online_intermission;
namespace nativemenu = rmre5::nativemenu;

namespace {

constexpr std::uint16_t kPistol = 0x0102, kShotgun = 0x0104;
const json kCard = {{"id", "fidelity_card"}, {"name", "Fidelity Card"}, {"game_item", "0x0419"},
                    {"picture", "fidelity_card.png"}, {"chest_weapon_every", 3}, {"chest_weapon_rarity", "rare"}};

// The fixture's pistol and shotgun with game items and ten more guns; alpha and beta each with a build skin carrying the Fidelity
// Card, alpha one starting with both its guns (pistol, shotgun); a map of twelve chests, all of them stood each arena; chests as
// `chests` says, no keys.
ContentSources Sources(const json& chests, const json& refine = json()) {
    auto sources = test::EditFixture([&](json&, json& weapons, json& characters, json&, json& economy) {
        for (json& w : weapons["weapons"]) {
            if (w["id"] == "pistol") w["game_item"] = kPistol;
            if (w["id"] == "shotgun") w["game_item"] = kShotgun;
        }
        for (int i = 0; i < 10; ++i)
            weapons["weapons"].push_back(json{{"id", "gun" + std::to_string(i)}, {"name", "Gun " + std::to_string(i)},
                                              {"category", "rifle"}, {"game_item", 0x0111 + i}});
        characters["characters"][0]["skins"] = json::array({json{{"id", "alpha_base"}, {"name", "Base"}, {"costume_index", 0}},
                                                            json{{"id", "alpha_card"}, {"name", "Card"}, {"costume_index", 1},
                                                                 {"build", {{"charms", {kCard}}}}},
                                                            json{{"id", "alpha_two"}, {"name", "Two"}, {"costume_index", 2},
                                                                 {"build", {{"starting_weapon", "pistol"}, {"more_starting_weapons", {"shotgun"}}}}}});
        characters["characters"][1]["skins"] = json::array({json{{"id", "beta_base"}, {"name", "Base"}, {"costume_index", 0}},
                                                            json{{"id", "beta_card"}, {"name", "Card"}, {"costume_index", 1},
                                                                 {"build", {{"charms", {kCard}}}}}});
        economy["keys"] = {{"enabled", false}};
        economy["coop"]["max_players"] = 4;
        economy["chests"] = chests;
        if (!refine.is_null()) economy["refine"] = refine;
    });
    sources.maps = R"({"schema_version":1,"maps":[{"id":"arena","name":"Arena","stage":0,"points":[[1000,0,0],[0,0,1000]],
        "chests":[[0,0,1],[2,0,0],[3,0,0],[4,0,0],[5,0,0],[6,0,0],[7,0,0],[8,0,0],[9,0,0],[10,0,0],[11,0,0],[12,0,0]],
        "roster":[{"class":"uEm10","weight":1}]}]})";
    return sources;
}

json Chests(double weapon, double item = 0.0) {
    return {{"per_arena", 12}, {"supplies_base", 10}, {"supplies_per_arena", 0}, {"weapon_chance", weapon}, {"item_chance", item}};
}

// The seat's run's gun of that game item.
std::optional<WeaponInstance> GunOf(HostSession& host, int seat, std::uint16_t item) {
    std::optional<WeaponInstance> out;
    host.WithSeatRun(seat, [&](RunController& run) {
        for (const auto& w : run.state().weapons)
            if (const auto* base = run.content().FindWeapon(w.base_id); base && base->game_item == item) out = w;
    });
    return out;
}
std::size_t Guns(HostSession& host, int seat) {
    std::size_t n = 0;
    host.WithSeatRun(seat, [&](RunController& run) { n = run.state().weapons.size(); });
    return n;
}

// The chest's state as the host sends it after the guest's Open, through the wire to the guest.
chest::State Wired(const chest::State& s, std::uint8_t peer = 1) {
    const chest::Binding host{0, peer, 0x1111, 0x2222, s.epoch}, guest{peer, 0, 0x2222, 0x1111, s.epoch};
    chest::Packet packet{};
    REQUIRE(chest::Encode(host, s, packet));
    chest::State out;
    REQUIRE(chest::Decode(guest, packet, out));
    return out;
}
chest::State Said(const HostSession::ChestLoot& loot, unsigned site, std::uint32_t revision) {
    chest::State s{40, revision + 1, UINT64_C(0xFFF), UINT64_C(1) << site, revision, loot.outcome, loot.item, loot.count,
                   loot.supplies, loot.count ? revision : 0u};
    s.gunTier = loot.gunTier;
    s.refinedItem = loot.refinedItem;
    s.refinedTier = loot.refinedTier;
    s.charm = loot.charm;
    return s;
}

}  // namespace

TEST_CASE("Online chests: a chest's gun goes to its opener as solo's does, and the guest's card shows it", "[online][online_chest][chest_guns]") {
    const auto content = test::Load(Sources(Chests(1.0)));
    HostSession host(content, {}, Capabilities::All());
    REQUIRE(host.Start({"alpha", ""}, {"beta", ""}, 22, 0, 1.0).ok());
    REQUIRE(host.ChestSites() == UINT64_C(0xFFF));
    const int seat = GENERATE(0, 1);
    const std::size_t partnerGuns = Guns(host, 1 - seat);
    const auto loot = host.OpenChestSite(seat, 0, 40);
    REQUIRE(loot.outcome == chest::Outcome::Opened);
    // One gun, its tier said; no ammo beside it (a chest holds one or the other, as solo's).
    REQUIRE(chest::Gun(loot.item));
    CHECK(loot.count == 1);
    REQUIRE(loot.gunTier >= 1);
    CHECK(loot.supplies == 10);
    const auto gun = GunOf(host, seat, loot.item);
    REQUIRE(gun);  // the opener's run's own, its tier the one said
    CHECK(RarityIndex(gun->rarity) + 1 == loot.gunTier);
    CHECK(Guns(host, 1 - seat) == partnerGuns);  // never the partner's
    CHECK_FALSE(GunOf(host, 1 - seat, loot.item));
    REQUIRE(host.ChestDeliveryPending(seat));
    bool stored = true;
    REQUIRE(host.SettleChestItem(seat, 0, 1, &stored) == 0);  // it reached the grid
    CHECK_FALSE(stored);
    CHECK_FALSE(host.ChestDeliveryPending(seat));
    CHECK(host.Kept(seat).empty());
    CHECK(GunOf(host, seat, loot.item));

    // The guest is told on the wire, and its card is solo's: the gun in its tier's border and tag.
    const auto said = Wired(Said(loot, 0, 1));
    CHECK(said.item == loot.item);
    CHECK(said.count == 1);
    CHECK(said.gunTier == loot.gunTier);
    chest::Exchange guest;
    REQUIRE(guest.Accept(chest::State{40, 1, UINT64_C(0xFFF)}));
    REQUIRE(guest.Accept(chest::Request{40, 1, 0}));
    REQUIRE(guest.Accept(said));
    const auto card = chest::Card(*content, chest::ContentsOf(said), 1, said.supplies, false);
    REQUIRE(card.parts.size() == 2);
    CHECK(card.parts[0].item == loot.item);
    CHECK(card.parts[0].name == rmre5::intermission::UpperText(chest::GunOf(*content, loot.item)->name));
    CHECK(card.parts[0].tag == rmre5::intermission::UpperText(std::string(RarityName(gun->rarity))));
    CHECK(card.parts[0].argb == rmre5::intermission::RarityColour(RarityName(gun->rarity)));
    CHECK(card.parts[1].naira);
    CHECK(card.note.empty());

    // A gun the seat holds is never a chest's: each chest one more of the seat's own.
    for (unsigned site = 1; site < 4; ++site) {
        const auto more = host.OpenChestSite(seat, site, 41.0 + site);
        REQUIRE(chest::Gun(more.item));
        CHECK(more.item != loot.item);
        REQUIRE(host.SettleChestItem(seat, site, 1));
    }
}

TEST_CASE("Online chests: a chest's gun with no room goes to its opener's storage; with that full it is sold and leaves their run",
          "[online][online_chest][chest_guns][online_storage]") {
    const auto content = test::Load(Sources(Chests(1.0)));
    HostSession host(content, {}, Capabilities::All());
    REQUIRE(host.Start({"alpha", ""}, {"beta", ""}, 7, 0, 1.0).ok());
    const int seat = GENERATE(0, 1);
    // Eight guns with no room: each in the storage (a full magazine), still the run's.
    for (unsigned site = 0; site < HostSession::kKeptGuns; ++site) {
        const auto loot = host.OpenChestSite(seat, site, 40.0 + site);
        REQUIRE(chest::Gun(loot.item));
        bool stored = false;
        REQUIRE(host.SettleChestItem(seat, site, 0, &stored) == 0);
        CHECK(stored);
        CHECK(host.KeepsGun(seat, loot.item));
        CHECK(GunOf(host, seat, loot.item));
    }
    REQUIRE(host.Kept(seat).size() == HostSession::kKeptGuns);
    CHECK(host.Kept(seat).front().count == HostSession::kFullGun);
    CHECK(host.Kept(1 - seat).empty());
    // The ninth: sold at what selling it pays, to the team, and gone from the opener's run.
    const auto wallet = host.CombatHud(50)->supplies;
    const auto loot = host.OpenChestSite(seat, 8, 50);
    REQUIRE(chest::Gun(loot.item));
    REQUIRE(GunOf(host, seat, loot.item));
    std::int64_t sale = 0;
    host.WithSeatRun(seat, [&](RunController& run) { sale = run.SaleValue(loot.item, 1); });
    REQUIRE(sale > 0);
    bool stored = true;
    REQUIRE(host.SettleChestItem(seat, 8, 0, &stored) == sale);
    CHECK_FALSE(stored);
    CHECK_FALSE(GunOf(host, seat, loot.item));
    CHECK_FALSE(host.KeepsGun(seat, loot.item));
    CHECK(host.CombatHud(50)->supplies == wallet + loot.supplies + sale);
    CHECK_FALSE(host.SettleChestItem(seat, 8, 0));  // once
    // The guest's card says where it went.
    const auto card = chest::Card(*content, chest::ContentsOf(Wired(Said(loot, 8, 1))), 0, loot.supplies + sale, false);
    REQUIRE_FALSE(card.parts.empty());
    CHECK(card.parts[0].item == loot.item);
    CHECK(card.note == "SOLD");
    CHECK(chest::Card(*content, chest::ContentsOf(Wired(Said(loot, 8, 1))), 0, loot.supplies, true).note == "IN YOUR STORAGE");
}

TEST_CASE("Online chests: a chest's refine goes to the gun in its opener's hands, else their best gun, as solo's",
          "[online][online_chest][chest_guns]") {
    const auto content = test::Load(Sources(Chests(0.0), {{"chest_chance", 1.0},
        {"price", {{"common", 0}, {"uncommon", 400}, {"rare", 650}, {"epic", 1100}, {"legendary", 1600}}}}));
    HostSession host(content, {}, Capabilities::All());
    REQUIRE(host.Start({"alpha", "alpha_two"}, {"beta", ""}, 22, 0, 1.0).ok());
    // Alpha holds the pistol and the shotgun, both Common: without a gun in hand the refine goes to the best one (the shotgun,
    // RefineTarget's last of equals).
    auto loot = host.OpenChestSite(0, 0, 40);
    REQUIRE(loot.outcome == chest::Outcome::Opened);
    CHECK(loot.count == 0);
    CHECK(loot.refinedItem == kShotgun);
    CHECK(loot.refinedTier == RarityIndex(Rarity::Uncommon) + 1);
    CHECK(GunOf(host, 0, kShotgun)->rarity == Rarity::Uncommon);
    // The pistol in hand: the refine is the pistol's, though the shotgun is the better gun now.
    loot = host.OpenChestSite(0, 1, 41, kPistol);
    CHECK(loot.refinedItem == kPistol);
    CHECK(GunOf(host, 0, kPistol)->rarity == Rarity::Uncommon);
    CHECK(GunOf(host, 0, kShotgun)->rarity == Rarity::Uncommon);
    // In the guest's hands, from its Open: the guest's own pistol, never the host's.
    const auto before = GunOf(host, 0, kPistol)->rarity;
    loot = host.OpenChestSite(1, 2, 42, kPistol);
    CHECK(loot.refinedItem == kPistol);
    CHECK(GunOf(host, 1, kPistol)->rarity == Rarity::Uncommon);
    CHECK(GunOf(host, 0, kPistol)->rarity == before);
    // A gun in hand that is not the run's (a grenade, a gun it does not hold): the best gun, as solo's.
    loot = host.OpenChestSite(1, 3, 43, 0x0115);
    CHECK(loot.refinedItem == kPistol);
    CHECK(GunOf(host, 1, kPistol)->rarity == Rarity::Rare);

    // The guest's Open carries its gun in hand; the state its refine.
    const chest::Binding h{0, 1, 0x1111, 0x2222, 40}, g{1, 0, 0x2222, 0x1111, 40};
    chest::Packet packet{};
    chest::Request open{40, 1, 2, chest::Kind::Open, 0, 0, kPistol}, heard;
    REQUIRE(chest::Encode(g, open, packet));
    REQUIRE(chest::Decode(h, packet, heard));
    CHECK(heard.held == kPistol);
    CHECK_FALSE(chest::Encode(g, chest::Request{40, 1, 2, chest::Kind::Open, 0, 0, 0x0106}, packet));   // a grenade is no gun
    CHECK_FALSE(chest::Encode(g, chest::Request{40, 2, 2, chest::Kind::Receipt, 1, 1, kPistol}, packet));  // only an Open's
    const auto said = Wired(Said(loot, 3, 1));
    CHECK(said.refinedItem == kPistol);
    CHECK(said.refinedTier == RarityIndex(Rarity::Rare) + 1);
    const auto card = chest::Card(*content, chest::ContentsOf(said), 0, said.supplies, false);
    REQUIRE(card.parts.size() == 2);
    CHECK(card.parts[0].item == kPistol);
    CHECK(card.parts[0].name == "PISTOL TO RARE");
    CHECK(card.parts[0].tag == "REFINED");
    CHECK(card.parts[0].argb == rmre5::intermission::RarityColour("rare"));
    CHECK(chest::CardLine(card) == "REFINED PISTOL TO RARE, " + rm::NairaText(10));
}

// With each player's own Naira a sold chest gun pays its seller alone, as every other online gun sale (second read, 2026-12-28):
// the chest's own Naira is still the team's, half each.
TEST_CASE("Online chests: with own wallets a chest gun with no room is sold into its opener's wallet alone",
          "[online][online_chest][chest_guns][online_storage]") {
    const auto content = test::Load(Sources(Chests(1.0)));
    HostSession host(content, {}, Capabilities::All());
    REQUIRE(host.SetOwnWallets(true).ok());
    REQUIRE(host.Start({"alpha", ""}, {"beta", ""}, 7, 0, 1.0).ok());
    const int seat = GENERATE(0, 1);
    for (unsigned site = 0; site < HostSession::kKeptGuns; ++site) {
        (void)host.OpenChestSite(seat, site, 40.0 + site);
        REQUIRE(host.SettleChestItem(seat, site, 0) == 0);  // into the storage
    }
    const std::int64_t mine0 = host.SeatSupplies(seat), theirs0 = host.SeatSupplies(1 - seat);
    const auto loot = host.OpenChestSite(seat, 8, 50);
    REQUIRE(chest::Gun(loot.item));
    const std::int64_t mine = host.SeatSupplies(seat), theirs = host.SeatSupplies(1 - seat);
    CHECK((mine - mine0) + (theirs - theirs0) == 10);  // the chest's Naira: the team's
    CHECK(loot.supplies == mine - mine0);
    CHECK(Wired(Said(loot, 8, 1)).supplies == 5);
    std::int64_t sale = 0;
    host.WithSeatRun(seat, [&](RunController& run) { sale = run.SaleValue(loot.item, 1); });
    REQUIRE(sale > 0);
    REQUIRE(host.SettleChestItem(seat, 8, 0) == sale);
    CHECK(host.SeatSupplies(seat) == mine + sale);
    CHECK(host.SeatSupplies(1 - seat) == theirs);
}

TEST_CASE("Online chests: the Fidelity Card's every third chest holds a gun, each carrier counting their own chests",
          "[online][online_chest][chest_guns][charms]") {
    const auto content = test::Load(Sources(Chests(0.0)));
    const CharmDef* card = nullptr;
    for (const auto& s : content->FindCharacter("alpha")->skins)
        for (const auto& c : s.build.charms) card = &c;
    REQUIRE(card);
    CHECK(rmre5::online_run::CharmPlaysOnline(*card));  // its chests count online (both PCs tell what they carry)
    HostSession host(content, {}, Capabilities::All());
    REQUIRE(host.Start({"alpha", "alpha_card"}, {"beta", "beta_card"}, 22, 0, 1.0).ok());
    for (int seat = 0; seat < 2; ++seat)
        REQUIRE(host.WithSeatRun(seat, [](RunController& run) { run.SetCarriedCharms({"fidelity_card"}); }));
    unsigned site = 0;
    const auto open = [&](int seat) {
        const auto loot = host.OpenChestSite(seat, site, 40.0 + site);
        REQUIRE(loot.outcome == chest::Outcome::Opened);
        if (loot.count) REQUIRE(host.SettleChestItem(seat, site, loot.count));
        ++site;
        return loot;
    };
    // Two each: no gun yet (the fixture's chests hold none of their own).
    for (int n = 0; n < 2; ++n) {
        for (int seat = 0; seat < 2; ++seat) {
            const auto loot = open(seat);
            CHECK(loot.count == 0);
            CHECK_FALSE(loot.charm);
        }
    }
    // The host's third: its gun, at least Rare, the partner's count untouched.
    auto loot = open(0);
    REQUIRE(chest::Gun(loot.item));
    CHECK(loot.charm);
    CHECK(loot.gunTier >= RarityIndex(Rarity::Rare) + 1);
    REQUIRE(GunOf(host, 0, loot.item));
    int partner = 0;
    host.WithSeatRun(1, [&](RunController& run) { partner = run.state().charm_chests; });
    CHECK(partner == 2);
    // Both counts go on with a continued run (CONTINUE ONLINE RUN, a stuck reload, a left fight's redo): each seat's own.
    RunState back;
    REQUIRE(ParseRunResume(SerializeRunResume(host.controller()->state()), back).ok());
    CHECK(back.charm_chests == 3);
    REQUIRE(back.seats.size() >= 2);
    CHECK(back.seats[1].charm_chests == 2);
    // The guest's own third: theirs.
    loot = open(1);
    REQUIRE(chest::Gun(loot.item));
    CHECK(loot.charm);
    REQUIRE(GunOf(host, 1, loot.item));
    // Its card names the card, as solo's note does.
    const auto said = Wired(Said(loot, site - 1, 1));
    CHECK(said.charm);
    CHECK(chest::Card(*content, chest::ContentsOf(said), 1, said.supplies, false).note == "FIDELITY CARD");
    // Not carried: not counted, no gun.
    REQUIRE(host.WithSeatRun(0, [](RunController& run) { run.SetCarriedCharms({}); }));
    for (int n = 0; n < 3; ++n) {
        loot = open(0);
        CHECK(loot.count == 0);
        CHECK_FALSE(loot.charm);
    }
}

TEST_CASE("Online chests: a chest's gun, refine and charm on the wire, said once", "[online][online_chest][chest_guns]") {
    const chest::Binding h{4, 9, 345, 678, 12}, g{9, 4, 678, 345, 12};
    chest::Exchange owner, host;
    chest::Packet packet{};
    const chest::State initial{12, 1, 18};
    REQUIRE(host.Accept(initial));
    REQUIRE(owner.Accept(initial));
    const chest::Request open{12, 1, 4, chest::Kind::Open, 0, 0, kPistol};
    REQUIRE(owner.Accept(open));
    REQUIRE(host.Accept(open));
    chest::State gun{12, 2, 18, 16, 1, chest::Outcome::Opened, 0x0115, 1, 10, 1};
    gun.gunTier = 3;
    gun.refinedItem = kPistol;
    gun.refinedTier = 2;
    gun.charm = true;
    REQUIRE(chest::Encode(h, gun, packet));
    chest::State heard;
    REQUIRE(chest::Decode(g, packet, heard));
    CHECK(heard == gun);
    REQUIRE(host.Accept(gun));
    REQUIRE(owner.Accept(heard));
    REQUIRE(owner.Accept(heard));  // said again: the same
    auto changed = gun;
    ++changed.revision;
    changed.gunTier = 4;
    CHECK_FALSE(owner.Accept(changed));  // the same answer never changes
    changed = gun;
    ++changed.revision;
    changed.charm = false;
    CHECK_FALSE(owner.Accept(changed));
    // What a state may say: a gun is one with its tier; a tier needs a gun; a refine its gun and tier.
    auto bad = gun;
    bad.count = 2;
    CHECK_FALSE(chest::Encode(h, bad, packet));
    bad = gun;
    bad.gunTier = 0;
    CHECK_FALSE(chest::Encode(h, bad, packet));
    bad = gun;
    bad.gunTier = 7;
    CHECK_FALSE(chest::Encode(h, bad, packet));
    bad = gun;
    bad.item = 0x0201;
    bad.count = 6;
    CHECK_FALSE(chest::Encode(h, bad, packet));  // ammo has no tier
    bad = gun;
    bad.refinedTier = 0;
    CHECK_FALSE(chest::Encode(h, bad, packet));
    bad = gun;
    bad.refinedItem = 0x0201;
    CHECK_FALSE(chest::Encode(h, bad, packet));
    bad = chest::State{12, 2, 18, 16, 1, chest::Outcome::Locked};
    bad.charm = true;
    CHECK_FALSE(chest::Encode(h, bad, packet));
    // The receipt for a gun that went to the storage: one gun, its state's loot cleared.
    const chest::Request receipt{12, 2, 4, chest::Kind::Receipt, 1, 0};
    REQUIRE(owner.Accept(receipt));
    REQUIRE(host.Accept(receipt));
    chest::State settled{12, 3, 18, 16, 2, chest::Outcome::Opened, 0, 0, 10, 0, true};
    REQUIRE(host.Accept(settled));
    REQUIRE(chest::Encode(h, settled, packet));
    REQUIRE(chest::Decode(g, packet, heard));
    REQUIRE(owner.Accept(heard));
    CHECK(owner.state->stored);
}

TEST_CASE("Online: the Tricell Lab Bench's three elements and a random one on the guest's screen, as solo's",
          "[online][online_stage_ui][online_upgrades][chest_guns]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    rmre5::online_stage_ui::Model ui;
    REQUIRE(ui.BeginResults(10, 1, 20, "CLEAR"));
    ui.SetArenaContext(loaded.content, "P2 - Sheva", 1, "");
    REQUIRE(ui.EnableIntermission(10, 1));
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.ConfirmResultsReady(10, 1, 20));
    std::array<rmre5::online_reward::Offer, rmre5::online_reward::kMaxChoices> offers{{{"supplies", "supplies", "50 SUPPLIES", "", ""}}};
    REQUIRE(ui.SetOffers(10, 1, 30, offers, 1));
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchRewards, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.ResolveReward(10, 1, 30, 0, true));

    im::View v;
    v.epoch = 10; v.revision = 3; v.phase = im::Phase::Pick; v.supplies = 900;
    v.count = 4;
    v.rows[0] = {im::Kind::ChooseElement, 0, true, "Incendiary", "", "m92f", 0, 0x0102, im::ElementCode(0, false)};
    v.rows[1] = {im::Kind::ChooseElement, 1, true, "Shock", "", "m92f", 0, 0x0102, im::ElementCode(1, false)};
    v.rows[2] = {im::Kind::ChooseElement, 2, true, "Toxic", "", "m92f", 0, 0x0102, im::ElementCode(4, false)};
    v.rows[3] = {im::Kind::ChooseElement, im::kRandomElement, true, "RANDOM ELEMENT", "", "m92f", 0, 0x0102, 0};
    REQUIRE(im::wire::ValidView(v));
    REQUIRE(ui.ShowIntermission(10, 1, v));
    const auto screen = ui.Build(nativemenu::ScreenId::MatchShop);
    CHECK(screen.header == "CHOOSE AN ELEMENT   M92F");
    REQUIRE(screen.items.size() == 4);
    CHECK(screen.items[0].label.rfind("INCENDIARY", 0) == 0);
    CHECK(screen.items[1].label.rfind("SHOCK", 0) == 0);
    CHECK(screen.items[2].label.rfind("TOXIC", 0) == 0);
    CHECK(screen.items[3].label == "RANDOM ELEMENT");
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchShop, 2).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.PendingIntermissionAction());
    CHECK(ui.PendingIntermissionAction()->kind == im::Kind::ChooseElement);
    CHECK(ui.PendingIntermissionAction()->choice == 2);  // the third element, not the random one
    CHECK(im::kRandomElement == 3);
}

// Discord 1587527121151201320 ("Clock (Chests) always give the contents to the host", 2026-12-29): the game breaks every statue
// on the host's PC, the guest's too (the guest's open is sent to the host and opened there for the guest's slot), and the host's
// PC took each break as its own player's, so the guest's Open of its own chest came back "already opened". Each PC now claims
// only its own player's break (online_chest::BrokeBy, the pickup's opener); the partner's PC asks for the partner's.
TEST_CASE("Online chests: a chest is its opener's, though the host's PC breaks the guest's statues too", "[online][online_chest]") {
    // Each PC's units: its own player and its copy of the partner's.
    constexpr std::uintptr_t hostPlayer = 0x1000, guestOnHost = 0x2000, guestPlayer = 0x3000, hostOnGuest = 0x4000;
    CHECK(chest::BrokeBy(guestOnHost, hostPlayer, hostPlayer) == chest::Breaker::Partner);  // the host's PC leaves the guest's
    CHECK(chest::BrokeBy(guestPlayer, guestPlayer, guestPlayer) == chest::Breaker::Mine);   // ... which the guest's PC asks for
    CHECK(chest::BrokeBy(hostPlayer, hostPlayer, hostPlayer) == chest::Breaker::Mine);
    CHECK(chest::BrokeBy(hostOnGuest, guestPlayer, guestPlayer) == chest::Breaker::Partner);
    CHECK(chest::BrokeBy(0, hostPlayer, hostPlayer) == chest::Breaker::Mine);            // an unread opener: this PC's, as before
    CHECK(chest::BrokeBy(hostPlayer, 0x9000, hostPlayer) == chest::Breaker::Mine);       // this PC's player now, whatever the arena began with

    // The host's run as the two PCs drive it (online_arena_chests.inc): a break is opened for a seat only by that seat's PC.
    const auto content = test::Load(Sources(Chests(1.0)));
    HostSession host(content, {}, Capabilities::All());
    REQUIRE(host.Start({"alpha", ""}, {"beta", ""}, 22, 0, 1.0).ok());
    auto breaks = [&](int pc, std::uintptr_t opener, unsigned site, double now) -> std::optional<HostSession::ChestLoot> {
        const std::uintptr_t mine = pc == 0 ? hostPlayer : guestPlayer;
        if (chest::BrokeBy(opener, mine, mine) == chest::Breaker::Partner) return std::nullopt;
        return host.OpenChestSite(pc, site, now);
    };
    const std::size_t hostGuns = Guns(host, 0);
    // The guest breaks site 2: the host's PC sees it first (its statue breaks before the guest's Open arrives) and leaves it.
    CHECK_FALSE(breaks(0, guestOnHost, 2, 40.0));
    CHECK_FALSE(host.ChestDeliveryPending(0));
    const auto guests = breaks(1, guestPlayer, 2, 40.2);
    REQUIRE(guests);
    REQUIRE(guests->outcome == chest::Outcome::Opened);
    REQUIRE(chest::Gun(guests->item));
    CHECK(GunOf(host, 1, guests->item));        // the guest's run's gun
    CHECK_FALSE(GunOf(host, 0, guests->item));  // never the host's
    CHECK(Guns(host, 0) == hostGuns);
    CHECK(host.ChestDeliveryPending(1));
    CHECK_FALSE(host.ChestDeliveryPending(0));
    CHECK(host.OpenedChests() & (UINT64_C(1) << 2));
    // The guest hears its own loot on the wire, as its card says it.
    const auto said = Wired(Said(*guests, 2, 1));
    CHECK(said.outcome == chest::Outcome::Opened);
    CHECK(said.item == guests->item);
    CHECK(said.count == 1);
    REQUIRE(host.SettleChestItem(1, 2, 1));

    // The host breaks site 3: the guest's PC sees it too and leaves it; the host's own.
    CHECK_FALSE(breaks(1, hostOnGuest, 3, 41.0));
    const auto hosts = breaks(0, hostPlayer, 3, 41.0);
    REQUIRE(hosts);
    REQUIRE(hosts->outcome == chest::Outcome::Opened);
    CHECK(GunOf(host, 0, hosts->item));
    CHECK_FALSE(host.ChestDeliveryPending(1));
    REQUIRE(host.SettleChestItem(0, 3, 1));
    // Once opened, a late Open of the same chest is the partner's already (each chest once).
    CHECK(host.OpenChestSite(0, 2, 42.0).outcome == chest::Outcome::AlreadyOpened);
    CHECK(host.OpenChestSite(1, 3, 42.0).outcome == chest::Outcome::AlreadyOpened);
}

TEST_CASE("an online chest card shows the opener's actual purse credit", "[online][online_chest][coop]") {
    auto options = Chests(0.0);
    options["supplies_base"] = 800;
    const auto content = test::Load(Sources(options));
    for (const int players : {2, 3, 4}) {
        for (const bool own : {false, true}) {
            CAPTURE(players, own);
            HostSession host(content, {}, Capabilities::All());
            REQUIRE(host.SetOwnWallets(own).ok());
            using rmre5::online_run::Player;
            std::vector<Player> guests(static_cast<std::size_t>(players - 1), Player{"beta", ""});
            REQUIRE(host.StartGroup({"alpha", ""}, guests, 7, 0, 1.0).ok());
            for (int seat = 0; seat < players; ++seat) {
                CAPTURE(seat);
                const auto before = host.SeatSupplies(seat);
                const auto site = static_cast<unsigned>(seat);
                const auto loot = host.OpenChestSite(seat, site, 40.0 + seat);
                REQUIRE(loot.outcome == chest::Outcome::Opened);
                const auto credited = host.SeatSupplies(seat) - before;
                CHECK(credited == (own ? 800 / players + 800 % players : 800));
                CHECK(loot.supplies == credited);
                const auto receipt = Said(loot, site, 1);
                const auto shown = seat ? Wired(receipt, static_cast<std::uint8_t>(seat)) : receipt;
                CHECK(shown.supplies == credited);
                const auto card = chest::Card(*content, chest::ContentsOf(shown), 0, shown.supplies, false);
                REQUIRE_FALSE(card.parts.empty());
                CHECK(card.parts.back().name == rm::NairaText(credited));
                CHECK(host.OpenChestSite(seat, site, 41.0 + seat).outcome == chest::Outcome::AlreadyOpened);
                CHECK(host.SeatSupplies(seat) == before + credited);
            }
        }
    }
}

TEST_CASE("group chest claims identify the opener without sending their loot to the other guests", "[online][online_chest][coop]") {
    chest::State s{40, 1, UINT64_C(0x8000000000000003)};
    chest::Exchange observer;
    REQUIRE(observer.Accept(Wired(s)));
    s.revision++;
    s.opened = UINT64_C(0x8000000000000001);
    s.claims = {1, 0, 0, 64};
    const auto other = Wired(s, 2);
    REQUIRE(observer.Accept(other));
    CHECK(other.claims == s.claims);
    CHECK_FALSE(other.receipt);
    CHECK_FALSE(other.item);
    CHECK(other.outcome == chest::Outcome::None);
    s.revision++;
    s.claims[2] = 64;
    CHECK_FALSE(chest::Valid(s));
    s.claims[2] = 65;
    CHECK_FALSE(chest::Valid(s));
    s.claims[2] = 2;
    CHECK_FALSE(chest::Valid(s));
    s.opened |= 2;
    REQUIRE(observer.Accept(Wired(s)));
    s.revision++;
    std::swap(s.claims[0], s.claims[3]);
    CHECK_FALSE(observer.Accept(Wired(s)));
}
