// A gun's traits on the online wire (2026-12-20, the "Online: the same run as solo" workshop, desk next-online-work, R1
// "solo"): the host sends each gun's tier, element and affixes, each PC writes solo's lines from them; the shop's view
// (format 12: twenty rows, their tiers and guns, the restocks, the guns' tiers, the sale share) and the reward offer carry them.
#include <array>
#include <limits>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_intermission_codec.h"
#include "../adapters/re5/src/online_reward_codec.h"
#include "rm/upgrade_stats.h"
#include "test_support.h"

namespace ot = rmre5::online_traits;

namespace {
rm::WeaponInstance HeldGun() {
    rm::WeaponInstance w;
    w.instance_id = "w7";
    w.base_id = "m92f";
    w.rarity = rm::Rarity::Rare;
    w.affixes = {{rm::AffixKind::DamagePct, 12.5, 0.0, ""}, {rm::AffixKind::LowHpTargetDamagePct, 20.0, 0.3, ""}};
    return w;
}
rm::WeaponInstance RefinedGun() {
    rm::WeaponInstance w = HeldGun();
    w.rarity = rm::Rarity::Epic;
    w.affixes[0].value = 18.0;
    w.affixes.push_back({rm::AffixKind::CritChance, 0.05, 0.0, ""});
    w.element_offer = {rm::Element::Shock, rm::Element::Cryo};
    return w;
}
rm::WeaponInstance LegendaryGun() {
    rm::WeaponInstance w = HeldGun();
    w.rarity = rm::Rarity::Legendary;
    w.elements = {rm::Element::Incendiary};
    w.element_evolved = true;
    w.affixes.push_back({rm::AffixKind::UniqueBloodthirst, 0.05, 0.0, "bloodthirst"});
    return w;
}
std::string Joined(const std::vector<std::string>& lines) {
    std::string out;
    for (const std::string& line : lines) out += (out.empty() ? "" : "; ") + line;
    return out;
}
const rmre5::online_inventory::Binding kHost{0, 1, 10, 20, 30};
const rmre5::online_inventory::Binding kGuest{1, 0, 20, 10, 30};
}  // namespace

TEST_CASE("A gun's traits cross the wire as the host's run holds them, and each PC writes solo's lines", "[online][online_traits]") {
    auto loaded = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(loaded.ok());
    const rm::Content& content = *loaded.content;
    for (const rm::WeaponInstance& w : {HeldGun(), RefinedGun(), LegendaryGun()}) {
        const ot::Gun gun = ot::FromWeapon(w);
        REQUIRE(gun.known);
        REQUIRE(ot::Valid(gun));
        std::array<std::uint8_t, 512> bytes{};
        std::uint8_t* p = bytes.data();
        REQUIRE(ot::Put(p, bytes.data() + bytes.size(), gun));
        CHECK(static_cast<std::size_t>(p - bytes.data()) == ot::Size(gun));
        const std::uint8_t* q = bytes.data();
        ot::Gun back;
        REQUIRE(ot::Get(q, bytes.data() + bytes.size(), back));
        CHECK(q == p);
        CHECK(back == gun);
        // Each PC's lines are solo's for the host's gun (its own content, the same on both).
        CHECK(ot::Detail(back, content) == Joined(rm::WeaponLines(w, content)));
        // No room for it: nothing written.
        std::uint8_t* r = bytes.data();
        CHECK_FALSE(ot::Put(r, bytes.data() + ot::Size(gun) - 1, gun));
        CHECK(r == bytes.data());
    }
    // A refine's parts as solo's: its growth, its new bonus, its element.
    const rm::WeaponInstance held = HeldGun(), refined = RefinedGun();
    const rm::RefineSummary online = ot::Refine(ot::FromWeapon(held), ot::FromWeapon(refined), content);
    const rm::RefineSummary solo = rm::DescribeRefine(&held, refined, content);
    CHECK(rm::RefineText(online, content, true, "") == rm::RefineText(solo, content, true, ""));
    CHECK(online.from == rm::Rarity::Rare);
    CHECK(online.to == rm::Rarity::Epic);
    CHECK(online.grow.size() == solo.grow.size());
    CHECK_FALSE(online.grow.empty());
    CHECK(online.gains.size() == solo.gains.size());
    CHECK_FALSE(online.gains.empty());
    CHECK(online.element == solo.element);
    CHECK(online.element_choice == solo.element_choice);
    // The gun as held not known (bought before this PC saw it): nothing grows, as solo's with none.
    const rm::RefineSummary blind = ot::Refine(ot::Gun{}, ot::FromWeapon(refined), content);
    CHECK(rm::RefineText(blind, content, true, "") == rm::RefineText(rm::DescribeRefine(nullptr, refined, content), content, true, ""));
    // More than the wire carries: no traits (its row keeps its text).
    rm::WeaponInstance crowded = LegendaryGun();
    crowded.affixes.resize(ot::kMaxAffixes + 1, crowded.affixes.front());
    CHECK_FALSE(ot::FromWeapon(crowded).known);
    CHECK(ot::Detail(ot::Gun{}, content) == "no affixes");
}

TEST_CASE("Trait bytes that Put would not write are refused", "[online][online_traits]") {
    using Bytes = std::array<std::uint8_t, 128>;
    const auto reads = [](Bytes b, std::size_t length) {
        const std::uint8_t* q = b.data();
        ot::Gun out;
        return ot::Get(q, b.data() + length, out);
    };
    Bytes bytes{};
    std::uint8_t* p = bytes.data();
    REQUIRE(ot::Put(p, bytes.data() + bytes.size(), ot::FromWeapon(HeldGun())));
    // rarity, flags, no elements, no offer, two affixes: the first without a threshold (11 bytes from 5), the second with
    // one (19 from 16: kind, flags, length, its value at 19, its threshold at 27).
    const std::size_t size = static_cast<std::size_t>(p - bytes.data());
    REQUIRE(size == 35);
    CHECK(reads(bytes, size));
    CHECK_FALSE(reads(bytes, size - 1));  // cut short
    Bytes odd = bytes;
    odd[0] = static_cast<std::uint8_t>(rm::kRarityCount);  // no such tier
    CHECK_FALSE(reads(odd, size));
    odd = bytes;
    odd[1] = 2;  // a flag it has not
    CHECK_FALSE(reads(odd, size));
    odd = bytes;
    odd[2] = 3;  // three elements
    CHECK_FALSE(reads(odd, size));
    odd = bytes;
    odd[4] = static_cast<std::uint8_t>(ot::kMaxAffixes + 1);
    CHECK_FALSE(reads(odd, size));
    odd = bytes;
    odd[5] = static_cast<std::uint8_t>(ot::kLastAffixKind + 1);  // no such affix
    CHECK_FALSE(reads(odd, size));
    odd = bytes;
    odd[6] = 2;
    CHECK_FALSE(reads(odd, size));
    odd = bytes;
    std::fill(odd.begin() + 27, odd.begin() + 35, std::uint8_t{0});  // a threshold flagged with none
    CHECK_FALSE(reads(odd, size));
    odd = bytes;
    ot::Put64(odd.data() + 8, std::numeric_limits<double>::quiet_NaN());  // a value that is no number
    CHECK_FALSE(reads(odd, size));
    // An element past the five.
    Bytes withElement{};
    p = withElement.data();
    REQUIRE(ot::Put(p, withElement.data() + withElement.size(), ot::FromWeapon(LegendaryGun())));
    const std::size_t elementSize = static_cast<std::size_t>(p - withElement.data());
    REQUIRE(withElement[2] == 1);
    CHECK(reads(withElement, elementSize));
    withElement[3] = ot::kElementKinds;
    CHECK_FALSE(reads(withElement, elementSize));
}

TEST_CASE("Format 12's shop view carries twenty rows with their tiers and guns, the restocks, the guns' tiers and the sale share",
          "[online][online_intermission]") {
    namespace im = rmre5::online_intermission;
    namespace w = rmre5::online_intermission::wire;
    im::View view;
    view.epoch = 30;
    view.revision = 4;
    view.phase = im::Phase::Shop;
    view.supplies = 5000;
    view.count = im::kMaxRows;
    for (std::size_t i = 0; i < im::kMaxRows; ++i)
        view.rows[i] = {im::Kind::Purchase, static_cast<std::uint8_t>(i), true, "AMMO " + std::to_string(i), "Ammo", "handgun_ammo", 40, 0x0201, 30};
    view.rows[0] = {im::Kind::Purchase, 0, true, "M92F", "Rare gun", "m92f", 900, 0x0102, 1};
    view.rows[0].rarity = 3;  // Rare (its index plus one)
    view.rows[0].gun = ot::FromWeapon(HeldGun());
    view.rows[1] = {im::Kind::Upgrade, 1, true, "Refine M92F", "Becomes Epic.", "", 1200, 0x0102, 0};
    view.rows[1].rarity = 4;
    view.rows[1].gun = ot::FromWeapon(HeldGun());
    view.rows[1].refined = ot::FromWeapon(RefinedGun());
    view.rows[2] = {im::Kind::Upgrade, 2, true, "Bolt to Lv 2", "Stronger.", "skill/bolt", 800};
    view.rows[3].rarity = 1;  // a Common item
    view.rows[19] = {im::Kind::Reroll, 0, true, "NEW STOCK", "Replace your current offers."};
    view.freeRestocks = 2;
    view.gunTierCount = 2;
    view.gunTiers[0] = {0x02, 2};
    view.gunTiers[1] = {0x10, 4};
    view.salePercent = 60;
    REQUIRE(w::ValidView(view));
    CHECK(im::SkillIconOf(view.rows[2].catalogId) == "bolt");
    w::ViewPackets packets{};
    REQUIRE(w::EncodeView(kHost, view, packets));
    w::ViewInbox inbox;
    for (const auto& packet : packets) REQUIRE(inbox.Accept(kGuest, packet));
    REQUIRE(inbox.Latest());
    CHECK(*inbox.Latest() == view);
    CHECK(inbox.Latest()->rows[1].refined == ot::FromWeapon(RefinedGun()));
    // Emptied in place (the arena's reset): nothing kept, and the same view assembles again.
    inbox.Clear();
    CHECK_FALSE(inbox.Latest());
    for (const auto& packet : packets) REQUIRE(inbox.Accept(kGuest, packet));
    REQUIRE(inbox.Latest());
    CHECK(*inbox.Latest() == view);

    auto bad = view;
    bad.rows[3].refined = ot::FromWeapon(RefinedGun());  // a refined gun on an item for sale
    CHECK_FALSE(w::ValidView(bad));
    bad = view;
    bad.rows[19].gun = ot::FromWeapon(HeldGun());  // a gun on NEW STOCK
    CHECK_FALSE(w::ValidView(bad));
    bad = view;
    bad.rows[0].rarity = static_cast<std::uint8_t>(rm::kRarityCount + 1);
    CHECK_FALSE(w::ValidView(bad));
    bad = view;
    bad.salePercent = 40;
    CHECK_FALSE(w::ValidView(bad));
    bad.salePercent = 101;
    CHECK_FALSE(w::ValidView(bad));
    bad = view;
    bad.gunTiers[1].gun = 0x02;  // the same gun twice
    CHECK_FALSE(w::ValidView(bad));
    bad = view;
    bad.gunTiers[2] = {0x09, 1};  // past the count
    CHECK_FALSE(w::ValidView(bad));
    bad = view;
    bad.gunTiers[0].rarity = static_cast<std::uint8_t>(rm::kRarityCount);
    CHECK_FALSE(w::ValidView(bad));
    im::View route;
    route.epoch = 30;
    route.revision = 1;
    route.phase = im::Phase::Route;
    CHECK(w::ValidView(route));
    route.freeRestocks = 1;  // only the shop has restocks
    CHECK_FALSE(w::ValidView(route));

    // A byte after the traits (before the destination's) set: the whole view is refused.
    auto next = view;
    next.revision = 5;
    w::ViewPackets changed{};
    REQUIRE(w::EncodeView(kHost, next, changed));
    changed.back()[w::kHeader + w::kChunk - 2] = 1;
    w::ViewInbox strict;
    for (std::size_t i = 0; i + 1 < changed.size(); ++i) REQUIRE(strict.Accept(kGuest, changed[i]));
    CHECK_FALSE(strict.Accept(kGuest, changed.back()));
    CHECK_FALSE(strict.Latest());
}

TEST_CASE("Guns' traits that do not fit the view drop from its last rows, which keep their text", "[online][online_intermission]") {
    namespace im = rmre5::online_intermission;
    namespace w = rmre5::online_intermission::wire;
    rm::WeaponInstance big = LegendaryGun();
    big.affixes.clear();
    for (std::size_t i = 0; i < ot::kMaxAffixes; ++i)
        big.affixes.push_back({rm::AffixKind::UniqueBloodthirst, 0.05, 0.25, std::string(ot::kUniqueLimit, 'b')});
    const ot::Gun heavy = ot::FromWeapon(big);
    REQUIRE(heavy.known);
    im::View view;
    view.epoch = 30;
    view.revision = 1;
    view.phase = im::Phase::Shop;
    view.count = im::kMaxRows;
    for (std::size_t i = 0; i < im::kMaxRows; ++i) {
        view.rows[i] = {im::Kind::Purchase, static_cast<std::uint8_t>(i), true, "GUN", "Every trait", "m92f", 900, 0x0102, 1};
        view.rows[i].gun = heavy;
    }
    CHECK(w::TraitsBytes(view) > w::kTraitsRoom);
    CHECK_FALSE(w::ValidView(view));
    w::FitTraits(view);
    CHECK(w::TraitsBytes(view) <= w::kTraitsRoom);
    CHECK(view.rows[0].gun == heavy);
    CHECK_FALSE(view.rows[im::kMaxRows - 1].gun.known);
    CHECK(view.rows[im::kMaxRows - 1].detail == "Every trait");
    REQUIRE(w::ValidView(view));
    w::ViewPackets packets{};
    REQUIRE(w::EncodeView(kHost, view, packets));
    w::ViewInbox inbox;
    for (const auto& packet : packets) REQUIRE(inbox.Accept(kGuest, packet));
    REQUIRE(inbox.Latest());
    CHECK(*inbox.Latest() == view);
}

TEST_CASE("A reward offer carries one offer's gun traits: a refine's gun as held and refined, or a gun's own", "[online][online_reward]") {
    namespace orw = rmre5::online_reward;
    orw::Message m;
    m.senderSlot = 0;
    m.ownerSlot = 1;
    m.type = orw::Type::Offers;
    m.senderChallenge = 10;
    m.recipientChallenge = 20;
    m.epoch = 30;
    m.offerId = 55;
    m.count = 3;
    m.offers[0] = {"perk", "fast_reload", "Fast Reload", "Reload faster.", "Common"};
    m.offers[1] = {"refine", "m92f", "Refine M92F", "Becomes Epic.", "Epic", ot::FromWeapon(HeldGun()), ot::FromWeapon(RefinedGun())};
    m.offers[2] = {"weapon", "m92f", "M92F", "Rare gun", "Rare"};
    REQUIRE(orw::Valid(m));
    orw::Packet bytes{};
    REQUIRE(orw::Encode(m, bytes));
    orw::Message back;
    REQUIRE(orw::Decode(bytes.data(), bytes.size(), back));
    CHECK(back.offers == m.offers);
    // A byte after the traits: refused.
    auto odd = bytes;
    odd.back() = 1;
    CHECK_FALSE(orw::Decode(odd.data(), odd.size(), back));
    // The refined gun alone (the gun as held unknown) goes too.
    auto alone = m;
    alone.offers[1].gun = {};
    REQUIRE(orw::Encode(alone, bytes));
    REQUIRE(orw::Decode(bytes.data(), bytes.size(), back));
    CHECK(back.offers == alone.offers);
    // A gun's own.
    auto gun = m;
    gun.offers[1] = {"item", "handgun_ammo", "Handgun Ammo x30", "Inventory item", ""};
    gun.offers[2].gun = ot::FromWeapon(LegendaryGun());
    REQUIRE(orw::Encode(gun, bytes));
    REQUIRE(orw::Decode(bytes.data(), bytes.size(), back));
    CHECK(back.offers == gun.offers);
    // One offer's traits at most; none on a perk; a held gun only beside its refined one; a refined gun only on a refine.
    auto two = m;
    two.offers[2].gun = ot::FromWeapon(HeldGun());
    CHECK_FALSE(orw::Valid(two));
    auto perk = gun;
    perk.offers[2].gun = {};
    perk.offers[0].gun = ot::FromWeapon(HeldGun());
    CHECK_FALSE(orw::Valid(perk));
    auto heldOnly = m;
    heldOnly.offers[1].refined = {};
    CHECK_FALSE(orw::Valid(heldOnly));
    auto refinedGun = gun;
    refinedGun.offers[2].refined = ot::FromWeapon(RefinedGun());
    CHECK_FALSE(orw::Valid(refinedGun));
    // More than the room after the rows.
    rm::WeaponInstance big = LegendaryGun();
    big.affixes.assign(ot::kMaxAffixes, {rm::AffixKind::UniqueBloodthirst, 0.05, 0.25, std::string(ot::kUniqueLimit, 'b')});
    auto huge = m;
    huge.offers[1].gun = ot::FromWeapon(big);
    REQUIRE(huge.offers[1].gun.known);
    CHECK_FALSE(orw::Valid(huge));
}
