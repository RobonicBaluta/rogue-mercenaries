// The character skills (configs/skills.json; the Character Skills workshop, 2026-12-10): one skill per character on LB+RB,
// a skin's own special moving to LB+R3; seven ways to charge (time, long, kills, style, stock, streak, hurt); own kills
// only; carried from arena to arena; the shop's two upgrade levels; every switch in the file (the user's idea: "Make it easy
// to rollback for each character independently").
#include <algorithm>
#include <string>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "test_support.h"

using namespace rm;
using nlohmann::json;

namespace {

// Alpha's skins: alpha_base (no special) and alpha_dash (a dash on LB+RB), and Naira enough to shop.
ContentSources Sources(const json& skills) {
    ContentSources src = test::EditFixture([](json&, json&, json& characters, json&, json& eco) {
        characters["characters"][0]["skins"] = json::array({
            json{{"id", "alpha_base"}, {"name", "Base"}, {"costume_index", 0}},
            json{{"id", "alpha_dash"},
                 {"name", "Dash"},
                 {"costume_index", 1},
                 {"build", {{"special", {{"kind", "dash"}, {"name", "Dash"}, {"cooldown_seconds", 2}, {"power", 5}}}}}},
        });
        eco["run"]["starting_supplies"] = 100000;
        eco["shop"]["restock_price"] = 5;
    });
    src.skills = skills.dump();
    return src;
}

json Skills(const json& skill, const json& extra = json::object(), bool enabled = true) {
    json entry = {{"character", "alpha"}, {"skill", skill}};
    for (const auto& [k, v] : extra.items()) entry[k] = v;
    return json{{"schema_version", 1}, {"enabled", enabled}, {"upgrades", {{"prices", {100, 200}}}}, {"characters", json::array({entry})}};
}

json Skill(const char* kind, const json& charge, double power = 600.0) {
    return json{{"kind", kind}, {"name", "Skill"}, {"icon", "fist"}, {"power", power}, {"charge", charge}};
}

std::vector<std::string> Errors(const json& skills) {
    const auto loaded = Content::LoadFromStrings(Sources(skills));
    for (const std::string& e : loaded.errors) UNSCOPED_INFO("got: " << e);
    return loaded.errors;
}

bool Has(const std::vector<std::string>& errors, std::string_view needle) {
    return std::any_of(errors.begin(), errors.end(), [&](const std::string& e) { return e.find(needle) != std::string::npos; });
}

void Kill(RunController& rc, double now, bool melee = false, bool headshot = false) {
    KillEvent k;
    k.now = now;
    k.by_player = true;
    k.was_melee = melee;
    k.headshot = headshot;
    rc.OnEnemyKilled(k);
}

void Hurt(RunController& rc, double now, double amount, double max = 1000.0) {
    DamageEvent d;
    d.now = now;
    d.amount = amount;
    d.hp_before = max;
    d.hp_after = max - amount;
    d.hp_max = max;
    rc.OnPlayerDamaged(d);
}

// A run of alpha's `skin` in its first arena.
void Start(test::Harness& h, const char* skin = "alpha_base") {
    REQUIRE(h.rc.StartRun("alpha", 7, skin).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
}

std::size_t SkillOffer(const RunController& rc) {
    const auto& offers = rc.ShopOffers();
    for (std::size_t i = 0; i < offers.size(); ++i) {
        if (offers[i].kind == ShopOfferKind::SkillUpgrade) return i;
    }
    return offers.size();
}

void ToShop(RunController& rc, double t) {
    test::ClearArena(rc, t);
    REQUIRE(rc.ContinueToRewards().ok());
    REQUIRE(rc.ChooseReward(0).ok());
    REQUIRE(rc.phase() == Phase::Shop);
}

}  // namespace

TEST_CASE("skills.json puts the skill on LB+RB and moves a skin's own special to LB+R3", "[skills]") {
    const auto content = test::Load(Sources(Skills(Skill("haymaker", {{"kind", "kills"}, {"kills", 10}}))));
    const CharacterDef* alpha = content->FindCharacter("alpha");
    REQUIRE(alpha != nullptr);
    const SkinBuild& base = FindSkin(*alpha, "alpha_base")->build;
    CHECK(base.special.kind == "haymaker");
    CHECK(base.skill_slot == 0);
    CHECK_FALSE(base.special_2.Any());
    const SkinBuild& dash = FindSkin(*alpha, "alpha_dash")->build;
    CHECK(dash.special.kind == "haymaker");
    CHECK(dash.special_2.kind == "dash");  // R2 "both"
    CHECK(dash.skill_slot == 0);
}

TEST_CASE("every skill switch rolls it back: the file's, the character's, each skin's", "[skills]") {
    const json skill = Skill("haymaker", {{"kind", "kills"}, {"kills", 10}});
    const auto plain = [](const std::shared_ptr<const Content>& c, const char* skin) {
        const SkinBuild& b = FindSkin(*c->FindCharacter("alpha"), skin)->build;
        return b.skill_slot < 0 && b.special.kind != "haymaker" && !b.special_2.Any();
    };
    const auto off = test::Load(Sources(Skills(skill, json::object(), false)));
    CHECK(plain(off, "alpha_base"));
    CHECK(plain(off, "alpha_dash"));
    CHECK(FindSkin(*off->FindCharacter("alpha"), "alpha_dash")->build.special.kind == "dash");  // as it was
    const auto character = test::Load(Sources(Skills(skill, {{"enabled", false}})));
    CHECK(plain(character, "alpha_base"));
    CHECK(plain(character, "alpha_dash"));
    const auto skin = test::Load(Sources(Skills(skill, {{"skins", {{"alpha_dash", false}}}})));
    CHECK_FALSE(plain(skin, "alpha_base"));
    CHECK(plain(skin, "alpha_dash"));
    // No file at all: nobody has a skill.
    ContentSources none = Sources(Skills(skill));
    none.skills.clear();
    const auto missing = test::Load(none);
    CHECK(plain(missing, "alpha_base"));
}

TEST_CASE("an own_special entry makes the skin's special the skill", "[skills]") {
    const json skills = {{"schema_version", 1}, {"characters", json::array({json{{"character", "alpha"}, {"own_special", true}}})}};
    const auto content = test::Load(Sources(skills));
    const SkinBuild& dash = FindSkin(*content->FindCharacter("alpha"), "alpha_dash")->build;
    CHECK(dash.special.kind == "dash");
    CHECK(dash.skill_slot == 0);
}

TEST_CASE("skills.json is checked when it loads", "[skills]") {
    const json good = Skill("haymaker", {{"kind", "kills"}, {"kills", 10}});
    CHECK(Errors(Skills(good)).empty());
    json who = Skills(good);
    who["characters"][0]["character"] = "nobody";
    CHECK(Has(Errors(who), "unknown character 'nobody'"));
    CHECK(Has(Errors(Skills(good, {{"skins", {{"alpha_nope", true}}}})), "no skin 'alpha_nope'"));
    CHECK(Has(Errors(Skills(Skill("haymaker", {{"kind", "luck"}}))), "unknown charge kind"));
    CHECK(Has(Errors(Skills(Skill("haymaker", {{"kind", "kills"}}))), "missing required field 'kills'"));
    CHECK(Has(Errors(Skills(Skill("haymaker", {{"kind", "time"}, {"kills", 3}}))), "belongs to the kills"));
    CHECK(Has(Errors(Skills(Skill("haymaker", {{"kind", "style"}, {"kills", 3}, {"style", "elbow"}}))), "style 'elbow'"));
    CHECK(Has(Errors(Skills(Skill("haymaker", {{"kind", "long"}, {"seconds_per_kill", 2}}))), "long charge needs its cooldown_seconds"));
    CHECK(Has(Errors(Skills(Skill("moonwalk", {{"kind", "kills"}, {"kills", 3}}))), "unknown special kind"));
    // A time skill needs its clock, like any special.
    CHECK(Has(Errors(Skills(Skill("haymaker", {{"kind", "time"}}))), "neither a cooldown nor every_arenas"));
}

TEST_CASE("a kills skill fills with kills, a melee kill counting two, and is spent by its use", "[skills]") {
    test::Harness h(test::Load(Sources(Skills(Skill("haymaker", {{"kind", "kills"}, {"kills", 10}})))));
    Start(h);
    SpecialState s = h.rc.Special(1.0, 0);
    CHECK(s.skill);
    CHECK_FALSE(s.ready);  // a counted skill starts the run empty
    CHECK(s.line == "0 / 10 kills");
    CHECK(h.rc.UseSpecial(1.0).code == ErrorCode::NotEligible);
    for (int i = 0; i < 5; ++i) Kill(h.rc, 2.0 + i * 0.1);
    Kill(h.rc, 3.0, true);  // two
    s = h.rc.Special(3.0, 0);
    CHECK(s.line == "7 / 10 kills");
    CHECK(s.fill == Catch::Approx(0.7));
    for (int i = 0; i < 3; ++i) Kill(h.rc, 4.0 + i * 0.1);
    s = h.rc.Special(5.0, 0);
    CHECK(s.ready);
    CHECK(s.charges == 1);
    CHECK(s.line == "Ready");
    for (int i = 0; i < 5; ++i) Kill(h.rc, 6.0 + i * 0.1);  // full: these wait for nothing
    REQUIRE(h.rc.UseSpecial(7.0).ok());
    s = h.rc.Special(7.5, 0);
    CHECK_FALSE(s.ready);
    CHECK(s.line == "0 / 10 kills");
}

TEST_CASE("a style skill fills only with its own style of kill", "[skills]") {
    test::Harness h(test::Load(Sources(Skills(Skill("assassin_mark", {{"kind", "style"}, {"kills", 3}, {"style", "headshot"}}, 0.5)))));
    Start(h);
    Kill(h.rc, 1.0);
    Kill(h.rc, 1.1, true);
    CHECK(h.rc.Special(1.2, 0).line == "0 / 3 headshots");
    Kill(h.rc, 1.3, false, true);
    Kill(h.rc, 1.4, false, true);
    CHECK(h.rc.Special(1.5, 0).line == "2 / 3 headshots");
    Kill(h.rc, 1.6, false, true);
    CHECK(h.rc.Special(1.7, 0).ready);
}

TEST_CASE("a stock skill holds several charges, one more each so many kills", "[skills]") {
    test::Harness h(test::Load(Sources(Skills(Skill("demolition", {{"kind", "stock"}, {"stock", 2}, {"kills", 3}}, 1500.0)))));
    Start(h);
    CHECK(h.rc.Special(0.5, 0).line == "0 of 2");
    for (int i = 0; i < 4; ++i) Kill(h.rc, 1.0 + i * 0.1);
    SpecialState s = h.rc.Special(2.0, 0);
    CHECK(s.charges == 1);
    CHECK(s.ready);
    CHECK(s.line == "1 of 2");
    CHECK(s.fill == Catch::Approx(1.0 / 3.0));
    for (int i = 0; i < 6; ++i) Kill(h.rc, 3.0 + i * 0.1);
    CHECK(h.rc.Special(4.0, 0).charges == 2);  // its cap
    REQUIRE(h.rc.UseSpecial(5.0).ok());
    REQUIRE(h.rc.UseSpecial(6.0).ok());
    CHECK(h.rc.UseSpecial(7.0).code == ErrorCode::NotEligible);
    CHECK(h.rc.Special(7.0, 0).line == "0 of 2");
}

TEST_CASE("a streak skill needs its kills in a row, each soon after the last", "[skills]") {
    test::Harness h(test::Load(Sources(Skills(Skill("lucky_break", {{"kind", "streak"}, {"kills", 3}, {"window_seconds", 3}}, 6.0)))));
    Start(h);
    Kill(h.rc, 1.0);
    Kill(h.rc, 2.0);
    SpecialState s = h.rc.Special(2.5, 0);
    CHECK(s.line == "2 / 3 in a row");
    CHECK(s.chain_left == Catch::Approx(2.5));
    CHECK(h.rc.Special(5.5, 0).line == "0 / 3 in a row");  // the run broke
    Kill(h.rc, 6.0);  // starts again
    Kill(h.rc, 8.0);
    CHECK_FALSE(h.rc.Special(8.5, 0).ready);
    Kill(h.rc, 10.5);
    CHECK(h.rc.Special(10.6, 0).ready);
}

TEST_CASE("the pause holds a streak's window and Assassin's Mark", "[skills]") {
    {
        test::Harness h(test::Load(Sources(Skills(Skill("lucky_break", {{"kind", "streak"}, {"kills", 3}, {"window_seconds", 3}}, 6.0)))));
        Start(h);
        Kill(h.rc, 1.0);
        Kill(h.rc, 2.0);
        h.rc.PauseClocks(12.0, 10.0);  // paused 2 to 12: the next kill at 13 is 1 s after the last
        CHECK(h.rc.Special(12.5, 0).line == "2 / 3 in a row");
        Kill(h.rc, 13.0);
        CHECK(h.rc.Special(13.1, 0).ready);
    }
    {
        json skill = Skill("assassin_mark", {{"kind", "style"}, {"kills", 1}, {"style", "headshot"}}, 0.5);
        skill["duration_seconds"] = 8;
        test::Harness h(test::Load(Sources(Skills(skill))));
        Start(h);
        Kill(h.rc, 1.0, false, true);
        REQUIRE(h.rc.UseSpecial(2.0).ok());
        CHECK(h.rc.Executes(9.0));
        h.rc.PauseClocks(13.0, 10.0);  // paused 3 to 13: its 8 s run to 20
        CHECK(h.rc.Executes(19.5));
        CHECK_FALSE(h.rc.Executes(20.5));
    }
}

TEST_CASE("a hurt skill fills with the damage taken", "[skills]") {
    test::Harness h(test::Load(Sources(Skills(json{{"kind", "g_surge"}, {"name", "Surge"}, {"duration_seconds", 4},
                                                   {"charge", {{"kind", "hurt"}, {"hurt_share", 0.5}}}}))));
    Start(h);
    Hurt(h.rc, 1.0, 200.0);
    CHECK(h.rc.Special(1.1, 0).line == "40%");
    Kill(h.rc, 1.2);  // kills do nothing for it
    CHECK(h.rc.Special(1.3, 0).line == "40%");
    Hurt(h.rc, 2.0, 300.0);
    REQUIRE(h.rc.Special(2.1, 0).ready);
    REQUIRE(h.rc.UseSpecial(3.0).ok());
    CHECK(h.rc.Invulnerable(6.5));  // G-Virus Surge: untouchable for its 4 s
    CHECK_FALSE(h.rc.Invulnerable(7.5));
}

TEST_CASE("a long skill's clock runs, and each kill takes seconds off it", "[skills]") {
    json skill = Skill("field_surgery", {{"kind", "long"}, {"seconds_per_kill", 3}}, 0.4);
    skill["cooldown_seconds"] = 100;
    test::Harness h(test::Load(Sources(Skills(skill))));
    Start(h);
    REQUIRE(h.rc.Special(0.5, 0).ready);  // the clock's kinds start ready
    REQUIRE(h.rc.UseSpecial(1.0).ok());
    CHECK(h.rc.Special(11.0, 0).line == "90 s");
    for (int i = 0; i < 10; ++i) Kill(h.rc, 11.0 + i * 0.01);
    CHECK(h.rc.Special(11.2, 0).cooldown_left == Catch::Approx(59.8).margin(0.01));
}

TEST_CASE("a skill's charge carries from one arena to the next", "[skills]") {
    test::Harness h(test::Load(Sources(Skills(Skill("haymaker", {{"kind", "kills"}, {"kills", 100}})))));
    REQUIRE(h.rc.StartRun("alpha", 7, "alpha_base").ok());
    ToShop(h.rc, 0.0);  // the arena's own kills (fewer than 100)
    const SpecialState before = h.rc.Special(50.0, 0);
    CHECK(before.fill_count > 0);
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(0).ok());
    REQUIRE(h.rc.BeginArena(100.0).ok());
    CHECK(h.rc.Special(100.5, 0).fill_count == before.fill_count);
}

TEST_CASE("the shop sells two skill levels: faster, then harder", "[skills]") {
    test::Harness h(test::Load(Sources(Skills(Skill("haymaker", {{"kind", "kills"}, {"kills", 10}})))));
    REQUIRE(h.rc.StartRun("alpha", 7, "alpha_base").ok());
    ToShop(h.rc, 0.0);
    std::size_t at = SkillOffer(h.rc);
    REQUIRE(at < h.rc.ShopOffers().size());
    CHECK(h.rc.ShopOffers()[at].price == 100);
    CHECK(h.rc.Snapshot(1.0).shop_offers[at].title == "Skill to Lv 2");
    REQUIRE(h.rc.Purchase(at).ok());
    CHECK(h.rc.SkillLevel() == 1);
    CHECK(h.rc.SkillPower(0) == 1.0);
    CHECK(h.rc.Special(1.0, 0).fill_need == 8);  // 10 x 0.75
    REQUIRE(h.rc.RerollShop().ok());
    at = SkillOffer(h.rc);
    REQUIRE(at < h.rc.ShopOffers().size());
    CHECK(h.rc.ShopOffers()[at].price == 200);
    REQUIRE(h.rc.Purchase(at).ok());
    CHECK(h.rc.SkillLevel() == 2);
    CHECK(h.rc.SkillPower(0) == Catch::Approx(1.5));
    CHECK(h.rc.SkillPower(1) == 1.0);
    REQUIRE(h.rc.RerollShop().ok());
    CHECK(SkillOffer(h.rc) == h.rc.ShopOffers().size());  // no third level
}

TEST_CASE("the faster level takes at least one kill off a short count", "[skills]") {
    test::Harness h(test::Load(Sources(Skills(Skill("haymaker", {{"kind", "kills"}, {"kills", 2}})))));
    REQUIRE(h.rc.StartRun("alpha", 7, "alpha_base").ok());
    ToShop(h.rc, 0.0);
    const std::size_t at = SkillOffer(h.rc);
    REQUIRE(at < h.rc.ShopOffers().size());
    REQUIRE(h.rc.Purchase(at).ok());
    CHECK(h.rc.Special(1.0, 0).fill_need == 1);  // 2 x 0.75 rounds to 2: one less
}

TEST_CASE("no skill, no skill tile in the shop", "[skills]") {
    test::Harness h(test::Load(Sources(Skills(Skill("haymaker", {{"kind", "kills"}, {"kills", 10}}), json::object(), false))));
    REQUIRE(h.rc.StartRun("alpha", 7, "alpha_base").ok());
    ToShop(h.rc, 0.0);
    CHECK(SkillOffer(h.rc) == h.rc.ShopOffers().size());
}

TEST_CASE("a time skill's first upgrade shortens its clock", "[skills]") {
    json skill = Skill("sweep_flip", {{"kind", "time"}}, 500.0);
    skill["cooldown_seconds"] = 12;
    test::Harness h(test::Load(Sources(Skills(skill))));
    REQUIRE(h.rc.StartRun("alpha", 7, "alpha_base").ok());
    ToShop(h.rc, 0.0);
    REQUIRE(h.rc.Purchase(SkillOffer(h.rc)).ok());
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(0).ok());
    REQUIRE(h.rc.BeginArena(100.0).ok());
    REQUIRE(h.rc.UseSpecial(101.0).ok());
    CHECK(h.rc.Special(101.0, 0).cooldown_left == Catch::Approx(9.0));
}

TEST_CASE("a skill's charge and level come back with a saved run", "[skills]") {
    test::Harness h(test::Load(Sources(Skills(Skill("haymaker", {{"kind", "kills"}, {"kills", 100}})))));
    REQUIRE(h.rc.StartRun("alpha", 7, "alpha_base").ok());
    ToShop(h.rc, 0.0);
    REQUIRE(h.rc.Purchase(SkillOffer(h.rc)).ok());
    const SpecialState before = h.rc.Special(50.0, 0);
    REQUIRE(h.rc.SaveResumePoint("{}").ok());
    REQUIRE(h.rc.SuspendRun(60.0, "test").ok());
    REQUIRE(h.rc.ResumeRun().ok());
    const SpecialState after = h.rc.Special(61.0, 0);
    CHECK(after.fill_count == before.fill_count);
    CHECK(after.level == 1);
}

TEST_CASE("Lucky Break's shots crit three times over; Assassin's Mark kills the wounded; a marked enemy's hits crit", "[skills]") {
    {
        test::Harness h(test::Load(Sources(Skills(Skill("lucky_break", {{"kind", "streak"}, {"kills", 1}, {"window_seconds", 3}}, 2.0)))));
        Start(h);
        Kill(h.rc, 1.0);
        REQUIRE(h.rc.UseSpecial(2.0).ok());
        CHECK(h.rc.SureCrits() == 2);
        HitContext hit;
        hit.now = 3.0;
        hit.base_damage = 100.0;
        hit.weapon_id = "pistol";
        hit.is_melee = false;
        const auto first = h.rc.ComputeOutgoingMultiplier(hit);
        CHECK(first.crit);
        CHECK(first.breakdown.crit_multiplier == Catch::Approx(3.0));
        h.rc.ComputeOutgoingMultiplier(hit);
        CHECK(h.rc.SureCrits() == 0);
        CHECK(h.rc.ComputeOutgoingMultiplier(hit).breakdown.crit_multiplier < 3.0);  // spent: back to the economy's
    }
    {
        json skill = Skill("assassin_mark", {{"kind", "style"}, {"kills", 1}, {"style", "headshot"}}, 0.5);
        skill["duration_seconds"] = 8;
        test::Harness h(test::Load(Sources(Skills(skill))));
        Start(h);
        Kill(h.rc, 1.0, false, true);
        REQUIRE(h.rc.UseSpecial(2.0).ok());
        HitContext hit;
        hit.now = 3.0;
        hit.base_damage = 100.0;
        hit.weapon_id = "pistol";
        hit.is_melee = false;
        hit.target_hp = 400.0;
        hit.target_hp_max = 1000.0;
        const auto has_execute = [](const OutgoingResult& r) {
            return std::any_of(r.procs.begin(), r.procs.end(), [](const WeaponProc& p) { return p.kind == ProcKind::Execute; });
        };
        CHECK(has_execute(h.rc.ComputeOutgoingMultiplier(hit)));
        hit.target_hp = 600.0;  // over half
        CHECK_FALSE(has_execute(h.rc.ComputeOutgoingMultiplier(hit)));
        hit.target_hp = 400.0;
        hit.target_is_boss = true;  // never a boss
        CHECK_FALSE(has_execute(h.rc.ComputeOutgoingMultiplier(hit)));
        hit.target_is_boss = false;
        hit.now = 10.5;  // its 8 s are over
        CHECK_FALSE(has_execute(h.rc.ComputeOutgoingMultiplier(hit)));
    }
    {
        test::Harness h(test::Load(Sources(Skills(Skill("haymaker", {{"kind", "kills"}, {"kills", 10}})))));
        Start(h);
        HitContext hit;
        hit.now = 1.0;
        hit.base_damage = 100.0;
        hit.weapon_id = "pistol";
        hit.is_melee = false;
        hit.target_marked = true;
        CHECK(h.rc.ComputeOutgoingMultiplier(hit).crit);
    }
}

TEST_CASE("Piers's bolts on the button: the kills fill its stock, not the next gun hit", "[skills]") {
    ContentSources src = Sources(Skills(Skill("overcharge", {{"kind", "stock"}, {"stock", 3}, {"kills", 2}}, 1500.0)));
    src = test::EditFixture([](json&, json&, json& characters, json&, json& eco) {
        characters["characters"][0]["skins"] = json::array({json{{"id", "alpha_base"}, {"name", "Base"}, {"costume_index", 0},
                                                               {"build", {{"overcharge", {{"every", 2}, {"damage", 500}}}}}}});
        eco["run"]["starting_supplies"] = 100000;
    });
    src.skills = Skills(Skill("overcharge", {{"kind", "stock"}, {"stock", 3}, {"kills", 2}}, 1500.0)).dump();
    test::Harness h(test::Load(src));
    Start(h);
    for (int i = 0; i < 4; ++i) Kill(h.rc, 1.0 + i * 0.1);
    CHECK_FALSE(h.rc.Overcharged());
    CHECK(h.rc.Special(2.0, 0).charges == 2);
}

TEST_CASE("a charm's special takes LB+R3 when the skill has LB+RB", "[skills]") {
    SkinBuild b;
    b.special.kind = "assassin_mark";
    b.skill_slot = 0;
    CharmDef grapple;
    grapple.id = "grapple_gun";
    grapple.special.kind = "flip";
    b.charms.push_back(grapple);
    ApplyCharmSpecial(b);
    CHECK(b.special.kind == "assassin_mark");
    CHECK(b.special_2.kind == "flip");
    CHECK(b.special_charm == "grapple_gun");
    CHECK(b.special_charm_slot == 1);
    ApplyCharmSpecial(b);  // once only
    CHECK(b.special_2.kind == "flip");
}

TEST_CASE("online: the guest's skill follows the host's count, and the host spends the guest's use", "[skills]") {
    test::Harness h(test::Load(Sources(Skills(Skill("haymaker", {{"kind", "kills"}, {"kills", 10}})))));
    Start(h);
    h.rc.MirrorSkill(1.0, 0, 159.0 / 255.0, 1, 0.0, false);  // the heartbeat's byte for 5 of 8
    SpecialState s = h.rc.Special(1.0, 0);
    CHECK(s.level == 1);
    CHECK(s.fill_need == 8);
    CHECK(s.fill_count == 5);
    CHECK(s.line == "5 / 8 kills");
    h.rc.MirrorSkill(2.0, 1, 0.0, 1, 0.0, false);
    REQUIRE(h.rc.Special(2.0, 0).ready);
    REQUIRE(h.rc.UseSpecial(3.0).ok());  // its own use, on its way to the host
    h.rc.MirrorSkill(3.1, 1, 0.0, 1, 0.0, true);  // the host has not applied it yet: still spent here
    CHECK_FALSE(h.rc.Special(3.1, 0).ready);

    test::Harness host(test::Load(Sources(Skills(Skill("haymaker", {{"kind", "kills"}, {"kills", 2}})))));
    Start(host);
    CHECK_FALSE(host.rc.HostUsesSkill(1.0));  // nothing to spend
    Kill(host.rc, 1.5);
    Kill(host.rc, 1.6);
    CHECK(host.rc.HostUsesSkill(2.0));
    CHECK(host.rc.Special(2.0, 0).charges == 0);
}

TEST_CASE("the shipped skills.json gives every character theirs, on the skins the user picked", "[skills]") {
    const auto content = test::Load(ReadContentSources(test::ConfigDir()));
    REQUIRE(content->skills().enabled);
    const auto build = [&](const char* character, const char* skin) -> const SkinBuild& {
        const CharacterDef* c = content->FindCharacter(character);
        REQUIRE(c != nullptr);
        const SkinDef* s = FindSkin(*c, skin);
        REQUIRE(s != nullptr);
        return s->build;
    };
    CHECK(build("chris", "chris_bsaa").special.kind == "haymaker");
    CHECK(build("sheva", "sheva_tribal").special.kind == "scout_mark");
    CHECK(build("jill", "jill_bsaa").special.kind == "sweep_flip");
    CHECK(build("jill", "jill_battle_suit").special.kind == "smg_spin");  // her note: not every skin has one (Twin Fury, 2026-12-14)
    CHECK(build("jill", "jill_battle_suit").skill_slot == -1);
    CHECK(build("jill", "jill_classic").special.kind == "perfect_dodge");
    CHECK(build("wesker", "wesker_re4").special.kind == "cobra_chain");  // "only for RE4 variant"
    CHECK(build("wesker", "wesker_midnight").special.kind == "dash");
    CHECK(build("wesker", "wesker_midnight").special_2.kind == "burst");
    CHECK(build("wesker", "wesker_stars").skill_slot == -1);
    CHECK(build("josh", "josh_bsaa").special.kind == "max_straight");
    CHECK(build("josh", "josh_bsaa").special_2.kind == "backup");  // his Backup on LB+R3
    CHECK(build("barry", "barry_stars").special.charge.kind == "stock");
    CHECK(build("rebecca", "rebecca_stars").special.charge.kind == "long");
    CHECK(build("excella", "excella_dress").special.kind == "disco_spin");
    CHECK(build("leon", "leon_dsc").special.charge.kind == "streak");
    CHECK(build("ada", "ada_agent").special.charge.style == "headshot");
    CHECK(build("hunk", "hunk_re2r").special.kind == "umbrella_strike");
    CHECK(build("claire", "claire_degeneration").skill_slot == 0);  // her Biker Charge, as today
    CHECK(build("krauser", "krauser_face_paint").skill_slot == 0);  // his Mutated Arm, as today (his trait gives it)
    CHECK(build("piers", "piers_asia").special.kind == "overcharge");
    CHECK(build("piers", "piers_asia").special_2.kind == "dash");
    CHECK(build("sherry", "sherry_asia").special.charge.kind == "hurt");
    CHECK(build("tester", "tester_kit").skill_slot == -1);
}
