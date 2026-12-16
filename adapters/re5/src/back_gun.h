// The gun on the back, through a move borrowed from a boss (engine::KeepBackGun, mod.cpp PlayBorrowedMotion).
//
// brody's report (Discord "Broken back weapon holster", 2026-12-16): after Wesker's dash the long gun on his back hung off
// its place for the rest of the stage. The game hangs it on the joint of bone 0x75, a child of 0x74 on the chest (Chris's
// body: Chris, Josh, Wesker). None of the game's own motions of a player moves the two (none in the 107 lists a player
// plays), so they stand where the model's set put them, at rest. The boss Wesker's motions do (64 of his 98, all eight the
// mod borrows), and so do the Uroboros form's: in the dash the holder goes from (-9, 17, -15) to (1, 0, -1), into the
// chest. The game's pose pass (0x0059EAA0) keeps a joint with no track at its own last pose, so nothing ever put them back.
//
// So a player a borrowed motion has played on keeps the two at rest from then on: the pose pass skips a joint with bit 0 of
// its flags (+4; the blend 0x00588230 and the matrix pass 0x0058B340 do not look at it, so the joint still follows the
// chest), and one found off its rest is put back. It is looked at again each tick, because a model put on (his own, after
// the Uroboros form) comes with new joints, under whatever motion still plays. For the game's own motions of a player,
// which move neither, held or not is the same, so they are never let go. The joint's bytes, and not the motion's tracks:
// the game's update runs on another thread than the mod's tick. (A costume mod can bring motions of its own that move them:
// Super Piers Nivans Revamped's put the holder where the dash does. Held, the gun is on his back there too.)
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace rmre5::backgun {

constexpr std::uint8_t kGunBone = 0x75;     // what 0x00C4DFF0 attaches the back gun to on Chris's body
constexpr std::uint8_t kHolderBone = 0x74;  // its parent
constexpr std::uint8_t kBodyBones = 64;     // bone ids under this are the body's (spine, limbs, head)
constexpr std::uint8_t kNone = 0xFF;

// A joint of a model (unit +0x318, 0x90 bytes each), as the model's set 0x00585F60 fills it.
constexpr std::size_t kJointFlags = 0x4;  // uint8, bit 0: the pose pass leaves this joint alone
constexpr std::uint8_t kJointHeld = 0x1;
constexpr std::size_t kJointRest = 0x10;  // its place at rest (cm)
constexpr std::size_t kJointTurn = 0x20;  // its turn from its parent (x, y, z, w)
constexpr std::size_t kJointAt = 0x40;    // its place from its parent (cm)
using JointBytes = std::array<std::uint8_t, 0x50>;  // as far as its place

struct Joint {
    std::uint8_t flags = 0;
    std::uint8_t parent = kNone;  // its parent's number (+5)
    std::uint8_t bone = kNone;    // its bone id (+7)
    float rest[3] = {};
    float turn[4] = {};
    float at[3] = {};
};

inline Joint ReadJoint(const JointBytes& raw) {
    Joint j;
    j.flags = raw[kJointFlags];
    j.parent = raw[5];
    j.bone = raw[7];
    std::memcpy(j.rest, raw.data() + kJointRest, sizeof(j.rest));
    std::memcpy(j.turn, raw.data() + kJointTurn, sizeof(j.turn));
    std::memcpy(j.at, raw.data() + kJointAt, sizeof(j.at));
    return j;
}

// The numbers of the two joints in a model; -1 where the model has no back gun's place.
struct Rig {
    int gun = -1;
    int holder = -1;
    [[nodiscard]] bool Here() const { return gun >= 0 && holder >= 0; }
    bool operator==(const Rig&) const = default;
};

// `gunJoint`, `holderJoint`: the model's bone map at the two ids (+0x31C); `read(number)`: that joint. The ids alone do not
// say it: the Uroboros form's body (em8200) gives them to two other bones, which its own motions must move.
template <class Read>
Rig FindRig(std::uint8_t gunJoint, std::uint8_t holderJoint, int count, Read&& read) {
    if (gunJoint >= count || holderJoint >= count) return {};
    const Joint gun = read(gunJoint);
    const Joint holder = read(holderJoint);
    if (gun.bone != kGunBone || gun.parent != holderJoint || holder.bone != kHolderBone || holder.parent >= count) return {};
    if (read(holder.parent).bone >= kBodyBones) return {};
    return {gunJoint, holderJoint};
}

// A joint's turn at rest, from the model's matrix of it (4 rows of 4) as the model's set 0x00585F60 makes it (+0x20).
inline std::array<float, 4> RestTurn(const std::array<float, 16>& m) {
    const auto cell = [&m](int row, int column) { return m[static_cast<std::size_t>(row * 4 + column)]; };
    std::array<float, 4> q{};
    const float trace = cell(0, 0) + cell(1, 1) + cell(2, 2);
    if (trace > 0.0f) {
        const float root = std::sqrt(trace + 1.0f);
        const float half = 0.5f / root;
        q = {(cell(1, 2) - cell(2, 1)) * half, (cell(2, 0) - cell(0, 2)) * half, (cell(0, 1) - cell(1, 0)) * half, root * 0.5f};
        return q;
    }
    int i = cell(0, 0) < cell(1, 1) ? 1 : 0;
    if (cell(i, i) < cell(2, 2)) i = 2;
    const int j = (i + 1) % 3, k = (j + 1) % 3;
    const float root = std::sqrt(cell(i, i) - cell(j, j) - cell(k, k) + 1.0f);
    const float half = 0.5f / root;
    q[static_cast<std::size_t>(i)] = root * 0.5f;
    q[static_cast<std::size_t>(j)] = (cell(i, j) + cell(j, i)) * half;
    q[static_cast<std::size_t>(k)] = (cell(i, k) + cell(k, i)) * half;
    q[3] = (cell(j, k) - cell(k, j)) * half;
    return q;
}

// What one of the two joints needs this tick.
struct Need {
    bool hold = false;   // its flags do not hold it
    bool place = false;  // it is off its rest
    float off = 0.0f;    // by how much (cm)
};

constexpr float kAtRest = 0.05f;        // cm
constexpr float kTurnedRest = 0.9999f;  // the cosine of half the turn between: under two degrees

inline Need Look(const Joint& joint, const std::array<float, 4>& restTurn) {
    Need need;
    need.hold = (joint.flags & kJointHeld) == 0;
    const float x = joint.at[0] - joint.rest[0], y = joint.at[1] - joint.rest[1], z = joint.at[2] - joint.rest[2];
    need.off = std::sqrt(x * x + y * y + z * z);
    float same = 0.0f;
    for (std::size_t n = 0; n < 4; ++n) same += joint.turn[n] * restTurn[n];
    need.place = need.off > kAtRest || std::fabs(same) < kTurnedRest;
    return need;
}

// What was done for a player's back gun.
struct Kept {
    Rig rig;              // none: his model has no such place (or it could not be read)
    bool held = false;    // newly held: the first time on this model
    bool placed = false;  // put back at rest
    float off = 0.0f;     // how far it was (cm)
};

// Holds the two joints at rest. `model`: Read(number) a Joint, Matrix(number) its matrix at rest (both std::optional),
// Flags(number, value) and Put(number, turn, at) write it (false: refused).
template <class Model>
Kept Keep(const Rig& rig, Model&& model) {
    Kept kept;
    if (!rig.Here()) return kept;
    for (const int number : {rig.gun, rig.holder}) {
        const auto joint = model.Read(number);
        const auto matrix = model.Matrix(number);
        if (!joint || !matrix) return {};
        const std::array<float, 4> turn = RestTurn(*matrix);
        const Need need = Look(*joint, turn);
        // Held first: put back before it, the game's next pose pass could take it away again.
        if (need.hold) {
            if (!model.Flags(number, static_cast<std::uint8_t>(joint->flags | kJointHeld))) return {};
            kept.held = true;
        }
        if (need.place) {
            if (!model.Put(number, turn, joint->rest)) return {};
            kept.placed = true;
        }
        kept.off = std::max(kept.off, need.off);
    }
    kept.rig = rig;
    return kept;
}

}  // namespace rmre5::backgun
