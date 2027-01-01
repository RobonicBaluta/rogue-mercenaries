// The skills online as solo's (2026-12-21, the user: "all skills have to work too"): what a skill shows on the partner's screen
// (skill_cues.h) both ways, Twin Fury's bullets to the host (Outbox::Stream), its moves and Krauser's on the partner's copy, what
// the partner's moves need loaded, Claire's charge, and a guest's timed skill staying spent.
#include <catch_amalgamated.hpp>

#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <string>

#include "../adapters/re5/src/online_arena_codec.h"
#include "../adapters/re5/src/online_specials_codec.h"
#include "../adapters/re5/src/preload_players.h"
#include "../adapters/re5/src/skill_cues.h"
#include "../adapters/re5/src/wesker_moves.h"
#include "rm/content.h"
#include "rm/run_controller.h"
#include "test_support.h"

using namespace rm;
namespace cue = rmre5::skillcue;
namespace sp = rmre5::online_specials;
namespace wk = rmre5::wesker;
namespace aw = rmre5::netprobe::arena_wire;
using rmre5::online_inventory::Binding;

namespace {
const Binding kGuest{1, 0, 0x2222, 0x1111, 77};
const Binding kHost{0, 1, 0x1111, 0x2222, 77};
const float kSpot[3] = {-10250.5f, 120.25f, 33000.0f};  // 330 m out: past what 16 bits of centimetres hold

sp::Message GuestSays(const cue::Cue& c) {
    sp::Message m;
    m.epoch = 77;
    m.revision = 1;
    m.cue = c;
    return m;
}

aw::Message Heartbeat(const cue::Cue& c) {
    aw::Message m;
    m.slot = 0;
    m.senderIsHost = true;
    m.resourcesReady = true;
    m.senderChallenge = 21;
    m.recipientChallenge = 42;
    m.snapshot.phase = rmre5::netprobe::ArenaPhase::Active;
    m.snapshot.sequence = 1;
    m.snapshot.epoch = 99;
    m.snapshot.target = 30;
    m.snapshot.remaining = 30;
    m.snapshot.hud = rmre5::netprobe::ArenaHud{};
    m.snapshot.hud->cue = c;
    return m;
}

// Every bullet's damage by enemy, as the host would apply what these uses say.
std::map<std::uint16_t, int> Damage(const sp::Outbox& out) {
    std::map<std::uint16_t, int> total;
    for (std::size_t i = 0; i < out.count; ++i)
        for (std::size_t k = 0; k < out.waiting[i].count; ++k) total[out.waiting[i].hits[k].enemy] += out.waiting[i].hits[k].damage;
    for (std::size_t k = 0; k < out.later.count; ++k) total[out.later.hits[k].enemy] += out.later.hits[k].damage;
    return total;
}
}  // namespace

TEST_CASE("a skill's cue crosses both ways as it was made", "[skills][online][cues]") {
    const cue::Cue kCues[] = {
        cue::Next({}, cue::Kind::Demolition, kSpot, 1.0f, 3.0, 9),
        cue::Next({}, cue::Kind::Umbrella, kSpot, -2.5f, 2.0, 0),
        cue::Next({}, cue::Kind::Bolt, kSpot, 3.14159f, 4.0, 0),
        cue::Next({}, cue::Kind::Mark, kSpot, 1.0f, 10.0, 7),
        cue::Next({}, cue::Kind::Zone, kSpot, 0.0f, 5.0, 40, 0, cue::kGas),
        cue::Cue{},  // no skill used yet
    };
    for (const cue::Cue& c : kCues) {
        INFO("kind " << static_cast<int>(c.kind));
        REQUIRE(cue::Valid(c));
        // The guest's, in its specials message.
        sp::Packet packet{};
        REQUIRE(sp::Encode(kGuest, GuestSays(c), packet));
        sp::Message back;
        REQUIRE(sp::Decode(kHost, packet, back));
        CHECK(back.cue == c);
        // The host's, in its heartbeat.
        aw::Packet beat{};
        REQUIRE(aw::Encode(Heartbeat(c), beat));
        aw::Message heard;
        REQUIRE(aw::Decode(beat.data(), beat.size(), heard));
        REQUIRE(heard.snapshot.hud);
        CHECK(heard.snapshot.hud->cue == c);
    }
    CHECK(kCues[0].at[2] == 33000.0f);
    CHECK(kCues[0].Seconds() == 3.0);
    CHECK(kCues[0].amount == 0);  // only the marks count enemies
    CHECK(std::fabs(kCues[1].Yaw() + 2.5f) < 0.001f);
    CHECK(kCues[3].amount == 7);
    CHECK(kCues[3].Seconds() == 10.0);
    CHECK(sp::kPacketSize == 404);
    CHECK(aw::kPacketSize == 652);  // 640 until the Nightmare block (2026-12-23), 540 until the new enemies' units (2026-12-23)
    CHECK(aw::kCueAt == 520);

    // A stray byte in either block is refused.
    sp::Packet packet{};
    REQUIRE(sp::Encode(kGuest, GuestSays(kCues[0]), packet));
    sp::Message back;
    auto stray = packet;
    stray[sp::kCueAt + 6] = 3;  // a move's level past Lv 3 (the Skills Upgrade workshop, 2026-12-27)
    CHECK_FALSE(sp::Decode(kHost, stray, back));
    stray = packet;
    stray[sp::kCueAt + 7] = cue::kBoom;  // a Demolition cue carries no flags: its blast is its kind's
    CHECK_FALSE(sp::Decode(kHost, stray, back));
    stray = packet;
    stray[sp::kCueAt] = cue::kLastKind + 1;  // a skill this version does not know
    CHECK_FALSE(sp::Decode(kHost, stray, back));
    aw::Packet beat{};
    REQUIRE(aw::Encode(Heartbeat(kCues[0]), beat));
    aw::Message heard;
    auto strayBeat = beat;
    strayBeat[aw::kCueAt + 7] = 1;
    CHECK_FALSE(aw::Decode(strayBeat.data(), strayBeat.size(), heard));
    strayBeat = beat;
    strayBeat[aw::kCueAt + 1] = 0;  // a use that never counted
    CHECK_FALSE(aw::Decode(strayBeat.data(), strayBeat.size(), heard));
}

// The Skills Upgrade workshop (2026-12-27): a cue names its move's level (the partner's copy plays Lv 2's and Lv 3's look:
// a wider Demolition that burns, Umbrella's napalm, Overcharge's arcs, a mark that jumps), and two new kinds: a Blast (a
// shockwave, a finale, a bowling ball: its radius, a boom or a burn) and a Zone (Rebecca's mist, HUNK's napalm).
TEST_CASE("a cue carries its move's level, a blast's and a zone's size and look", "[skills][online][cues][skills_upgrade]") {
    const cue::Cue kCues[] = {
        cue::Next({}, cue::Kind::Demolition, kSpot, 0.0f, 3.0, 0, 2),
        cue::Next({}, cue::Kind::Umbrella, kSpot, 1.5f, 2.0, 0, 2),
        cue::Next({}, cue::Kind::Bolt, kSpot, 0.5f, 4.0, 0, 2),
        cue::Next({}, cue::Kind::Mark, kSpot, 0.0f, 14.0, 8, 2),
        cue::Next({}, cue::Kind::Blast, kSpot, 0.0f, 0.35, 40, 2, cue::kBoom),
        cue::Next({}, cue::Kind::Blast, kSpot, 0.0f, 0.0, 80, 2, cue::kBurn),
        cue::Next({}, cue::Kind::Zone, kSpot, 0.0f, 15.0, 40, 2, cue::kMist),
        cue::Next({}, cue::Kind::Zone, kSpot, 0.0f, 6.0, 30, 2, cue::kNapalm),
        cue::Next({}, cue::Kind::Surge, kSpot, 0.0f, 16.0, 0, 2),  // Sherry's G-Virus Surge, its seconds (2026-12-27)
    };
    for (const cue::Cue& c : kCues) {
        INFO("kind " << static_cast<int>(c.kind) << " flags " << static_cast<int>(c.flags));
        REQUIRE(cue::Valid(c));
        CHECK(c.level == 2);
        sp::Packet packet{};
        REQUIRE(sp::Encode(kGuest, GuestSays(c), packet));
        sp::Message back;
        REQUIRE(sp::Decode(kHost, packet, back));
        CHECK(back.cue == c);
        aw::Packet beat{};
        REQUIRE(aw::Encode(Heartbeat(c), beat));
        aw::Message heard;
        REQUIRE(aw::Decode(beat.data(), beat.size(), heard));
        REQUIRE(heard.snapshot.hud);
        CHECK(heard.snapshot.hud->cue == c);
    }
    CHECK(kCues[4].Radius() == 400.0f);  // 4 m: Chris's shockwave
    CHECK(kCues[4].flags == cue::kBoom);
    CHECK(kCues[6].Radius() == 400.0f);
    CHECK(kCues[6].Seconds() == 15.0);
    CHECK(cue::Next({}, cue::Kind::Demolition, kSpot, 0.0f, 3.0, 0, 7).level == 2);  // clamped
    CHECK(cue::Next({}, cue::Kind::Zone, kSpot, 0.0f, 6.0, 30, 0, cue::kBoom).flags == cue::kMist);  // a zone is one of its two
    CHECK(cue::Next({}, cue::Kind::Blast, kSpot, 0.0f, 0.0, 0, 0).amount == 1);  // never a blast of nothing

    // What each kind may hold.
    cue::Cue bad = kCues[4];
    bad.flags = cue::kMist;  // a blast's looks are a boom and a burn
    CHECK_FALSE(cue::Valid(bad));
    bad = kCues[6];
    bad.flags = cue::kMist | cue::kNapalm;  // a zone is one or the other
    CHECK_FALSE(cue::Valid(bad));
    bad = kCues[7];
    bad.tenths = 0;  // a zone lasts
    CHECK_FALSE(cue::Valid(bad));
    bad = kCues[4];
    bad.amount = 0;  // a blast has a size
    CHECK_FALSE(cue::Valid(bad));
    bad = kCues[1];
    bad.flags = cue::kBurn;  // the Umbrella's napalm is its level's, not a flag
    CHECK_FALSE(cue::Valid(bad));
    bad = kCues[0];
    bad.level = 3;
    CHECK_FALSE(cue::Valid(bad));
    // G-Virus Surge's: its seconds, nothing else.
    CHECK(kCues[8].Seconds() == 16.0);
    bad = kCues[8];
    bad.tenths = 0;  // it runs for a while
    CHECK_FALSE(cue::Valid(bad));
    bad = kCues[8];
    bad.amount = 3;
    CHECK_FALSE(cue::Valid(bad));
    bad = kCues[8];
    bad.yaw = 100;
    CHECK_FALSE(cue::Valid(bad));
    CHECK(cue::Next({}, cue::Kind::Surge, kSpot, 0.0f, 0.0, 0).tenths == 1);  // never a surge of nothing
}

TEST_CASE("a cue is always one the other PC takes, whatever the game's numbers are", "[skills][online][cues]") {
    // (A cue the codec refused would hold back the whole heartbeat, and with it the pair.)
    const float inf = std::numeric_limits<float>::infinity(), nan = std::numeric_limits<float>::quiet_NaN();
    const float kPlaces[][3] = {{0.0f, 0.0f, 0.0f}, {nan, 0.0f, inf}, {-inf, 2.0e6f, -2.0e6f}};
    for (const auto& at : kPlaces) {
        for (const float yaw : {0.0f, 40.0f, -40.0f, 3.1416f, -3.1416f, nan, inf}) {
            for (const double seconds : {-1.0, 0.0, 3.0, 1000.0}) {
                for (const auto kind : {cue::Kind::Demolition, cue::Kind::Umbrella, cue::Kind::Bolt, cue::Kind::Mark, cue::Kind::Surge}) {
                    const cue::Cue c = cue::Next({}, kind, at, yaw, seconds, 1000);
                    INFO("kind " << static_cast<int>(kind) << " yaw " << yaw << " seconds " << seconds);
                    CHECK(cue::Valid(c));
                }
            }
        }
    }
    // The same way round however many turns the yaw counted.
    const cue::Cue turned = cue::Next({}, cue::Kind::Bolt, kSpot, 1.0f + 4.0f * 3.14159265f, 0.0, 0);
    CHECK(std::fabs(turned.Yaw() - 1.0f) < 0.001f);
}

TEST_CASE("each use shows once on the partner's screen, and one from before it listened does not", "[skills][online][cues]") {
    const cue::Cue first = cue::Next({}, cue::Kind::Bolt, kSpot, 0.0f, 0.0, 0);
    CHECK(first.serial == 1);
    CHECK_FALSE(cue::IsNew(nullptr, first));  // the arena's first message: it may be the last arena's
    const cue::Cue none{};
    CHECK(cue::IsNew(&none, first));
    CHECK_FALSE(cue::IsNew(&first, first));  // said again by every message after
    const cue::Cue again = cue::Next(first, cue::Kind::Bolt, kSpot, 0.0f, 0.0, 0);
    CHECK(cue::IsNew(&first, again));  // the same skill, the same place: another use
    CHECK_FALSE(cue::IsNew(&first, none));
    cue::Cue last = first;
    last.serial = 255;
    const cue::Cue wrapped = cue::Next(last, cue::Kind::Mark, kSpot, 0.0f, 10.0, 5);
    CHECK(wrapped.serial == 1);  // 0 is "none yet"
    CHECK(cue::IsNew(&last, wrapped));
}

TEST_CASE("Twin Fury's bullets go to the host added up by enemy, late but not lost over two silent seconds", "[skills][online][cues]") {
    sp::Outbox out;
    out.Reset(77);
    // Six bullets between two messages, on two enemies: one use, two hits.
    for (int n = 0; n < 3; ++n) {
        REQUIRE(out.Stream(sp::Move::Smg, {5, 70, -1}));
        REQUIRE(out.Stream(sp::Move::Smg, {6, 70, n == 1 ? std::int8_t{9} : std::int8_t{-1}}));
    }
    REQUIRE(out.count == 1);
    CHECK(out.waiting[0].count == 2);
    CHECK(out.waiting[0].hits[0] == sp::Hit{5, 210, -1});
    CHECK(out.waiting[0].hits[1] == sp::Hit{6, 210, 9});  // its reel, whichever bullet had it
    sp::Message m = out.Build(0);
    sp::Packet packet{};
    REQUIRE(sp::Encode(kGuest, m, packet));

    // Two seconds of fire with the host silent: all the uses but one fill, the rest gathers, and nothing is missing.
    int fired = 6;
    std::map<std::uint16_t, int> expected{{5, 210}, {6, 210}};
    for (int tick = 0; tick < 13; ++tick) {
        for (int n = 0; n < 6; ++n, ++fired) {
            const std::uint16_t enemy = static_cast<std::uint16_t>(5 + fired % 4);
            REQUIRE(out.Stream(sp::Move::Smg, {enemy, 70, -1}));
            expected[enemy] += 70;
        }
        m = out.Build(0);
        CHECK(sp::Valid(m));
    }
    CHECK(out.count == sp::kActions - 1);
    CHECK(out.later.count == 4);
    CHECK(Damage(out) == expected);

    // The use kept free: a flash grenade thrown in the middle of it still goes, and the bullets stay behind it.
    sp::Action* flash = out.Open(sp::Move::Flash);
    REQUIRE(flash != nullptr);
    REQUIRE(out.Stream(sp::Move::Smg, {5, 70, -1}));
    expected[5] += 70;
    CHECK(out.count == sp::kActions);
    CHECK(out.waiting[sp::kActions - 1].move == sp::Move::Flash);
    CHECK(out.waiting[sp::kActions - 1].count == 0);
    CHECK(Damage(out) == expected);

    // The host's side takes every use once, in order, and frees them: the total is what was fired.
    std::map<std::uint16_t, int> applied;
    int flashes = 0, bullets = 0;
    sp::Inbox in;
    for (int beat = 0; beat < 4 && (out.count || out.later.count); ++beat) {
        REQUIRE(sp::Encode(kGuest, out.Build(0), packet));
        sp::Message back;
        REQUIRE(sp::Decode(kHost, packet, back));
        REQUIRE(in.Accept(back));
        while (const sp::Action* next = in.Next()) {
            (next->move == sp::Move::Flash ? flashes : bullets) += 1;
            for (std::size_t k = 0; k < next->count; ++k) applied[next->hits[k].enemy] += next->hits[k].damage;
            in.Applied(next->revision);
        }
        out.Acknowledged(in.applied);
    }
    CHECK(out.count == 0);
    CHECK(out.later.count == 0);
    CHECK(applied == expected);
    CHECK(flashes == 1);
    CHECK(bullets == static_cast<int>(sp::kActions));  // the three that waited and what gathered

    // A new arena forgets what the last one's enemies were owed.
    for (int n = 0; n < 5; ++n) {
        REQUIRE(out.Stream(sp::Move::Smg, {5, 70, -1}));
        (void)out.Build(0);
    }
    REQUIRE(out.later.count == 1);
    out.Reset(78);
    CHECK(out.later.count == 0);
    CHECK(out.count == 0);
}

TEST_CASE("a stream keeps to its limits: a crowd past a use's, a hit past the most a use says", "[skills][online][cues]") {
    sp::Outbox out;
    out.Reset(77);
    for (std::uint16_t enemy = 1; enemy <= sp::kHits + 3; ++enemy) REQUIRE(out.Stream(sp::Move::Smg, {enemy, 70, -1}));
    CHECK(out.count == 2);  // twelve in the first, three in the next
    CHECK(out.waiting[0].count == sp::kHits);
    CHECK(out.waiting[1].count == 3);
    out.Reset(77);
    REQUIRE(out.Stream(sp::Move::Smg, {1, sp::kMaxDamage - 10, -1}));
    REQUIRE(out.Stream(sp::Move::Smg, {1, 70, -1}));
    CHECK(out.count == 2);
    CHECK(sp::Valid(out.Build(0)));
    // Another move's use is not joined.
    out.Reset(77);
    REQUIRE(out.Open(sp::Move::Flash));
    REQUIRE(out.Stream(sp::Move::Smg, {1, 70, -1}));
    CHECK(out.count == 2);
    CHECK(out.waiting[0].count == 0);
}

TEST_CASE("Twin Fury and Krauser's arm play on the partner's copy, from their own boss's motions", "[skills][online][wesker]") {
    const std::pair<const char*, const char*> kMoves[] = {
        {"smg_spin", "uEm84"}, {"dual_smg", "uEm84"}, {"smg_slide", "uEm84"}, {"smg_stream", "uEm84"}, {"arm_sweep", "uEm80"}, {"dash", "uEm80"}};
    for (const auto& [name, archive] : kMoves) {
        INFO(name);
        const wk::Move m = wk::MoveOf(name);
        REQUIRE(m != wk::Move::None);
        CHECK(std::string(wk::BossMoveName(m)) == name);
        const auto* source = rmre5::preloads::BossSourceOf(wk::BossListOwner(m));
        REQUIRE(source != nullptr);
        CHECK(std::string(source->archive) == archive);
        const wk::Look before{0, wk::Move::None, 4, 0};
        CHECK(wk::Compare(&before, wk::Look{0, m, 5, 0}).play);
    }
    CHECK(std::string(wk::BossListOwner(wk::Move::ArmSweep)) == "krauser");  // (the same list as Wesker's today)
}

TEST_CASE("the loads bring what the online partner's moves need, once", "[skills][online][run]") {
    // (Which kinds borrow is this test's own list; mod.cpp's is SpecialBorrowsBoss. What is checked is whose moves count.)
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto player = [&](const char* character, const char* skin) {
        const CharacterDef* c = loaded.content->FindCharacter(character);
        REQUIRE(c != nullptr);
        const SkinDef* s = FindSkin(*c, skin);
        REQUIRE(s != nullptr);
        const PerkDef* trait = !c->starting_passive.empty() ? loaded.content->FindPerk(c->starting_passive) : nullptr;
        return rmre5::preloads::Player{character, s->id, &s->build, trait != nullptr && trait->build ? &*trait->build : nullptr, false};
    };
    const auto needs = [](const std::vector<rmre5::preloads::Player>& local, const rmre5::preloads::Player* partner) {
        const auto borrows = [](const std::string& kind) {
            return IsTwinFuryKind(kind) || kind == "dash" || kind == "burst" || kind == "arm_sweep";
        };
        std::vector<std::string> out;
        for (const char* a : rmre5::preloads::EachOnce(
                 local, [&](const rmre5::preloads::Player& p) { return rmre5::preloads::BossArchiveOf(p, borrows); }, partner)) out.emplace_back(a);
        return out;
    };
    const auto chris = player("chris", "chris_bsaa");
    const auto jill = player("jill", "jill_battle_suit");
    const auto krauser = player("krauser", loaded.content->FindCharacter("krauser")->skins.front().id.c_str());
    CHECK(needs({chris}, nullptr).empty());
    CHECK(needs({chris}, &jill) == std::vector<std::string>{"uEm84"});
    CHECK(needs({chris}, &krauser) == std::vector<std::string>{"uEm80"});
    CHECK(needs({jill}, &jill) == std::vector<std::string>{"uEm84"});  // both of them play her
    CHECK(needs({jill}, &krauser) == std::vector<std::string>{"uEm84", "uEm80"});
}

TEST_CASE("Claire's charge crosses as its own move, its sure crits with it even when it hits nobody", "[skills][online]") {
    sp::Message m;
    m.epoch = 77;
    m.revision = 1;
    m.count = 1;
    m.actions[0].revision = 1;
    m.actions[0].move = sp::Move::Charge;
    m.actions[0].crits = 3;  // Shotgun Rush
    sp::Packet packet{};
    REQUIRE(sp::Encode(kGuest, m, packet));
    sp::Message back;
    REQUIRE(sp::Decode(kHost, packet, back));
    CHECK(back == m);
    m.actions[0].count = 1;
    m.actions[0].hits[0] = {5, 300, 7};
    REQUIRE(sp::Encode(kGuest, m, packet));
    REQUIRE(sp::Decode(kHost, packet, back));
    CHECK(back.actions[0].move == sp::Move::Charge);
    CHECK(back.actions[0].hits[0].damage == 300);
}

TEST_CASE("a guest's timed skill stays spent while the host's heartbeats go on", "[skills][online]") {
    // Claire's Biker Charge and Krauser's Mutated Arm run on a clock (skills.json own_special): their uses are not told to the
    // host's seat, whose count comes back with every heartbeat (MirrorSkill) and must not give them back.
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    for (const char* character : {"claire", "krauser"}) {
        INFO(character);
        const std::string skin = loaded.content->FindCharacter(character)->skins.front().id;
        RunControllerOptions options;
        options.capabilities = Capabilities::All();
        RunController shadow(loaded.content, Profile{}, options);
        OnlineSeatContext context;
        context.unlocked_characters = {character, skin};
        context.installed_mod_skins = {skin};
        REQUIRE(shadow.SetOnlineSeatContext(0, context).ok());
        const Status started = shadow.StartRun(character, 1, skin);
        INFO(started.message);
        REQUIRE(started.ok());
        REQUIRE(shadow.MirrorOnlineArena(1, true, 10.0).ok());
        const int slot = shadow.SkillSlot();
        REQUIRE(slot >= 0);
        REQUIRE(shadow.Special(10.0, slot).ready);
        REQUIRE(shadow.UseSpecial(10.0, 1.0, slot).ok());
        for (double now = 10.1; now < 12.0; now += 0.1) shadow.MirrorSkill(now, 0, 0.0, 0, 0.0, false);
        CHECK_FALSE(shadow.Special(12.0, slot).ready);
    }
}
