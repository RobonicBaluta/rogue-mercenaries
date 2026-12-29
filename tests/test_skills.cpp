// The character skills (configs/skills.json; the Character Skills workshop, 2026-12-10): one skill per character on LB+RB,
// a skin's own special moving to LB+R3; seven ways to charge (time, long, kills, style, stock, streak, hurt); own kills
// only; carried from arena to arena; the shop's two upgrade levels; every switch in the file (the user's idea: "Make it easy
// to rollback for each character independently").
#include <algorithm>
#include <set>
#include <utility>
#include <string>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "rm/unlock_all.h"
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

// Since the Skills Upgrade workshop (2026-12-27) a move has levels only when skills.json's "moves" lists it: the skill's kind
// is listed (no tricks of its own words), and `moves` adds others.
json Skills(const json& skill, const json& extra = json::object(), bool enabled = true, const json& moves = json::object()) {
    json entry = {{"character", "alpha"}, {"skill", skill}};
    for (const auto& [k, v] : extra.items()) entry[k] = v;
    json listed = moves;
    if (skill.contains("kind") && !listed.contains(skill["kind"].get<std::string>())) listed[skill["kind"].get<std::string>()] = json::object();
    return json{{"schema_version", 1}, {"enabled", enabled}, {"upgrades", {{"prices", {100, 200}}}}, {"moves", listed},
                {"characters", json::array({entry})}};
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
    CHECK_FALSE(h.rc.Invulnerable(3.5));  // G-Virus Surge is no longer untouchable (the Sherry surge rework, 2026-12-27)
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
    CHECK(build("wesker", "wesker_midnight").special.power == Catch::Approx(7.0));  // "a bit longer" (2026-12-29): 5 m before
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
    // Sherry's surge fills with kills since its rework (2026-12-27): being hurt filled it, and its full heal gave it all back.
    CHECK(build("sherry", "sherry_asia").special.charge.kind == "kills");
    CHECK(build("sherry", "sherry_asia").special.charge.kills == 10);
    CHECK(build("sherry", "sherry_asia").special.duration_seconds == Catch::Approx(10.0));
    CHECK(build("sherry", "sherry_asia").special.power == Catch::Approx(0.1));
    CHECK(build("tester", "tester_kit").skill_slot == -1);
}

// ---- Each move's own levels (the Skills Upgrade workshop, 2026-12-27, https://claude.ai/artifact/3spm3n6gZSiznHbz7zTK4R) ----
namespace {

json UpTwin() {
    return json{
        {"special",
         {{"kind", "smg_spin"}, {"name", "Spin"}, {"icon", "smg_spin"}, {"cooldown_seconds", 1}, {"power", 450}, {"duration_seconds", 3.5},
          {"charge", {{"kind", "stock"}, {"stock", 4}, {"kills", 5}, {"cost", 4}}}}},
        {"special_2",
         {{"kind", "dual_smg"}, {"name", "Sweep"}, {"icon", "dual_smg"}, {"cooldown_seconds", 20}, {"power", 70}, {"duration_seconds", 2.5},
          {"charge", {{"kind", "long"}, {"seconds_per_kill", 1}}}}},
        {"special_3",
         {{"kind", "smg_slide"}, {"name", "Slide"}, {"icon", "smg_slide"}, {"cooldown_seconds", 1.5}, {"power", 60}, {"duration_seconds", 2},
          {"charge", {{"kind", "charges"}, {"stock", 2}, {"seconds", 12}}}}},
        {"special_4",
         {{"kind", "smg_stream"}, {"name", "Stream"}, {"icon", "smg_stream"}, {"cooldown_seconds", 1}, {"power", 60}, {"duration_seconds", 2.5},
          {"charge", {{"kind", "shared"}, {"from", 0}, {"cost", 2}}}}},
    };
}

// alpha_base (the skill alone), alpha_dash (the skill, and a dash on LB+R3) and alpha_twin (four moves, the skill off).
ContentSources UpSources(const json& skills) {
    ContentSources src = test::EditFixture([](json&, json&, json& characters, json&, json& eco) {
        characters["characters"][0]["skins"] = json::array({
            json{{"id", "alpha_base"}, {"name", "Base"}, {"costume_index", 0}},
            json{{"id", "alpha_dash"},
                 {"name", "Dash"},
                 {"costume_index", 1},
                 {"build",
                  {{"special", {{"kind", "dash"}, {"name", "Dash"}, {"icon", "dash"}, {"cooldown_seconds", 2}, {"power", 5},
                                {"duration_seconds", 0.5}}}}}},
            json{{"id", "alpha_twin"}, {"name", "Twin"}, {"costume_index", 2}, {"build", UpTwin()}},
        });
        eco["run"]["starting_supplies"] = 100000;
        eco["shop"]["restock_price"] = 5;
    });
    src.skills = skills.dump();
    return src;
}

json UpSkills(const json& skill, const json& moves) {
    return json{{"schema_version", 1},
                {"enabled", true},
                {"upgrades",
                 {{"prices", {100, 200}},
                  {"prices_by_moves", json::array({json{{"moves", 2}, {"prices", {80, 140}}}, json{{"moves", 4}, {"prices", {60, 110}}}})}}},
                {"moves", moves},
                {"characters", json::array({json{{"character", "alpha"}, {"skill", skill}, {"skins", {{"alpha_twin", false}}}}})}};
}

json TwinMoves() {
    return json{{"smg_spin", {{"lv2", "Kills in it refill it"}, {"lv3", "Ends in a blast"}}},
                {"dual_smg", json::object()},
                {"smg_slide", {{"lv2", "Untouchable"}, {"lv3", "A third charge"}}},
                {"smg_stream", {{"lv2", "Costs a quarter"}, {"lv3", "Piercing"}, {"faster", false}}}};
}

std::vector<std::size_t> MoveOffers(const RunController& rc) {
    std::vector<std::size_t> out;
    const auto& offers = rc.ShopOffers();
    for (std::size_t i = 0; i < offers.size(); ++i) {
        if (offers[i].kind == ShopOfferKind::SkillUpgrade) out.push_back(i);
    }
    return out;
}

// Each move's level, two bits a button (RunController::MirrorMoveLevels).
std::uint8_t Levels(int a, int b = 0, int c = 0, int d = 0) { return static_cast<std::uint8_t>(a | (b << 2) | (c << 4) | (d << 6)); }

// The levels bought in the first shop, then the next arena begun at 100 s (it fills a "charges" move's new charges).
void LevelsThenArena(test::Harness& h, std::uint8_t levels) {
    ToShop(h.rc, 0.0);
    h.rc.MirrorMoveLevels(levels);
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(0).ok());
    REQUIRE(h.rc.BeginArena(100.0).ok());
}

}  // namespace

TEST_CASE("skills upgrade: two moves, each with its own levels, at the two-move prices", "[skills][skills_upgrade]") {
    test::Harness h(test::Load(UpSources(UpSkills(Skill("haymaker", {{"kind", "kills"}, {"kills", 10}}),
                                                  json{{"haymaker", {{"lv2", "Holds two"}, {"lv3", "Shockwave"}}},
                                                       {"dash", {{"trick", "wesker_dash"}, {"lv2", "Floors them"}, {"lv3", "Three in a row"},
                                                                 {"harder", false}}}}))));
    REQUIRE(h.rc.StartRun("alpha", 7, "alpha_dash").ok());
    CHECK(h.rc.LevelledMoves() == 2);
    ToShop(h.rc, 0.0);
    std::vector<std::size_t> offers = MoveOffers(h.rc);
    REQUIRE(offers.size() == 2);  // both moves, no draw
    const RunSnapshot snap = h.rc.Snapshot(1.0);
    CHECK(h.rc.ShopOffers()[offers[0]].price == 80);
    CHECK(h.rc.ShopOffers()[offers[1]].price == 80);
    CHECK(snap.shop_offers[offers[0]].title == "Skill to Lv 2");
    CHECK(snap.shop_offers[offers[0]].detail == "Holds two; 25% faster");
    CHECK(snap.shop_offers[offers[0]].slot == 0);
    CHECK(snap.shop_offers[offers[1]].title == "Dash to Lv 2");
    CHECK(snap.shop_offers[offers[1]].slot == 1);
    CHECK(snap.shop_offers[offers[1]].id == "dash");
    REQUIRE(h.rc.Purchase(offers[1]).ok());  // the dash alone goes up
    CHECK(h.rc.MoveLevel(1) == 1);
    CHECK(h.rc.MoveLevel(0) == 0);
    CHECK(h.rc.SkillLevel() == 0);
    REQUIRE(h.rc.RerollShop().ok());
    offers = MoveOffers(h.rc);
    REQUIRE(offers.size() == 2);
    const RunSnapshot again = h.rc.Snapshot(2.0);
    for (const std::size_t at : offers) {
        const int slot = again.shop_offers[at].slot;
        CHECK(h.rc.ShopOffers()[at].price == (slot == 1 ? 140 : 80));
        if (slot == 1) CHECK(again.shop_offers[at].detail == "Three in a row");  // its harder is off: the trick alone
    }
}

TEST_CASE("skills upgrade: four moves, two of them a shop, drawn again by RESTOCK", "[skills][skills_upgrade]") {
    test::Harness h(test::Load(UpSources(UpSkills(Skill("haymaker", {{"kind", "kills"}, {"kills", 10}}), TwinMoves()))));
    REQUIRE(h.rc.StartRun("alpha", 7, "alpha_twin").ok());
    CHECK(h.rc.LevelledMoves() == 4);
    ToShop(h.rc, 0.0);
    std::set<int> seen;
    for (int i = 0; i < 12; ++i) {
        const std::vector<std::size_t> offers = MoveOffers(h.rc);
        REQUIRE(offers.size() == 2);
        CHECK(h.rc.ShopOffers()[offers[0]].target_slot != h.rc.ShopOffers()[offers[1]].target_slot);
        for (const std::size_t at : offers) {
            CHECK(h.rc.ShopOffers()[at].price == 60);
            seen.insert(h.rc.ShopOffers()[at].target_slot);
        }
        REQUIRE(h.rc.RerollShop().ok());
    }
    CHECK(seen.size() >= 3);
    // Two moves at Lv 3: the other two are offered, with no draw.
    h.rc.MirrorMoveLevels(Levels(2, 0, 2, 0));
    REQUIRE(h.rc.RerollShop().ok());
    const std::vector<std::size_t> offers = MoveOffers(h.rc);
    REQUIRE(offers.size() == 2);
    std::set<int> slots;
    for (const std::size_t at : offers) slots.insert(h.rc.ShopOffers()[at].target_slot);
    CHECK(slots == std::set<int>{1, 3});
}

TEST_CASE("skills upgrade: Battle Suit Jill's tricks in the core: a third slide, a cheaper stream, a spin its kills fill", "[skills][skills_upgrade]") {
    test::Harness h(test::Load(UpSources(UpSkills(Skill("haymaker", {{"kind", "kills"}, {"kills", 10}}), TwinMoves()))));
    REQUIRE(h.rc.StartRun("alpha", 7, "alpha_twin").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    CHECK(h.rc.Special(0.1, 2).charges_max == 2);
    CHECK(h.rc.Special(0.1, 3).cost == 2);
    test::KillN(h.rc, h.rc.RemainingEnemies(), 1.0);
    REQUIRE(h.rc.CompleteArena(30.0).ok());
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    h.rc.MirrorMoveLevels(Levels(1, 0, 2, 1));
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(0).ok());
    REQUIRE(h.rc.BeginArena(100.0).ok());
    CHECK(h.rc.Special(100.1, 2).charges_max == 3);  // Lv 3: a third charge
    CHECK(h.rc.Special(100.1, 2).charges == 3);      // full as the arena begins
    CHECK(h.rc.Special(100.1, 3).cost == 1);         // Lv 2: a quarter of the spin's meter
    CHECK(h.rc.Special(100.1, 0).fill_need == 4);    // Lv 2's boost: 5 x 0.75
    // Its charge (9 s, Lv 2's boost on 12) comes back on its own clock, from the move's end.
    REQUIRE(h.rc.UseSpecial(101.0, 1.0, 2, 1.0).ok());
    CHECK(h.rc.Special(102.0, 2).charges == 2);
    CHECK(h.rc.Special(102.0 + 9.0 - 0.01, 2).charges == 2);
    CHECK(h.rc.Special(102.0 + 9.0 + 0.01, 2).charges == 3);
    // A full spin, then its own kills fill it a quarter for every 3.
    const int spin_before = h.rc.Special(119.0, 0).charges;
    for (int i = 0; i < 4 * (4 - spin_before); ++i) Kill(h.rc, 120.0 + i * 0.01);
    REQUIRE(h.rc.Special(121.0, 0).charges == 4);
    REQUIRE(h.rc.UseSpecial(122.0, 1.0, 0, 3.5).ok());
    for (int i = 0; i < 3; ++i) Kill(h.rc, 123.0 + i * 0.1);
    CHECK(h.rc.Special(124.0, 0).charges == 1);
    for (int i = 0; i < 3; ++i) Kill(h.rc, 130.0 + i * 0.1);  // after it: 4 a quarter again
    CHECK(h.rc.Special(131.0, 0).charges == 1);
    Kill(h.rc, 131.5);
    CHECK(h.rc.Special(132.0, 0).charges == 2);
}

TEST_CASE("skills upgrade: the slide at Lv 2 is untouchable while it plays", "[skills][skills_upgrade]") {
    test::Harness h(test::Load(UpSources(UpSkills(Skill("haymaker", {{"kind", "kills"}, {"kills", 10}}), TwinMoves()))));
    REQUIRE(h.rc.StartRun("alpha", 7, "alpha_twin").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    REQUIRE(h.rc.UseSpecial(1.0, 1.0, 2, 2.0).ok());
    CHECK_FALSE(h.rc.Invulnerable(2.0));  // Lv 1: not
    h.rc.MirrorMoveLevels(Levels(0, 0, 1, 0));
    REQUIRE(h.rc.UseSpecial(5.0, 1.0, 2, 2.0).ok());
    CHECK(h.rc.Invulnerable(6.0));
    h.rc.SpecialMoveOver(6.5, 2, false);  // the slide over sooner: so is its untouchable
    CHECK_FALSE(h.rc.Invulnerable(6.6));
}

TEST_CASE("skills upgrade: Claire's two charges, Krauser's arm on kills, Josh's straight on any kill, Wesker's three dashes", "[skills][skills_upgrade]") {
    {
        json skill = Skill("charge", {{"kind", "time"}}, 300.0);
        skill["cooldown_seconds"] = 10;
        test::Harness h(test::Load(UpSources(UpSkills(skill, json{{"charge", json::object()}}))));
        REQUIRE(h.rc.StartRun("alpha", 7, "alpha_base").ok());
        LevelsThenArena(h, Levels(1));
        const SpecialState s = h.rc.Special(100.5, 0);
        CHECK(s.charge == "charges");
        CHECK(s.charges_max == 2);
        CHECK(s.charges == 2);
        REQUIRE(h.rc.UseSpecial(101.0, 1.0, 0, 0.5).ok());
        REQUIRE(h.rc.UseSpecial(103.0, 1.0, 0, 0.5).ok());  // a moment between, not 10 s
        CHECK_FALSE(h.rc.UseSpecial(105.0, 1.0, 0, 0.5).ok());
        CHECK(h.rc.Special(101.5 + 7.5 + 0.01, 0).charges == 1);  // each back in 10 s, a quarter off (Lv 2's boost)
    }
    {
        json skill = Skill("arm_sweep", {{"kind", "time"}}, 2500.0);
        skill["cooldown_seconds"] = 30;
        test::Harness h(test::Load(UpSources(UpSkills(skill, json{{"arm_sweep", json::object()}}))));
        Start(h);
        h.rc.MirrorMoveLevels(Levels(1));
        REQUIRE(h.rc.UseSpecial(1.0, 1.0, 0, 1.0).ok());
        CHECK(h.rc.Special(2.0, 0).cooldown_left == Catch::Approx(22.5));  // 30 x 0.75
        Kill(h.rc, 3.0);
        CHECK(h.rc.Special(3.0, 0).cooldown_left == Catch::Approx(19.5));  // 21.5 left, 2 s nearer
    }
    {
        test::Harness h(test::Load(UpSources(UpSkills(Skill("max_straight", {{"kind", "style"}, {"kills", 5}, {"style", "melee"}}),
                                                      json{{"max_straight", json::object()}}))));
        Start(h);
        h.rc.MirrorMoveLevels(Levels(1));
        CHECK(h.rc.Special(0.5, 0).fill_need == 8);  // 10 of any kind, a quarter off
        Kill(h.rc, 1.0);                            // a gun's kill counts
        Kill(h.rc, 1.1, true);                      // a melee kill counts two
        CHECK(h.rc.Special(1.2, 0).fill_count == 3);
    }
    {
        test::Harness h(test::Load(UpSources(UpSkills(Skill("haymaker", {{"kind", "kills"}, {"kills", 10}}),
                                                      json{{"dash", {{"trick", "wesker_dash"}}}}))));
        REQUIRE(h.rc.StartRun("alpha", 7, "alpha_dash").ok());
        LevelsThenArena(h, Levels(0, 2));
        CHECK(h.rc.Special(100.5, 1).charges == 3);
        REQUIRE(h.rc.UseSpecial(101.0, 1.0, 1, 0.5).ok());  // a quarter second between dashes
        REQUIRE(h.rc.UseSpecial(101.8, 1.0, 1, 0.5).ok());
        REQUIRE(h.rc.UseSpecial(102.6, 1.0, 1, 0.5).ok());
        CHECK_FALSE(h.rc.UseSpecial(103.4, 1.0, 1, 0.5).ok());
        CHECK(h.rc.Special(103.1 + 1.5 - 0.01, 1).charges == 0);
        CHECK(h.rc.Special(103.1 + 1.5 + 0.01, 1).charges == 3);  // all three back at once, 2 s x 0.75 after the last
    }
}

TEST_CASE("skills upgrade: Chris's Haymaker holds two at Lv 2", "[skills][skills_upgrade]") {
    test::Harness h(test::Load(UpSources(UpSkills(Skill("haymaker", {{"kind", "kills"}, {"kills", 4}}), json{{"haymaker", json::object()}}))));
    Start(h);
    h.rc.MirrorMoveLevels(Levels(1));
    for (int i = 0; i < 6; ++i) Kill(h.rc, 1.0 + i * 0.1);  // 3 a charge with the boost
    CHECK(h.rc.Special(2.0, 0).charges == 2);
    CHECK(h.rc.Special(2.0, 0).charges_max == 2);
}

TEST_CASE("skills upgrade: Excella's encore at Lv 3 is a free second spin within 4 s", "[skills][skills_upgrade]") {
    test::Harness h(test::Load(UpSources(UpSkills(Skill("disco_spin", {{"kind", "style"}, {"kills", 1}, {"style", "melee"}}),
                                                  json{{"disco_spin", json::object()}}))));
    Start(h);
    h.rc.MirrorMoveLevels(Levels(2));
    Kill(h.rc, 0.5, true);
    REQUIRE(h.rc.UseSpecial(1.0, 1.0, 0, 1.0).ok());
    CHECK_FALSE(h.rc.Special(1.5, 0).encore);  // still spinning
    const SpecialState s = h.rc.Special(3.0, 0);
    CHECK(s.encore);
    CHECK(s.ready);
    CHECK(s.line == "Again!");
    REQUIRE(h.rc.UseSpecial(3.0, 1.0, 0, 1.0).ok());  // free: no charge
    CHECK_FALSE(h.rc.Special(4.5, 0).encore);
    CHECK_FALSE(h.rc.UseSpecial(4.5, 1.0, 0, 1.0).ok());  // once only
    // Unused, the window closes.
    Kill(h.rc, 5.0, true);
    REQUIRE(h.rc.UseSpecial(6.0, 1.0, 0, 1.0).ok());
    CHECK(h.rc.Special(7.0 + 3.9, 0).encore);
    CHECK_FALSE(h.rc.Special(7.0 + 4.1, 0).encore);
}

// The Sherry surge rework (2026-12-27; the user: "we need to rework completely, she's basically inmortal"; the workshop
// https://claude.ai/artifact/F8Fit6bJuosmbNZ3MmBe4U, 1A at its middle strength): 10 kills fill it; for 10 s each kill heals her
// 10% and nothing makes her flinch; nothing makes her untouchable; its own kills don't fill it again. Lv 2: each kill in it adds a
// second, up to 16 s; Lv 3 (and its boost): 15% a kill.
namespace {
std::vector<HealRequest> SurgeHeals(RunController& rc) {
    std::vector<HealRequest> out;
    for (HealRequest& r : rc.ConsumeHealRequests())
        if (r.source == "g_surge") out.push_back(std::move(r));
    return out;
}
}  // namespace

TEST_CASE("G-Virus Surge: kills fill it; for 10 s each kill heals 10%, no flinch, no untouchable", "[skills][sherry_surge]") {
    json skill = Skill("g_surge", {{"kind", "kills"}, {"kills", 10}}, 0.1);
    skill["duration_seconds"] = 10;
    test::Harness h(test::Load(UpSources(UpSkills(skill, json{{"g_surge", {{"lv2", "Each kill in it adds 1 s, up to 16 s"}}}}))));
    Start(h);
    Hurt(h.rc, 0.5, 600.0);  // being hurt fills nothing now
    CHECK_FALSE(h.rc.Special(0.6, 0).ready);
    for (int i = 0; i < 9; ++i) Kill(h.rc, 1.0 + i * 0.1);
    CHECK_FALSE(h.rc.Special(2.0, 0).ready);
    CHECK(SurgeHeals(h.rc).empty());  // no surge yet: no heal
    Kill(h.rc, 2.0);
    REQUIRE(h.rc.Special(2.1, 0).ready);
    REQUIRE(h.rc.UseSpecial(3.0).ok());
    CHECK(h.rc.SurgeLeft(3.0) == Catch::Approx(10.0));
    CHECK_FALSE(h.rc.Invulnerable(3.5));
    IncomingContext hit;
    hit.now = 4.0;
    hit.amount = 50.0;
    hit.hp = 500.0;
    hit.hp_max = 1000.0;
    const IncomingResult in = h.rc.ComputeIncoming(hit);
    CHECK(in.multiplier > 0.0);  // she takes the hit ...
    CHECK(in.no_reaction);       // ... without a flinch

    // Each kill in it heals 10 percent, and fills nothing.
    for (int i = 0; i < 3; ++i) Kill(h.rc, 5.0 + i);
    const std::vector<HealRequest> heals = SurgeHeals(h.rc);
    REQUIRE(heals.size() == 3);
    for (const HealRequest& r : heals) CHECK(r.fraction_of_max == Catch::Approx(0.1));
    CHECK(h.rc.Special(8.0, 0).fill_count == 0);
    CHECK(h.rc.SurgeLeft(8.0) == Catch::Approx(5.0));  // Lv 1: kills add no time

    // Over at 13 s: a kill heals nothing and fills it again.
    CHECK(h.rc.SurgeLeft(13.0) == 0.0);
    hit.now = 13.5;
    CHECK_FALSE(h.rc.ComputeIncoming(hit).no_reaction);
    Kill(h.rc, 13.5);
    CHECK(SurgeHeals(h.rc).empty());
    CHECK(h.rc.Special(13.6, 0).fill_count == 1);
}

TEST_CASE("G-Virus Surge: Lv 2 adds a second a kill up to 16 s, Lv 3 heals 15%; an arena's own", "[skills][skills_upgrade][sherry_surge]") {
    json skill = Skill("g_surge", {{"kind", "kills"}, {"kills", 10}}, 0.1);
    skill["duration_seconds"] = 10;
    test::Harness h(test::Load(UpSources(UpSkills(skill, json{{"g_surge", {{"lv2", "Each kill in it adds 1 s, up to 16 s"}}}}))));
    Start(h);
    h.rc.MirrorMoveLevels(Levels(1));
    for (int i = 0; i < 8; ++i) Kill(h.rc, 1.0 + i * 0.1);  // Lv 2's boost: 8 kills
    REQUIRE(h.rc.Special(2.0, 0).ready);
    REQUIRE(h.rc.UseSpecial(2.0).ok());
    CHECK(h.rc.SurgeLeft(2.0) == Catch::Approx(10.0));
    Kill(h.rc, 3.0);
    CHECK(h.rc.SurgeLeft(3.0) == Catch::Approx(10.0));  // 13 s, not 12
    for (int i = 0; i < 10; ++i) Kill(h.rc, 4.0 + i * 0.1);
    CHECK(h.rc.SurgeLeft(5.0) == Catch::Approx(13.0));  // at most 16 s from its use: 18 s
    for (const HealRequest& r : SurgeHeals(h.rc)) CHECK(r.fraction_of_max == Catch::Approx(0.1));
    IncomingContext hit;
    hit.now = 17.5;
    hit.amount = 50.0;
    hit.hp = 500.0;
    hit.hp_max = 1000.0;
    CHECK(h.rc.ComputeIncoming(hit).no_reaction);  // its no-flinch follows

    // Lv 3: 15 percent a kill.
    h.rc.MirrorMoveLevels(Levels(2));
    for (int i = 0; i < 8; ++i) Kill(h.rc, 20.0 + i * 0.1);
    REQUIRE(h.rc.UseSpecial(21.0).ok());
    Kill(h.rc, 22.0);
    const std::vector<HealRequest> heals = SurgeHeals(h.rc);
    REQUIRE(heals.size() == 1);
    CHECK(heals[0].fraction_of_max == Catch::Approx(0.15));

    // The next arena begins without it (its 16 s would run to 37 s).
    test::KillN(h.rc, h.rc.RemainingEnemies(), 23.0);
    REQUIRE(h.rc.IsArenaComplete());
    REQUIRE(h.rc.SurgeLeft(24.0) > 0.0);
    REQUIRE(h.rc.CompleteArena(24.0).ok());
    CHECK(h.rc.SurgeLeft(24.0) == 0.0);  // over with its arena (the second read: a quick next arena kept its no-flinch)
    CHECK_FALSE(h.rc.Unstoppable(24.5));
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(0).ok());
    REQUIRE(h.rc.BeginArena(26.0).ok());
    CHECK(h.rc.SurgeLeft(26.5) == 0.0);
    hit.now = 26.5;
    CHECK_FALSE(h.rc.ComputeIncoming(hit).no_reaction);
}

TEST_CASE("G-Virus Surge: the pause holds it; an online shadow's arena end ends it", "[skills][sherry_surge]") {
    json skill = Skill("g_surge", {{"kind", "kills"}, {"kills", 10}}, 0.1);
    skill["duration_seconds"] = 10;
    test::Harness h(test::Load(UpSources(UpSkills(skill, json{{"g_surge", json::object()}}))));
    Start(h);
    for (int i = 0; i < 10; ++i) Kill(h.rc, 1.0 + i * 0.1);
    REQUIRE(h.rc.UseSpecial(2.0).ok());
    h.rc.PauseClocks(10.0, 5.0);  // paused from 5 to 10: 7 s still to run
    CHECK(h.rc.SurgeLeft(10.0) == Catch::Approx(7.0));
    CHECK(h.rc.SurgeStarted() == Catch::Approx(7.0));
    CHECK(h.rc.Unstoppable(16.5));
    CHECK_FALSE(h.rc.Unstoppable(17.5));
    Kill(h.rc, 16.0);
    CHECK(SurgeHeals(h.rc).size() == 1);  // a kill at 16 s is still in it
    // An online guest's shadow: its arena over (the host's word) ends it there too.
    for (int i = 0; i < 10; ++i) Kill(h.rc, 20.0 + i * 0.1);
    REQUIRE(h.rc.UseSpecial(21.0).ok());
    REQUIRE(h.rc.MirrorOnlineArena(1, false, 22.0).ok());
    CHECK(h.rc.SurgeLeft(22.0) == 0.0);
    CHECK_FALSE(h.rc.Unstoppable(22.5));
}

TEST_CASE("G-Virus Surge online: the guest's shadow takes the host's longer count", "[skills][sherry_surge][online]") {
    json skill = Skill("g_surge", {{"kind", "kills"}, {"kills", 10}}, 0.1);
    skill["duration_seconds"] = 10;
    test::Harness h(test::Load(UpSources(UpSkills(skill, json{{"g_surge", json::object()}}))));
    Start(h);
    for (int i = 0; i < 10; ++i) Kill(h.rc, 1.0 + i * 0.1);
    REQUIRE(h.rc.UseSpecial(2.0).ok());
    h.rc.MirrorSurge(5.0, 7.0);  // the host says 7 s left, as here: nothing
    CHECK(h.rc.SurgeLeft(5.0) == Catch::Approx(7.0));
    h.rc.MirrorSurge(5.0, 7.4);  // a message's delay (the host began it a little later): nothing
    CHECK(h.rc.SurgeLeft(5.0) == Catch::Approx(7.0));
    h.rc.MirrorSurge(5.0, 8.0);  // a kill's second there
    CHECK(h.rc.SurgeLeft(5.0) == Catch::Approx(8.0));
    h.rc.MirrorSurge(5.0, 10.0);  // two more
    CHECK(h.rc.SurgeLeft(5.0) == Catch::Approx(10.0));
    IncomingContext hit;
    hit.now = 14.5;
    hit.amount = 50.0;
    hit.hp = 500.0;
    hit.hp_max = 1000.0;
    CHECK(h.rc.ComputeIncoming(hit).no_reaction);
    h.rc.MirrorSurge(20.0, 0.0);  // none: nothing
    h.rc.MirrorSurge(20.0, 1000.0);  // nonsense: nothing
    CHECK(h.rc.SurgeLeft(20.0) == 0.0);
}

TEST_CASE("skills upgrade: Ada's mark longer, then on kills; Leon's lucky shot back on a kill; Rebecca's untouchable", "[skills][skills_upgrade]") {
    {
        json skill = Skill("assassin_mark", {{"kind", "style"}, {"kills", 1}, {"style", "headshot"}}, 0.5);
        skill["duration_seconds"] = 8;
        test::Harness h(test::Load(UpSources(UpSkills(skill, json{{"assassin_mark", {{"harder", false}}}}))));
        Start(h);
        h.rc.MirrorMoveLevels(Levels(1));
        Kill(h.rc, 1.0, false, true);
        REQUIRE(h.rc.UseSpecial(2.0).ok());
        CHECK(h.rc.state().execute_until == Catch::Approx(14.0));  // 12 s at Lv 2
        Kill(h.rc, 3.0);
        CHECK(h.rc.state().execute_until == Catch::Approx(14.0));  // kills add nothing yet
        h.rc.MirrorMoveLevels(Levels(2));
        Kill(h.rc, 4.0, false, true);
        REQUIRE(h.rc.UseSpecial(5.0).ok());
        CHECK(h.rc.state().execute_until == Catch::Approx(17.0));
        for (int i = 0; i < 12; ++i) Kill(h.rc, 6.0 + i * 0.1);
        CHECK(h.rc.state().execute_until == Catch::Approx(25.0));  // a second a kill, up to 20 s from its use
    }
    {
        test::Harness h(test::Load(UpSources(UpSkills(Skill("lucky_break", {{"kind", "streak"}, {"kills", 1}, {"window_seconds", 3}}, 2.0),
                                                      json{{"lucky_break", json::object()}}))));
        Start(h);
        h.rc.MirrorMoveLevels(Levels(1));
        Kill(h.rc, 1.0);
        REQUIRE(h.rc.UseSpecial(2.0).ok());
        CHECK(h.rc.SureCrits() == 8);  // 8 shots at Lv 2
        HitContext hit;
        hit.now = 3.0;
        hit.base_damage = 100.0;
        hit.weapon_id = "pistol";
        hit.is_melee = false;
        hit.target_hp = 50.0;
        hit.target_hp_max = 1000.0;
        (void)h.rc.ComputeOutgoingMultiplier(hit);
        CHECK(h.rc.SureCrits() == 7);  // Lv 2: a kill spends it
        h.rc.MirrorMoveLevels(Levels(2));
        (void)h.rc.ComputeOutgoingMultiplier(hit);
        CHECK(h.rc.SureCrits() == 7);  // Lv 3: a lucky shot that kills comes back
        hit.target_hp = 100000.0;
        (void)h.rc.ComputeOutgoingMultiplier(hit);
        CHECK(h.rc.SureCrits() == 6);  // one that does not kill is spent
    }
    {
        json skill = Skill("field_surgery", {{"kind", "time"}}, 0.4);
        skill["cooldown_seconds"] = 100;
        test::Harness h(test::Load(UpSources(UpSkills(skill, json{{"field_surgery", json::object()}}))));
        Start(h);
        h.rc.MirrorMoveLevels(Levels(1));
        REQUIRE(h.rc.UseSpecial(1.0).ok());
        CHECK(h.rc.Invulnerable(5.9));
        CHECK_FALSE(h.rc.Invulnerable(6.1));
    }
}

TEST_CASE("skills upgrade: a refund toward a move's charge (Cobra Chain's half, Piers's dash a kill)", "[skills][skills_upgrade]") {
    test::Harness h(test::Load(UpSources(UpSkills(Skill("cobra_chain", {{"kind", "kills"}, {"kills", 12}}), json{{"cobra_chain", json::object()}}))));
    Start(h);
    h.rc.MirrorMoveLevels(Levels(2));
    CHECK(h.rc.Special(0.5, 0).fill_need == 9);
    h.rc.MoveRefund(1.0, 0, 0.0, 0.5);
    CHECK(h.rc.Special(1.0, 0).fill_count == 4);  // 4.5 of 9
    h.rc.MoveRefund(1.1, 0, 1.0);
    h.rc.MoveRefund(1.2, 0, 0.0, 0.5);
    CHECK(h.rc.Special(1.2, 0).charges == 1);
}

TEST_CASE("skills upgrade: each move's level and its shop's offers come back with a saved run, and cross online in one byte", "[skills][skills_upgrade]") {
    test::Harness h(test::Load(UpSources(UpSkills(Skill("haymaker", {{"kind", "kills"}, {"kills", 10}}),
                                                  json{{"haymaker", json::object()}, {"dash", {{"trick", "wesker_dash"}}}}))));
    REQUIRE(h.rc.StartRun("alpha", 7, "alpha_dash").ok());
    ToShop(h.rc, 0.0);
    const std::vector<std::size_t> offers = MoveOffers(h.rc);
    REQUIRE(offers.size() == 2);
    const std::size_t dash = h.rc.ShopOffers()[offers[0]].target_slot == 1 ? offers[0] : offers[1];
    REQUIRE(h.rc.Purchase(dash).ok());
    CHECK(h.rc.PackedMoveLevels() == Levels(0, 1));
    REQUIRE(h.rc.SaveResumePoint("{}").ok());
    REQUIRE(h.rc.SuspendRun(60.0, "test").ok());
    REQUIRE(h.rc.ResumeRun().ok());
    CHECK(h.rc.MoveLevel(1) == 1);
    CHECK(h.rc.MoveLevel(0) == 0);
    std::set<int> slots;
    for (const std::size_t at : MoveOffers(h.rc)) slots.insert(h.rc.ShopOffers()[at].target_slot);
    CHECK(slots == std::set<int>{0, 1});
    h.rc.MirrorMoveLevels(Levels(2, 2));
    CHECK(h.rc.PackedMoveLevels() == Levels(2, 2));
    h.rc.MirrorMoveLevels(Levels(3, 1));  // no level 3 on the wire: that button stays
    CHECK(h.rc.MoveLevel(0) == 2);
    CHECK(h.rc.MoveLevel(1) == 1);
}

TEST_CASE("skills upgrade: a move's line, and what the file refuses", "[skills][skills_upgrade]") {
    SkillsConfig sk;
    MoveUpgrade u;
    u.text = {"A third charge", "Piercing"};
    CHECK(MoveLevelLine(sk, u, 1) == "A third charge; 25% faster");
    CHECK(MoveLevelLine(sk, u, 2) == "Piercing; 50% harder");
    u.harder = false;
    CHECK(MoveLevelLine(sk, u, 2) == "Piercing");
    MoveUpgrade none;
    CHECK(MoveLevelLine(sk, none, 1) == "Charges 25% faster");
    CHECK(MoveLevelLine(sk, none, 2) == "Hits 50% harder");
    CHECK(MoveLevelLine(sk, none, 3).empty());
    const json skill = Skill("haymaker", {{"kind", "kills"}, {"kills", 10}});
    const auto errors = [](const json& skills) {
        const auto loaded = Content::LoadFromStrings(UpSources(skills));
        for (const std::string& e : loaded.errors) UNSCOPED_INFO("got: " << e);
        return loaded.errors;
    };
    CHECK(Has(errors(UpSkills(skill, json{{"haymaker", {{"lv2", std::string(45, 'x')}}}})), "longer than 44"));
    CHECK(Has(errors(UpSkills(skill, json{{"haymaker", {{"trick", "spin_twice"}}}})), "unknown trick"));
    CHECK(errors(UpSkills(skill, TwinMoves())).empty());
}

TEST_CASE("skills upgrade: the shipped skills.json gives every move its levels and the workshop's prices", "[skills][skills_upgrade]") {
    const auto content = test::Load(ReadContentSources(test::ConfigDir()));
    const SkillsConfig& sk = content->skills();
    // Every character's skill and every skin's own move (not the tester's pick, nor a charm's) has its two levels.
    for (const CharacterDef& c : content->characters()) {
        for (const SkinDef& skin : c.skins) {
            for (int slot = 0; slot < kSpecialSlots; ++slot) {
                const SkinSpecial& sp = skin.build.Special(slot);
                if (!sp.Any() || sp.kind == "element_pick") continue;
                INFO(c.id << " " << skin.id << " " << sp.kind);
                CHECK(sk.MoveOf(c.id, sp.kind) != nullptr);
            }
        }
    }
    for (const auto& [character, trait] : {std::pair{"claire", "claire_biker"}, std::pair{"krauser", "krauser_mutated_arm"}}) {
        const PerkDef* p = content->FindPerk(trait);
        REQUIRE(p != nullptr);
        REQUIRE(p->build);
        CHECK(sk.MoveOf(character, p->build->special.kind) != nullptr);
    }
    CHECK(sk.MoveOf("wesker", "dash")->trick == "wesker_dash");
    CHECK(sk.MoveOf("piers", "dash")->trick == "piers_dash");
    CHECK(sk.PricesFor(1) == std::array<std::int64_t, 2>{5000, 9000});
    CHECK(sk.PricesFor(2) == std::array<std::int64_t, 2>{4000, 7000});
    CHECK(sk.PricesFor(4) == std::array<std::int64_t, 2>{3000, 5500});
}

TEST_CASE("skills upgrade: the fight's helpers: a move by its trick, a guard, Disco Spin's pay, Ada's reloads", "[skills][skills_upgrade]") {
    {
        test::Harness h(test::Load(UpSources(UpSkills(Skill("disco_spin", {{"kind", "style"}, {"kills", 1}, {"style", "melee"}}),
                                                      json{{"disco_spin", json::object()}}))));
        REQUIRE(h.rc.StartRun("alpha", 7, "alpha_base").ok());
        // Out of the fight a guard and the pay do nothing.
        h.rc.GuardUntil(1.0e9);
        CHECK_FALSE(h.rc.Invulnerable(1.0e6));
        h.rc.MirrorMoveLevels(Levels(1));
        CHECK(h.rc.MovePays(0.5, 0, 3) == 0);
        h.rc.MirrorMoveLevels(Levels(0));
        REQUIRE(h.rc.BeginArena(0.0).ok());
        CHECK(h.rc.MoveSlotOf("disco_spin") == 0);
        CHECK(h.rc.MoveSlotOf("haymaker") == -1);
        const std::int64_t before = h.rc.TeamSupplies();
        CHECK(h.rc.MovePays(1.0, 0, 3) == 0);  // Lv 1 pays nothing
        h.rc.MirrorMoveLevels(Levels(1));
        CHECK(h.rc.MovePays(1.0, 0, 3) == 3 * RunController::kSpinPaysEach);  // Lv 2: 100 Naira for each one floored
        CHECK(h.rc.MovePays(1.1, 0, 0) == 0);
        CHECK(h.rc.MovePays(1.2, 0, 80) == 50 * RunController::kSpinPaysEach);  // never more than 50 at once
        CHECK(h.rc.MovePays(1.3, 1, 3) == 0);  // only the spin's own slot
        CHECK(h.rc.TeamSupplies() == before + 53 * RunController::kSpinPaysEach);
        // A guard keeps the player untouchable until then, only in the fight, and never shortens one.
        h.rc.GuardUntil(5.0);
        CHECK(h.rc.Invulnerable(4.9));
        CHECK_FALSE(h.rc.Invulnerable(5.1));
        h.rc.GuardUntil(3.0);
        CHECK(h.rc.Invulnerable(4.9));
        // A plain guard's hits still take their reaction; an unstoppable one's (Midnight Wesker's dodge) none, and grabs break.
        IncomingContext hit;
        hit.now = 4.0;
        hit.amount = 50.0;
        hit.hp = 500.0;
        hit.hp_max = 1000.0;
        IncomingResult plain = h.rc.ComputeIncoming(hit);
        CHECK(plain.multiplier == 0.0);
        CHECK_FALSE(plain.no_reaction);
        CHECK_FALSE(h.rc.BreaksGrabs(4.0));
        h.rc.GuardUntil(6.0, true);
        hit.now = 5.5;
        IncomingResult dodged = h.rc.ComputeIncoming(hit);
        CHECK(dodged.multiplier == 0.0);
        CHECK(dodged.no_reaction);
        CHECK(h.rc.BreaksGrabs(5.5));
        CHECK(h.rc.Unstoppable(5.9));
        CHECK_FALSE(h.rc.Unstoppable(6.1));
        CHECK_FALSE(h.rc.Invulnerable(6.1));
    }
    {
        json skill = Skill("assassin_mark", {{"kind", "style"}, {"kills", 1}, {"style", "headshot"}}, 0.5);
        skill["duration_seconds"] = 8;
        test::Harness h(test::Load(UpSources(UpSkills(skill, json{{"assassin_mark", {{"harder", false}}}}))));
        Start(h);
        const auto kill = [&](double now, bool headshot = false) {
            KillEvent k;
            k.now = now;
            k.by_player = true;
            k.was_melee = false;
            k.headshot = headshot;
            return h.rc.OnEnemyKilled(k);
        };
        kill(1.0, true);
        REQUIRE(h.rc.UseSpecial(2.0).ok());
        CHECK(kill(3.0).refill_fraction < 1.0);  // Lv 1: no reload
        h.rc.MirrorMoveLevels(Levels(1));
        CHECK(kill(4.0).refill_fraction == 1.0);  // Lv 2: each kill in the mark reloads her gun
        CHECK(kill(20.0).refill_fraction < 1.0);  // ... in the mark only
    }
}

TEST_CASE("skills upgrade: Josh's Backup every arena at Lv 3, and the best gun Sheva carries at Lv 2", "[skills][skills_upgrade]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    Profile p;
    UnlockEverything(p, *r.content);
    test::Harness h(r.content, p);
    REQUIRE(h.rc.StartRun("josh", 7, "josh_bsaa").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    const int slot = h.rc.MoveSlotOf("backup");
    REQUIRE(slot >= 0);
    CHECK(h.rc.MoveEveryArenas(slot) == 2);
    h.rc.MirrorMoveLevels(static_cast<std::uint8_t>(1 << (slot * 2)));
    CHECK(h.rc.MoveEveryArenas(slot) == 2);
    h.rc.MirrorMoveLevels(static_cast<std::uint8_t>(2 << (slot * 2)));
    CHECK(h.rc.MoveEveryArenas(slot) == 1);
    // His best gun by its damage share: the Uncommon Lv 2 SIG 556 he starts with, over his handgun.
    const WeaponInstance* best = h.rc.BestGun();
    REQUIRE(best != nullptr);
    CHECK(best->base_id == "sig556");
    for (const WeaponInstance& w : h.rc.state().weapons) CHECK(h.rc.GunShare(w) <= h.rc.GunShare(*best));
}

TEST_CASE("skills upgrade: levels that reach an online guest's shadow mid-arena, and an own special's count kept there", "[skills][skills_upgrade][online]") {
    {
        // Midnight Wesker's three dashes: the heartbeat's levels come after the arena's start refilled his charges.
        test::Harness h(test::Load(UpSources(UpSkills(Skill("haymaker", {{"kind", "kills"}, {"kills", 10}}),
                                                      json{{"dash", {{"trick", "wesker_dash"}}}}))));
        REQUIRE(h.rc.StartRun("alpha", 7, "alpha_dash").ok());
        REQUIRE(h.rc.BeginArena(0.0).ok());
        h.rc.MirrorMoveLevels(Levels(0, 2));
        CHECK(h.rc.Special(0.5, 1).charges == 3);
        REQUIRE(h.rc.UseSpecial(1.0, 1.0, 1, 0.5).ok());
        h.rc.MirrorMoveLevels(Levels(0, 1));  // a level down (never in a run) settles what it has
        CHECK(h.rc.Special(1.2, 1).charges_max <= 1);
    }
    {
        // An own special as the skill (Claire's charge, Krauser's arm; here the skin's dash with Wesker's three charges): an
        // online guest's uses of it never reach the host, so the host's count (the heartbeat's) does not refill it.
        const json skills = {{"schema_version", 1},
                             {"enabled", true},
                             {"upgrades", {{"prices", {100, 200}}}},
                             {"moves", {{"dash", {{"trick", "wesker_dash"}}}}},
                             {"characters", json::array({json{{"character", "alpha"}, {"own_special", true}}})}};
        test::Harness h(test::Load(UpSources(skills)));
        REQUIRE(h.rc.StartRun("alpha", 7, "alpha_dash").ok());
        REQUIRE(h.rc.BeginArena(0.0).ok());
        CHECK(h.rc.SkillIsOwnSpecial());
        REQUIRE(h.rc.SkillSlot() == 0);
        REQUIRE(h.rc.MoveUpgradeOf(0) != nullptr);
        h.rc.MirrorMoveLevels(Levels(2));
        CHECK(h.rc.Special(0.5, 0).charges == 3);
        REQUIRE(h.rc.UseSpecial(1.0, 1.0, 0, 0.5).ok());
        CHECK(h.rc.Special(1.2, 0).charges == 2);
        h.rc.MirrorSkill(1.3, 3, 0.0, 2, 0.0, false);  // the host's seat never spent one
        CHECK(h.rc.Special(1.4, 0).charges == 2);
        CHECK(h.rc.SkillLevel() == 2);
    }
    {
        // Chris's Haymaker is a skills.json skill: its count is the host's.
        const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
        REQUIRE(r.ok());
        Profile p;
        UnlockEverything(p, *r.content);
        test::Harness h(r.content, p);
        REQUIRE(h.rc.StartRun("chris", 7).ok());
        REQUIRE(h.rc.BeginArena(0.0).ok());
        CHECK_FALSE(h.rc.SkillIsOwnSpecial());
        h.rc.MirrorSkill(1.0, 1, 0.0, 0, 0.0, false);
        CHECK(h.rc.Special(1.1, h.rc.SkillSlot()).charges == 1);
    }
}
