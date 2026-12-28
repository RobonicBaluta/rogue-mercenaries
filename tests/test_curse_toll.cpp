// The curses that charge for shooting, and the curse that sticks (the Frailty Rework workshop, 2026-12-20; the user: "Frailty is
// more of a buff and is what enables people to reach very high stages in endless, we need to rework it"): Frailty costs half a
// percent of the full health for every 1,000 damage the guns deal, Empty Pockets 10 Naira for every 100, by the health the hits
// take off; neither gives anything back; Ascension's curse stays the same until an arena is cleared; online each player pays
// for their own shots, the guest's as the host counts them (adapters/re5/src/curse_toll.h, online_supply.h).
#include <algorithm>
#include <array>
#include <cmath>
#include <set>
#include <string>
#include <tuple>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "../adapters/re5/src/curse_toll.h"
#include "../adapters/re5/src/hud_layout.h"
#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_supply.h"
#include "../adapters/re5/src/player_rescues.h"
#include "rm/profile.h"
#include "rm/stops.h"
#include "rm/unlock_all.h"
#include "test_support.h"

using namespace rm;
namespace ct = rmre5::cursetoll;
namespace supply = rmre5::online_supply;

namespace {

constexpr int kDyingLine = 2;  // re5::off::kPlayerDownAtHp

std::shared_ptr<const Content> Shipped() {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : r.errors) UNSCOPED_INFO(e);
    REQUIRE(r.ok());
    return r.content;
}

Profile Open(const Content& content, int ascension) {
    Profile p;
    UnlockEverything(p, content);
    p.ascension.pick = ascension;
    return p;
}

std::string AscensionCurse(const RunController& rc) {
    for (const auto& c : rc.HeldCurses())
        if (c.source == "ascension") return c.id;
    return {};
}

// A run with `curse` ("" none) in its first arena.
void Fight(test::Harness& h, const char* curse, std::uint64_t seed = 5) {
    REQUIRE(h.rc.SetAscensionPick(0).ok());
    REQUIRE(h.rc.StartRun("chris", seed).ok());
    if (*curse) REQUIRE(h.rc.DevGrantPerk(curse).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    REQUIRE(h.rc.phase() == Phase::ArenaActive);
}

// The game's damage a shot at a gun's first and last level (the game's own table, 0x011C05EC).
struct GunPower {
    const char* id;
    double first, last;
};
constexpr GunPower kGuns[] = {
    {"m92f", 150, 250},      {"h_and_k_p8", 140, 300}, {"sig_p226", 170, 250}, {"px4", 300, 300},           {"samurai_edge", 400, 400},
    {"m93r", 150, 250},
    {"ithaca_m37", 200, 400}, {"m3", 300, 900},         {"hydra", 280, 550},    {"jail_breaker", 180, 350},   {"vz61", 50, 100},
    {"h_and_k_mp5", 60, 120}, {"sig556", 80, 180},      {"ak74", 90, 250},      {"gatling", 450, 450},        {"s75", 750, 2000},
    {"psg1", 600, 1200},      {"dragunov", 700, 1400},  {"l_hawk", 1400, 3000}, {"m29", 1500, 3200},          {"m500", 2100, 5000},
    {"grenade_launcher", 1000, 1000}, {"rocket_launcher", 30000, 30000}, {"longbow", 1000, 1000}, {"flamethrower", 40, 40},
};

}  // namespace

TEST_CASE("Curse toll: the shipped curses only take", "[curse_toll]") {
    const auto content = Shipped();
    const PerkDef* frailty = content->FindPerk("curse_frailty");
    REQUIRE(frailty != nullptr);
    REQUIRE(frailty->effects.size() == 1);
    CHECK(frailty->effects[0].kind == EffectKind::HealthPerDamage);
    CHECK(frailty->effects[0].params.fraction == Catch::Approx(0.005));
    CHECK(RunController::CurseText(*frailty) == "Every 1,000 damage your guns deal costs half a percent of your health.");
    const PerkDef* pockets = content->FindPerk("curse_empty_pockets");
    REQUIRE(pockets != nullptr);
    REQUIRE(pockets->effects.size() == 1);
    CHECK(pockets->effects[0].kind == EffectKind::SuppliesPerDamage);
    CHECK(pockets->effects[0].params.value == Catch::Approx(0.1));
    CHECK(RunController::CurseText(*pockets) == "Every 100 damage your guns deal costs 10 Naira.");
    // Any curse a stop or Ascension can give: not one effect a player would want (the endless ammo and the heal on every kill
    // were what made these two the way to arena 80 and 210).
    for (const std::string& id : content->stops().curses) {
        const PerkDef* def = content->FindPerk(id);
        REQUIRE(def != nullptr);
        INFO(id);
        CHECK_FALSE(def->build.has_value());
        for (const EffectDef& e : def->effects) {
            const bool takes = e.kind == EffectKind::HealthPerDamage || e.kind == EffectKind::SuppliesPerDamage ||
                               e.kind == EffectKind::NoCrits || e.kind == EffectKind::BreakInEachArena ||
                               (e.kind == EffectKind::OutgoingDamageMult && e.params.value < 0.0);
            CHECK(takes);
        }
    }
    CHECK_FALSE(ParseEffectKind("infinite_ammo").has_value());
    CHECK_FALSE(ParseEffectKind("self_damage_per_shot").has_value());
}

TEST_CASE("Curse toll: no gun at any level comes out ahead under a curse, arenas 1 to 80", "[curse_toll]") {
    const auto content = Shipped();
    const EconomyConfig& eco = content->economy();
    std::set<std::string> covered;
    for (const GunPower& gun : kGuns) covered.insert(gun.id);
    for (const auto& w : content->weapons()) {
        INFO(w.id);
        CHECK((w.category == WeaponCategory::Melee || covered.count(w.id) == 1));  // a new gun goes in the table above
    }
    test::Harness plain(content, Open(*content, 0)), frail(content, Open(*content, 0)), broke(content, Open(*content, 0));
    Fight(plain, "");
    Fight(frail, "curse_frailty");
    Fight(broke, "curse_empty_pockets");
    for (const GunPower& gun : kGuns) {
        const WeaponBaseDef* def = content->FindWeapon(gun.id);
        REQUIRE(def != nullptr);
        REQUIRE(ct::Costs(false, def));
        for (int level = 0; level <= 10; ++level) {
            // Its levels from the game's, then the run's on top (a tenth a step: past what the run's bench gives).
            const double power = (gun.first + (gun.last - gun.first) * std::min(level, 5) / 5.0) * (1.0 + 0.1 * std::max(0, level - 5));
            for (int arena = 1; arena <= 80; ++arena) {
                const double tough = 1.0 + eco.ladder.toughness_per_arena * eco.ladder.Steps(arena);
                for (const int health : {1000, 1250}) {
                    const int hit = std::max(1, static_cast<int>(std::lround(power / tough)));
                    double blood = 0.0;
                    std::int64_t naira = 0, shots = 0;
                    const std::int64_t before = broke.rc.state().supplies.balance();
                    for (int left = health; left > 0; left -= hit) {
                        const int taken = std::min(left, hit);  // what is past the kill is free
                        ++shots;
                        const auto nothing = plain.rc.GunDamageToll(taken);
                        const auto a = frail.rc.GunDamageToll(taken);
                        const auto b = broke.rc.GunDamageToll(taken);
                        if (nothing.health != 0.0 || nothing.naira != 0 || a.naira != 0 || b.health != 0.0 || !(a.health > 0.0)) {
                            FAIL(gun.id << " level " << level << " arena " << arena);
                        }
                        blood += a.health;
                        naira += b.naira;
                    }
                    // The same enemy costs the same with every gun in every arena: no gun is the way round it.
                    if (std::abs(blood - 0.005 * health / 1000.0) > 1e-9 || naira < 0 || broke.rc.state().supplies.balance() != before - naira) {
                        FAIL(gun.id << " level " << level << " arena " << arena << ": blood " << blood << ", naira " << naira);
                    }
                }
            }
        }
    }
    SUCCEED();
    // And a kill gives a cursed player nothing a plain one does not get: the same Naira, the same healing.
    const auto kills = [](RunController& rc) {
        (void)rc.ConsumeHealRequests();
        const std::int64_t before = rc.state().supplies.balance();
        test::KillN(rc, 5, 20.0, "m92f");
        double heal = 0.0;
        for (const auto& r : rc.ConsumeHealRequests()) heal += r.fraction_of_max;
        return std::pair<double, std::int64_t>{heal, rc.state().supplies.balance() - before};
    };
    const auto p = kills(plain.rc), f = kills(frail.rc), b = kills(broke.rc);
    CHECK(f.first == p.first);
    CHECK(b.first == p.first);
    CHECK(f.second == p.second);
    CHECK(b.second == p.second);
}

TEST_CASE("Curse toll: Empty Pockets takes 10 Naira for every 100 damage, then what is left, then nothing", "[curse_toll]") {
    const auto content = Shipped();
    test::Harness h(content, Open(*content, 0));
    Fight(h, "curse_empty_pockets");
    REQUIRE(h.rc.DevGrantSupplies(1000).ok());
    const std::int64_t start = h.rc.state().supplies.balance();
    CHECK(h.rc.GunDamageToll(100).naira == 10);
    CHECK(h.rc.GunDamageToll(150).naira == 15);
    // A small gun's parts of a Naira add up: 25 hits of 52 are 130.
    std::int64_t small = 0;
    for (int i = 0; i < 25; ++i) small += h.rc.GunDamageToll(52).naira;
    CHECK(small == 130);
    CHECK(h.rc.state().supplies.balance() == start - 155);
    CHECK(h.rc.GunDamageToll(0).naira == 0);
    CHECK(h.rc.GunDamageToll(-40).naira == 0);
    // Down to the last of it, not past: the shot that costs more than there is takes what there is.
    const std::int64_t left = h.rc.state().supplies.balance();
    const auto all = h.rc.GunDamageToll(static_cast<int>(left * 10 + 500));
    CHECK(all.naira == left);
    CHECK(h.rc.state().supplies.balance() == 0);
    CHECK(h.rc.GunDamageToll(1000).naira == 0);
    // ... and what could not be paid is not owed once there is Naira again.
    REQUIRE(h.rc.DevGrantSupplies(500).ok());
    CHECK(h.rc.GunDamageToll(100).naira == 10);
    // Between arenas nothing costs.
    test::KillN(h.rc, h.rc.RemainingEnemies(), 30.0);
    REQUIRE(h.rc.CompleteArena(60.0).ok());
    CHECK(h.rc.GunDamageToll(1000).naira == 0);
}

TEST_CASE("Curse toll: only a gun's hits cost", "[curse_toll]") {
    const auto content = Shipped();
    CHECK(ct::Costs(false, content->FindWeapon("m92f")));
    CHECK(ct::Costs(false, content->FindWeapon("rocket_launcher")));
    CHECK(ct::Costs(false, content->FindWeapon("grenade_launcher")));
    CHECK_FALSE(ct::Costs(true, content->FindWeapon("m92f")));        // a kick, a punch, the knife: the gun only held
    CHECK_FALSE(ct::Costs(false, content->FindWeapon("stun_rod")));
    CHECK_FALSE(ct::Costs(false, nullptr));                          // a grenade in the hand
    // The rocket launcher is thrown away as it fires: its blast finds the rod, another gun or nothing held.
    CHECK(ct::Costs(false, nullptr, true));
    CHECK(ct::Costs(false, content->FindWeapon("stun_rod"), true));
    CHECK_FALSE(ct::Costs(true, nullptr, true));  // a kick meanwhile
    CHECK(ct::RocketHit(true, nullptr, 400));     // nothing held that could have made it: the blast's far edge too
    CHECK(ct::RocketHit(true, content->FindWeapon("stun_rod"), 1350));
    CHECK_FALSE(ct::RocketHit(true, content->FindWeapon("stun_rod"), 200));  // the rod's own hit
    CHECK_FALSE(ct::RocketHit(false, nullptr, 30000));
}

TEST_CASE("Curse toll: the health comes off whole points at a time and stops at a sliver", "[curse_toll]") {
    ct::Blood b;
    // A handgun's 150 on 1,000 health: three quarters of a point; the second hit takes the first whole one.
    b.Add(0.005 * 150 / 1000.0);
    CHECK(b.Take(1000, 1000, kDyingLine) == 0);
    b.Add(0.005 * 150 / 1000.0);
    CHECK(b.Take(1000, 1000, kDyingLine) == 1);
    // A whole arena's worth in small hits loses nothing to rounding: 72 enemies of 1,000 are 36 percent.
    ct::Blood arena;
    int hp = 1000;
    for (int i = 0; i < 72 * 10; ++i) {
        arena.Add(0.005 * 100 / 1000.0);
        hp = rmre5::HealthAfterOwnHurt(hp, arena.Take(hp, 1000, kDyingLine), kDyingLine);
    }
    CHECK(hp == 640);
    // Never the last of it, and nothing owed there: what is shot at a sliver is not taken from the next herb.
    ct::Blood deep;
    deep.Add(0.5);
    CHECK(deep.Take(10, 1000, kDyingLine) == 8);
    CHECK(deep.owed == 0.0);
    deep.Add(0.5);
    CHECK(deep.Take(2, 1000, kDyingLine) == 0);
    CHECK(deep.Take(600, 1000, kDyingLine) == 0);
    CHECK(deep.Take(1, 1000, kDyingLine) == 0);  // dying: left as it is
    deep.Add(-1.0);
    deep.Add(std::nan(""));
    CHECK(deep.owed == 0.0);
    // 1,500 health pays the same share.
    ct::Blood big;
    big.Add(0.02);
    CHECK(big.Take(1500, 1500, kDyingLine) == 30);
}

TEST_CASE("Curse toll: the number beside the ring adds a burst up, then rises and fades; the tag blinks", "[curse_toll]") {
    ct::Pop p;
    CHECK(p.At(0.0).alpha == 0.0f);
    CHECK(p.Blink(0.0) == 0.0f);
    p.Add(0.001, 10.0);
    CHECK(p.At(10.0).alpha == 1.0f);
    CHECK(p.At(10.0).lift == 0.0f);
    CHECK(p.Blink(10.0) == 1.0f);
    p.Add(0.002, 10.2);
    CHECK(p.share == Catch::Approx(0.003));  // the same burst
    CHECK(p.At(10.5).lift == 0.0f);          // it waits while they may keep coming
    CHECK(p.At(11.0).lift == 0.0f);          // (a pistol's next shot, the guest's next message)
    const auto up = p.At(11.4);
    CHECK(up.lift > 10.0f);
    CHECK(up.lift <= ct::kPopLift);
    CHECK(up.alpha > 0.0f);
    CHECK(p.At(12.1).alpha == 0.0f);
    p.Add(0.004, 12.5);
    CHECK(p.share == Catch::Approx(0.004));  // a new number
    CHECK(p.At(12.5).lift == 0.0f);
    p.Add(0.0, 13.0);
    CHECK(p.lastAt == 12.5);
    // Empty Pockets': the tag blinks, no number.
    ct::Pop naira;
    naira.Touch(5.0);
    CHECK(naira.Blink(5.0) == 1.0f);
    CHECK(naira.At(5.0).alpha == 0.0f);
    // A gun firing ten a second never blinks it more than twice a second.
    ct::Pop fast;
    std::set<double> blinks;
    for (int i = 0; i < 50; ++i) {
        fast.Add(0.0005, 20.0 + i * 0.1);
        blinks.insert(fast.blinkAt);
    }
    CHECK(blinks.size() <= 10);
    CHECK(blinks.size() >= 8);

    CHECK(ct::Text(0.0041) == "-0.4%");
    CHECK(ct::Text(0.0001) == "-0.1%");
    CHECK(ct::Text(0.02) == "-2%");
    CHECK(ct::Text(0.0999) == "-10%");
    CHECK(ct::Text(0.1234) == "-12%");
    // G-Virus Surge's heals rise in green the same way (the Sherry surge rework, 2026-12-27).
    CHECK(ct::HealText(0.1) == "+10%");
    CHECK(ct::HealText(0.025) == "+2.5%");
    CHECK(ct::HealText(0.15) == "+15%");
}

TEST_CASE("Curse toll: the HUD's number has its own place, which the layout can move", "[curse_toll]") {
    using namespace rmre5;
    const hudlayout::Layout d = hudlayout::Defaults();
    CHECK(d.toll.on);
    // Left of the game's health ring (its middle 1040, 583, its radius 90), and risen still under the weapon card (bottom 490).
    const hudlayout::Point at = hudlayout::Place(d.toll, 50.0f, 28.0f);
    CHECK(at.x + 50.0f <= 955.0f);
    CHECK(at.y - ct::kPopLift >= 489.0f);
    std::vector<std::string> errors;
    const auto moved = hudlayout::Parse(nlohmann::json::parse(R"({"modules": {"toll": {"on": false, "x": 100, "y": 60}}})"), &errors);
    CHECK(errors.empty());
    CHECK_FALSE(moved.toll.on);
    CHECK(moved.toll.x == 100.0f);
}

TEST_CASE("Kept curse: leaving or dying before an arena is cleared brings the same curse again", "[curse_toll][ascension]") {
    const auto content = Shipped();
    for (const std::uint64_t first : {3ull, 11ull, 29ull}) {
        test::Harness h(content, Open(*content, 11));
        REQUIRE(h.rc.StartRun("chris", first).ok());
        const std::string curse = AscensionCurse(h.rc);
        REQUIRE_FALSE(curse.empty());
        CHECK(h.rc.profile().ascension.kept_curse == std::vector<std::string>{curse});
        // Left at once, left in the fight, dead in the fight: the next runs, other seeds and another character, start with it.
        REQUIRE(h.rc.AbandonRun(1.0).ok());
        REQUIRE(h.rc.EndRun().ok());
        for (std::uint64_t seed = 100; seed < 108; ++seed) {
            REQUIRE(h.rc.StartRun(seed % 2 ? "sheva" : "chris", seed).ok());
            CHECK(AscensionCurse(h.rc) == curse);
            REQUIRE(h.rc.BeginArena(0.0).ok());
            REQUIRE((seed % 3 ? h.rc.AbandonRun(5.0) : h.rc.OnPlayerDied(5.0)).ok());
            REQUIRE(h.rc.EndRun().ok());
        }
        // Kept by the save on disk.
        const auto saved = ParseProfile(SerializeProfile(h.rc.profile()));
        REQUIRE(saved.ok());
        CHECK(saved.value().profile.ascension == h.rc.profile().ascension);
        test::Harness next(content, saved.value().profile);
        REQUIRE(next.rc.StartRun("chris", 500).ok());
        CHECK(AscensionCurse(next.rc) == curse);
        // An arena cut short (END THIS ARENA) is none cleared; one cleared lets it go.
        REQUIRE(next.rc.BeginArena(0.0).ok());
        test::KillN(next.rc, next.rc.RemainingEnemies(), 1.0);
        REQUIRE(next.rc.CompleteArena(40.0).ok());
        CHECK(next.rc.profile().ascension.kept_curse.empty());
        CHECK(AscensionCurse(next.rc) == curse);  // this run keeps its own
        REQUIRE(next.rc.AbandonRun(50.0).ok());
        REQUIRE(next.rc.EndRun().ok());
        std::set<std::string> drawn;
        Profile fresh = next.rc.profile();
        for (std::uint64_t seed = 600; seed < 630; ++seed) {
            test::Harness r(content, fresh);
            REQUIRE(r.rc.StartRun("chris", seed).ok());
            drawn.insert(AscensionCurse(r.rc));
        }
        CHECK(drawn.size() > 2);  // drawn at random again
    }
}

TEST_CASE("Kept curse: a cut arena keeps it, another kind of run leaves it alone", "[curse_toll][ascension]") {
    const auto content = Shipped();
    test::Harness h(content, Open(*content, 11));
    REQUIRE(h.rc.StartRun("chris", 8).ok());
    const std::string curse = AscensionCurse(h.rc);
    REQUIRE(h.rc.BeginArena(0.0).ok());
    test::KillN(h.rc, 3, 1.0);
    REQUIRE(h.rc.CompleteArena(20.0, ArenaEnd::Cut).ok());
    CHECK(h.rc.profile().ascension.kept_curse == std::vector<std::string>{curse});
    REQUIRE(h.rc.AbandonRun(30.0).ok());
    REQUIRE(h.rc.EndRun().ok());
    // A run with no Cursed start has no curse, and its cleared arena does not let the kept one go.
    REQUIRE(h.rc.SetAscensionPick(0).ok());
    REQUIRE(h.rc.StartRun("chris", 9).ok());
    CHECK(h.rc.HeldCurses().empty());
    test::ClearArena(h.rc, 0.0);
    CHECK(h.rc.profile().ascension.kept_curse == std::vector<std::string>{curse});
    REQUIRE(h.rc.AbandonRun(60.0).ok());
    REQUIRE(h.rc.EndRun().ok());
    REQUIRE(h.rc.SetAscensionPick(11).ok());
    REQUIRE(h.rc.StartRun("chris", 10).ok());
    CHECK(AscensionCurse(h.rc) == curse);
    // A curse that is no more (a later version's list): drawn anew.
    Profile gone = Open(*content, 11);
    gone.ascension.kept_curse = {"curse_of_old"};
    test::Harness n(content, gone);
    REQUIRE(n.rc.StartRun("chris", 12).ok());
    CHECK_FALSE(AscensionCurse(n.rc).empty());
    CHECK(n.rc.profile().ascension.kept_curse == std::vector<std::string>{AscensionCurse(n.rc)});
    // A profile from before this has none; a broken list is refused, not read as something else.
    nlohmann::json j = nlohmann::json::parse(SerializeProfile(Open(*content, 11)));
    CHECK_FALSE(j["ascension"].contains("kept_curse"));
}

TEST_CASE("Kept curse: split screen, each player keeps their own", "[curse_toll][ascension]") {
    const auto content = Shipped();
    bool apart = false;
    for (std::uint64_t seed = 1; seed <= 12; ++seed) {
        test::Harness h(content, Open(*content, 11));
        const auto curses = [&] {
            std::array<std::string, 2> out;
            for (int seat = 0; seat < 2; ++seat) {
                SeatScope scope(h.rc, seat);
                out[static_cast<std::size_t>(seat)] = AscensionCurse(h.rc);
            }
            return out;
        };
        REQUIRE(h.rc.StartRun("chris", seed).ok());
        REQUIRE(h.rc.AddSeat("sheva", "").ok());
        const auto one = curses();
        apart = apart || one[0] != one[1];
        REQUIRE(h.rc.AbandonRun(1.0).ok());
        REQUIRE(h.rc.EndRun().ok());
        REQUIRE(h.rc.StartRun("chris", seed + 100).ok());
        REQUIRE(h.rc.AddSeat("sheva", "").ok());
        CHECK(curses() == one);
    }
    CHECK(apart);
}

TEST_CASE("Kept curse: a solo run's cleared arena lets go of its own player's alone", "[curse_toll][ascension]") {
    const auto content = Shipped();
    Profile p = Open(*content, 11);
    p.ascension.kept_curse = {"curse_frailty", "curse_shaky_hands"};  // a split-screen run left at once
    test::Harness h(content, p);
    REQUIRE(h.rc.StartRun("chris", 5).ok());
    CHECK(AscensionCurse(h.rc) == "curse_frailty");
    test::ClearArena(h.rc, 0.0);
    CHECK(h.rc.profile().ascension.kept_curse == std::vector<std::string>{"", "curse_shaky_hands"});
    const auto saved = ParseProfile(SerializeProfile(h.rc.profile()));
    REQUIRE(saved.ok());
    CHECK(saved.value().profile.ascension == h.rc.profile().ascension);
    REQUIRE(h.rc.AbandonRun(60.0).ok());
    REQUIRE(h.rc.EndRun().ok());
    REQUIRE(h.rc.StartRun("chris", 6).ok());
    REQUIRE(h.rc.AddSeat("sheva", "").ok());
    SeatScope second(h.rc, 1);
    CHECK(AscensionCurse(h.rc) == "curse_shaky_hands");
}

TEST_CASE("Curse toll online: what Frailty takes is no hit on its player, an enemy's is", "[curse_toll][online]") {
    const auto content = Shipped();
    rmre5::online_run::HostSession host(content, Open(*content, 0), Capabilities::All());
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, 3, 0, 1.0).ok());
    const auto taken = [&](int seat) { return host.CombatHud(40.0)->seats[static_cast<std::size_t>(seat)].damageTaken; };
    const auto hits = [&] { return host.controller()->state().arenas.back().hits; };
    host.ObserveHealth(0, 1000, 1000, 2.0);
    host.ObserveHealth(1, 1200, 1200, 2.0);
    // Both shoot for a while, the guest's health going down a step behind the host's count, a point at a time or a few.
    int guest = 1200, mine = 1000;
    ct::Blood owed[2];
    double now = 2.0;
    for (int i = 0; i < 60; ++i, now += 0.1) {
        const double share = 0.005 * 180 / 1000.0;
        host.ExpectToll(0, share, now);
        host.ExpectToll(1, share, now);
        owed[0].Add(share);
        owed[1].Add(share);
        mine -= owed[0].Take(mine, 1000, kDyingLine);
        if (i % 4 == 3) guest -= owed[1].Take(guest, 1200, kDyingLine);
        host.ObserveHealth(0, mine, 1000, now);
        host.ObserveHealth(1, guest, 1200, now);
    }
    CHECK(mine < 950);
    CHECK(guest < 1140);
    CHECK(hits() == 0);
    CHECK(taken(0) == 0);
    CHECK(taken(1) == 0);
    // An enemy's hit while they shoot is one, whole; the cost that comes after it still is none.
    host.ExpectToll(1, 0.004, now);
    guest -= 90;
    host.ObserveHealth(1, guest, 1200, now + 0.1);
    CHECK(hits() == 1);
    CHECK(taken(1) == 90);
    guest -= 4;
    host.ObserveHealth(1, guest, 1200, now + 0.4);
    CHECK(hits() == 1);
    CHECK(taken(1) == 90);
    // Nobody shot for a while: every drop is a hit, a point's too.
    host.ObserveHealth(1, guest - 1, 1200, now + 10.0);
    CHECK(hits() == 2);
    // At the sliver, healed by a kill before the cost arrives: still no hit (the cost is taken off the healed health).
    host.ObserveHealth(0, 2, 1000, now + 10.0);
    const int before = hits();
    host.ExpectToll(0, 0.006, now + 10.1);
    host.ObserveHealth(0, 2, 1000, now + 10.2);
    host.ObserveHealth(0, 32, 1000, now + 10.3);
    host.ObserveHealth(0, 26, 1000, now + 10.6);
    CHECK(hits() == before);
    // The other seat's shots excuse nothing of this one's.
    host.ExpectToll(0, 0.05, now + 11.0);
    host.ObserveHealth(1, guest - 21, 1200, now + 11.1);
    CHECK(hits() == before + 1);
}

TEST_CASE("Curse toll online: the host counts each player's shots, each PC takes its own player's health", "[curse_toll][online]") {
    const auto content = Shipped();
    CHECK(PerkWorksOnline(*content->FindPerk("curse_frailty")));
    CHECK(PerkWorksOnline(*content->FindPerk("curse_empty_pockets")));  // since 2026-12-22 (card E): test_online_stops
    Profile p = Open(*content, 11);
    p.ascension.kept_curse = {"curse_marked"};  // the host's own, from a solo run: an online run draws its own
    int seen = 0;
    for (std::uint64_t seed = 1; seed <= 40 && seen < 4; ++seed) {
        rmre5::online_run::HostSession host(content, p, Capabilities::All());
        REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
        REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, seed, 0, 1.0).ok());
        std::array<bool, 2> frail{};
        for (int seat = 0; seat < 2; ++seat) {
            REQUIRE(host.WithSeatRun(seat, [&](RunController& run) {
                CHECK_FALSE(AscensionCurse(run).empty());  // Marked among them since 2026-12-28 (test_online_stops)
                frail[static_cast<std::size_t>(seat)] = AscensionCurse(run) == "curse_frailty";
            }));
        }
        if (!frail[1]) continue;
        ++seen;
        // The host's game settles both players' hits: twelve of the guest's shotgun, 300 each.
        double guestOwes = 0.0, hostOwes = 0.0;
        for (int i = 0; i < 12; ++i) {
            REQUIRE(host.WithSeatRun(1, [&](RunController& run) { guestOwes += run.GunDamageToll(300).health; }));
            REQUIRE(host.WithSeatRun(0, [&](RunController& run) { hostOwes += run.GunDamageToll(300).health; }));
        }
        CHECK(guestOwes == Catch::Approx(0.018));
        CHECK(hostOwes == Catch::Approx(frail[0] ? 0.018 : 0.0));  // each player's own curse, their own shots
        // Across: the arena's total so far, three times a second.
        const supply::Binding kHost{4, 9, 345, 678, 12}, kGuest{9, 4, 678, 345, 12};
        ct::Heard heard;
        ct::Blood blood;
        int hp = 1000;
        std::uint32_t sequence = 0;
        const auto tell = [&](double total, bool lost = false) {
            supply::Message m;
            m.epoch = 12;
            m.sequence = ++sequence;
            m.fromHost = true;
            m.guestTakePercent = 100;
            m.guestToll = ct::ToWire(total);
            supply::Packet packet{};
            REQUIRE(supply::Encode(kHost, m, packet));
            if (lost) return;
            supply::Message got;
            REQUIRE(supply::Decode(kGuest, packet, got));
            CHECK(got == m);
            blood.Add(heard.Fresh(got.guestToll));
            hp -= blood.Take(hp, 1000, kDyingLine);
        };
        tell(0.0);
        tell(guestOwes / 3.0);
        CHECK(hp == 994);
        tell(guestOwes / 2.0, true);  // a lost one loses nothing
        tell(guestOwes);
        tell(guestOwes);  // the same again takes nothing more
        CHECK(hp == 982);
    }
    CHECK(seen == 4);
    // This PC back in an arena under way: what was counted before is not taken twice.
    ct::Heard back;
    CHECK(back.Fresh(400) == 0.0);
    CHECK(back.Fresh(450) == Catch::Approx(0.005));
    CHECK(back.Fresh(440) == 0.0);  // never back
    CHECK(back.Fresh(450) == 0.0);
    CHECK(ct::ToWire(100.0) == 65535);
    CHECK(ct::ToWire(-1.0) == 0);
    // Only the host counts.
    supply::Message guest;
    guest.epoch = 12;
    guest.sequence = 1;
    guest.guestToll = 5;
    supply::Packet packet{};
    CHECK_FALSE(supply::Encode(supply::Binding{9, 4, 678, 345, 12}, guest, packet));
}
