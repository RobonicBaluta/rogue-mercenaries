// The character skills online and on the screens (the Character Skills workshop, 2026-12-10): the guest's use crossing to the
// host (online_specials Move::Skill), the guest's charge coming back in the heartbeat (ArenaSkills), the chains on the partner's
// copy (wesker::Move), the skill's upgrade tile in the shops (solo and online).
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/intermission_screens.h"
#include "../adapters/re5/src/online_arena_codec.h"
#include "../adapters/re5/src/kill_credit.h"
#include "../adapters/re5/src/online_intermission_codec.h"
#include "../adapters/re5/src/online_specials_codec.h"
#include "../adapters/re5/src/wesker_moves.h"

namespace wk = rmre5::wesker;
namespace sp = rmre5::online_specials;
namespace aw = rmre5::netprobe::arena_wire;
namespace im = rmre5::online_intermission;
namespace wire = rmre5::online_intermission::wire;
using rmre5::online_inventory::Binding;

namespace {
const Binding kGuest{1, 0, 0x2222, 0x1111, 77};
const Binding kHost{0, 1, 0x1111, 0x2222, 77};

sp::Message OneUse(const sp::Action& a) {
    sp::Message m;
    m.epoch = 77;
    m.revision = 1;
    m.count = 1;
    m.actions[0] = a;
    m.actions[0].revision = 1;
    return m;
}

aw::Message Heartbeat(const rmre5::netprobe::ArenaHud& hud) {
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
    m.snapshot.hud = hud;
    return m;
}
}  // namespace

TEST_CASE("a guest's skill use crosses to the host once, its later hits without a second charge", "[skills][online]") {
    sp::Action use;
    use.move = sp::Move::Skill;
    use.stacks = 1;  // the use itself: the host spends its charge
    use.heal = 40;   // Field Surgery: the host's player takes 40 percent
    use.count = 2;
    use.hits[0] = {5, 600, 0x6D};
    use.hits[1] = {6, 600, 0x6D};
    sp::Packet packet{};
    const sp::Message m = OneUse(use);
    REQUIRE(sp::Encode(kGuest, m, packet));
    sp::Message back;
    REQUIRE(sp::Decode(kHost, packet, back));
    CHECK(back == m);
    CHECK(back.actions[0].stacks == 1);
    CHECK(back.actions[0].heal == 40);

    sp::Action more = use;  // hits that came once the use was sent: no charge, no heal
    more.stacks = 0;
    more.heal = 0;
    CHECK(sp::Encode(kGuest, OneUse(more), packet));

    auto wrong = use;
    wrong.stacks = 2;  // only 1 marks the use
    CHECK_FALSE(sp::Encode(kGuest, OneUse(wrong), packet));
    wrong = more;
    wrong.heal = 40;  // the heal goes with the use itself
    CHECK_FALSE(sp::Encode(kGuest, OneUse(wrong), packet));
    wrong = use;
    wrong.heal = sp::kMaxSkillHeal + 1;  // a percent
    CHECK_FALSE(sp::Encode(kGuest, OneUse(wrong), packet));
    wrong = use;
    wrong.move = sp::Move::Burst;  // no other move carries a heal or stacks
    wrong.heal = 0;
    CHECK_FALSE(sp::Encode(kGuest, OneUse(wrong), packet));
    CHECK(sp::Move::Skill < sp::kLastMove);  // Josh's backup call after it (desk josh-online, test_online_specials)
}

TEST_CASE("a skill's hits after its use went out join a new use that spends nothing, and the host applies each once",
          "[skills][online]") {
    sp::Outbox out;
    out.Reset(77);
    sp::Action* use = out.Open(sp::Move::Skill);  // the use itself (QueueGuestSkillUse)
    REQUIRE(use);
    use->stacks = 1;
    use->count = 1;
    use->hits[0] = {5, 300, 0x6D};
    const sp::Message first = out.Build(0);  // sent: it takes no more hits
    CHECK(out.Open() == nullptr);
    sp::Action* later = out.Open(sp::Move::Skill);  // the chain's next blow (QueueOnlineSpecialHit)
    REQUIRE(later);
    CHECK(later->stacks == 0);
    later->count = 1;
    later->hits[0] = {6, 300, 0x73};
    const sp::Message second = out.Build(0);
    REQUIRE(second.count == 2);
    sp::Packet packet{};
    REQUIRE(sp::Encode(kGuest, second, packet));

    // The host: the first use once (its charge), then the hits, then nothing again however often the message comes.
    sp::Inbox in;  // takes the arena's epoch from the first message
    sp::Message back;
    REQUIRE(sp::Decode(kHost, packet, back));
    REQUIRE(in.Accept(back));
    const sp::Action* next = in.Next();
    REQUIRE(next);
    CHECK(next->stacks == 1);
    in.Applied(next->revision);
    next = in.Next();
    REQUIRE(next);
    CHECK(next->stacks == 0);
    in.Applied(next->revision);
    CHECK(in.Next() == nullptr);
    CHECK_FALSE(in.Accept(first));  // an older message: refused
    CHECK(in.Next() == nullptr);
}

TEST_CASE("the guest's skill comes back in the heartbeat's skills block", "[skills][online][combat_hud]") {
    rmre5::netprobe::ArenaHud hud;
    hud.skills = rmre5::netprobe::ArenaSkills{2, 128, 1, 37, 5, 40};
    aw::Message m = Heartbeat(hud);
    aw::Packet packet{};
    REQUIRE(aw::Encode(m, packet));
    CHECK(packet.size() == 652);  // 640 until the Nightmare block (2026-12-23), 540 until the new enemies' units (2026-12-23), 520 until the skill cues, 480 until the traits block (2026-12-21), 380 until the skills (2026-12-10), 388 until the stop block (2026-12-20), 464 until the named guns, 472 until the perks at work
    CHECK(aw::kSkillsAt == 440);  // after sixteen elites (2026-12-20; 380 with six)
    CHECK(packet[aw::kSkillsAt] == 1);
    aw::Message copy;
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    REQUIRE(copy.snapshot.hud);
    REQUIRE(copy.snapshot.hud->skills);
    CHECK(*copy.snapshot.hud->skills == *hud.skills);

    // A move's level past Lv 3 (its last byte, two bits a button since the Skills Upgrade workshop, 2026-12-27), a level past
    // the shop's two, a heal over 100 percent, a heal counted with no percent: refused.
    auto stray = packet;
    stray[aw::kSkillsAt + 7] = 0b0000'1100;  // the second button's two bits at 3
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));
    stray[aw::kSkillsAt + 7] = 0b1010'0110;  // 2, 1, 2, 2: each at most Lv 3
    REQUIRE(aw::Decode(stray.data(), stray.size(), copy));
    CHECK(copy.snapshot.hud->skills->moveLevels == 0b1010'0110);
    stray = packet;
    stray[aw::kSkillsAt + 3] = 3;
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));
    stray = packet;
    stray[aw::kSkillsAt + 6] = 101;
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));
    stray = packet;
    stray[aw::kSkillsAt + 6] = 0;
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));

    // Field Surgery at Lv 2: the heal's top bit keeps the guest untouchable too; its share is the other seven bits.
    rmre5::netprobe::ArenaSkills guarded{2, 128, 1, 37, 5, static_cast<std::uint8_t>(40 | rmre5::netprobe::ArenaSkills::kHealGuards), 0b0100};
    CHECK(guarded.HealShare() == 40);
    hud.skills = guarded;
    aw::Message g = Heartbeat(hud);
    REQUIRE(aw::Encode(g, packet));
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    CHECK(*copy.snapshot.hud->skills == guarded);
    stray = packet;
    stray[aw::kSkillsAt + 5] = 0;  // a guard with no heal counted
    stray[aw::kSkillsAt + 6] = rmre5::netprobe::ArenaSkills::kHealGuards;
    CHECK_FALSE(aw::Decode(stray.data(), stray.size(), copy));

    // None: the block stays zero and comes back as none.
    m.snapshot.hud->skills.reset();
    REQUIRE(aw::Encode(m, packet));
    for (std::size_t i = aw::kSkillsAt; i < aw::kSkillsAt + aw::kSkillsSize; ++i) CHECK(packet[i] == 0);
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    CHECK_FALSE(copy.snapshot.hud->skills);
    CHECK(aw::kStopAt == aw::kSkillsAt + aw::kSkillsSize);  // the stop block after it (2026-12-20)
    CHECK(aw::kGunsAt == aw::kStopAt + aw::kStopSize);       // the seats' named guns after that (o-looks)
    CHECK(aw::kPerksAt == aw::kGunsAt + aw::kGunsSize);      // the guest's perks at work (2026-12-20)
    CHECK(aw::kTraitsAt == aw::kPerksAt + aw::kPerksSize);   // what its traits did (2026-12-21)
    CHECK(aw::kCueAt == aw::kTraitsAt + aw::kTraitsSize);    // what the host's last skill shows (2026-12-21)
    CHECK(aw::kUnitsAt == aw::kCueAt + rmre5::skillcue::kSize);  // the host's new enemies (2026-12-23)
    CHECK(aw::kNightmareAt == aw::kUnitsAt + aw::kUnitsSize);    // the host's Nightmare fight (2026-12-23), the packet's last
    CHECK(aw::kPacketSize == aw::kNightmareAt + aw::kNightmareSize);
}

TEST_CASE("the host's Field Surgery reaches each guest once with that guest's own skill state", "[skills][online][combat_hud]") {
    namespace np = rmre5::netprobe;
    struct Guest {
        int health = 20;
        double guardUntil = 0;
        void GuardUntil(double until) { guardUntil = until; }
    };
    for (const int players : {2, 3, 4}) {
        np::FieldSurgery surgery;
        surgery.Cast(99, players, 0, 40, true);
        std::array<np::SurgeryReceipt, 4> receipts{};
        for (int seat = 1; seat < players; ++seat) {
            CAPTURE(players, seat);
            np::ArenaHud hud;
            auto& skills = hud.skills.emplace();
            skills.charges = static_cast<std::uint8_t>(seat);
            REQUIRE(surgery.ForGuest(99, seat, skills));
            auto frame = Heartbeat(hud);
            frame.snapshot.players = static_cast<std::uint8_t>(players);
            frame.snapshot.fallenSeats = static_cast<std::uint8_t>(1u << (players - 1));
            aw::Packet packet{};
            REQUIRE(aw::Encode(frame, packet));
            aw::Message copy;
            REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
            CHECK(copy.snapshot.players == players);
            CHECK(copy.snapshot.fallenSeats == frame.snapshot.fallenSeats);
            REQUIRE(copy.snapshot.hud);
            REQUIRE(copy.snapshot.hud->skills);
            const auto& seen = *copy.snapshot.hud->skills;
            CHECK(seen.charges == seat);
            Guest guest;
            auto heal = [&](int percent) { guest.health += percent; };
            auto& receipt = receipts[seat];
            REQUIRE(receipt.Apply(seen, 10.0, guest, heal));
            CHECK(guest.health == 60);
            CHECK(guest.guardUntil == 15.0);
            CHECK_FALSE(receipt.Apply(seen, 11.0, guest, heal));
            CHECK(guest.health == 60);
            CHECK(guest.guardUntil == 15.0);
            CHECK_FALSE(surgery.ForGuest(100, seat, skills));  // a new arena cannot repeat the old heal
            if (players < 4) {
                packet[94] |= static_cast<std::uint8_t>(1u << players);  // seat outside this team
                CHECK_FALSE(aw::Decode(packet.data(), packet.size(), copy));
            }
        }
    }
}

TEST_CASE("P3's Field Surgery is relayed to P2 and P4 without healing P3 twice", "[skills][online][combat_hud]") {
    namespace np = rmre5::netprobe;
    const Binding p3{2, 0, 0x3333, 0x1111, 77}, host{0, 2, 0x1111, 0x3333, 77};
    sp::Action use;
    use.move = sp::Move::Skill;
    use.stacks = 1;
    use.heal = 40;
    use.flags = sp::kGuards;
    sp::Packet request{};
    REQUIRE(sp::Encode(p3, OneUse(use), request));
    sp::Message decoded;
    REQUIRE(sp::Decode(host, request, decoded));
    sp::Inbox in;
    REQUIRE(in.Accept(decoded));
    REQUIRE(in.Next());
    np::FieldSurgery surgery;
    const auto& cast = *in.Next();
    surgery.Cast(decoded.epoch, 4, 2, cast.heal, (cast.flags & sp::kGuards) != 0);
    in.Applied(cast.revision);
    REQUIRE(in.Accept(decoded));
    CHECK_FALSE(in.Next());

    for (int seat : {1, 2, 3}) {
        np::ArenaHud hud;
        auto& skills = hud.skills.emplace();
        CHECK(surgery.ForGuest(77, seat, skills) == (seat != 2));
        auto frame = Heartbeat(hud);
        frame.snapshot.epoch = 77;
        frame.snapshot.players = 4;
        aw::Packet packet{};
        REQUIRE(aw::Encode(frame, packet));
        aw::Message copy;
        REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
        REQUIRE(copy.snapshot.hud);
        REQUIRE(copy.snapshot.hud->skills);
        const auto& seen = *copy.snapshot.hud->skills;
        CHECK(seen.healSerial == (seat == 2 ? 0 : 1));
        CHECK(seen.HealShare() == (seat == 2 ? 0 : 40));
        CHECK(((seen.healPercent & np::ArenaSkills::kHealGuards) != 0) == (seat != 2));
    }

    // P3 receives its first remote heal, P4 receives its second. An old heartbeat cannot renew the guard.
    surgery.Cast(77, 4, 0, 20, false);
    np::ArenaSkills p3View, p4View;
    REQUIRE(surgery.ForGuest(77, 2, p3View));
    REQUIRE(surgery.ForGuest(77, 3, p4View));
    CHECK(p3View.healSerial == 1);
    CHECK(p4View.healSerial == 2);
    struct Guard {
        double until = 0;
        void GuardUntil(double t) { until = t; }
    } guard;
    np::SurgeryReceipt receipt;
    int total = 0;
    auto heal = [&](int percent) { total += percent; };
    // Two casts before P4's next heartbeat, only the first guarded. Even without the earlier
    // heartbeat, P4 gets both shares, the guard and no replay on seeing either message again.
    np::ArenaHud together;
    together.skills = p4View;
    auto frame = Heartbeat(together);
    frame.snapshot.epoch = 77;
    frame.snapshot.players = 4;
    aw::Packet packet{};
    REQUIRE(aw::Encode(frame, packet));
    aw::Message copy;
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    REQUIRE(copy.snapshot.hud);
    REQUIRE(copy.snapshot.hud->skills);
    const auto both = *copy.snapshot.hud->skills;
    REQUIRE(receipt.Apply(both, 20.0, guard, heal));
    CHECK(total == 60);
    CHECK(guard.until == 25.0);
    CHECK_FALSE(receipt.Apply(both, 21.0, guard, heal));
    np::ArenaSkills first;
    first.healSerial = 1;
    first.healPercent = 40 | np::ArenaSkills::kHealGuards;
    CHECK_FALSE(receipt.Apply(first, 22.0, guard, heal));
    CHECK(total == 60);
    CHECK(guard.until == 25.0);

    // P4 could also have seen the first heartbeat. The unguarded second heal never refreshes that guard.
    receipt = {};
    total = 0;
    REQUIRE(receipt.Apply(first, 30.0, guard, heal));
    REQUIRE(receipt.Apply(both, 31.0, guard, heal));
    CHECK(total == 60);
    CHECK(guard.until == 35.0);
    surgery.Cast(77, 4, 1, 25, false);
    REQUIRE(surgery.ForGuest(77, 3, *frame.snapshot.hud->skills));
    REQUIRE(aw::Encode(frame, packet));
    REQUIRE(aw::Decode(packet.data(), packet.size(), copy));
    REQUIRE(copy.snapshot.hud);
    REQUIRE(copy.snapshot.hud->skills);
    receipt = {};
    total = 0;
    REQUIRE(receipt.Apply(*copy.snapshot.hud->skills, 40.0, guard, heal));
    CHECK(total == 85);  // P3, P1 and P2 before the next heartbeat
    CHECK(guard.until == 45.0);
    packet[aw::kEarlierHealsAt] = 0;  // gap in the history
    CHECK_FALSE(aw::Decode(packet.data(), packet.size(), copy));
    receipt.seen = 255;
    CHECK(receipt.Apply(first, 50.0, guard, heal));
    CHECK(guard.until == 55.0);
}

TEST_CASE("the skills' chains play on the partner's copy by name", "[skills][online][wesker]") {
    for (const char* name : {"haymaker", "sweep_flip", "cobra_chain", "max_straight", "max_straight_own", "disco_spin"}) {
        const wk::Move m = wk::MoveOf(name);
        INFO(name);
        CHECK(m != wk::Move::None);
        CHECK(std::string(wk::BossMoveName(m)) == name);
        CHECK(wk::Valid(wk::Look{0, m, 1, 0}));
    }
    CHECK(static_cast<std::uint8_t>(wk::Move::DiscoSpin) < wk::kLastMove);  // Twin Fury and Krauser's arm after them (test_skill_cues)
    // A new chain move is a play on the copy, as the form's moves are.
    const wk::Look before{0, wk::Move::None, 4, 0};
    const wk::LookChange c = wk::Compare(&before, wk::Look{0, wk::Move::Haymaker, 5, 0});
    CHECK(c.play);
}

TEST_CASE("the skill's upgrade is a tile under UPGRADES with its own icon, online too", "[skills][online]") {
    CHECK(rmre5::intermission::ShopCategory("skill", "fist") == "UPGRADES");
    CHECK(std::string(rmre5::intermission::OfferIcon(nullptr, "skill", "fist")) == "fist");
    CHECK(std::string(rmre5::intermission::OfferIcon(nullptr, "skill", "no_such_icon")) == "star");
    std::string name, level;
    REQUIRE(rmre5::intermission::SplitUpgradeTitle("One-Two Haymaker to Lv 2", name, level));
    CHECK(name == "One-Two Haymaker");
    CHECK(level == "LV 1 > 2");

    im::View v;
    v.epoch = 7;
    v.revision = 3;
    v.phase = im::Phase::Shop;
    v.supplies = 9000;
    v.count = 2;
    v.rows[0] = {im::Kind::Upgrade, 4, true, "One-Two Haymaker to Lv 2", "Your skill charges 25% faster"};
    v.rows[0].price = 5000;
    v.rows[0].catalogId = im::kSkillUpgradeId;  // no gun
    v.rows[1] = {im::Kind::LeaveShop, 0, true, "LEAVE SHOP", "Ready to vote for the next route."};
    wire::Body body{};
    im::View back;
    REQUIRE(wire::EncodeBody(v, body));
    REQUIRE(wire::DecodeBody(body, v.epoch, v.revision, back));
    CHECK(back == v);
    auto wrong = v;
    wrong.rows[0].gameItem = 0x0101;  // a skill's tile has no gun
    CHECK_FALSE(wire::EncodeBody(wrong, body));
    wrong = v;
    wrong.rows[0].catalogId = "m92f";  // nor another catalog id
    CHECK_FALSE(wire::EncodeBody(wrong, body));
}

TEST_CASE("group mist and Umbrella Strike keep the caster through the host and teammate heartbeats", "[skills][online][combat_hud]") {
    namespace sc = rmre5::skillcue;
    const auto [players, source] = GENERATE(std::pair{3, 2}, std::pair{4, 2}, std::pair{4, 3});
    const bool mist = GENERATE(true, false);
    const auto member = static_cast<std::uint8_t>(source);
    const auto challenge = static_cast<std::uint64_t>(0x2000 + source);
    const Binding guest{member, 0, challenge, 0x1111, 77}, host{0, member, 0x1111, challenge, 77};
    const float at[3]{120, 10, 335};
    sp::Message send;
    send.epoch = 77;
    send.revision = 1;
    send.cue = mist ? sc::Next({}, sc::Kind::Zone, at, 0, 8, 40, 2, sc::kMist)
                    : sc::Next({}, sc::Kind::Umbrella, at, 0.25f, 1, 0, 2);
    sp::Packet request{};
    REQUIRE(sp::Encode(guest, send, request));
    sp::Message heard;
    REQUIRE(sp::Decode(host, request, heard));
    sp::Inbox inbox;
    REQUIRE(inbox.Accept(heard));
    const auto& cue = inbox.latest.cue;
    REQUIRE(cue == send.cue);
    const auto other = sc::Next({}, sc::Kind::Zone, at, 0, 6, 30, 2, sc::kMist);
    REQUIRE(other.serial == cue.serial);  // P2 can cast in the same tick
    const auto check = [&](int local, const sc::Cue& received) {
        sc::TeamCues seen;
        if (local != 1) REQUIRE(seen.Take(77, players, local, 1, other));
        REQUIRE(seen.Take(77, players, local, source, received));
        CHECK_FALSE(seen.Take(77, players, local, source, received));
        CHECK_FALSE(seen.Take(77, players, local, local, received));
        CHECK(seen.Take(78, players, local, source, received));
        const int turn = sc::RemoteTurn(source);
        REQUIRE(sc::IsRemote(turn));
        CHECK(sc::Owner(turn, local) == source);
        CHECK(sc::Owner(0, local) == local);
        if (!mist) {
            REQUIRE(received.kind == sc::Kind::Umbrella);
            REQUIRE(sc::LeavesNapalm(received.level));
            CHECK_FALSE(sc::LeavesNapalm(1));
        } else {
            REQUIRE(received.kind == sc::Kind::Zone);
            CHECK(received.Radius() == 400.0f);
            CHECK(received.Seconds() == 8.0);
        }
        const auto effects = sc::Effects(mist ? received.flags : sc::kNapalm, local == 0);
        CHECK(effects.healHere == mist);
        CHECK(effects.poison == (mist && !local));
        CHECK(effects.burn == (!mist && !local));
        if (effects.poison) {
            rmre5::killcredit::TickOwners owners;
            owners.poison = sc::Owner(turn, local);
            owners.burn = sc::Owner(sc::RemoteTurn(1), local);
            int last = -1;
            owners.Timed(false, true, 10.0, 20.0, [&](int caster, double, bool, bool) { last = caster; });
            CHECK(last == source);  // P2's fire expired first
        }
    };
    check(0, cue);
    for (int recipient = 1; recipient < players; ++recipient) {
        rmre5::netprobe::ArenaHud hud;
        if (recipient != source) hud.guestCues[source - 1] = cue;
        if (recipient != 1) hud.guestCues[0] = other;
        auto frame = Heartbeat(hud);
        frame.snapshot.epoch = 77;
        frame.snapshot.players = static_cast<std::uint8_t>(players);
        aw::GroupPacket packet{};
        REQUIRE(aw::Encode(frame, packet));
        aw::Packet shortFrame{};
        CHECK_FALSE(aw::Encode(frame, shortFrame));
        aw::Message back;
        CHECK_FALSE(aw::Decode(packet.data(), shortFrame.size(), back));
        REQUIRE(aw::Decode(packet.data(), packet.size(), back));
        REQUIRE(back.snapshot.hud);
        const auto& cues = back.snapshot.hud->guestCues;
        CHECK(cues[recipient - 1] == sc::Cue{});
        if (recipient != source) check(recipient, cues[source - 1]);
        packet[aw::kPacketSize] = 255;
        CHECK_FALSE(aw::Decode(packet.data(), packet.size(), back));
        frame.snapshot.players = 2;
        CHECK_FALSE(aw::Encode(frame, packet));
    }
}
