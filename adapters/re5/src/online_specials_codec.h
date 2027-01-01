#pragma once

// M11b B6 (2026-11-29): an online guest's special moves, guest -> host. The guest plays its own specials (their input,
// rules, cooldowns, movement, invulnerability and pictures) on its machine; what they hit, the host applies, as it is
// the damage authority: each use's hits (an arena enemy's network id, the damage, the Majini's reaction). Uses carry a
// revision per arena and are sent again until the host's heartbeat names the newest it applied
// (netprobe::ArenaSpecials::guestAck); the host applies each revision once, in order. The message also carries which
// of the guest's build charms are in its grid (the host's seat counts their kill stacks). Bound to the arena's session
// as the chest messages are; cooperating peers, not authentication. No transport or game effects here.
#include <array>
#include <cstddef>
#include <cstdint>

#include "online_inventory_codec.h"
#include "skill_cues.h"
#include "wesker_moves.h"

namespace rmre5::online_specials {

constexpr std::size_t kActions = 4;   // uses not yet acknowledged
constexpr std::size_t kHits = 12;     // per use (a burst or Uroboros's blast reaches a crowd)
// A hit's most: Uroboros Wesker's chop on a boss at CHAIN x4 is 1600 x 1.5 x 1.5 x 1.5 = 5400 at arena 1, and his form's
// hits grow with the arenas (CharmTransform::damage_grows; the Uroboros Wesker Oomph workshop, 2026-12-10): 5000 cut them.
constexpr std::uint16_t kMaxDamage = 30000;
constexpr std::size_t kHeader = 48, kActionSize = 12 + kHits * 6;
constexpr std::size_t kCueAt = kHeader + kActions * kActionSize;  // 384 until 2026-12-21; then the guest's last skill cue:
constexpr std::size_t kPacketSize = kCueAt + skillcue::kSize;     // 404
constexpr std::uint8_t kMaxCrits = 20;
using Packet = std::array<std::uint8_t, kPacketSize>;
using online_inventory::Binding;

// What the use was (the host's log, and its rules: a transformation's scene holds every enemy). Heal (M11b B3): a big heal
// of the guest's, no hits, the health it gave in `heal`: the host's seat takes it for the build's windows after one.
// 2026-11-30 (Midnight Wesker's rework): the form's own moves, and End (END IT: the stacks its seconds gave back in `stacks`).
// ArmSweep (Krauser's Mutated Arm, 2026-11-30): its kills are melee kills (his arrows back). Vampire (M11b B6, 2026-11-30):
// a vampiric mini-boss's hit on the guest, its one hit the mini-boss and the health it took: the host heals it with that.
// Skill (the Character Skills workshop, 2026-12-10): the guest's character skill (configs/skills.json). The use itself has
// `stacks` 1: the host spends its charge on the guest's seat (RunController::HostUsesSkill: Lucky Break's crits, Assassin's
// Mark's window), and with `heal` (Rebecca's Field Surgery) heals its own player that percent of their health. Its hits that
// come once the use was sent go in more Skill uses with `stacks` 0 (nothing spent again). `stacks` 2 (the Sherry surge rework,
// 2026-12-27): the guest got up from a lethal hit, nothing else in it: the host fills its seat's skill when the perk that got it
// up does that (Sherry's G-Virus; RunController::GetUpFillsSkill).
// ArmDance and Leap (the Uroboros Wesker Oomph workshop, 2026-12-10): the form's finisher and its leap.
// Ally (desk josh-online, 2026-12-20; Doro as the guest: "Nothing spawned when he used the ability"): the guest's Josh calls
// for Backup, nothing else in it (no hits, holds, crits, heal or stacks): the host adds Sheva, the game's computer partner,
// beside the guest's player, and its heartbeat names her player slot (netprobe::ArenaSpecials::ally) for the guest's game.
// Flash (2026-12-21, the "Online: the next steps" workshop's perks): the guest threw a flash grenade and its build does more
// with one (Flash Pouch), nothing else in it: the host watches where it goes off, as it does its own player's.
// Charge (2026-12-21, "all skills have to work too"): Claire's Biker Charge, the enemies she rode down and her Shotgun Rush's
// sure crits; with Rockfort Island's fire (the host's own copy of her build says so) they burn on the host.
// Flame (desk flamethrower, 2026-12-28; the user: "online flamethrower doesn't deal the damage it should deal"): the guest's
// flamethrower, the mod's own flame on what its PC sees in it (solo's DriveFlameStream), a stream as Twin Fury's bullets: each
// hit an enemy in it and its base share of the flame (kFlameDps a second, before any multiplier), the seconds it was in the
// flame added up. No reaction, hold, crit, heal or stacks: the host scales it by the guest's own flamethrower (its seat's
// level, rarity, refine, perks) and sets its element's burn, poison, chill and arcs, as for its own player's flame.
enum class Move : std::uint8_t { Other, Dash, Lunge, Burst, Flip, Dodge, Transform, Strike, Smg, Cover, Heal, End, Lash, Javelin, Slam,
                                 Tornado, Surge, Eruption, ArmSweep, Vampire, ArmDance, Leap, Skill, Ally, Flash, Charge, Flame };
constexpr Move kLastMove = Move::Flame;
// The mod's own flame (mod.cpp kStreamDps, kStreamHitEvery): its damage a second before the gun's multiplier, and the share
// of it one tick of the flame is.
constexpr double kFlameDps = 300.0;
constexpr double kFlameTick = 0.2;
constexpr std::uint16_t kFlameTickShare = 60;  // kFlameDps * kFlameTick
static_assert(kFlameTickShare == static_cast<std::uint16_t>(kFlameDps * kFlameTick + 0.5));
// A Flame hit's seconds in the flame (its damage is kFlameDps a second of it): the host deals that much of the guest's flame.
constexpr double FlameSeconds(std::uint16_t share) { return share / kFlameDps; }
// The form's moves that hit (the host throws the bodies they kill, and knocks down the big ones that live).
constexpr bool FormMove(Move m) {
    return m == Move::Lash || m == Move::Javelin || m == Move::Slam || m == Move::Tornado || m == Move::Surge || m == Move::Eruption ||
           m == Move::ArmDance || m == Move::Leap;
}
constexpr std::uint16_t kMaxSkillHeal = 100;  // Move::Skill's heal: a percent of the partner's health
constexpr std::uint8_t kHoldAll = 1;   // flags: every arena enemy is held for `holdTenths` (Uroboros's scene)
constexpr std::uint8_t kHoldHits = 2;  // flags: the hits' enemies are held for `holdTenths` (a perfect dodge; damage may be 0)
// The Skills Upgrade workshop (2026-12-27): Move::Skill's use itself (stacks 1) with kGuards: Rebecca's Field Surgery at Lv 2,
// the host's player untouchable 5 s. A hit's reaction kShock: the host shocks the enemy (a stun) after the damage (Battle Suit
// Jill's shock rounds, Piers's dash at Lv 2).
constexpr std::uint8_t kGuards = 4;
constexpr std::int8_t kShock = -2;

struct Hit {
    std::uint16_t enemy = 0;    // its network id (the same on both machines)
    std::uint16_t damage = 0;   // 1..kMaxDamage
    std::int8_t reaction = -1;  // the Majini's reaction action (re5::off::kEm10Dmg*), -1 none, kShock a stun
    bool operator==(const Hit&) const = default;
};
struct Action {
    std::uint32_t revision = 0;
    Move move = Move::Other;
    std::uint8_t flags = 0;
    std::uint8_t holdTenths = 0;  // with a hold flag
    std::uint8_t count = 0;       // hits
    std::uint8_t crits = 0;       // sure crits for the guest's next shots (a perfect dodge's reward)
    std::uint16_t heal = 0;       // Move::Heal: the health the big heal gave (1..65535), else 0
    std::uint8_t stacks = 0;      // Move::Transform: the guest's stacks once it began; Move::End: once its seconds came back;
                                  // Move::Skill: 1 on the use itself
    std::array<Hit, kHits> hits{};
    bool operator==(const Action&) const = default;
};
struct Message {
    std::uint64_t epoch = 0;
    std::uint32_t revision = 0;  // the message's own, strictly rising
    std::uint8_t carried = 0;    // bit n: the guest's build charm n is in its grid
    wesker::Look look{};         // how the guest's player looks (its form, its borrowed move, its bursts) for the host's copy
    // Real bosses online (2026-12-09, the Online: What's Next workshop, q-bosses "first", N1 "own"): what the guest's PC sees
    // of the arena's boss (online_bosses::Seen: 0 none, 1 standing, 2 moving) and that unit's network id (0 with none); the
    // host's check turns a boss the guest never sees moving into a champion fight. The header's reserved bytes 42-44.
    std::uint8_t bossSeen = 0;
    std::uint16_t bossId = 0;
    skillcue::Cue cue{};         // what the guest's last skill shows on the host's screen (2026-12-21)
    std::uint8_t count = 0;      // uses, oldest first, their revisions consecutive
    std::array<Action, kActions> actions{};
    bool operator==(const Message&) const = default;
};

// An egg use is a separate, arena-bound action. It cannot carry a hit, a heal or a skill use.
constexpr std::uint8_t kEggEaten = 3;
inline bool Valid(const Action& a) {
    // A heal is that alone: its health, no hits, holds or crits; any other use has no heal.
    // A skill's heal is a percent (Field Surgery's for the partner).
    if (a.move == Move::Heal ? (!a.heal || a.count || a.flags || a.holdTenths || a.crits)
                             : a.move == Move::Skill ? a.heal > kMaxSkillHeal : a.heal != 0) return false;
    if (a.stacks && a.move != Move::Transform && a.move != Move::End && !(a.move == Move::Skill && (a.stacks == 1 || a.stacks == 2 || a.stacks == kEggEaten)))
        return false;
    if (a.move == Move::Skill && a.stacks >= 2 && (a.count || a.flags || a.holdTenths || a.crits)) return false;  // the get-up or the egg alone
    if (a.move == Move::Skill && a.heal && a.stacks != 1) return false;  // the heal goes with the use itself
    if (a.move == Move::Vampire && (a.count != 1 || a.flags || a.crits)) return false;  // one hit: the mini-boss, the health
    if ((a.move == Move::Ally || a.move == Move::Flash) && (a.count || a.flags || a.holdTenths || a.crits)) return false;  // the call, the throw alone
    if ((a.flags & kGuards) && !(a.move == Move::Skill && a.stacks == 1)) return false;
    if (a.move == Move::Flame && (a.flags || a.holdTenths || a.crits)) return false;  // the flame's share alone
    if (!a.revision || a.move > kLastMove || a.flags > (kHoldAll | kHoldHits | kGuards) ||
        (!(a.flags & (kHoldAll | kHoldHits)) && a.holdTenths) || a.count > kHits || a.crits > kMaxCrits) return false;
    for (std::size_t i = 0; i < kHits; ++i) {
        const Hit& h = a.hits[i];
        if (i >= a.count ? !(h == Hit{})
                         : (!h.enemy || (!h.damage && !(a.flags & kHoldHits)) || h.damage > kMaxDamage || h.reaction < kShock)) return false;
        if (i < a.count && a.move == Move::Flame && h.reaction != -1) return false;  // the flame asks no reaction
    }
    return true;
}
inline bool Valid(const Message& m) {
    if (!m.epoch || !m.revision || m.count > kActions || !wesker::Valid(m.look) || m.bossSeen > 2 || (m.bossSeen == 0) != (m.bossId == 0) ||
        !skillcue::Valid(m.cue)) return false;
    for (std::size_t i = 0; i < kActions; ++i) {
        if (i >= m.count) {
            if (!(m.actions[i] == Action{})) return false;
            continue;
        }
        if (!Valid(m.actions[i]) || (i && m.actions[i].revision != m.actions[i - 1].revision + 1)) return false;
    }
    return true;
}

inline bool Encode(const Binding& b, const Message& m, Packet& p) {
    if (!online_inventory::Valid(b) || m.epoch != b.epoch || !Valid(m)) return false;
    p.fill(0);
    p[0] = 15; p[1] = b.localSlot; p[2] = 10; p[3] = 0;
    p[4] = 'R'; p[5] = 'M'; p[6] = 'P'; p[7] = '1';
    online_inventory::Write64(p.data() + 8, b.localChallenge);
    online_inventory::Write64(p.data() + 16, b.peerChallenge);
    online_inventory::Write64(p.data() + 24, m.epoch);
    online_inventory::Write32(p.data() + 32, m.revision);
    p[36] = m.count;
    p[37] = m.carried;
    p[38] = m.look.form;  // the header's reserved bytes 38-41 (2026-11-30)
    p[39] = static_cast<std::uint8_t>(m.look.move);
    p[40] = m.look.serial;
    p[41] = m.look.bursts;
    p[42] = m.bossSeen;  // ... and 42-44 (2026-12-09)
    online_inventory::Write16(p.data() + 43, m.bossId);
    for (std::size_t i = 0; i < m.count; ++i) {
        const Action& a = m.actions[i];
        auto* q = p.data() + kHeader + i * kActionSize;
        online_inventory::Write32(q, a.revision);
        q[4] = static_cast<std::uint8_t>(a.move);
        q[5] = a.flags;
        q[6] = a.holdTenths;
        q[7] = a.count;
        q[8] = a.crits;
        online_inventory::Write16(q + 9, a.heal);  // the use's reserved bytes 9-10 (M11b B3)
        q[11] = a.stacks;                          // ... and 11 (2026-11-30)
        for (std::size_t k = 0; k < a.count; ++k) {
            auto* h = q + 12 + k * 6;
            online_inventory::Write16(h, a.hits[k].enemy);
            online_inventory::Write16(h + 2, a.hits[k].damage);
            h[4] = static_cast<std::uint8_t>(a.hits[k].reaction);
        }
    }
    skillcue::Write(p.data() + kCueAt, m.cue);
    return true;
}

// Decoded with this machine's binding, then encoded again as the peer would have: the envelope, the direction and every
// reserved byte must match.
inline bool Decode(const Binding& b, const Packet& p, Message& out) {
    Message m;
    m.epoch = b.epoch;
    m.revision = online_inventory::Read32(p.data() + 32);
    m.count = p[36];
    m.carried = p[37];
    m.look = {p[38], static_cast<wesker::Move>(p[39]), p[40], p[41]};
    m.bossSeen = p[42];
    m.bossId = online_inventory::Read16(p.data() + 43);
    if (m.count > kActions || !skillcue::Read(p.data() + kCueAt, m.cue)) return false;
    for (std::size_t i = 0; i < m.count; ++i) {
        Action& a = m.actions[i];
        const auto* q = p.data() + kHeader + i * kActionSize;
        a.revision = online_inventory::Read32(q);
        a.move = static_cast<Move>(q[4]);
        a.flags = q[5];
        a.holdTenths = q[6];
        a.count = q[7];
        a.crits = q[8];
        a.heal = online_inventory::Read16(q + 9);
        a.stacks = q[11];
        if (a.count > kHits) return false;
        for (std::size_t k = 0; k < a.count; ++k) {
            const auto* h = q + 12 + k * 6;
            a.hits[k] = {online_inventory::Read16(h), online_inventory::Read16(h + 2), static_cast<std::int8_t>(h[4])};
        }
    }
    Packet expected{};
    const Binding peer{b.peerSlot, b.localSlot, b.peerChallenge, b.localChallenge, b.epoch};
    if (!Encode(peer, m, expected) || p != expected) return false;
    out = m;
    return true;
}

// The host's side: a message is taken when it is newer than the last; Next gives the first use not applied yet, Applied
// moves past it. A use is applied once whatever the retransmissions.
struct Inbox {
    std::uint64_t epoch = 0;
    std::uint32_t revision = 0;  // the newest message taken
    std::uint32_t applied = 0;   // the newest use applied (the heartbeat's guestAck)
    std::uint8_t carried = 0;
    Message latest{};

    bool Accept(const Message& m) {
        if (!Valid(m)) return false;
        if (m.epoch != epoch) {
            *this = {};
            epoch = m.epoch;
        } else if (m.revision <= revision) {
            return m.revision == revision && m == latest;
        }
        // Uses older than the applied one may still ride along; none may be skipped.
        if (m.count && m.actions[0].revision > applied + 1) return false;
        revision = m.revision;
        carried = m.carried;
        latest = m;
        return true;
    }
    const Action* Next() const {
        for (std::size_t i = 0; i < latest.count; ++i)
            if (latest.actions[i].revision == applied + 1) return &latest.actions[i];
        return nullptr;
    }
    void Applied(std::uint32_t use) {
        if (use == applied + 1) applied = use;
    }
};

// The guest's side: uses wait until the host names them applied; at most kActions wait. A use takes more hits only until
// it is first sent (the host may apply it from that message).
struct Outbox {
    std::uint64_t epoch = 0;
    std::uint32_t revision = 0;      // the last message sent
    std::uint32_t nextUse = 1;
    std::array<Action, kActions> waiting{};
    std::uint8_t count = 0;
    std::uint8_t sealed = 0;         // the first `sealed` uses were sent
    Action later{};                  // a stream's hits with no use free for them (Stream); its revision comes with its use

    void Reset(std::uint64_t arena) {
        *this = {};
        epoch = arena;
    }
    // A new use; null when kActions wait already (the host is not answering).
    Action* Open(Move move) {
        if (count >= kActions || nextUse == UINT32_MAX) return nullptr;
        Action& a = waiting[count++];
        a = {};
        a.revision = nextUse++;
        a.move = move;
        return &a;
    }
    // The newest use while it can still take hits (not sent yet), else null.
    Action* Open() { return count > sealed ? &waiting[count - 1] : nullptr; }
    // One hit of a stream of them (2026-12-21, Twin Fury's 40 bullets a second): one entry an enemy in the use being filled, its
    // damage added up, so a use holds what the crowd took since the last message. While the host is slow to answer they gather
    // in `later`, a use as soon as one is free: they come late, not lost, until `later` holds kHits enemies or kMaxDamage on
    // one of them. The last free use is never a stream's (StreamRoom), so a flash or a dash in the middle of it still goes.
    // False: no room at all, the bullet is dropped.
    bool Stream(Move move, const Hit& hit) {
        Settle();
        if (!later.count) {
            Action* use = Open();
            if (use && use->move == move && Gather(*use, hit)) return true;
            use = StreamRoom() ? Open(move) : nullptr;
            if (use) return Gather(*use, hit);
            later.move = move;
        }
        return later.move == move && Gather(later, hit);
    }
    bool StreamRoom() const { return count + 1u < kActions; }
    void Settle() {
        if (!later.count || !StreamRoom()) return;
        if (Action* use = Open(later.move)) {
            const std::uint32_t its = use->revision;
            *use = later;
            use->revision = its;
            later = {};
        }
    }
    static bool Gather(Action& use, const Hit& hit) {
        for (std::size_t i = 0; i < use.count; ++i) {
            Hit& h = use.hits[i];
            if (h.enemy != hit.enemy) continue;
            if (h.damage > kMaxDamage - hit.damage) return false;
            h.damage = static_cast<std::uint16_t>(h.damage + hit.damage);
            if (h.reaction == -1 || hit.reaction == kShock) h.reaction = hit.reaction;  // a shock wins
            return true;
        }
        if (use.count >= kHits || hit.damage > kMaxDamage) return false;
        use.hits[use.count++] = hit;
        return true;
    }
    void Acknowledged(std::uint32_t use) {
        std::size_t keep = 0, gone = 0;
        for (std::size_t i = 0; i < count; ++i) {
            if (waiting[i].revision > use) waiting[keep++] = waiting[i];
            else if (i < sealed) ++gone;
        }
        for (std::size_t i = keep; i < count; ++i) waiting[i] = {};
        count = static_cast<std::uint8_t>(keep);
        sealed = static_cast<std::uint8_t>(sealed - gone);
        Settle();
    }
    Message Build(std::uint8_t carried) {
        Message m;
        m.epoch = epoch;
        m.revision = ++revision;
        m.carried = carried;
        m.count = count;
        for (std::size_t i = 0; i < count; ++i) m.actions[i] = waiting[i];
        sealed = count;
        return m;
    }
    // How many uses of `move` wait (sent or not).
    std::size_t Waiting(Move move) const {
        std::size_t n = 0;
        for (std::size_t i = 0; i < count; ++i) n += waiting[i].move == move ? 1 : 0;
        return n;
    }
};

// A stream that keeps to `uses` places in the outbox (desk flamethrower, 2026-12-28: the guest's flame, held for minutes, took
// three of the four uses on a slow link and left a dash or a skill one, its hits after the first message lost). Its hits wait
// here, added up by enemy, while that many of its uses wait for the host, and go in the next one: late, not lost, until kHits
// enemies or kMaxDamage on one of them wait here.
struct StreamHold {
    Action held{};  // its move and the hits waiting; no revision

    explicit StreamHold(Move move) { held.move = move; }
    void Clear() {
        const Move move = held.move;
        held = {};
        held.move = move;
    }
    // False: no room here either, the hit is dropped.
    bool Add(const Hit& hit) { return Outbox::Gather(held, hit); }
    // Room in `out` for this stream: its use not sent yet, else a new one while fewer than `uses` of its wait.
    bool Room(const Outbox& out, std::size_t uses) const {
        if (out.count > out.sealed && out.waiting[out.count - 1].move == held.move) return true;
        return out.Waiting(held.move) < uses && out.StreamRoom() && !out.later.count;
    }
    // What waits here into `out` when it has room; the hits that went.
    std::size_t Flush(Outbox& out, std::size_t uses) {
        if (!held.count || !Room(out, uses)) return 0;
        Action keep{};
        keep.move = held.move;
        std::size_t went = 0;
        for (std::size_t i = 0; i < held.count; ++i) {
            if (out.Stream(held.move, held.hits[i])) ++went;
            else keep.hits[keep.count++] = held.hits[i];
        }
        held = keep;
        return went;
    }
};

}  // namespace rmre5::online_specials
