// Solo's boss-arena rewards online (desk online-2: the Online: Next Moves workshop's o-parity, "named guns as rewards after a
// boss or a champion (Red9 and the rest), and the refine card"): the online reward screen's offers of a named gun and of a
// refine as the wire carries them (adapters/re5/src/online_reward_codec.h OfferOf), and which named guns can come online
// (core/rewards NamedWorksOnline, NamedAvailable).
#include <memory>
#include <string>

#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_named_ammo.h"
#include "../adapters/re5/src/online_reward_codec.h"
#include "rm/content.h"
#include "rm/rewards.h"
#include "test_support.h"

using namespace rm;
namespace reward = rmre5::online_reward;

namespace {
std::shared_ptr<const Content> LoadContent() {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    return loaded.content;
}
}  // namespace

TEST_CASE("Online rewards: a named gun and a refine go as both screens show them", "[online][online_named]") {
    // A plain gun: its base; a named one: kind "named" and its own id (its base gun's item reaches the grid).
    const auto plain = reward::OfferOf("weapon", "m92f", "M92F (Rare)", "+10% damage", "Rare", "");
    CHECK(plain.kind == "weapon");
    CHECK(plain.id == "m92f");
    const auto named = reward::OfferOf("weapon", "h_and_k_p8", "Blacktail (Legendary)", "Bloodthirst", "Legendary", "blacktail");
    CHECK(named.kind == "named");
    CHECK(named.id == "blacktail");
    // A refine: its gun's base id, not the host run's instance id (the guest's PC knows no instances).
    const auto refine = reward::OfferOf("refine", "w17", "Refine M92F (Epic)", "revealed when you take it", "Epic", "", "m92f");
    CHECK(refine.kind == "refine");
    CHECK(refine.id == "m92f");
    CHECK(reward::OfferOf("refine", "w17", "Refine", "", "Epic", "", "").id == "w17");
    // Every other kind as before.
    const auto item = reward::OfferOf("item", "handgun_ammo", "Handgun Ammo x30", "Inventory item", "", "");
    CHECK(item == reward::Offer{"item", "handgun_ammo", "Handgun Ammo x30", "Inventory item", ""});
    CHECK(reward::OfferOf("supplies", "", "+50", "", "", "").id == "supplies");
    // A long line of a gun's bonuses is cut to the field at a whole bonus, never inside the Naira sign.
    std::string bonuses;
    for (int i = 0; i < 12; ++i) bonuses += (bonuses.empty() ? "" : "; ") + std::string("+12% damage to \xE2\x82\xA6");
    const auto cut = reward::OfferOf("weapon", "m92f", "M92F (Legendary)", bonuses, "Legendary", "");
    CHECK(cut.detail.size() < 128);
    CHECK(cut.detail.ends_with("..."));
    CHECK(cut.detail.find("\xE2\x82...") == std::string::npos);
    CHECK(reward::Text(cut.detail, 128, false));
    const auto refined = reward::OfferOf("refine", "w3", "Refine M92F", bonuses, "Epic", "", "m92f");
    CHECK(reward::Text(refined.detail, 128, false));
    CHECK(reward::Clip("+10% damage", 128) == "+10% damage");
}

TEST_CASE("Online rewards: only named guns whose traits work between two machines come online", "[online][online_named]") {
    const auto content = LoadContent();
    // Its rounds more, rounds back on a kill and never running out come online since 2026-12-22 (card E: each PC keeps its own
    // player's record): the Striker, the Chicago Typewriter. Bottomless' refill and Last Word's stay solo.
    REQUIRE(content->FindNamedWeapon("striker"));
    REQUIRE(content->FindNamedWeapon("chicago_typewriter"));
    REQUIRE(content->FindNamedWeapon("blacktail"));
    CHECK(NamedWorksOnline(*content, *content->FindNamedWeapon("striker")));
    CHECK(NamedWorksOnline(*content, *content->FindNamedWeapon("chicago_typewriter")));
    CHECK(NamedWorksOnline(*content, *content->FindNamedWeapon("blacktail")));
    int online = 0;
    bool striker = false, typewriter = false;
    for (const NamedWeaponDef& n : content->named_weapons()) {
        bool own = false;  // a unique on its owner's own record that stays solo
        for (const std::string& id : n.uniques) {
            const UniqueAffixDef* u = content->FindUnique(id);
            own = own || u == nullptr || u->kind == AffixKind::UniqueBottomless || u->kind == AffixKind::UniqueLastWord;
        }
        CHECK(NamedWorksOnline(*content, n) == !own);
        OfferContext ctx;
        ctx.content = content.get();
        ctx.online = true;
        const bool offered = NamedAvailable(ctx, n);
        // Online: never a pack unique (the partner's PC may not have its mod), never a player's own gun.
        if (n.needs_mod || n.custom || own) CHECK_FALSE(offered);
        if (offered) ++online;
        striker = striker || (offered && n.id == "striker");
        typewriter = typewriter || (offered && n.id == "chicago_typewriter");
        // Solo as before: every one but a player's own and a pack unique without its mod.
        ctx.online = false;
        CHECK(NamedAvailable(ctx, n) == (!n.custom && !n.needs_mod));
    }
    CHECK(online > 0);
    CHECK(striker);
    CHECK(typewriter);
}

TEST_CASE("Online named guns: each PC's player's Striker and Chicago Typewriter on their own records", "[online][online_named]") {
    namespace na = rmre5::online_named_ammo;
    namespace looks = rmre5::online_gun_looks;
    const auto content = LoadContent();
    const auto bit = [&](const std::string& id) {
        const auto& named = content->named_weapons();
        for (std::size_t i = 0; i < named.size(); ++i)
            if (named[i].id == id) return 1u << i;
        FAIL("no named gun " << id);
        return 0u;
    };
    const auto item = [&](const std::string& id) {
        const WeaponBaseDef* base = content->FindWeapon(content->FindNamedWeapon(id)->base);
        REQUIRE(base);
        return static_cast<std::uint16_t>(base->game_item);
    };
    // The heartbeat's mask of the player's named guns: only those with a trait on their own record, by their base gun's item.
    const auto own = na::OwnOf(*content, bit("striker") | bit("chicago_typewriter") | bit("blacktail"));
    REQUIRE(own.size() == 2);
    REQUIRE(own.count(item("striker")) == 1);
    CHECK(own.at(item("striker")).magazine == content->FindNamedWeapon("striker")->magazine);
    CHECK_FALSE(own.at(item("striker")).infinite);
    REQUIRE(own.count(item("chicago_typewriter")) == 1);
    CHECK(own.at(item("chicago_typewriter")).infinite);
    CHECK(own.at(item("chicago_typewriter")).magazine == 0);
    CHECK(own.count(item("blacktail")) == 0);
    CHECK(na::OwnOf(*content, 0).empty());
    CHECK(na::OwnOf(*content, bit("blacktail")).empty());
    // The Striker gone (sold, or a mask out of date in the shop gave a plain Jail Breaker its rounds more): its item's maximum
    // goes back; the Typewriter's never running out is no maximum, nothing to put back.
    const auto gone = na::Shrunk(own, na::OwnOf(*content, bit("chicago_typewriter")));
    REQUIRE(gone.size() == 1);
    CHECK(gone.begin()->first == item("striker"));
    CHECK(gone.begin()->second.magazine == content->FindNamedWeapon("striker")->magazine);
    CHECK(na::Shrunk(own, own).empty());
    CHECK(na::Shrunk(na::OwnOf(*content, bit("chicago_typewriter")), {}).empty());
    CHECK(na::Shrunk({{0x117, {8, false}}}, {{0x117, {4, false}}}).size() == 1);  // fewer rounds more
    CHECK(na::Shrunk({{0x117, {4, false}}}, {{0x117, {8, false}}}).empty());
    // The game's reload fills to its table's size (the maximum less the rounds more): those move in after it, once.
    CHECK(na::BonusAfterReload(2, 7, 15, 8) == 8);
    CHECK(na::BonusAfterReload(7, 15, 15, 8) == 0);   // full already
    CHECK(na::BonusAfterReload(8, 7, 15, 8) == 0);    // a shot, not a reload
    CHECK(na::BonusAfterReload(2, 6, 15, 8) == 0);    // a partial count (a pickup), not the game's reload
    CHECK(na::BonusAfterReload(-1, 7, 15, 8) == 0);   // the first count seen
    CHECK(na::BonusAfterReload(2, 7, 15, 0) == 0);    // no rounds more
    // Never running out: back to full; nothing for a full magazine or none.
    CHECK(na::Refill(29, 30) == 1);
    CHECK(na::Refill(0, 30) == 30);
    CHECK(na::Refill(30, 30) == 0);
    CHECK(na::Refill(-1, 30) == 0);
    CHECK(na::Refill(0, 1) == 0);
}
