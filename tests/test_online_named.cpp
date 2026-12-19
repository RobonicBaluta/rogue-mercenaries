// Solo's boss-arena rewards online (desk online-2: the Online: Next Moves workshop's o-parity, "named guns as rewards after a
// boss or a champion (Red9 and the rest), and the refine card"): the online reward screen's offers of a named gun and of a
// refine as the wire carries them (adapters/re5/src/online_reward_codec.h OfferOf), and which named guns can come online
// (core/rewards NamedWorksOnline, NamedAvailable).
#include <memory>
#include <string>

#include <catch_amalgamated.hpp>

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
    // A trait on its owner's own gun record (rounds more in the magazine, rounds back on a kill, never running out, Bottomless'
    // refill, Last Word's) stays solo: the Striker, the Chicago Typewriter.
    REQUIRE(content->FindNamedWeapon("striker"));
    REQUIRE(content->FindNamedWeapon("chicago_typewriter"));
    REQUIRE(content->FindNamedWeapon("blacktail"));
    CHECK_FALSE(NamedWorksOnline(*content, *content->FindNamedWeapon("striker")));
    CHECK_FALSE(NamedWorksOnline(*content, *content->FindNamedWeapon("chicago_typewriter")));
    CHECK(NamedWorksOnline(*content, *content->FindNamedWeapon("blacktail")));
    int online = 0;
    for (const NamedWeaponDef& n : content->named_weapons()) {
        const bool own = n.magazine > 0 || n.reload_on_kill > 0 || n.infinite_ammo;
        if (own) CHECK_FALSE(NamedWorksOnline(*content, n));
        OfferContext ctx;
        ctx.content = content.get();
        ctx.online = true;
        const bool offered = NamedAvailable(ctx, n);
        // Online: never a pack unique (the partner's PC may not have its mod), never a player's own gun.
        if (n.needs_mod || n.custom || own) CHECK_FALSE(offered);
        if (offered) ++online;
        // Solo as before: every one but a player's own and a pack unique without its mod.
        ctx.online = false;
        CHECK(NamedAvailable(ctx, n) == (!n.custom && !n.needs_mod));
    }
    CHECK(online > 0);
}
