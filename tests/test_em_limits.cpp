// Enhanced Movement limited in Rogue runs (adapters/re5/src/em_limits.h; the "Enhanced Movement in runs" workshop, the user's
// answers of 2026-12-23): its dodge, gun changes, speed changes and drone are off in every run, found by the shape of EM's code;
// the player's own values come back when the run ends and are what EM's settings file keeps.
#include <catch_amalgamated.hpp>

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "../adapters/re5/src/em_limits.h"
#include "../adapters/re5/src/plugin_mods.h"

using namespace rmre5::emlimits;

namespace {

void Put(std::vector<std::uint8_t>& code, std::initializer_list<int> bytes) {
    for (const int b : bytes) code.push_back(static_cast<std::uint8_t>(b));
}
void Put32(std::vector<std::uint8_t>& code, std::uint32_t v) {
    for (int k = 0; k < 4; ++k) code.push_back(static_cast<std::uint8_t>(v >> (8 * k)));
}

// EM 4.0's shapes, as its code has them, with the addresses given.
void GunStub(std::vector<std::uint8_t>& c, std::uint32_t general, std::uint32_t master, std::uint32_t table) {
    Put(c, {0x52, 0x83, 0x3D});
    Put32(c, general);
    Put(c, {0x00, 0x74, 0x2C, 0x83, 0x3D});
    Put32(c, master);
    Put(c, {0x00, 0x74, 0x23, 0x8B, 0x54, 0x24, 0x0C, 0x81, 0xE2, 0xFF, 0x00, 0x00, 0x00, 0x83, 0xFA, 0x50, 0x73, 0x16, 0x81, 0x3C, 0x95});
    Put32(c, table);
    Put(c, {0x00, 0x00, 0x80, 0x3F, 0xCC});
}
void DodgeDefaults(std::vector<std::uint8_t>& c, std::uint32_t dodge, std::uint32_t recharge, std::uint32_t key) {
    Put(c, {0xC7, 0x05});
    Put32(c, dodge);
    Put(c, {0x01, 0x00, 0x00, 0x00, 0xC7, 0x05});
    Put32(c, recharge);
    Put(c, {0x3C, 0x00, 0x00, 0x00, 0xC7, 0x05});
    Put32(c, key);
    Put(c, {0x09, 0x00, 0x00, 0x00, 0xC3});
}
void MoveRead(std::vector<std::uint8_t>& c, std::uint32_t keyboard, std::uint32_t pad) {
    Put(c, {0xA1});
    Put32(c, keyboard);
    Put(c, {0x3B, 0x05});
    Put32(c, pad);
    Put(c, {0x74, 0x11, 0x89, 0xD9, 0xE8, 0x23, 0xFC, 0xFB, 0xFF, 0x8D, 0x04, 0x80, 0x8B, 0x04, 0xC5});
    Put32(c, keyboard);
    Put(c, {0x66, 0x0F, 0x6E, 0xC0, 0x66, 0x0F, 0xEB, 0x05, 0x00, 0x4E, 0x0C, 0x10});
}
void RunRead(std::vector<std::uint8_t>& c, std::uint32_t pad, std::uint32_t keyboard, int loads) {
    Put(c, {0xB8});
    Put32(c, pad);
    Put(c, {0xB9});
    Put32(c, keyboard);
    for (int i = 0; i < loads; ++i) Put(c, {0xF3, 0x0F, 0x10, 0x15, 0x70, 0x4F, 0x0C, 0x10});
    Put(c, {0x0F, 0x45, 0xC8, 0xF3, 0x0F, 0x10, 0x01, 0x90});
}
void DroneToggle(std::vector<std::uint8_t>& c, std::uint32_t drone, std::uint32_t a, std::uint32_t b) {
    Put(c, {0x80, 0x35});
    Put32(c, drone);
    Put(c, {0x01, 0xBB, 0x01, 0x00, 0x00, 0x00, 0xC7, 0x05});
    Put32(c, a);
    Put(c, {0x00, 0x00, 0x00, 0x00, 0xC7, 0x05});
    Put32(c, b);
    Put(c, {0x00, 0x00, 0x00, 0x00, 0xC3});
}

std::vector<std::uint8_t> Em40Code() {
    std::vector<std::uint8_t> c(64, 0xCC);
    GunStub(c, 0x100D2504, 0x100D2648, 0x100D2004);
    DodgeDefaults(c, 0x100D266C, 0x100D2658, 0x100D264C);
    GunStub(c, 0x100D2504, 0x100D2648, 0x100D2144);
    MoveRead(c, 0x100D250C, 0x100D2534);
    RunRead(c, 0x100D2660, 0x100D265C, 2);
    GunStub(c, 0x100D2504, 0x100D2648, 0x100D2284);
    MoveRead(c, 0x100D250C, 0x100D2534);
    DroneToggle(c, 0x10100998, 0x10101BAC, 0x10100CE0);
    c.insert(c.end(), 32, 0xCC);
    return c;
}

const auto kInData = [](std::uint32_t a) { return a >= 0x100D0000 && a < 0x10130000; };

struct FakeMemory final : Memory {
    std::map<std::uint32_t, std::int32_t> words;
    std::map<std::uint32_t, std::uint8_t> bytes;
    std::uint32_t unreadable = 0;
    bool Read32(std::uint32_t at, std::int32_t& out) override {
        const auto it = words.find(at);
        if (at == unreadable || it == words.end()) return false;
        out = it->second;
        return true;
    }
    bool Write32(std::uint32_t at, std::int32_t value) override {
        words[at] = value;
        return true;
    }
    bool Read8(std::uint32_t at, std::uint8_t& out) override {
        const auto it = bytes.find(at);
        if (it == bytes.end()) return false;
        out = it->second;
        return true;
    }
    bool Write8(std::uint32_t at, std::uint8_t value) override {
        bytes[at] = value;
        return true;
    }
};

Layout Em40Layout() {
    Layout l;
    l.guns = 0x100D2648;
    l.dodge = 0x100D266C;
    l.moveKeyboard = 0x100D250C;
    l.movePad = 0x100D2534;
    l.runKeyboard = 0x100D265C;
    l.runPad = 0x100D2660;
    l.drone = 0x10100998;
    l.droneA = 0x10101BAC;
    l.droneB = 0x10100CE0;
    return l;
}

// A player's EM 4.0 settings: dodge on, gun changes on, faster moving and running.
FakeMemory PlayersEm() {
    FakeMemory m;
    m.words = {{0x100D266C, 1}, {0x100D2648, 1}, {0x100D250C, 130}, {0x100D2534, 120},
               {0x100D265C, 150}, {0x100D2660, 100}, {0x10101BAC, 5}, {0x10100CE0, 7}};
    m.bytes = {{0x10100998, 0}};
    return m;
}

}  // namespace

TEST_CASE("EM limits: a pattern takes the addresses EM's code names", "[emlimits]") {
    const Pattern p = ParsePattern("83 3D @ 00 ?? 74");
    REQUIRE(p.bytes.size() == 9);
    CHECK(p.takes == std::vector<std::size_t>{2});
    CHECK(p.bytes[6] == 0x00);
    CHECK(p.bytes[7] == -1);
    const std::vector<std::uint8_t> code = {0x90, 0x83, 0x3D, 0x48, 0x26, 0x0D, 0x10, 0x00, 0x12, 0x74, 0x83, 0x3D, 1, 2, 3, 4, 0x00, 0x00, 0x75};
    const auto found = FindAll(code.data(), code.size(), p);
    REQUIRE(found.size() == 1);
    CHECK(found[0] == std::vector<std::uint32_t>{0x100D2648});
}

TEST_CASE("EM limits: its switches are found by the shape of the code that uses them", "[emlimits]") {
    const std::vector<std::uint8_t> code = Em40Code();
    const Layout l = FindLayout(code.data(), code.size(), kInData);
    CHECK(l.guns == 0x100D2648);
    CHECK(l.dodge == 0x100D266C);
    CHECK(l.moveKeyboard == 0x100D250C);
    CHECK(l.movePad == 0x100D2534);
    CHECK(l.runKeyboard == 0x100D265C);
    CHECK(l.runPad == 0x100D2660);
    CHECK(l.drone == 0x10100998);
    CHECK(l.droneA == 0x10101BAC);
    CHECK(l.droneB == 0x10100CE0);
    // The running speed's read with no loads between, or three.
    for (const int loads : {0, 3}) {
        std::vector<std::uint8_t> c(16, 0xCC);
        RunRead(c, 0x100D2660, 0x100D265C, loads);
        const Layout r = FindLayout(c.data(), c.size(), kInData);
        CHECK(r.runPad == 0x100D2660);
        CHECK(r.runKeyboard == 0x100D265C);
    }
}

TEST_CASE("EM limits: a shape that does not add up is not taken", "[emlimits]") {
    SECTION("gun stubs naming two master switches") {
        std::vector<std::uint8_t> c(16, 0xCC);
        GunStub(c, 0x100D2504, 0x100D2648, 0x100D2004);
        GunStub(c, 0x100D2504, 0x100D2650, 0x100D2144);
        CHECK(FindLayout(c.data(), c.size(), kInData).guns == 0);
    }
    SECTION("an address outside its data") {
        std::vector<std::uint8_t> c(16, 0xCC);
        GunStub(c, 0x100D2504, 0x00400000, 0x100D2004);
        DodgeDefaults(c, 0x00B6CEF0, 0x100D2658, 0x100D264C);
        const Layout l = FindLayout(c.data(), c.size(), kInData);
        CHECK(l.guns == 0);
        CHECK(l.dodge == 0);
    }
    SECTION("two dodge switches") {
        std::vector<std::uint8_t> c(16, 0xCC);
        DodgeDefaults(c, 0x100D266C, 0x100D2658, 0x100D264C);
        DodgeDefaults(c, 0x100D2670, 0x100D2658, 0x100D264C);
        CHECK(FindLayout(c.data(), c.size(), kInData).dodge == 0);
    }
    SECTION("movement blocks not a device apart") {
        std::vector<std::uint8_t> c(16, 0xCC);
        MoveRead(c, 0x100D250C, 0x100D2530);
        CHECK(FindLayout(c.data(), c.size(), kInData).moveKeyboard == 0);
    }
    SECTION("nothing of EM") {
        const std::vector<std::uint8_t> c(256, 0x90);
        const Layout l = FindLayout(c.data(), c.size(), kInData);
        CHECK(l.guns == 0);
        CHECK(l.dodge == 0);
        CHECK(l.moveKeyboard == 0);
        CHECK(l.runKeyboard == 0);
        CHECK(l.drone == 0);
    }
}

TEST_CASE("EM limits: a run holds them off and puts the player's values back after", "[emlimits]") {
    FakeMemory m = PlayersEm();
    Limiter lim(Em40Layout());
    // Outside a run: nothing touched.
    TickReport r = lim.Tick(false, m);
    CHECK_FALSE(r.began);
    CHECK(m.words[0x100D266C] == 1);
    CHECK_FALSE(lim.Holding());
    // The run starts: dodge and gun changes off, the speeds at EM's standard.
    r = lim.Tick(true, m);
    CHECK(r.began);
    CHECK(r.taken.size() == 6);
    CHECK(lim.Holding());
    CHECK(m.words[0x100D266C] == 0);
    CHECK(m.words[0x100D2648] == 0);
    CHECK(m.words[0x100D250C] == 100);
    CHECK(m.words[0x100D2534] == 100);
    CHECK(m.words[0x100D265C] == 100);
    CHECK(m.words[0x100D2660] == 100);
    // Turned back on in EM's menu during the run: off again, the new value is the player's for after.
    m.words[0x100D250C] = 140;
    m.words[0x100D266C] = 1;
    r = lim.Tick(true, m);
    CHECK(r.changedBack == std::vector<int>{kDodge, kMoveKeyboard});
    CHECK(m.words[0x100D250C] == 100);
    CHECK(m.words[0x100D266C] == 0);
    // Its drone (F8) turned on: off, as its own toggle turns it off.
    m.bytes[0x10100998] = 1;
    r = lim.Tick(true, m);
    CHECK(r.droneOff);
    CHECK(m.bytes[0x10100998] == 0);
    CHECK(m.words[0x10101BAC] == 0);
    CHECK(m.words[0x10100CE0] == 0);
    // The run is over: the player's own values back.
    r = lim.Tick(false, m);
    CHECK(r.ended);
    CHECK(r.leftChanged.empty());
    CHECK_FALSE(lim.Holding());
    CHECK(m.words[0x100D266C] == 1);
    CHECK(m.words[0x100D2648] == 1);
    CHECK(m.words[0x100D250C] == 140);
    CHECK(m.words[0x100D2534] == 120);
    CHECK(m.words[0x100D265C] == 150);
    CHECK(m.words[0x100D2660] == 100);
    // Outside a run its drone is the player's.
    m.bytes[0x10100998] = 1;
    r = lim.Tick(false, m);
    CHECK_FALSE(r.droneOff);
    CHECK(m.bytes[0x10100998] == 1);
}

TEST_CASE("EM limits: what is not there, unreadable or not EM's is left alone", "[emlimits]") {
    FakeMemory m = PlayersEm();
    m.words[0x100D2648] = 7;      // not a switch's value
    m.unreadable = 0x100D2534;    // a read that faults
    Layout l = Em40Layout();
    l.runPad = 0;                 // not found
    Limiter lim(l);
    TickReport r = lim.Tick(true, m);
    CHECK(r.insane == std::vector<int>{kGuns});
    CHECK(r.taken == std::vector<int>{kDodge, kMoveKeyboard, kRunKeyboard});
    CHECK(m.words[0x100D2648] == 7);
    CHECK(m.words[0x100D2660] == 100);
    // Changed by something else after the run held it (not to the run's value): left as it is at the end.
    m.words[0x100D265C] = 180;
    lim.Tick(true, m);  // held again: the player's new value is 180
    m.words[0x100D265C] = 90;
    (void)lim.FileValue("KeyboardMouse", "RunSpeedPercent", "90");  // EM saved it: the player's 90 now
    m.words[0x100D265C] = 100;
    r = lim.Tick(false, m);
    CHECK(m.words[0x100D265C] == 90);
    m = PlayersEm();
    Limiter other(Em40Layout());
    other.Tick(true, m);
    m.words[0x100D266C] = 1;  // EM read its file again just before the end
    r = other.Tick(false, m);
    CHECK(r.leftChanged == std::vector<int>{kDodge});
    CHECK(m.words[0x100D266C] == 1);
}

TEST_CASE("EM limits: its settings file keeps the player's own values", "[emlimits]") {
    FakeMemory m = PlayersEm();
    Limiter lim(Em40Layout());
    // Outside a run: written as EM gives it.
    CHECK_FALSE(lim.FileValue("General", "DodgeEnabled", "0"));
    lim.Tick(true, m);
    CHECK(lim.FileValue("General", "DodgeEnabled", "0") == std::optional<std::string>("1"));
    CHECK(lim.FileValue("Weapons", "Enabled", "0") == std::optional<std::string>("1"));
    CHECK(lim.FileValue("weapons", "enabled", "0") == std::optional<std::string>("1"));
    CHECK(lim.FileValue("KeyboardMouse", "MovementPercent", "100") == std::optional<std::string>("130"));
    CHECK(lim.FileValue("Controller", "MovementPercent", "100") == std::optional<std::string>("120"));
    CHECK(lim.FileValue("KeyboardMouse", "RunSpeedPercent", "100") == std::optional<std::string>("150"));
    CHECK(lim.FileValue("Controller", "RunSpeedPercent", "100") == std::optional<std::string>("100"));
    // Other keys, and the same names elsewhere: as EM gives them.
    CHECK_FALSE(lim.FileValue("Camera", "Enabled", "0"));
    CHECK_FALSE(lim.FileValue("Controller", "Enabled", "1"));
    CHECK_FALSE(lim.FileValue("General", "Enabled", "1"));
    CHECK_FALSE(lim.FileValue("General", "DodgeCooldownSeconds", "60"));
    CHECK_FALSE(lim.FileValue("ControllerBinds1", "MovementPercent", "100"));
    // A value the player picks in EM's menu during the run: written, and theirs after the run.
    CHECK_FALSE(lim.FileValue("Controller", "MovementPercent", "90"));
    lim.Tick(false, m);
    CHECK(m.words[0x100D2534] == 90);
    // For a moment after the run a save of EM's that read the run's values is still caught; the player's own go through.
    CHECK(lim.FileValue("General", "DodgeEnabled", "0") == std::optional<std::string>("1"));
    CHECK_FALSE(lim.FileValue("General", "DodgeEnabled", "1"));
    CHECK_FALSE(lim.FileValue("Controller", "MovementPercent", "90"));
    for (int i = 0; i < Limiter::kGraceTicks; ++i) lim.Tick(false, m);
    CHECK_FALSE(lim.FileValue("General", "DodgeEnabled", "0"));  // then EM's again
}

TEST_CASE("EM limits: after the run its settings file is checked once", "[emlimits]") {
    FakeMemory m = PlayersEm();
    Layout l = Em40Layout();
    l.runPad = 0;  // not found: never held, never checked
    Limiter lim(l);
    lim.Tick(true, m);
    lim.Tick(true, m);
    TickReport r = lim.Tick(false, m);
    CHECK(r.ended);
    CHECK(r.checkFile.empty());
    int checks = 0;
    std::vector<int> checked;
    for (int i = 0; i < Limiter::kGraceTicks + 50; ++i) {
        r = lim.Tick(false, m);
        if (!r.checkFile.empty()) {
            ++checks;
            checked = r.checkFile;
            CHECK(i == Limiter::kGraceTicks - 1);
        }
    }
    CHECK(checks == 1);
    CHECK(checked == std::vector<int>{kDodge, kGuns, kMoveKeyboard, kMovePad, kRunKeyboard});
    // The file: the run's value where the player's is another -> theirs; right already, not there, or theirs is the run's -> left.
    CHECK(lim.FileFix(kDodge, 0) == std::optional<std::int32_t>(1));
    CHECK(lim.FileFix(kMoveKeyboard, 100) == std::optional<std::int32_t>(130));
    CHECK_FALSE(lim.FileFix(kMoveKeyboard, 130));
    CHECK_FALSE(lim.FileFix(kDodge, std::nullopt));
    CHECK_FALSE(lim.FileFix(kRunPad, 100));  // not found: never held
    Limiter full(Em40Layout());
    full.Tick(true, m);
    full.Tick(false, m);
    CHECK_FALSE(full.FileFix(kRunPad, 100));  // the player's controller running speed is EM's standard 100 already
    CHECK(full.FileFix(kRunKeyboard, 100) == std::optional<std::int32_t>(150));
}

TEST_CASE("EM limits: the check after a run changes only what the run changed in its settings file", "[emlimits]") {
    FakeMemory m = PlayersEm();
    Limiter lim(Em40Layout());
    TickReport r = lim.Tick(true, m);
    CHECK(r.readFile.size() == 6);  // the file read as the run takes hold
    lim.NoteFileBefore(kDodge, 0);             // EM's menu turned its dodge on without saving: the file still says off
    lim.NoteFileBefore(kGuns, 1);
    lim.NoteFileBefore(kMoveKeyboard, std::nullopt);  // not in the file yet
    lim.Tick(false, m);
    CHECK_FALSE(lim.FileFix(kDodge, 0));  // off before the run too: left
    CHECK(lim.FileFix(kGuns, 0) == std::optional<std::int32_t>(1));  // the run's value reached it: the player's back
    CHECK(lim.FileFix(kMoveKeyboard, 100) == std::optional<std::int32_t>(130));  // written in the run: the player's
    CHECK(lim.FileFix(kRunKeyboard, 100) == std::optional<std::int32_t>(150));   // not read (no file then): as before
    // A run that starts during the grace does not read the file again (it may hold the first run's value by now).
    r = lim.Tick(true, m);
    CHECK(r.began);
    CHECK(r.readFile.empty());
    CHECK(lim.FileFix(kGuns, 0) == std::optional<std::int32_t>(1));
    // After the check, the next run reads it afresh.
    lim.Tick(false, m);
    for (int i = 0; i < Limiter::kGraceTicks; ++i) lim.Tick(false, m);
    CHECK(lim.Tick(true, m).readFile.size() == 6);
    CHECK(kFileKeys[kGuns].section == "Weapons");
    CHECK(kFileKeys[kGuns].key == "Enabled");
    for (int s = 0; s < kSettings; ++s) CHECK(Limiter::SettingOf(kFileKeys[static_cast<std::size_t>(s)].section, kFileKeys[static_cast<std::size_t>(s)].key) == s);
}

TEST_CASE("EM limits: a run that starts during the grace takes the check over", "[emlimits]") {
    FakeMemory m = PlayersEm();
    Limiter lim(Em40Layout());
    lim.Tick(true, m);
    lim.Tick(false, m);
    for (int i = 0; i < 10; ++i) CHECK(lim.Tick(false, m).checkFile.empty());
    TickReport r = lim.Tick(true, m);  // the next arena (an online trip back into a run)
    CHECK(r.began);
    CHECK(m.words[0x100D266C] == 0);
    for (int i = 0; i < Limiter::kGraceTicks + 5; ++i) CHECK(lim.Tick(true, m).checkFile.empty());
    lim.Tick(false, m);
    int checks = 0;
    for (int i = 0; i < Limiter::kGraceTicks; ++i) checks += lim.Tick(false, m).checkFile.empty() ? 0 : 1;
    CHECK(checks == 1);
    CHECK(m.words[0x100D266C] == 1);
}

TEST_CASE("EM limits: its version, and what could not be found", "[emlimits]") {
    CHECK(KnownVersion(0x6B06F98C, 0xABB000) == "4.0");
    CHECK(KnownVersion(0x6AE78921, 0xAC9000) == "3.5");
    CHECK(KnownVersion(0x6B06F98C, 0xAC9000).empty());
    CHECK(VersionId(0x6B06F98C, 0xABB000) == "4.0");
    CHECK(VersionId(0x6C000001, 0xAD0000) == "new 6C000001 AD0000");
    CHECK(NotFound(Limiter(Em40Layout()), true).empty());
    Layout l = Em40Layout();
    l.drone = 0;
    CHECK(NotFound(Limiter(l), false).empty());  // 3.5 has no drone
    CHECK(NotFound(Limiter(l), true) == "its drone");
    l.dodge = 0;
    l.runKeyboard = 0;
    CHECK(NotFound(Limiter(l), true) == "its dodge, its speed and its drone");
    CHECK(NotFound(Limiter(Layout{}), true) == "its dodge, its gun changes, its speed and its drone");
}

TEST_CASE("EM limits: MOD SETTINGS says it is limited in runs", "[emlimits][modfiles]") {
    using namespace rmre5::pluginmods;
    Facts f;
    f.running = true;
    f.foundAtStart = true;
    f.arc = EmArc::Ready;
    CHECK(Judge(f).value == "RUNNING");  // its code not read yet
    f.limitsRead = true;
    Status s = Judge(f);
    CHECK(s.value == "LIMITED IN RUNS");
    CHECK_FALSE(s.problem);
    CHECK(s.help.find("dodge") != std::string::npos);
    // UNRANKED (2026-12-24): limited in ranked runs, and the line says where it is all kept.
    CHECK(s.help.find("ranked runs") != std::string::npos);
    CHECK(s.help.find("UNRANKED") != std::string::npos);
    f.newVersion = true;
    s = Judge(f);
    CHECK(s.value == "NEW VERSION");
    CHECK_FALSE(s.problem);
    CHECK(s.help.find("not checked") != std::string::npos);
    f.notLimited = "its dodge";
    s = Judge(f);
    CHECK(s.value == "NEW VERSION");
    CHECK(s.problem);
    CHECK(s.help.find("its dodge") != std::string::npos);
    // A checked version where something was not found says so too (not LIMITED IN RUNS).
    f.newVersion = false;
    f.notLimited = "its dodge, its gun changes, its speed and its drone";
    s = Judge(f);
    CHECK(s.value == "NOT ALL LIMITED");
    CHECK(s.problem);
    CHECK(s.help.find("could not be turned") != std::string::npos);
    std::size_t lineStart = 0;
    while (lineStart <= s.help.size()) {
        const std::size_t end = s.help.find('\n', lineStart);
        const std::size_t len = (end == std::string::npos ? s.help.size() : end) - lineStart;
        CHECK(len <= 46);
        if (end == std::string::npos) break;
        lineStart = end + 1;
    }
    // 3.5 has no drone: its help does not name one.
    f.notLimited.clear();
    f.limitsDrone = false;
    s = Judge(f);
    CHECK(s.value == "LIMITED IN RUNS");
    CHECK(s.help.find("drone") == std::string::npos);
    f.limitsDrone = true;
    CHECK(Judge(f).help.find("drone") != std::string::npos);
    // Its moves missing still comes first: the one thing to do.
    f.arc = EmArc::Missing;
    CHECK(Judge(f).value == "MOVES MISSING");
}

TEST_CASE("EM limits: MOD SETTINGS' help is broken into lines at spaces", "[emlimits][modfiles]") {
    using rmre5::pluginmods::WrapHelp;
    CHECK(WrapHelp("one two three", 7) == "one two\nthree");
    CHECK(WrapHelp("one two three", 40) == "one two three");
    CHECK(WrapHelp("  spaced   out  ", 40) == "spaced out");
    CHECK(WrapHelp("averyveryverylongword short", 5) == "averyveryverylongword\nshort");
    CHECK(WrapHelp("", 10).empty());
}

// The real DLLs (RM_EM_DLLS: paths separated by ';'), mapped as Windows maps them: 4.0 and 3.5 give the switches read statically.
TEST_CASE("EM limits: the switches in EM's own DLLs", "[.][emlimits_real]") {
#pragma warning(suppress : 4996)
    const char* list = std::getenv("RM_EM_DLLS");
    if (list == nullptr) SKIP("RM_EM_DLLS is not set");
    std::string paths(list);
    std::size_t start = 0;
    int checked = 0;
    while (start <= paths.size()) {
        const std::size_t end = paths.find(';', start);
        const std::string path = paths.substr(start, end == std::string::npos ? std::string::npos : end - start);
        start = end == std::string::npos ? paths.size() + 1 : end + 1;
        if (path.empty()) continue;
        std::ifstream in(path, std::ios::binary);
        REQUIRE(in);
        const std::vector<std::uint8_t> file((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        REQUIRE(file.size() > 0x400);
        std::uint32_t lfanew = 0;
        std::memcpy(&lfanew, file.data() + 0x3C, 4);
        const std::uint8_t* nt = file.data() + lfanew;
        std::uint32_t linkTime = 0, imageSize = 0, base = 0;
        std::uint16_t sections = 0, optSize = 0;
        std::memcpy(&sections, nt + 6, 2);
        std::memcpy(&linkTime, nt + 8, 4);
        std::memcpy(&optSize, nt + 20, 2);
        std::memcpy(&base, nt + 24 + 28, 4);
        std::memcpy(&imageSize, nt + 24 + 56, 4);
        std::vector<std::uint8_t> image(imageSize, 0);
        struct Sec {
            std::uint32_t va, size, raw, rawSize, flags;
        };
        std::vector<Sec> secs;
        for (int i = 0; i < sections; ++i) {
            const std::uint8_t* h = nt + 24 + optSize + i * 40;
            Sec s{};
            std::memcpy(&s.size, h + 8, 4);
            std::memcpy(&s.va, h + 12, 4);
            std::memcpy(&s.rawSize, h + 16, 4);
            std::memcpy(&s.raw, h + 20, 4);
            std::memcpy(&s.flags, h + 36, 4);
            const std::uint32_t n = std::min(s.rawSize, s.size);
            if (s.raw + n <= file.size() && s.va + n <= image.size()) std::memcpy(image.data() + s.va, file.data() + s.raw, n);
            secs.push_back(s);
        }
        const auto isData = [&](std::uint32_t a) {
            for (const Sec& s : secs) {
                const std::uint32_t lo = base + s.va, hi = lo + std::max(s.size, s.rawSize);
                if ((s.flags & 0x80000000u) && !(s.flags & 0x20000000u) && a >= lo && a + 4 <= hi) return true;
            }
            return false;
        };
        Layout l;
        for (const Sec& s : secs) {
            if (!(s.flags & 0x20000000u)) continue;
            const Layout f = FindLayout(image.data() + s.va, s.size, isData);
            if (f.guns) l = f;
        }
        const std::string_view version = KnownVersion(linkTime, imageSize);
        INFO(path << " version " << version);
        if (version == "4.0") {
            CHECK(l.guns == 0x100D2648);
            CHECK(l.dodge == 0x100D266C);
            CHECK(l.moveKeyboard == 0x100D250C);
            CHECK(l.movePad == 0x100D2534);
            CHECK(l.runKeyboard == 0x100D265C);
            CHECK(l.runPad == 0x100D2660);
            CHECK(l.drone == 0x10100998);
            ++checked;
        } else if (version == "3.5") {
            CHECK(l.guns == 0x100D162C);
            CHECK(l.dodge == 0x100D15EC);
            CHECK(l.moveKeyboard == 0x100D1514);
            CHECK(l.movePad == 0x100D153C);
            CHECK(l.runKeyboard == 0x100D15FC);
            CHECK(l.runPad == 0x100D1604);
            CHECK(l.drone == 0);
            ++checked;
        } else {
            CHECK(l.guns != 0);  // a version not read statically: at least its gun switch
        }
    }
    CHECK(checked > 0);
}
