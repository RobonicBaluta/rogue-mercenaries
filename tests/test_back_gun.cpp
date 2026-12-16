// The gun on the back through a move borrowed from a boss (back_gun.h): brody's report, 2026-12-16 ("After Wesker uses his
// abilities, back weapons holsters will break").
#include <catch_amalgamated.hpp>

#include <array>
#include <cmath>
#include <cstring>
#include <optional>
#include <vector>

#include "../adapters/re5/src/back_gun.h"

using namespace rmre5::backgun;

namespace {

using Place = std::array<float, 3>;
using Turn = std::array<float, 4>;
constexpr Turn kStraight = {0.0f, 0.0f, 0.0f, 1.0f};

// A model's joints as the game keeps them, and its three passes over them as read on 2026-12-16: the layer's start 0x0059D760
// takes the pose to blend from, the pose pass 0x0059EAA0 gives a joint its track's value, or leaves it at its own last pose
// without one, or skips it when bit 0 of its flags is set, and the blend 0x00588230 mixes the two and keeps the result. A
// model set (0x00585F60) makes the joints anew, at rest and with no flags, and the motion that plays is bound to them at the
// next update.
struct Model {
    struct Track {
        std::uint8_t bone = kNone;
        Place at{};
        Turn turn = kStraight;
    };
    using Motion = std::vector<Track>;

    std::vector<JointBytes> joints;
    std::vector<std::array<float, 16>> matrices;
    std::array<std::uint8_t, 256> map{};
    std::vector<Place> from;
    std::vector<std::optional<Track>> tracks;
    Motion playing;
    bool rebind = false;

    Model() { map.fill(kNone); }

    void Add(std::uint8_t bone, std::uint8_t parent, Place rest) {
        JointBytes raw{};
        raw[5] = parent;
        raw[7] = bone;
        std::memcpy(raw.data() + 0x10, rest.data(), sizeof(rest));
        std::memcpy(raw.data() + 0x20, kStraight.data(), sizeof(kStraight));
        std::memcpy(raw.data() + 0x40, rest.data(), sizeof(rest));
        map[bone] = static_cast<std::uint8_t>(joints.size());
        joints.push_back(raw);
        matrices.push_back({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, rest[0], rest[1], rest[2], 1});
        from.push_back(rest);
        tracks.emplace_back();
    }

    JointBytes& Raw(int joint) { return joints[static_cast<std::size_t>(joint)]; }
    [[nodiscard]] Place At(int joint) const {
        Place at{};
        std::memcpy(at.data(), joints[static_cast<std::size_t>(joint)].data() + 0x40, sizeof(at));
        return at;
    }
    [[nodiscard]] Turn TurnOf(int joint) const {
        Turn turn{};
        std::memcpy(turn.data(), joints[static_cast<std::size_t>(joint)].data() + 0x20, sizeof(turn));
        return turn;
    }

    void Start(const Motion& motion) {
        playing = motion;
        for (std::size_t j = 0; j < joints.size(); ++j) {
            from[j] = At(static_cast<int>(j));
            tracks[j].reset();
        }
        for (const Track& t : motion) {
            if (map[t.bone] != kNone) tracks[map[t.bone]] = t;
        }
    }

    void Frame(float left) {  // `left`: the share of the blend still to go, 1 to 0
        if (rebind) {
            rebind = false;
            Start(Motion(playing));
        }
        for (std::size_t j = 0; j < joints.size(); ++j) {
            Place at = At(static_cast<int>(j));
            if ((joints[j][0x4] & 0x1) == 0 && tracks[j]) {  // the game's own byte and bit
                at = tracks[j]->at;
                std::memcpy(joints[j].data() + 0x20, tracks[j]->turn.data(), sizeof(Turn));
            }
            for (std::size_t k = 0; k < 3; ++k) at[k] += (from[j][k] - at[k]) * left;
            std::memcpy(joints[j].data() + 0x40, at.data(), sizeof(at));
        }
    }

    // Another model on the same unit: its joints at rest, whatever motion plays left to play.
    void SetModel(const Model& other) {
        joints = other.joints;
        matrices = other.matrices;
        map = other.map;
        from.assign(joints.size(), Place{});
        tracks.assign(joints.size(), std::nullopt);
        rebind = true;
    }

    [[nodiscard]] Rig Found() const {
        return FindRig(map[kGunBone], map[kHolderBone], static_cast<int>(joints.size()),
                       [this](int j) { return ReadJoint(joints[static_cast<std::size_t>(j)]); });
    }

    // What Keep asks of a model (engine::KeepBackGun's is the game's memory).
    [[nodiscard]] std::optional<Joint> Read(int j) const { return ReadJoint(joints[static_cast<std::size_t>(j)]); }
    [[nodiscard]] std::optional<std::array<float, 16>> Matrix(int j) const { return matrices[static_cast<std::size_t>(j)]; }
    bool Flags(int j, std::uint8_t value) {
        Raw(j)[0x4] = value;
        return true;
    }
    bool Put(int j, const Turn& turn, const float (&at)[3]) {
        CHECK((Raw(j)[0x4] & 0x1) == 1);  // held before it is put back, or the next pose pass takes it away again
        std::memcpy(Raw(j).data() + 0x20, turn.data(), sizeof(turn));
        std::memcpy(Raw(j).data() + 0x40, at, sizeof(at));
        return true;
    }

    Kept Tick() { return Keep(Found(), *this); }  // the mod's tick (mod.cpp KeepBackGuns)
};

float Left(int frame) { return frame < 10 ? 1.0f - static_cast<float>(frame) / 10.0f : 0.0f; }

constexpr Place kHolderRest = {-8.8f, 16.6f, -15.4f};  // Midnight Wesker's (pl1500)
constexpr Place kGunRest = {0.0f, -1.5f, 0.0f};

Model Wesker() {
    Model m;
    m.Add(0, kNone, {0.0f, 100.0f, 0.0f});
    m.Add(2, 0, {0.0f, 30.0f, 0.0f});
    m.Add(kHolderBone, 1, kHolderRest);
    m.Add(kGunBone, 2, kGunRest);
    return m;
}

// The Uroboros form's body (em8200): the two ids are other bones there.
Model Uroboros() {
    Model m;
    m.Add(0, kNone, {0.0f, 100.0f, 0.0f});
    m.Add(2, 0, {0.0f, 30.0f, 0.0f});
    m.Add(0x79, 1, {});
    m.Add(kGunBone, 2, {});
    m.Add(0x73, 1, {});
    m.Add(kHolderBone, 4, {});
    return m;
}

const Turn kTurned = {0.0f, 0.6f, 0.0f, 0.8f};
// The boss Wesker's dash (em80 0x20), its last frame; one of the form's (em82); and his own standing, with no track for either.
const Model::Motion kDash = {{2, {0.0f, 25.0f, 5.0f}}, {kHolderBone, {1.2f, -0.2f, -1.1f}, kTurned}, {kGunBone, {3.0f, -3.8f, 6.8f}, kTurned}};
const Model::Motion kForm = {{2, {0.0f, 28.0f, 2.0f}}, {kHolderBone, {4.0f, 5.0f, 6.0f}, kTurned}, {kGunBone, {7.0f, 8.0f, 9.0f}, kTurned}};
const Model::Motion kStand = {{2, {0.0f, 30.0f, 0.0f}}};

void CheckOnHisBack(const Model& m) {
    const Rig rig = m.Found();
    REQUIRE(rig.Here());
    CHECK(m.At(rig.holder) == kHolderRest);
    CHECK(m.At(rig.gun) == kGunRest);
    CHECK(m.TurnOf(rig.holder) == kStraight);
    CHECK(m.TurnOf(rig.gun) == kStraight);
}

}  // namespace

TEST_CASE("the gun on Wesker's back stays there through the dash and after it", "[hands]") {
    Model m = Wesker();
    CHECK(m.Found() == Rig{3, 2});
    const Kept first = m.Tick();  // before the motion begins
    CHECK(first.held);
    CHECK_FALSE(first.placed);
    for (const Model::Motion& motion : {kDash, kStand, kDash, kDash, kStand}) {
        m.Start(motion);
        for (int frame = 0; frame < 30; ++frame) {
            m.Frame(Left(frame));
            CheckOnHisBack(m);
            const Kept kept = m.Tick();
            CHECK_FALSE(kept.held);
            CHECK_FALSE(kept.placed);
        }
        CHECK(m.At(1) == motion[0].at);  // the rest of him moves
    }
}

TEST_CASE("without the hold the dash leaves the gun off its place for good", "[hands]") {
    // What the report showed, and why the hold is there: his own motions never put it back.
    Model m = Wesker();
    for (const Model::Motion& motion : {kDash, kStand, kStand, kStand}) {
        m.Start(motion);
        for (int frame = 0; frame < 30; ++frame) m.Frame(Left(frame));
    }
    const Rig rig = m.Found();
    const Need need = Look(ReadJoint(m.Raw(rig.holder)), kStraight);
    CHECK(need.hold);
    CHECK(need.place);
    CHECK(need.off > 20.0f);
}

TEST_CASE("his own model put on under the Uroboros form's motion has the gun on its back", "[hands]") {
    // The form's end: his body comes back with new joints while a motion that moves them still plays. Its move refused, or on
    // the partner's copy (the look and the move arrive apart), nothing else plays for a while.
    Model m = Wesker();
    m.Tick();
    m.SetModel(Uroboros());
    m.Start(kForm);
    for (int frame = 0; frame < 30; ++frame) {
        m.Frame(Left(frame));
        CHECK_FALSE(m.Tick().rig.Here());
    }
    CHECK(m.At(3) == Place{7.0f, 8.0f, 9.0f});  // the form's own bones go where its motion wants them
    m.SetModel(Wesker());

    SECTION("held as it is put on") {
        const Kept kept = m.Tick();
        CHECK(kept.held);
        CHECK_FALSE(kept.placed);
        for (int frame = 0; frame < 30; ++frame) {
            m.Frame(Left(frame));
            CheckOnHisBack(m);
            m.Tick();
        }
    }
    SECTION("an update of the game's slips in between: put back, and nothing taken for its place but its rest") {
        m.Frame(0.0f);
        CHECK(m.At(m.Found().holder) == Place{4.0f, 5.0f, 6.0f});
        const Kept kept = m.Tick();
        CHECK(kept.held);
        CHECK(kept.placed);
        CHECK(kept.off > 20.0f);
        CheckOnHisBack(m);
        m.Frame(0.0f);
        CheckOnHisBack(m);
    }
    SECTION("his own motion begins from that wrong pose: the blend pulls at it, and it ends in its place") {
        m.Frame(0.0f);
        m.Start(kStand);
        for (int frame = 0; frame < 30; ++frame) {
            m.Frame(Left(frame));
            m.Tick();
            CheckOnHisBack(m);
        }
        CHECK_FALSE(m.Tick().placed);
    }
}

TEST_CASE("only a body with the back gun's place is held", "[hands]") {
    SECTION("the Uroboros form (em8200): the two ids are other bones there, its own motions move them") {
        CHECK_FALSE(Uroboros().Found().Here());
    }
    SECTION("Sheva's body has no such joints") {
        Model m;
        m.Add(0, kNone, {});
        m.Add(2, 0, {});
        CHECK_FALSE(m.Found().Here());
        CHECK_FALSE(m.Tick().held);
    }
    SECTION("a holder that does not hang on the body") {
        Model m;
        m.Add(0, kNone, {});
        m.Add(0x60, 0, {});
        m.Add(kHolderBone, 1, {});
        m.Add(kGunBone, 2, {});
        CHECK_FALSE(m.Found().Here());
    }
    SECTION("the two side by side on the chest, not one on the other") {
        Model m;
        m.Add(0, kNone, {});
        m.Add(2, 0, {});
        m.Add(kHolderBone, 1, {});
        m.Add(kGunBone, 1, {});
        CHECK_FALSE(m.Found().Here());
    }
    SECTION("a bone map past the joints") {
        Model m = Wesker();
        m.map[kGunBone] = 200;
        CHECK_FALSE(m.Found().Here());
    }
}

TEST_CASE("a joint's turn at rest is read from the model's matrix as the game reads it", "[hands]") {
    const auto near = [](const Turn& a, const Turn& b) {
        float same = 0.0f;
        for (std::size_t n = 0; n < 4; ++n) same += a[n] * b[n];
        return std::fabs(std::fabs(same) - 1.0f) < 1e-5f;
    };
    const float h = std::sqrt(0.5f);
    // Rows of 4, a point times the matrix: a quarter turn about x takes y to z.
    CHECK(near(RestTurn({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 5, 6, 7, 1}), kStraight));
    CHECK(near(RestTurn({1, 0, 0, 0, 0, 0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1}), {h, 0, 0, h}));
    CHECK(near(RestTurn({0, 0, -1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1}), {0, h, 0, h}));
    CHECK(near(RestTurn({0, 1, 0, 0, -1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}), {0, 0, h, h}));
    // Half turns: no trace to go by.
    CHECK(near(RestTurn({1, 0, 0, 0, 0, -1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1}), {1, 0, 0, 0}));
    CHECK(near(RestTurn({-1, 0, 0, 0, 0, 1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1}), {0, 1, 0, 0}));
    CHECK(near(RestTurn({-1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}), {0, 0, 1, 0}));
    // 120 degrees about (1, 1, 1): x to y, y to z, z to x (its trace is 0).
    CHECK(near(RestTurn({0, 1, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 1}), {0.5f, 0.5f, 0.5f, 0.5f}));

    Joint turned;
    std::memcpy(turned.turn, kTurned.data(), sizeof(turned.turn));
    CHECK(Look(turned, kStraight).place);       // in its place, but turned away
    CHECK_FALSE(Look(turned, kTurned).place);   // a costume whose holder rests turned stays so
    for (float& part : turned.turn) part = -part;
    CHECK_FALSE(Look(turned, kTurned).place);   // the same turn, its signs the other way round
}
