#include <algorithm>
#include <array>
#include <cmath>
#include <set>

#include <catch_amalgamated.hpp>

#include "rm/rewards.h"
#include "test_support.h"

using namespace rm;

namespace {

OfferContext FixtureContext(const Content& content, const StringSet& unlocked, const StringMap<int>& owned,
                            const Capabilities& caps, const char* character = "alpha") {
    OfferContext ctx;
    ctx.content = &content;
    ctx.character = content.FindCharacter(character);
    ctx.capabilities = &caps;
    ctx.unlocked_perks = &unlocked;
    ctx.unlocked_weapons = &unlocked;
    ctx.owned_perks = &owned;
    return ctx;
}

std::string Describe(const RewardChoice& c) {
    switch (c.kind) {
        case RewardKind::Perk: return "perk:" + c.perk_id;
        case RewardKind::Weapon: return "weapon:" + c.weapon.base_id + ":" + std::string(RarityName(c.rarity));
        case RewardKind::Supplies: return "supplies:" + std::to_string(c.supplies);
    }
    return "?";
}

}  // namespace

TEST_CASE("reward offer for a fixed seed matches the snapshot", "[rewards]") {
    auto content = test::LoadFixture();
    const StringSet unlocked;
    const StringMap<int> owned;
    const Capabilities caps = Capabilities::All();
    const OfferContext ctx = FixtureContext(*content, unlocked, owned, caps);
    std::vector<std::string> got;
    for (std::uint64_t seed : {1ull, 2ull, 3ull}) {
        Rng rng = Rng::Derive(seed, streams::kReward);
        int serial = 0;
        for (const RewardChoice& c : GenerateRewardOffer(rng, ctx, [&serial] { return "w" + std::to_string(++serial); })) {
            got.push_back(Describe(c));
        }
    }
    // Pinned with kRngVersion 1 and the test fixture; update intentionally if the generator changes.
    const std::vector<std::string> expected = {
#include "reward_snapshot.inc"
    };
    for (const std::string& g : got) UNSCOPED_INFO(g);
    CHECK(got == expected);
}

TEST_CASE("the arena's rank sets its offer's floor: S+ Epic or better, S Rare, A Uncommon, B and C no Legendary", "[rewards]") {
    // The user, 2026-12-01: an S+ offered junk and a B a Legendary; "yeah do so" to the floor by rank (economy rewards.rank).
    auto content = test::Load(test::EditFixture([](nlohmann::json&, nlohmann::json&, nlohmann::json&, nlohmann::json&, nlohmann::json& economy) {
        economy["rewards"]["rank"] = {{"floor", {{"A", "uncommon"}, {"S", "rare"}, {"S+", "epic"}}}, {"floor_legendary", 0.33},
                                      {"splus_no_common", true}, {"legendary_from", "A"}};
        economy["rewards"]["rarity_weights"] = {{"common", 40}, {"uncommon", 20}, {"rare", 15}, {"epic", 10}, {"legendary", 15}};
    }));
    const StringSet unlocked;
    const StringMap<int> owned;
    const Capabilities caps = Capabilities::All();
    const auto liftable = [](const RewardChoice& c) { return c.kind == RewardKind::Weapon || c.kind == RewardKind::Supplies; };
    int legendaryAtSPlus = 0, legendaryUnranked = 0;
    for (int marks = -1; marks <= 5; ++marks) {
        for (std::uint64_t seed = 1; seed <= 150; ++seed) {
            OfferContext ctx = FixtureContext(*content, unlocked, owned, caps);
            ctx.rank_marks = marks;
            Rng rng = Rng::Derive(seed, streams::kReward);
            int serial = 0;
            const auto offer = GenerateRewardOffer(rng, ctx, [&serial] { return "w" + std::to_string(++serial); });
            INFO("marks " << marks << " seed " << seed);
            int best = -1;
            for (const RewardChoice& c : offer) {
                if (liftable(c) || c.kind == RewardKind::Perk) best = std::max(best, static_cast<int>(RarityIndex(c.rarity)));
                if (liftable(c) && marks >= 0 && marks < 3) CHECK(RarityIndex(c.rarity) < RarityIndex(Rarity::Legendary));
                if (liftable(c) && marks == 5) CHECK(c.rarity != Rarity::Common);
                if (liftable(c) && c.rarity == Rarity::Legendary && marks == 5) ++legendaryAtSPlus;
                if (liftable(c) && c.rarity == Rarity::Legendary && marks < 0) ++legendaryUnranked;
            }
            if (marks == 5) CHECK(best >= static_cast<int>(RarityIndex(Rarity::Epic)));
            if (marks == 4) CHECK(best >= static_cast<int>(RarityIndex(Rarity::Rare)));
            if (marks == 3) CHECK(best >= static_cast<int>(RarityIndex(Rarity::Uncommon)));
        }
    }
    CHECK(legendaryAtSPlus > 0);
    CHECK(legendaryUnranked > 0);  // no rank (the shop, a chest): the plain rolls, Legendary possible
}

TEST_CASE("the rank draws from a stream of its own and online lifts a gun first, as offline", "[rewards]") {
    // An online seat's rank once shifted the other seat's offer (test_online_run_session's results bridge): the rank must
    // leave the reward stream where it found it. Online it lifted only Naira while guns did not reach the players; they do
    // now, so a good rank lifts a gun first there too (2026-12-20, desk next-online-work), never a perk (none online).
    auto content = test::Load(test::EditFixture([](nlohmann::json&, nlohmann::json&, nlohmann::json&, nlohmann::json&, nlohmann::json& economy) {
        economy["rewards"]["rank"] = {{"floor", {{"A", "uncommon"}, {"S", "rare"}, {"S+", "epic"}}}, {"floor_legendary", 0.33},
                                      {"splus_no_common", true}, {"legendary_from", "A"}};
        economy["rewards"]["rarity_weights"] = {{"common", 40}, {"uncommon", 20}, {"rare", 15}, {"epic", 10}, {"legendary", 15}};
    }));
    const StringSet unlocked;
    const StringMap<int> owned;
    const Capabilities caps = Capabilities::All();
    const auto full = [](const RewardChoice& c) {
        std::string s = std::string(RewardKindName(c.kind)) + ":" + std::string(RarityName(c.rarity)) + ":" + c.perk_id + ":" +
                        c.item_id + ":" + std::to_string(c.supplies);
        if (c.kind == RewardKind::Weapon) {
            s += ":" + c.weapon.instance_id + ":" + c.weapon.base_id + ":" + c.weapon.named_id;
            for (const Affix& a : c.weapon.affixes) s += ":" + std::to_string(static_cast<int>(a.kind)) + "=" + std::to_string(a.value);
            for (Element e : c.weapon.elements) s += ":e" + std::to_string(static_cast<int>(e));
        }
        return s;
    };
    const auto offer = [&](Rng& rng, const OfferContext& ctx, int& serial) {
        std::vector<std::string> got;
        for (const RewardChoice& c : GenerateRewardOffer(rng, ctx, [&serial] { return "w" + std::to_string(++serial); })) got.push_back(full(c));
        return got;
    };
    int changed = 0, onlineLifted = 0, onlineGuns = 0;
    for (int marks : {0, 1, 3, 4, 5}) {
        for (std::uint64_t seed = 1; seed <= 150; ++seed) {
            INFO("marks " << marks << " seed " << seed);
            const OfferContext plain = FixtureContext(*content, unlocked, owned, caps);
            OfferContext ranked = plain;
            ranked.rank_marks = marks;
            Rng a = Rng::Derive(seed, streams::kReward);
            Rng b = a;
            int serialA = 0, serialB = 0;
            const auto first = offer(a, plain, serialA);
            const auto firstRanked = offer(b, ranked, serialB);
            if (first != firstRanked) ++changed;
            CHECK(a.draws() == b.draws());
            CHECK(serialA == serialB);  // a remade gun keeps its instance id
            CHECK(offer(a, plain, serialA) == offer(b, plain, serialB));

            OfferContext online = ranked;
            online.online = true;
            OfferContext onlineUnranked = plain;
            onlineUnranked.online = true;
            Rng c = Rng::Derive(seed, streams::kReward);
            int serialC = 0;
            Rng d = Rng::Derive(seed, streams::kReward);
            int serialD = 0;
            const auto onlinePlain = GenerateRewardOffer(d, onlineUnranked, [&serialD] { return "w" + std::to_string(++serialD); });
            const auto onlineRanked = GenerateRewardOffer(c, online, [&serialC] { return "w" + std::to_string(++serialC); });
            CHECK(c.draws() == d.draws());
            REQUIRE(onlinePlain.size() == onlineRanked.size());
            bool gunLifted = false, nairaLifted = false, hadGun = false, perksOnly = true;
            for (const RewardChoice& choice : onlinePlain) {
                hadGun |= choice.kind == RewardKind::Weapon;
                perksOnly &= choice.kind == RewardKind::Perk;
            }
            for (std::size_t i = 0; i < onlinePlain.size(); ++i) {
                if (full(onlineRanked[i]) == full(onlinePlain[i])) continue;
                // A gun remade at the floor keeps its instance id; Naira takes a new sum; a perk is never lifted (none reach the
                // online reward screen), only made Naira at the floor when the offer has nothing else.
                CHECK((onlinePlain[i].kind != RewardKind::Perk || (perksOnly && onlineRanked[i].kind == RewardKind::Supplies)));
                if (onlineRanked[i].kind == RewardKind::Weapon) {
                    CHECK(onlineRanked[i].weapon.instance_id == onlinePlain[i].weapon.instance_id);
                    gunLifted = true;
                } else {
                    CHECK(onlineRanked[i].kind == RewardKind::Supplies);
                    nairaLifted = true;
                }
                ++onlineLifted;
            }
            onlineGuns += gunLifted ? 1 : 0;
            // The floor's lift goes to a gun when the offer has one (Naira changes beside it only by the Legendary cap or
            // S+'s no-Common rule, which marks 0 and 5 test; at A and S the floor alone moves Naira).
            if ((marks == 3 || marks == 4) && hadGun && nairaLifted) CHECK(gunLifted);
        }
    }
    CHECK(changed > 0);       // the rank did change offers
    CHECK(onlineLifted > 0);  // and online it lifted something
    CHECK(onlineGuns > 0);    // a gun among them
}

TEST_CASE("reward offers are distinct and respect pools", "[rewards]") {
    auto content = test::LoadFixture();
    const StringSet unlocked;
    StringMap<int> owned = {{"dmg_up", 3}, {"berserk", 1}};
    const Capabilities caps = Capabilities::All();
    const OfferContext ctx = FixtureContext(*content, unlocked, owned, caps);
    for (std::uint64_t seed = 0; seed < 2000; ++seed) {
        Rng rng(seed);
        int serial = 0;
        const auto offer = GenerateRewardOffer(rng, ctx, [&serial] { return "w" + std::to_string(++serial); });
        REQUIRE(offer.size() == 3);
        std::set<std::string> seen;
        int weapons = 0;
        int supplies = 0;
        for (const RewardChoice& c : offer) {
            CHECK(seen.insert(Describe(c)).second);
            if (c.kind == RewardKind::Weapon) ++weapons;
            if (c.kind == RewardKind::Supplies) {
                ++supplies;
                CHECK(c.supplies > 0);
            }
            if (c.kind == RewardKind::Perk) {
                CHECK(c.perk_id != "dmg_up");       // max stacks
                CHECK(c.perk_id != "turtle");       // excluded by berserk
                CHECK(c.perk_id != "jackpot");      // locked
                CHECK(c.perk_id != "beta_passive"); // other character
                CHECK(c.perk_id != "coop_reserved");
                CHECK(content->FindPerk(c.perk_id)->category != PerkCategory::Curse);
            }
            if (c.kind == RewardKind::Weapon) CHECK(c.weapon.base_id != "rifle");  // locked weapon
        }
        CHECK(weapons <= 1);
        CHECK(supplies <= 1);
    }
}

TEST_CASE("offers are padded with distinct supplies when pools are empty", "[rewards]") {
    ContentSources src = test::EditFixture([](auto& perks, auto&, auto&, auto&, auto&) {
        for (auto& p : perks["perks"]) {
            if (p["id"] != "curse_weak" && p["id"] != "beta_passive" && p["id"] != "dmg_up") p["enabled"] = false;
        }
    });
    auto content = test::Load(src);
    const StringSet unlocked;
    const StringMap<int> owned = {{"dmg_up", 3}};
    Capabilities caps;  // nothing verified: no perk or weapon can work
    caps.Add(cap::kKillEvents);
    const OfferContext ctx = FixtureContext(*content, unlocked, owned, caps);
    for (std::uint64_t seed = 0; seed < 200; ++seed) {
        Rng rng(seed);
        const auto offer = GenerateRewardOffer(rng, ctx, {});
        REQUIRE(offer.size() == 3);
        std::set<std::int64_t> amounts;
        for (const RewardChoice& c : offer) {
            CHECK(c.kind == RewardKind::Supplies);
            CHECK(amounts.insert(c.supplies).second);
        }
    }
}

TEST_CASE("rarity distribution matches weights over 100k draws", "[rewards]") {
    auto content = test::LoadFixture();
    const RarityWeights base = content->economy().rewards.rarity_weights;
    for (const double shift : {0.0, 0.4, -0.3}) {
        const RarityWeights w = ShiftRarityWeights(base, shift);
        double total = 0.0;
        for (double v : w) total += v;
        std::array<int, kRarityCount> counts{};
        Rng rng = Rng::Derive(2026, "rarity_test");
        constexpr int kDraws = 100000;
        for (int i = 0; i < kDraws; ++i) ++counts[RarityIndex(RollRarity(rng, w))];
        for (std::size_t i = 0; i < kRarityCount; ++i) {
            const double expected = w[i] / total;
            const double observed = static_cast<double>(counts[i]) / kDraws;
            const double sigma = std::sqrt(expected * (1.0 - expected) / kDraws);
            INFO("shift " << shift << " rarity " << i << " expected " << expected << " observed " << observed);
            CHECK(std::fabs(observed - expected) < 5.0 * sigma + 1e-4);
        }
    }
    // Positive shift strictly favours rarer tiers.
    const RarityWeights up = ShiftRarityWeights(base, 0.4);
    const RarityWeights flat = ShiftRarityWeights(base, 0.0);
    auto share = [](const RarityWeights& w, std::size_t i) {
        double t = 0;
        for (double v : w) t += v;
        return w[i] / t;
    };
    CHECK(share(up, RarityIndex(Rarity::Legendary)) > share(flat, RarityIndex(Rarity::Legendary)));
    CHECK(share(up, RarityIndex(Rarity::Common)) < share(flat, RarityIndex(Rarity::Common)));
}

