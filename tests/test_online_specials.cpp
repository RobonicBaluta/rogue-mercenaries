// M11b B6 (2026-11-29): specials online. The guest's uses and the host's acknowledgement on the wire, the guest's shadow
// run (its own specials and windows, the host's stacks), and the host session's seats playing specials and charm stacks.
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_arena_codec.h"
#include "../adapters/re5/src/online_match_roster.h"
#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_specials_codec.h"
#include "../adapters/re5/src/hook_impact.h"
#include "rm/content.h"
#include "test_support.h"

using namespace rm;
namespace sp = rmre5::online_specials;
namespace aw = rmre5::netprobe::arena_wire;
using rmre5::online_inventory::Binding;

namespace {

// The guest (slot 1) sends; the host (slot 0) receives.
const Binding kGuest{1, 0, 0x2222, 0x1111, 77};
const Binding kHost{0, 1, 0x1111, 0x2222, 77};

sp::Action Use(std::uint32_t revision, sp::Move move, std::initializer_list<sp::Hit> hits) {
    sp::Action a;
    a.revision = revision;
    a.move = move;
    for (const auto& h : hits) a.hits[a.count++] = h;
    return a;
}

aw::Message ActiveArena() {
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
    m.snapshot.stage = 0;
    return m;
}

// As the guest makes it (OnlineGuestShadow): no store, its own selection's seat.
std::unique_ptr<RunController> Shadow(const std::shared_ptr<const Content>& content, const char* character, const char* skin) {
    RunControllerOptions options;
    options.capabilities = Capabilities::All();
    auto shadow = std::make_unique<RunController>(content, Profile{}, options);
    OnlineSeatContext context;
    context.unlocked_characters = {character, skin};
    context.installed_mod_skins.insert(skin);
    REQUIRE(shadow->SetOnlineSeatContext(0, context).ok());
    REQUIRE(shadow->StartRun(character, 1, skin).ok());
    return shadow;
}

}  // namespace

TEST_CASE("only the striking PC accents a damaging Hook, once per swing", "[online][online_specials]") {
    namespace impact = rmre5::hookimpact;
    for (int owner : {0, 1}) {
        CHECK(impact::Connected(owner == 0, true, 600, 100) == (owner == 0));
        CHECK(impact::Connected(owner == 1, true, 600, 0) == (owner == 1));
        CHECK(impact::Motes(owner, owner, true) > impact::Motes(owner, 1 - owner, true));
        CHECK(impact::Motes(owner, 0, false) == 7);
        for (int source = 0; source < 4; ++source)
            CHECK(impact::Motes(impact::kPartner + source, owner, false) == 2);
    }
    CHECK_FALSE(impact::Connected(true, true, 600, 600));
    CHECK_FALSE(impact::Connected(true, true, 0, -50));
    CHECK_FALSE(impact::Connected(true, false, 600, 0));
    impact::Burst b;
    REQUIRE(b.Begin(2, 1.0));
    CHECK_FALSE(b.Begin(2, 1.02));
    CHECK(b.Visible(2, 1.1));
    CHECK_FALSE(b.Visible(2, 1.18));
    CHECK_FALSE(b.Visible(3, 1.1));
    CHECK(b.Begin(2, 2.0));
    CHECK(b.Begin(3, 2.05));
    impact::Contact hit{1, 2, 0x10A, 4.45};
    CHECK_FALSE(hit.Take(2, 1, 0x10A, 20, 4.0));
    CHECK(hit.Take(2, 1, 0x10A, 35, 4.18));
    CHECK_FALSE(hit.Take(2, 1, 0x10A, 36, 4.2));
    hit = {1, 2, 0x112, 5.45};
    CHECK_FALSE(hit.Take(2, 1, 0x10A, 35, 5.1));
    CHECK_FALSE(hit.Take(2, 1, 0x112, 35, 5.2));
    hit = {1, 2, 0x112, 6.45};
    CHECK_FALSE(hit.Take(2, 1, 0x112, 35, 6.5));
}

TEST_CASE("a confirmed Hook sends a small silent impact to either partner once", "[online][online_specials]") {
    namespace impact = rmre5::hookimpact;
    namespace cue = rmre5::skillcue;
    const float at[3] = {820.25f, 130.0f, -2500.0f};
    const cue::Cue last{};
    const auto dust = impact::DustCue(last, at);
    auto answer = ActiveArena();
    answer.snapshot.hud.emplace().cue = dust;
    aw::Packet heartbeat{};
    aw::Message guest;
    REQUIRE(aw::Encode(answer, heartbeat));
    REQUIRE(aw::Decode(heartbeat.data(), heartbeat.size(), guest));
    const auto& seen = guest.snapshot.hud->cue;
    CHECK(impact::IsDust(seen));
    CHECK(seen.at == dust.at);
    CHECK(cue::IsNew(&last, seen));
    CHECK_FALSE(cue::IsNew(&seen, seen));
    sp::Message outgoing, host;
    outgoing.epoch = kGuest.epoch;
    outgoing.revision = 1;
    outgoing.cue = dust;
    sp::Packet packet{};
    REQUIRE(sp::Encode(kGuest, outgoing, packet));
    REQUIRE(sp::Decode(kHost, packet, host));
    CHECK(impact::IsDust(host.cue));
    CHECK(host.cue.at == dust.at);
    CHECK_FALSE(impact::IsDust(cue::Next({}, cue::Kind::Blast, at, 0, 0, 30)));
    CHECK_FALSE(impact::IsDust(cue::Next({}, cue::Kind::Blast, at, 0, 0, 1, 0, cue::kBoom)));
}

TEST_CASE("a guest Hook waits for the host and a health drop on its target", "[online][online_specials]") {
    sp::Message request;
    request.epoch = 77;
    request.revision = 8;
    request.count = 1;
    request.actions[0] = Use(4, sp::Move::Skill, {{321, 100, -1}, {322, 100, -1}});
    sp::Packet packet{};
    sp::Message host;
    REQUIRE(sp::Encode(kGuest, request, packet));
    REQUIRE(sp::Decode(kHost, packet, host));
    const auto& action = host.actions[0];
    rmre5::hookimpact::Pending pending;
    pending.Watch({4, 321, 600}, 200, 1.0);
    pending.Watch({4, 322, 500}, 200, 1.0);
    CHECK_FALSE(pending.Ready(3, 300, 1.1));
    CHECK_FALSE(pending.Ready(action.revision, 200, 1.1));  // host killed the target, guest hit refused
    auto answer = ActiveArena();
    answer.snapshot.epoch = host.epoch;
    answer.senderChallenge = kHost.localChallenge;
    answer.recipientChallenge = kHost.peerChallenge;
    auto& hud = answer.snapshot.hud.emplace();
    hud.specials.emplace().guestAck = action.revision;
    hud.seats[1].offense.damageDealt = 300;
    aw::Packet heartbeat{};
    aw::Message guest;
    REQUIRE(aw::Encode(answer, heartbeat));
    REQUIRE(aw::Decode(heartbeat.data(), heartbeat.size(), guest));
    aw::ReplayWindow window;
    REQUIRE(window.Accept(guest));
    auto clear = guest;
    clear.snapshot.hud.reset();
    clear.snapshot.phase = rmre5::netprobe::ArenaPhase::Cleared;
    clear.snapshot.remaining = 0;
    ++clear.snapshot.sequence;
    REQUIRE(window.Accept(clear));
    REQUIRE(pending.Ready(window.guestAck, window.guestDamage, 1.15));
    clear.snapshot.phase = rmre5::netprobe::ArenaPhase::Preparing;
    clear.snapshot.remaining = clear.snapshot.target;
    ++clear.snapshot.epoch;
    REQUIRE(window.BeginContinuation(clear));
    CHECK_FALSE(pending.Ready(window.guestAck, window.guestDamage, 1.16));
    const auto& seen = *guest.snapshot.hud;
    REQUIRE(pending.Ready(seen.specials->guestAck, seen.seats[1].offense.damageDealt, 1.1));
    CHECK_FALSE(pending.LostHealth(action.revision, 323, 0));
    CHECK_FALSE(pending.LostHealth(action.revision, 321, 600));
    CHECK(pending.LostHealth(action.revision, 322, 400));  // second hit alone
    CHECK(pending.LostHealth(action.revision, action.hits[0].enemy, 600 - action.hits[0].damage));
    CHECK_FALSE(pending.Ready(action.revision, 300, 1.4));
    pending = {};
    CHECK_FALSE(pending.Ready(action.revision, 300, 1.15));
}

TEST_CASE("an online guest's special uses cross the wire intact, bound to its session", "[online][online_specials]") {
    sp::Message m;
    m.epoch = 77;
    m.revision = 5;
    m.carried = 1;
    m.count = 2;
    m.actions[0] = Use(3, sp::Move::Dash, {{0x0102, 200, 9}, {0x0104, 200, 9}});
    m.actions[1] = Use(4, sp::Move::Burst, {{0x0102, 350, 7}});
    sp::Packet packet{};
    REQUIRE(sp::Encode(kGuest, m, packet));
    CHECK(packet.size() == 404);  // 384 until the skill cues (2026-12-21)
    CHECK(packet[2] == 10);
    sp::Message back;
    REQUIRE(sp::Decode(kHost, packet, back));
    CHECK(back == m);
    // Another session's, or the host's own direction, is not taken.
    CHECK_FALSE(sp::Decode(kGuest, packet, back));
    Binding other = kHost;
    other.epoch = 78;
    CHECK_FALSE(sp::Decode(other, packet, back));
    // A byte past the uses, or past a use's hits, is refused.
    auto stray = packet;
    stray[sp::kHeader + 2 * sp::kActionSize] = 1;
    CHECK_FALSE(sp::Decode(kHost, stray, back));
    stray = packet;
    stray[sp::kHeader + 12 + 2 * 6] = 1;
    CHECK_FALSE(sp::Decode(kHost, stray, back));

    // What a use may hold.
    auto bad = m;
    bad.actions[1].revision = 6;  // uses follow one another
    CHECK_FALSE(sp::Valid(bad));
    bad = m;
    bad.actions[0].hits[0].damage = sp::kMaxDamage + 1;
    CHECK_FALSE(sp::Valid(bad));
    bad = m;
    bad.actions[0].hits[0].enemy = 0;
    CHECK_FALSE(sp::Valid(bad));
    bad = m;
    bad.actions[0].holdTenths = 40;  // a hold only with its flag
    CHECK_FALSE(sp::Valid(bad));
    bad.actions[0].flags = sp::kHoldAll;
    CHECK(sp::Valid(bad));
    bad = m;
    bad.actions[2] = Use(5, sp::Move::Dash, {});  // nothing past the count
    CHECK_FALSE(sp::Valid(bad));

    // A perfect dodge: the enemies it holds (no damage) and her sure crits, for the host to apply.
    sp::Message dodge;
    dodge.epoch = 77;
    dodge.revision = 6;
    dodge.count = 1;
    dodge.actions[0] = Use(5, sp::Move::Dodge, {{0x0102, 0, -1}, {0x0104, 0, -1}});
    CHECK_FALSE(sp::Valid(dodge));  // damage 0 only with the hold
    dodge.actions[0].flags = sp::kHoldHits;
    dodge.actions[0].holdTenths = 20;
    dodge.actions[0].crits = 3;
    REQUIRE(sp::Encode(kGuest, dodge, packet));
    REQUIRE(sp::Decode(kHost, packet, back));
    CHECK(back == dodge);
    CHECK(back.actions[0].crits == 3);
    dodge.actions[0].crits = sp::kMaxCrits + 1;
    CHECK_FALSE(sp::Valid(dodge));

    // The Skills Upgrade workshop (2026-12-27): a shock round's hit (Battle Suit Jill's sweep, Piers's dash at Lv 2) asks the
    // host to stun the enemy after the damage; Field Surgery at Lv 2 (the skill's use, no hits) keeps the host's player
    // untouchable too.
    sp::Message upgraded;
    upgraded.epoch = 77;
    upgraded.revision = 7;
    upgraded.count = 2;
    upgraded.actions[0] = Use(6, sp::Move::Dash, {{0x0102, 120, sp::kShock}, {0x0104, 120, 9}});
    upgraded.actions[1] = Use(7, sp::Move::Skill, {});
    upgraded.actions[1].stacks = 1;
    upgraded.actions[1].flags = sp::kGuards;
    REQUIRE(sp::Valid(upgraded));
    REQUIRE(sp::Encode(kGuest, upgraded, packet));
    REQUIRE(sp::Decode(kHost, packet, back));
    CHECK(back == upgraded);
    CHECK(back.actions[0].hits[0].reaction == sp::kShock);
    bad = upgraded;
    bad.actions[0].hits[0].reaction = sp::kShock - 1;  // no reaction below the shock
    CHECK_FALSE(sp::Valid(bad));
    bad = upgraded;
    bad.actions[0].flags = sp::kGuards;  // only the skill's own use guards
    CHECK_FALSE(sp::Valid(bad));
    bad = upgraded;
    bad.actions[1].stacks = 2;  // ... its use itself, not its chain's blows
    CHECK_FALSE(sp::Valid(bad));

    // The Sherry surge rework (2026-12-27): `stacks` 2 is the guest's get-up, alone; the host fills its seat's skill when the perk
    // that got it up does that (HostFillsGuestSkill).
    sp::Message getUp;
    getUp.epoch = 77;
    getUp.revision = 8;
    getUp.count = 1;
    getUp.actions[0] = Use(8, sp::Move::Skill, {});
    getUp.actions[0].stacks = 2;
    REQUIRE(sp::Valid(getUp));
    REQUIRE(sp::Encode(kGuest, getUp, packet));
    REQUIRE(sp::Decode(kHost, packet, back));
    CHECK(back == getUp);
    CHECK(back.actions[0].stacks == 2);
    bad = getUp;
    bad.actions[0].heal = 10;  // no heal with it
    CHECK_FALSE(sp::Valid(bad));
    bad = getUp;
    bad.actions[0] = Use(8, sp::Move::Skill, {{0x0102, 120, 9}});
    bad.actions[0].stacks = 2;  // no hits with it
    CHECK_FALSE(sp::Valid(bad));
    bad = getUp;
    bad.actions[0].stacks = sp::kEggEaten;
    REQUIRE(sp::Encode(kGuest, bad, packet));
    REQUIRE(sp::Decode(kHost, packet, back));
    CHECK(back == bad);
    auto stale = kHost;
    ++stale.epoch;
    CHECK_FALSE(sp::Decode(stale, packet, back));
    bad.actions[0].heal = 10;
    CHECK_FALSE(sp::Valid(bad));
    bad = getUp;
    bad.actions[0].stacks = 4;
    CHECK_FALSE(sp::Valid(bad));
}

TEST_CASE("a shock round's hits gather with the shock kept", "[online][online_specials][skills_upgrade]") {
    sp::Outbox out;
    out.Reset(77);
    REQUIRE(out.Stream(sp::Move::Dash, {0x0102, 50, 9}));
    REQUIRE(out.Stream(sp::Move::Dash, {0x0102, 50, sp::kShock}));
    REQUIRE(out.Stream(sp::Move::Dash, {0x0102, 50, 9}));  // a later plain hit leaves the shock
    REQUIRE(out.count == 1);
    const sp::Action& use = out.waiting[0];
    REQUIRE(use.count == 1);
    CHECK(use.hits[0].damage == 150);
    CHECK(use.hits[0].reaction == sp::kShock);
}

// Desk flamethrower (2026-12-28, the user: "online flamethrower doesn't deal the damage it should deal"): the guest's flame
// crosses as a stream, each enemy in it once a use with its seconds in the flame added up (kFlameTickShare a tick of it), no
// reaction; the host deals it with the guest's own flamethrower.
TEST_CASE("a guest's flame crosses as a stream, its seconds per enemy added up", "[online][online_specials][flamethrower]") {
    CHECK(sp::kFlameTickShare == 60);  // mod.cpp's kStreamDps 300 a second, a tick every 0.2 s (its static_assert keeps them one)
    sp::Outbox out;
    out.Reset(77);
    for (int tick = 0; tick < 5; ++tick) {  // a second of flame on two Majini
        REQUIRE(out.Stream(sp::Move::Flame, {0x0102, sp::kFlameTickShare, -1}));
        REQUIRE(out.Stream(sp::Move::Flame, {0x0104, sp::kFlameTickShare, -1}));
    }
    REQUIRE(out.count == 1);
    const auto message = out.Build(0);
    REQUIRE(sp::Valid(message));
    sp::Packet packet{};
    REQUIRE(sp::Encode(kGuest, message, packet));
    sp::Message back;
    REQUIRE(sp::Decode(kHost, packet, back));
    CHECK(back == message);
    REQUIRE(back.count == 1);
    const sp::Action& use = back.actions[0];
    CHECK(use.move == sp::Move::Flame);
    REQUIRE(use.count == 2);
    CHECK(use.hits[0].enemy == 0x0102);
    CHECK(use.hits[0].damage == 300);
    CHECK(use.hits[0].reaction == -1);
    CHECK(sp::FlameSeconds(use.hits[0].damage) == Catch::Approx(1.0));
    CHECK(sp::FlameSeconds(use.hits[1].damage) == Catch::Approx(1.0));

    // Sent once, the use takes no more: the next tick opens the next use, a Twin Fury burst after it its own, and the flame
    // after that waits (the last free use is never a stream's) until the host names the first applied.
    REQUIRE(out.Stream(sp::Move::Flame, {0x0102, sp::kFlameTickShare, -1}));
    REQUIRE(out.Stream(sp::Move::Smg, {0x0102, 40, -1}));
    REQUIRE(out.Stream(sp::Move::Flame, {0x0102, sp::kFlameTickShare, -1}));
    REQUIRE(out.count == 3);
    CHECK(out.waiting[1].move == sp::Move::Flame);
    CHECK(out.waiting[2].move == sp::Move::Smg);
    CHECK(out.later.move == sp::Move::Flame);
    CHECK(out.later.count == 1);
    out.Acknowledged(use.revision);
    REQUIRE(out.count == 3);
    CHECK(out.waiting[2].move == sp::Move::Flame);
    CHECK(out.waiting[2].hits[0].damage == sp::kFlameTickShare);
    CHECK(sp::Valid(out.Build(0)));

    // The flame's share alone: no reaction (a shock round's stun), hold, crits, heal or stacks.
    auto bad = message;
    bad.actions[0].hits[0].reaction = sp::kShock;
    CHECK_FALSE(sp::Valid(bad));
    CHECK_FALSE(sp::Encode(kGuest, bad, packet));
    bad = message;
    bad.actions[0].hits[0].reaction = 9;
    CHECK_FALSE(sp::Valid(bad));
    bad = message;
    bad.actions[0].flags = sp::kHoldHits;
    bad.actions[0].holdTenths = 10;
    CHECK_FALSE(sp::Valid(bad));
    bad = message;
    bad.actions[0].crits = 1;
    CHECK_FALSE(sp::Valid(bad));
    bad = message;
    bad.actions[0].heal = 5;
    CHECK_FALSE(sp::Valid(bad));
    bad = message;
    bad.actions[0].stacks = 1;
    CHECK_FALSE(sp::Valid(bad));
    bad = message;
    bad.actions[0].hits[0].damage = 0;  // an enemy in it was in the flame
    CHECK_FALSE(sp::Valid(bad));
}

// The second read (2026-12-28): a flame held for minutes on a slow link took three of the four uses, so a dash or a skill had
// one, and its hits after that use was sent were lost. The guest's flame keeps to two uses; its ticks wait in the hold, added
// up by enemy, and go in the next use once the host answers one.
TEST_CASE("a guest's flame keeps to two uses, its ticks held until the host answers", "[online][online_specials][flamethrower]") {
    sp::Outbox out;
    out.Reset(77);
    sp::StreamHold hold(sp::Move::Flame);
    const auto tick = [&](std::uint16_t enemy) {
        REQUIRE(hold.Add({enemy, sp::kFlameTickShare, -1}));
        return hold.Flush(out, 2);
    };
    CHECK(tick(0x0102) == 1);  // a use of its own
    CHECK(tick(0x0102) == 1);  // the same use, not sent yet
    REQUIRE(out.count == 1);
    CHECK(out.waiting[0].hits[0].damage == 2 * sp::kFlameTickShare);
    out.Build(0);
    CHECK(tick(0x0104) == 1);  // the second use
    out.Build(0);
    CHECK(tick(0x0102) == 0);  // two wait for the host: held
    CHECK(tick(0x0102) == 0);
    CHECK(tick(0x0106) == 0);
    REQUIRE(out.count == 2);
    CHECK(out.Waiting(sp::Move::Flame) == 2);
    REQUIRE(hold.held.count == 2);
    CHECK(hold.held.hits[0].damage == 2 * sp::kFlameTickShare);
    // A dash in the middle has two uses free: its hits after the first message still go.
    auto* dash = out.Open(sp::Move::Dash);
    REQUIRE(dash);
    dash->hits[dash->count++] = {0x0108, 200, 9};
    out.Build(0);
    REQUIRE(out.Open(sp::Move::Dash));
    CHECK(hold.Flush(out, 2) == 0);  // still two of the flame's wait
    // The host applies the first flame use: one place free, kept for a move that is no stream (Outbox::StreamRoom).
    out.Acknowledged(out.waiting[0].revision);
    CHECK(out.count == 3);
    CHECK(hold.Flush(out, 2) == 0);
    out.Build(0);
    // ... then the second and the dash's first: what was held goes in one use, nothing lost.
    out.Acknowledged(out.waiting[1].revision);
    REQUIRE(out.count == 1);
    CHECK(hold.Flush(out, 2) == 2);
    CHECK(hold.held.count == 0);
    const sp::Action& last = out.waiting[out.count - 1];
    CHECK(last.move == sp::Move::Flame);
    REQUIRE(last.count == 2);
    CHECK(last.hits[0].damage == 2 * sp::kFlameTickShare);
    CHECK(last.hits[1].enemy == 0x0106);
    CHECK(sp::Valid(out.Build(0)));
    // A new arena: nothing held.
    REQUIRE(hold.Add({0x0102, sp::kFlameTickShare, -1}));
    hold.Clear();
    CHECK(hold.held.count == 0);
    CHECK(hold.held.move == sp::Move::Flame);
}

TEST_CASE("the host applies each guest use once and in order", "[online][online_specials]") {
    sp::Outbox out;
    out.Reset(77);
    sp::Inbox in;
    // The guest's dash: two hits, sent; the use is sealed (a later hit opens the next use).
    auto* dash = out.Open(sp::Move::Dash);
    REQUIRE(dash);
    dash->hits[dash->count++] = {0x0102, 200, 9};
    REQUIRE(out.Open() == dash);
    dash->hits[dash->count++] = {0x0104, 200, 9};
    auto first = out.Build(1);
    CHECK_FALSE(out.Open());
    REQUIRE(in.Accept(first));
    CHECK(in.carried == 1);
    REQUIRE(in.Next());
    CHECK(in.Next()->revision == 1);
    CHECK(in.Next()->count == 2);
    // A burst after it, before the host has applied the dash: both ride the next message.
    auto* burst = out.Open(sp::Move::Burst);
    REQUIRE(burst);
    burst->hits[burst->count++] = {0x0102, 350, 7};
    auto second = out.Build(1);
    CHECK(second.count == 2);
    REQUIRE(in.Accept(second));
    CHECK(in.Accept(second));        // the same message again is fine
    CHECK_FALSE(in.Accept(first));   // an older one is not
    in.Applied(in.Next()->revision);
    CHECK(in.applied == 1);
    REQUIRE(in.Next());
    CHECK(in.Next()->move == sp::Move::Burst);
    in.Applied(2);
    CHECK_FALSE(in.Next());
    in.Applied(2);  // once
    CHECK(in.applied == 2);
    // The host's heartbeat names 2: the guest forgets both, and new uses start at 3.
    out.Acknowledged(2);
    CHECK(out.count == 0);
    CHECK(out.sealed == 0);
    auto* next = out.Open(sp::Move::Flip);
    REQUIRE(next);
    CHECK(next->revision == 3);
    // A message that skips a use is refused.
    sp::Message skip = out.Build(0);
    skip.actions[0].revision = 4;
    skip.revision = 9;
    CHECK_FALSE(in.Accept(skip));
    // At most four uses wait.
    out.Reset(77);
    for (int i = 0; i < 4; ++i) REQUIRE(out.Open(sp::Move::Dash));
    CHECK_FALSE(out.Open(sp::Move::Dash));
    // A new arena starts both sides again.
    sp::Message arena2;
    arena2.epoch = 78;
    arena2.revision = 1;
    REQUIRE(in.Accept(arena2));
    CHECK(in.applied == 0);
}

TEST_CASE("the heartbeat carries both seats' charm stacks and the guest's applied use", "[online][online_specials][combat_hud]") {
    auto m = ActiveArena();
    rmre5::netprobe::ArenaHud hud;
    hud.specials = rmre5::netprobe::ArenaSpecials{{12, 30}, 7};
    m.snapshot.hud = hud;
    aw::Packet packet{};
    aw::Message copy;
    REQUIRE(aw::Encode(m, packet));
    CHECK(packet.size() == 652);  // 640 until the Nightmare block (2026-12-23), 540 until the new enemies' units (2026-12-23), 520 until the skill cues, 480 until the traits block (2026-12-21), 232 until a champion fight's block (2026-11-29), 244 until the statuses, 308 until his look, 316 until the arrows, 320 until the rounds back, 340 until the elites, 380 until the skills, 388 until the stop block, 464 until the named guns, 472 until the perks at work
    CHECK(packet[aw::kSpecialsAt] == 1);
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    REQUIRE(copy.snapshot.hud);
    REQUIRE(copy.snapshot.hud->specials);
    CHECK(*copy.snapshot.hud->specials == *hud.specials);
    auto stray = packet;
    stray[aw::kSpecialsAt + 3] = 5;  // pair with stray group caller bits
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));
    // Conventional pair with players in slots 0 and 1. The occupied slots are checked against the roster.
    hud.specials->ally = 2;
    m.snapshot.hud = hud;
    REQUIRE(aw::Encode(m, packet));
    CHECK(packet[aw::kSpecialsAt + 3] == 2);
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    REQUIRE(copy.snapshot.hud->specials);
    CHECK(copy.snapshot.hud->specials->ally == 2);
    CHECK(*copy.snapshot.hud->specials == *hud.specials);
    stray = packet;
    stray[aw::kSpecialsAt + 3] = 3;
    REQUIRE(aw::Decode(stray.data(), stray.size(), copy));
    CHECK(copy.snapshot.hud->specials->ally == 3);
    stray[aw::kSpecialsAt + 3] = 4;
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));
    // Two Joshes (2026-12-23): the second backup partner's slot in byte 3's high half, beside the first's; the same slot twice,
    // or one outside the slot range, does not cross.
    hud.specials->ally = 2;
    hud.specials->ally2 = 3;
    m.snapshot.hud = hud;
    REQUIRE(aw::Encode(m, packet));
    CHECK(packet.size() == 652);
    CHECK(packet[aw::kSpecialsAt + 3] == 0x32);
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    REQUIRE(copy.snapshot.hud->specials);
    CHECK(copy.snapshot.hud->specials->ally == 2);
    CHECK(copy.snapshot.hud->specials->ally2 == 3);
    CHECK(*copy.snapshot.hud->specials == *hud.specials);
    stray = packet;
    stray[aw::kSpecialsAt + 3] = 0x23;  // Sheva in 3 (the Port's own Josh in 2), the second in 2
    REQUIRE(aw::Decode(stray.data(), stray.size(), copy));
    CHECK(copy.snapshot.hud->specials->ally == 3);
    CHECK(copy.snapshot.hud->specials->ally2 == 2);
    stray[aw::kSpecialsAt + 3] = 0x30;  // the second alone (Sheva gone first): it stands
    REQUIRE(aw::Decode(stray.data(), stray.size(), copy));
    CHECK(copy.snapshot.hud->specials->ally == 0);
    CHECK(copy.snapshot.hud->specials->ally2 == 3);
    stray[aw::kSpecialsAt + 3] = 0x33;
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));
    stray[aw::kSpecialsAt + 3] = 0x42;
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));
    hud.specials->ally2 = 2;  // the same slot as the first: the host never sends it
    m.snapshot.hud = hud;
    CHECK_FALSE(aw::Encode(m, packet));
    hud.specials->ally2 = 0;
    hud.specials->ally = 4;
    m.snapshot.hud = hud;
    CHECK_FALSE(aw::Encode(m, packet));
    // Without it the block is zero, and a block on a frame with no HUD is refused.
    m.snapshot.hud->specials.reset();
    REQUIRE(aw::Encode(m, packet));
    for (std::size_t i = aw::kSpecialsAt; i < aw::kPacketSize; ++i) CHECK(packet[i] == 0);
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    CHECK_FALSE(copy.snapshot.hud->specials);
    auto ready = ActiveArena();
    ready.snapshot.phase = rmre5::netprobe::ArenaPhase::Preparing;
    REQUIRE(aw::Encode(ready, packet));
    packet[aw::kSpecialsAt] = 1;
    CHECK_FALSE(aw::Decode(packet.data(), packet.size(), copy));
}

// Josh Skill online (2026-12-23, "You still can't use both Josh skill at the same time, only sheva appears"): the host's own
// second call was refused and the guest's PC never knew. The block's byte 0 now carries, beside its flag, a bit for each seat
// that flips with each of its calls the host's game answered with nobody, and the last one's seat and why; the same 652 bytes.
TEST_CASE("the heartbeat tells the guest's PC which backup call brought nobody and why", "[online][online_specials][combat_hud]") {
    namespace np = rmre5::netprobe;
    auto m = ActiveArena();
    np::ArenaHud hud;
    hud.specials = np::ArenaSpecials{{0, 0}, 1, 2};
    hud.specials->refusedHost = 1;
    hud.specials->refusedGuest = 1;
    hud.specials->refusedSeat = 1;
    hud.specials->refusedWhy = np::BackupWhyCode("NOT LOADED HERE");
    m.snapshot.hud = hud;
    aw::Packet packet{};
    aw::Message copy;
    REQUIRE(aw::Encode(m, packet));
    CHECK(packet.size() == 652);
    CHECK(packet[aw::kSpecialsAt] == (1 | 1 << 1 | 1 << 2 | 1 << 3 | 6 << 4));
    CHECK(packet[aw::kSpecialsAt + 3] == 2);  // Sheva's slot beside it, as before
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    REQUIRE(copy.snapshot.hud->specials);
    CHECK(*copy.snapshot.hud->specials == *hud.specials);
    CHECK(std::string(np::BackupWhyWords(copy.snapshot.hud->specials->refusedWhy)) == "NOT LOADED HERE");
    // The host's own call (seat 0), every why in turn.
    for (std::uint8_t why = 0; why <= 15; ++why) {
        hud.specials->refusedHost = static_cast<std::uint8_t>(why % 2);
        hud.specials->refusedGuest = static_cast<std::uint8_t>(why / 2 % 2);
        hud.specials->refusedSeat = static_cast<std::uint8_t>(why / 4 % 2);
        hud.specials->refusedWhy = why;
        m.snapshot.hud = hud;
        REQUIRE(aw::Encode(m, packet));
        REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
        CHECK(*copy.snapshot.hud->specials == *hud.specials);
    }
    // A flip past 1 or a seat past the guest is never sent; a block whose flag bit is off but holds refusals is refused.
    hud.specials->refusedHost = 2;
    m.snapshot.hud = hud;
    CHECK_FALSE(aw::Encode(m, packet));
    hud.specials->refusedHost = 0;
    hud.specials->refusedGuest = 2;
    m.snapshot.hud = hud;
    CHECK_FALSE(aw::Encode(m, packet));
    hud.specials->refusedGuest = 1;
    hud.specials->refusedSeat = 2;
    m.snapshot.hud = hud;
    CHECK_FALSE(aw::Encode(m, packet));
    hud.specials->refusedSeat = 0;
    m.snapshot.hud = hud;
    REQUIRE(aw::Encode(m, packet));
    auto stray = packet;
    stray[aw::kSpecialsAt] = static_cast<std::uint8_t>(stray[aw::kSpecialsAt] & ~1u);
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));
    // On a frame with no HUD the refusals are as refused as the flag.
    auto ready = ActiveArena();
    ready.snapshot.phase = np::ArenaPhase::Preparing;
    REQUIRE(aw::Encode(ready, packet));
    packet[aw::kSpecialsAt] = 0x6F;
    CHECK_FALSE(aw::Decode(packet.data(), packet.size(), copy));
}

// The screen's words each refusal crosses as (mod.cpp HostAddsAlly, AddPartner): every one the host can say comes back the same;
// none, or words not in the list, read as the host's game refusing.
TEST_CASE("a backup refusal's words cross as a half byte", "[online][online_specials]") {
    namespace np = rmre5::netprobe;
    for (const char* words : {"NO ONLINE ARENA", "THE ARENA IS NOT ON", "THE CALLER IS NOT KNOWN HERE", "BOTH ARE HERE", "NOT READY YET",
                              "NOT LOADED HERE", "NO FREE SLOT", "THE GAME REFUSED", "NOT POSSIBLE HERE", "SHE IS HERE"}) {
        const std::uint8_t code = np::BackupWhyCode(words);
        CHECK(code >= 1);
        CHECK(code < 15);
        CHECK(std::string(np::BackupWhyWords(code)) == words);
    }
    CHECK(np::BackupWhyCode("") == np::kBackupWhyOther);
    CHECK(np::BackupWhyCode("SOMETHING NEW") == np::kBackupWhyOther);
    CHECK(std::string(np::BackupWhyWords(np::kBackupWhyOther)) == "THE HOST'S GAME REFUSED");
    CHECK(std::string(np::BackupWhyWords(0)) == "THE HOST'S GAME REFUSED");
}

// Desk josh-online (2026-12-20, the user: "Nothing spawned when he used the ability, he was a guest"): the guest's Josh calls
// for Backup with a use of its own, nothing in it but the call; the host applies it once (adds Sheva) however often it rides.
TEST_CASE("a guest's Call for Backup crosses as a use of its own, the call alone", "[online][online_specials]") {
    sp::Outbox out;
    out.Reset(77);
    auto* call = out.Open(sp::Move::Ally);
    REQUIRE(call);
    CHECK(call->count == 0);
    const auto message = out.Build(0);
    CHECK(sp::Valid(message));
    sp::Packet packet{};
    REQUIRE(sp::Encode(kGuest, message, packet));
    sp::Message back;
    REQUIRE(sp::Decode(kHost, packet, back));
    CHECK(back == message);
    REQUIRE(back.count == 1);
    CHECK(back.actions[0].move == sp::Move::Ally);
    sp::Inbox in;
    REQUIRE(in.Accept(back));
    REQUIRE(in.Next());
    CHECK(in.Next()->move == sp::Move::Ally);
    in.Applied(in.Next()->revision);
    CHECK(in.Accept(back));  // sent again before the heartbeat's acknowledgement: not applied again
    CHECK_FALSE(in.Next());
    out.Acknowledged(in.applied);
    CHECK(out.count == 0);

    // The call alone: no hits, holds, crits, heal or stacks.
    auto bad = message;
    bad.actions[0].hits[bad.actions[0].count++] = {0x0102, 150, -1};
    CHECK_FALSE(sp::Valid(bad));
    CHECK_FALSE(sp::Encode(kGuest, bad, packet));
    bad = message;
    bad.actions[0].flags = sp::kHoldAll;
    bad.actions[0].holdTenths = 10;
    CHECK_FALSE(sp::Valid(bad));
    bad = message;
    bad.actions[0].crits = 1;
    CHECK_FALSE(sp::Valid(bad));
    bad = message;
    bad.actions[0].heal = 5;
    CHECK_FALSE(sp::Valid(bad));
    bad = message;
    bad.actions[0].stacks = 1;
    CHECK_FALSE(sp::Valid(bad));
    CHECK(sp::kLastMove == sp::Move::Flame);  // the flash grenade's throw, Claire's charge (2026-12-21), the guest's flame (2026-12-28)
}

TEST_CASE("P3 Backup waits for a real summon and only the caller sees an acknowledgement", "[online][online_specials]") {
    namespace np = rmre5::netprobe;
    CHECK(np::BackupLoads(2, 0) == 0);
    CHECK(np::BackupLoads(2, 2) == 2);
    CHECK(np::BackupLoads(3, 0) == 2);  // P3 is Josh, unseen in P1's and P2's preload picks
    CHECK(np::BackupLoads(4, 1) == 2);
    sp::Outbox out;
    out.Reset(77);
    REQUIRE(out.Open(sp::Move::Ally));
    const Binding p3{2, 0, 0x3333, 0x1111, 77}, host{0, 2, 0x1111, 0x3333, 77};
    sp::Packet request{};
    REQUIRE(sp::Encode(p3, out.Build(0), request));
    sp::Message decoded;
    CHECK_FALSE(sp::Decode(kHost, request, decoded));  // P2's link cannot accept P3's action
    REQUIRE(sp::Decode(host, request, decoded));
    sp::Inbox in;
    REQUIRE(in.Accept(decoded));
    REQUIRE(in.Next());
    REQUIRE(in.Next()->move == sp::Move::Ally);
    const auto rev = in.Next()->revision;
    np::BackupReplies replies;
    int attempts = 0, joined = -1;
    const auto summon = [&](int caller) -> std::optional<std::uint8_t> {
        if (++attempts == 1) return std::nullopt;  // game still placing a unit
        joined = caller;
        return 0;
    };
    if (replies.Try(77, 3, 2, rev, 10.0, summon)) in.Applied(rev);
    CHECK(in.applied == 0);
    CHECK(joined == -1);
    REQUIRE(in.Accept(decoded));
    REQUIRE(in.Next());
    const auto result = replies.Try(77, 3, 2, in.Next()->revision, 10.5, summon);
    REQUIRE(result);
    REQUIRE(*result == 0);
    CHECK(joined == 2);
    in.Applied(rev);
    CHECK(in.Accept(decoded));
    CHECK_FALSE(in.Next());
    CHECK(replies.Try(77, 3, 2, rev, 11.0, summon) == result);
    CHECK(attempts == 2);

    for (int recipient : {1, 2}) {
        auto frame = ActiveArena();
        frame.snapshot.players = 3;
        frame.snapshot.epoch = 77;
        auto& view = frame.snapshot.hud.emplace().specials.emplace();
        view.guestAck = recipient == 2 ? in.applied : 0;
        view.ally = np::BackupToken(3, 3);
        view.callers[0] = static_cast<std::uint8_t>(joined);
        auto invalid = view;
        invalid.ally = 5;
        CHECK_FALSE(np::ValidBackup(invalid, 3));
        replies.ForGuest(77, recipient, view);
        aw::Packet packet{};
        REQUIRE(aw::Encode(frame, packet));
        aw::Message copy;
        REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
        REQUIRE(copy.snapshot.players == 3);
        REQUIRE(copy.snapshot.hud);
        REQUIRE(copy.snapshot.hud->specials);
        const auto& seen = *copy.snapshot.hud->specials;
        CHECK(np::NativeBackupSlot(3, seen.ally) == 3);
        CHECK(seen.Joined(0, recipient, 3, 0) == (recipient == 2));
        CHECK_FALSE(seen.Joined(0, recipient, 3, view.ally));
        CHECK(seen.refusedGuest == 0);
        out.Acknowledged(seen.guestAck);
        CHECK(out.count == (recipient == 2 ? 0 : 1));
        packet[aw::kSpecialsAt + 3] = 13;  // P4 is absent
        CHECK_FALSE(aw::Decode(packet.data(), packet.size(), copy));
    }
}

TEST_CASE("a busy or full arena refuses only the requesting guest and never duplicates the refund", "[online][online_specials]") {
    namespace np = rmre5::netprobe;
    np::BackupReplies replies;
    int attempts = 0;
    const auto busy = [&](int) -> std::optional<std::uint8_t> { ++attempts; return std::nullopt; };
    CHECK_FALSE(replies.Try(77, 3, 2, 1, 10.0, busy));
    CHECK_FALSE(replies.Try(77, 3, 2, 1, 12.9, busy));
    CHECK(replies.Try(77, 3, 2, 1, 13.0, busy) == np::BackupWhyCode("NOT READY YET"));
    const auto full = [&](int) { ++attempts; return np::BackupWhyCode("BOTH ARE HERE"); };
    CHECK(replies.Try(78, 4, 2, 1, 14.0, full) == np::BackupWhyCode("BOTH ARE HERE"));
    CHECK(replies.Try(78, 4, 2, 1, 15.0, full) == np::BackupWhyCode("BOTH ARE HERE"));
    CHECK(attempts == 4);
    for (int recipient : {1, 2, 3}) {
        auto frame = ActiveArena();
        frame.snapshot.players = 4;
        frame.snapshot.epoch = 78;
        auto& view = frame.snapshot.hud.emplace().specials.emplace();
        replies.ForGuest(78, recipient, view);
        aw::Packet packet{};
        REQUIRE(aw::Encode(frame, packet));
        aw::Message copy;
        REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
        REQUIRE(copy.snapshot.hud);
        REQUIRE(copy.snapshot.hud->specials);
        const auto& seen = *copy.snapshot.hud->specials;
        CHECK(seen.refusedGuest == (recipient == 2));
        CHECK(seen.refusedWhy == (recipient == 2 ? np::BackupWhyCode("BOTH ARE HERE") : 0));
        CHECK(seen.ally == 0);
    }
}

TEST_CASE("Fairytale guest keeps her buff across updates and loses it on the next arena", "[online][online_specials][gift]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    auto shadow = Shadow(loaded.content, "jill", "jill_fairytale");
    REQUIRE(shadow->MirrorOnlineArena(1, true).ok());
    REQUIRE(shadow->EatGoldenEgg());
    REQUIRE(shadow->MirrorOnlineArena(1, true).ok());
    CHECK(shadow->state().basket_stacks == 1);
    REQUIRE(shadow->MirrorOnlineArena(2, true).ok());
    CHECK(shadow->state().basket_stacks == 0);
}

TEST_CASE("P3 keeps Josh's charge when the arena ends before the host answers", "[online][online_specials]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    auto shadow = Shadow(loaded.content, "josh", "josh_bsaa");
    REQUIRE(shadow->MirrorOnlineArena(1, true).ok());
    const int slot = shadow->MoveSlotOf("backup");
    REQUIRE(slot >= 0);
    REQUIRE(shadow->UseSpecial(10.0, 1.0, slot).ok());
    CHECK_FALSE(shadow->Special(10.1, slot).ready);
    rmre5::netprobe::BackupTicket ticket{77, 1, slot, 10.0};
    CHECK_FALSE(ticket.RefundAtEnd(77, false));
    SECTION("the last heartbeat arrives") { REQUIRE(ticket.RefundAtEnd(77, true)); }
    SECTION("the first heartbeat of the next arena arrives instead") { REQUIRE(ticket.RefundAtEnd(78, false)); }
    REQUIRE(shadow->GiveBackSpecial(11.0, ticket.button).ok());
    CHECK_FALSE(ticket.RefundAtEnd(78, true));
    REQUIRE(shadow->MirrorOnlineArena(2, true).ok());
    CHECK(shadow->Special(12.0, slot).ready);
}

TEST_CASE("an online guest's shadow run plays its own specials in the host's arena", "[online][online_specials]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    auto owned = Shadow(loaded.content, "wesker", "wesker_midnight");
    RunController& shadow = *owned;
    CHECK_FALSE(shadow.Special(10.0, 0).ready);  // no arena yet
    CHECK_FALSE(shadow.UseSpecial(10.0, 1.0, 0).ok());
    REQUIRE(shadow.MirrorOnlineArena(1, true).ok());
    CHECK(shadow.phase() == Phase::ArenaActive);
    CHECK(shadow.Special(10.0, 0).ready);
    // The dash: its cooldown and its untouchable half second, as solo's.
    REQUIRE(shadow.UseSpecial(10.0, 1.0, 0).ok());
    CHECK_FALSE(shadow.Special(10.5, 0).ready);
    CHECK(shadow.Invulnerable(10.2));
    IncomingContext hit;
    hit.now = 10.2;
    hit.amount = 300;
    hit.hp = 1000;
    hit.hp_max = 1000;
    CHECK(shadow.ComputeIncoming(hit).multiplier == 0.0);
    CHECK_FALSE(shadow.Invulnerable(11.0));
    // The virus in its grid and the host's 30 stacks: Uroboros on its own button (hold LB + L3, 2026-11-30), spending them.
    shadow.SetCarriedCharms({"uroboros_virus"});
    shadow.MirrorCharmStacks(29);
    CHECK_FALSE(shadow.TransformReady(20.0));
    shadow.MirrorCharmStacks(30);
    CHECK(shadow.CharmStacks() == 30);
    REQUIRE(shadow.TransformReady(20.0));
    CHECK(shadow.ActiveSpecial(20.0, 2).kind == "transform");
    CHECK(shadow.ActiveSpecial(20.0, 1).kind == "burst");
    REQUIRE(shadow.UseSpecial(20.0, 1.0, 2).ok());
    CHECK(shadow.CharmStacks() == 0);
    CHECK(shadow.Transformed(30.0));
    CHECK(shadow.ActiveSpecial(30.0, 3).kind == "lash");
    CHECK(shadow.Invulnerable(30.0));
    hit.now = 30.0;
    const auto transformed = shadow.ComputeIncoming(hit);
    CHECK(transformed.multiplier == 0.0);
    CHECK(transformed.no_reaction);
    // The arena over: no special until the next one.
    REQUIRE(shadow.MirrorOnlineArena(1, false).ok());
    CHECK_FALSE(shadow.Special(60.0, 0).ready);
    CHECK_FALSE(shadow.UseSpecial(60.0, 1.0, 0).ok());
    REQUIRE(shadow.MirrorOnlineArena(2, true).ok());
    CHECK(shadow.state().arena_index == 2);
    CHECK(shadow.Special(60.0, 0).ready);
    CHECK_FALSE(shadow.MirrorOnlineArena(0, true).ok());
}

TEST_CASE("the host session's seats play their specials and count their own charm stacks", "[online][online_specials]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const int wesker = GENERATE(0, 1);
    rmre5::online_run::HostSession host(loaded.content, {}, Capabilities::All());
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    OnlineSeatContext context;
    context.unlocked_characters = {"wesker", "wesker_midnight"};
    REQUIRE(host.SetSeatContext(wesker, context).ok());
    const rmre5::online_run::Player midnight{"wesker", "wesker_midnight"}, chris{"chris", ""};
    REQUIRE(host.Start(wesker == 0 ? midnight : chris, wesker == 1 ? midnight : chris, 7, 0, 1.0).ok());
    // The seat's own run: its dash, its window on the hits it takes through the session.
    bool ran = false;
    REQUIRE(host.WithSeatRun(wesker, [&](RunController& run) {
        ran = true;
        CHECK(run.state().character_id == "wesker");
        run.SetCarriedCharms({"uroboros_virus"});
        REQUIRE(run.UseSpecial(2.0, 1.0, 0).ok());
    }));
    CHECK(ran);
    host.WithSeatRun(1 - wesker, [&](RunController& run) {
        CHECK(run.state().character_id == "chris");
        CHECK_FALSE(run.Special(2.0, 0).kind == "dash");
    });
    IncomingContext hit;
    hit.now = 2.2;
    hit.amount = 300;
    hit.hp = 700;
    hit.hp_max = 700;
    REQUIRE(host.Incoming(wesker, hit));
    CHECK(host.Incoming(wesker, hit)->multiplier == 0.0);
    hit.now = 2.2;
    REQUIRE(host.Incoming(1 - wesker, hit));
    CHECK(host.Incoming(1 - wesker, hit)->multiplier > 0.0);
    // His kills add stacks; the other player's do not.
    const std::vector<PlayerSpot> spots{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    int kills = 0;
    for (double now = 3; kills < 4 && now < 100; ++now) {
        for (const auto& spawn : host.Tick(now, spots)) {
            REQUIRE(host.Spawned(spawn.ticket));
            KillEvent kill;
            kill.now = now;
            kill.enemy_class = spawn.unit_class;
            kill.by_player = kill.grant_seat_effects = true;
            REQUIRE(host.Killed(spawn.ticket, kills < 3 ? wesker : 1 - wesker, kill).counted);
            if (++kills == 4) break;
        }
    }
    REQUIRE(kills == 4);
    int stacks = -1;
    host.WithSeatRun(wesker, [&](RunController& run) { stacks = run.CharmStacks(); });
    CHECK(stacks == 3);
    host.WithSeatRun(1 - wesker, [&](RunController& run) { stacks = run.CharmStacks(); });
    CHECK(stacks == 0);
    // A hit he takes (his health seen falling) clears them.
    host.ObserveHealth(wesker, 700, 700, 50.0);
    host.ObserveHealth(wesker, 500, 700, 51.0);
    host.WithSeatRun(wesker, [&](RunController& run) { stacks = run.CharmStacks(); });
    CHECK(stacks == 0);
    CHECK_FALSE(host.WithSeatRun(2, [](RunController&) {}));
}

// M11b B7 (2026-11-29): with more enemies on, the host's director asks for the online maps' other regular classes; one
// this arena cannot make leaves its director.
TEST_CASE("an online arena's director spawns the classes it is allowed and drops one it cannot make", "[online][online_more_enemies]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    rmre5::online_run::HostSession host(loaded.content, {}, Capabilities::All());
    REQUIRE(host.AllowOnlyClasses({"uEm10", "uEm11"}).ok());
    REQUIRE(host.Start({"chris", ""}, {"sheva", ""}, 11, 0, 1.0).ok());  // Public Assembly: uEm10 and uEm11
    const std::vector<PlayerSpot> spots{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    int other = 0, after = 0;
    bool dropped = false;
    for (double now = 2; now < 400 && host.remaining(); ++now) {
        for (const auto& spawn : host.Tick(now, spots)) {
            CHECK((spawn.unit_class == "uEm10" || spawn.unit_class == "uEm11"));
            if (spawn.unit_class == "uEm11") {
                if (dropped) ++after;
                else if (++other == 2) {
                    // Not in memory here: the request fails and the class is gone from this arena.
                    host.SpawnFailed(spawn.ticket);
                    host.ClassUnavailable("uEm11");
                    dropped = true;
                    continue;
                }
            }
            REQUIRE(host.Spawned(spawn.ticket));
            KillEvent kill;
            kill.now = now;
            kill.enemy_class = spawn.unit_class;
            kill.by_player = true;
            REQUIRE(host.Killed(spawn.ticket, 0, kill).counted);
        }
    }
    CHECK(other >= 2);
    CHECK(dropped);
    CHECK(after == 0);
    CHECK(host.remaining() == 0);
}

// M11b B3 (2026-11-30): a guest's big heal reaches the host as a use of its own, and the host's seat takes it: the
// build's window after it (Rebecca's +30 percent for 12 s) then counts on the host, which computes the guest's hits.
TEST_CASE("a guest's big heal crosses the wire and opens its seat's window on the host", "[online][online_specials]") {
    sp::Message m;
    m.epoch = 77;
    m.revision = 9;
    m.count = 1;
    m.actions[0] = Use(8, sp::Move::Heal, {});
    CHECK_FALSE(sp::Valid(m));  // a heal names its health
    m.actions[0].heal = 900;
    REQUIRE(sp::Valid(m));
    sp::Packet packet{};
    REQUIRE(sp::Encode(kGuest, m, packet));
    sp::Message back;
    REQUIRE(sp::Decode(kHost, packet, back));
    CHECK(back == m);
    CHECK(back.actions[0].heal == 900);
    auto bad = m;
    bad.actions[0] = Use(8, sp::Move::Heal, {{0x0102, 100, -1}});
    bad.actions[0].heal = 900;
    CHECK_FALSE(sp::Valid(bad));  // a heal has no hits
    bad = m;
    bad.actions[0].move = sp::Move::Dash;
    CHECK_FALSE(sp::Valid(bad));  // only a heal has a heal

    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    rmre5::online_run::HostSession host(loaded.content, {}, Capabilities::All());
    OnlineSeatContext rebecca;
    rebecca.unlocked_characters = {"rebecca", "rebecca_stars"};
    REQUIRE(host.SetSeatContext(1, rebecca).ok());
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host.Start({"chris", "chris_bsaa"}, {"rebecca", "rebecca_stars"}, 77, 0, 1.0).ok());
    HitContext hit;
    hit.now = 2.0;
    hit.base_damage = 100;
    hit.target_hp = 1000;
    hit.target_hp_max = 1000;
    const auto before = host.Outgoing(1, hit);
    REQUIRE(before);
    HealContext heal;
    heal.now = 3.0;
    heal.amount = 900;  // a spray: more than her build's 60 percent of 1000
    heal.hp = 100;
    heal.hp_max = 1000;
    const auto healed = host.Healed(1, heal);
    REQUIRE(healed);
    CHECK(healed->high_tier);
    hit.now = 4.0;
    const auto after = host.Outgoing(1, hit);
    const auto mine = host.Outgoing(0, hit);
    REQUIRE(after);
    REQUIRE(mine);
    CHECK(after->multiplier == Catch::Approx(before->multiplier * 1.3));
    CHECK(mine->multiplier == Catch::Approx(1.0));  // the host's own hits are not hers
    hit.now = 16.0;  // past its 12 s
    CHECK(host.Outgoing(1, hit)->multiplier == Catch::Approx(before->multiplier));
}

TEST_CASE("Josh's backup reaches a pair occupying native slots 2 and 3", "[online][online_specials][combat_hud]") {
    namespace roster = rmre5::online_roster;
    rmre5::match_check::View native;
    native.seatState.fill(0);
    native.seatState[2] = native.seatState[3] = 2;
    native.seatByte[9] = 0x82;
    native.seatByte[1] = 0x83;
    native.own = 9;
    const auto host = roster::Match(native, 2, 2);
    native.own = 1;
    const auto guest = roster::Match(native, 2, 3);
    REQUIRE(host);
    REQUIRE(guest);
    REQUIRE(host->Pair());
    REQUIRE(guest->Pair());
    REQUIRE(host->CanAddBackup(1));
    CHECK_FALSE(host->CanAddBackup(0));
    CHECK_FALSE(host->CanAddBackup(2));
    CHECK_FALSE(guest->CanAddBackup(3));
    auto m = ActiveArena();
    m.slot = 9;
    auto& backup = m.snapshot.hud.emplace().specials.emplace();
    backup.guestAck = 7;
    backup.ally = 1;
    aw::Packet packet{};
    aw::Message received;
    REQUIRE(aw::Encode(m, packet));
    CHECK(packet[aw::kSpecialsAt + 3] == 1);
    REQUIRE(aw::Decode(packet.data(), packet.size(), received));
    REQUIRE(aw::MatchesPeer(received, false, 1, 9, 42, 21));
    REQUIRE(received.snapshot.hud);
    REQUIRE(received.snapshot.hud->specials);
    const auto& seen = *received.snapshot.hud->specials;
    CHECK(seen.guestAck == 7);
    REQUIRE(seen.ally == 1);
    CHECK(guest->CanAddBackup(seen.ally));
    CHECK(seen.Joined(0, 1, guest->players, 0));
    // Slot 1 is still forbidden when a conventional pair occupies it, even if an actor temporarily vanishes.
    auto conventional = *guest;
    conventional.seats = {0, 1, -1, -1};
    CHECK_FALSE(conventional.CanAddBackup(seen.ally));
    CHECK(conventional.CanAddBackup(2));
    CHECK(conventional.CanAddBackup(3));
}

TEST_CASE("Josh's online backup uses every vacant native slot before adding independent fighters", "[online][online_specials]") {
    namespace np = rmre5::netprobe;
    namespace ai = rmre5::backup_ai;
    using rmre5::online_roster::Group;
    Group pair;
    pair.seats = {0, 1, -1, -1};
    CHECK(pair.BackupSlot(-1, [](int) { return true; }) == 2);
    CHECK(pair.BackupSlot(-1, [](int slot) { return slot != 2; }) == 3);
    CHECK(pair.BackupSlot(2, [](int slot) { return slot != 2; }) == -1);
    for (int vacant = 0; vacant <= 4; ++vacant) {
        Group group;
        group.players = 0;
        for (int slot = 0; slot < 4; ++slot)
            if (slot != vacant) group.seats[group.players++] = slot;
        const int players = group.players;
        const auto full = np::BackupWhyCode("BOTH ARE HERE");
        CHECK(group.BackupSlot(-1, [](int) { return false; }) == -1);
        np::BackupReplies replies;
        auto frame = ActiveArena();
        frame.snapshot.players = static_cast<std::uint8_t>(players);
        auto& view = frame.snapshot.hud.emplace().specials.emplace();
        int adds = 0;
        auto call = [&](int seat) -> std::uint8_t {
            const int which = np::NextBackup(view.ally != 0, view.ally2 != 0);
            if (which < 0) return full;
            const int slot = group.BackupSlot(-1, [&](int) { return adds == 0; });
            REQUIRE(ai::Independent(players, which) == (slot < 0));
            if (slot < 0) {
                (which ? view.ally2 : view.ally) = np::FighterToken(which);
                view.poses[which] = ai::Pack({{200, -100, which ? 120.0f : -120.0f}, 1.0f, ai::Action::Run, 5});
            } else {
                view.ally = np::BackupToken(players, slot);
            }
            view.callers[which] = static_cast<std::uint8_t>(seat);
            ++adds;
            return 0;
        };
        REQUIRE(replies.Try(77, players, players - 1, 1, 1, call) == 0);
        REQUIRE(replies.Try(77, players, players - 1, 1, 2, call) == 0);
        REQUIRE(adds == 1);
        CHECK(call(0) == 0);
        CHECK(replies.Try(77, players, 1, 1, 3, call) == full);
        CHECK(adds == 2);
        for (int seat = 1; seat < players; ++seat) {
            replies.ForGuest(77, seat, view);
            aw::GroupPacket packet{};
            REQUIRE(aw::Encode(frame, packet));
            aw::Message received;
            REQUIRE(aw::Decode(packet.data(), packet.size(), received));
            const auto& seen = *received.snapshot.hud->specials;
            CHECK(seen == view);
            if (players == 3) {
                const int wanted = np::NativeBackupSlot(players, seen.ally);
                CHECK(wanted == vacant);
                CHECK(group.BackupSlot(wanted, [](int) { return true; }) == vacant);
            } else {
                CHECK(seen.ally == np::FighterToken(0));
            }
            CHECK(seen.ally2 == np::FighterToken(1));
            CHECK(seen.Joined(0, seat, players, 0) == (seat == players - 1));
            CHECK((seen.refusedGuest != 0) == (seat == 1));
            if (seat == 1) CHECK(seen.refusedWhy == full);
            auto bad = packet;
            bad.back() = 0; // Jill is present but has no valid action
            CHECK_FALSE(aw::Decode(bad.data(), bad.size(), received));
            packet[aw::kSpecialsAt + 3] |= 0xf0;
            CHECK_FALSE(aw::Decode(packet.data(), packet.size(), received));
        }
        view.ally2 = 4;
        CHECK_FALSE(np::ValidBackup(view, players));
    }
}

TEST_CASE("Backup can hold position, follow around a wall, fire confirmed hits and reload", "[online][online_specials]") {
    namespace ai = rmre5::backup_ai;
    ai::Fighter f;
    f.state.at = {-150, 0, 0};
    int tries = 0;
    auto step = [&](ai::Point from, float dx, float dz, float distance) -> std::optional<ai::Point> {
        if (++tries == 1) return std::nullopt;
        return ai::Point{from[0] + distance * dx, from[1], from[2] + distance * dz};
    };
    CHECK_FALSE(f.Move({0, 0, 0}, {}, 0.1f, 0.0, step));
    CHECK(f.state.at[0] == -150);
    CHECK(f.Move({800, 0, 0}, {}, 0.1f, 0.1, step));
    CHECK(tries == 2);
    CHECK(f.state.at[0] > -150);
    CHECK(f.state.at[0] < -108);
    CHECK(f.state.action == ai::Action::Run);
    const ai::Point enemy{0, 0, 900};
    CHECK_FALSE(f.Fire(enemy, 0.1, [] { return true; }));
    CHECK_FALSE(f.Move({0, 0, 0}, enemy, 0.1f, 0.2, step));
    CHECK_FALSE(f.Fire(enemy, 0.2, [] { return false; }));
    CHECK(f.state.shots == 0);
    CHECK(f.rounds == 10);
    int hp = 1100;
    auto damage = [&] { hp -= 100; return true; };
    for (int i = 1; i <= 10; ++i) {
        REQUIRE(f.Fire(enemy, 1.25 * i, damage));
        CHECK_FALSE(f.Fire(enemy, 1.25 * i + 0.1, damage));
    }
    CHECK(hp == 100);
    CHECK_FALSE(f.Move({0, 0, 0}, enemy, 0.1f, 13.0, step));
    REQUIRE(f.state.action == ai::Action::Reload);
    CHECK_FALSE(f.Fire(enemy, 14.0, damage));
    const auto copy = ai::Unpack(ai::Pack(f.state));
    REQUIRE(copy);
    CHECK(copy->shots == 10);
    CHECK(copy->action == ai::Action::Reload);
    CHECK(ai::Distance(copy->at, f.state.at) <= 3.0f);
    CHECK_FALSE(f.Move({0, 0, 0}, enemy, 0.1f, 15.0, step));
    CHECK(f.Fire(enemy, 15.0, damage));
    CHECK(hp == 0);
    CHECK(f.Move({0, 0, 0}, ai::Point{-90, 0, 0}, 0.1f, 16.0, step));
    const auto caller = f.state.at;
    CHECK(f.Move(caller, {}, 0.1f, 16.1, step));
    CHECK(ai::Distance(f.state.at, caller) > 40.0f);
    const auto teammate = f.state.at;
    CHECK(f.Move({0, 0, 0}, {}, 0.1f, 16.2, step, teammate));
    CHECK(ai::Distance(f.state.at, teammate) > 40.0f);
    f.state.at[0] = 1000000.0f;
    CHECK_FALSE(ai::Unpack(ai::Pack(f.state)));
}
