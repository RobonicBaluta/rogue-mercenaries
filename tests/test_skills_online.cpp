// The character skills online and on the screens (the Character Skills workshop, 2026-12-10): the guest's use crossing to the
// host (online_specials Move::Skill), the guest's charge coming back in the heartbeat (ArenaSkills), the chains on the partner's
// copy (wesker::Move), the skill's upgrade tile in the shops (solo and online).
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/intermission_screens.h"
#include "../adapters/re5/src/online_arena_codec.h"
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
