// QOL Fixes held off in Rogue runs (adapters/re5/src/qol_limits.h; the "Enhanced Movement in runs" workshop's QOL answer, "Off in
// runs", 2026-12-23/24): where a game switch of QOL's is on, a run puts the game's own bytes back and QOL's after the run; a site
// that is neither QOL's nor the game's leaves its switch alone.
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "../adapters/re5/src/qol_limits.h"

using namespace rmre5::qollimits;

namespace {

constexpr std::uint32_t kQolBase = 0x10000000;  // where the emulator had it (its preferred base)
constexpr std::uint32_t kQolSize = 0x28000;
constexpr std::uint32_t kLobbyPointerAt = 0x00A4B314;  // QOL puts its lobby layout's name here whatever its switches
constexpr std::uint32_t kUnitedTitleScreen = 0x24742;  // its UnitedTitleScreen byte (QOL.dll + this)
constexpr std::uint32_t kArchives = 0x007D4EB5;        // the Mercenaries archives' pushes (four players and UnitedTitleScreen)

struct FakeMemory final : Memory {
    std::map<std::uint32_t, std::uint8_t> bytes;
    std::set<std::uint32_t> refuse;  // a write starting here fails
    int writes = 0;
    bool Read(std::uint32_t at, std::uint8_t* out, std::size_t n) override {
        for (std::size_t i = 0; i < n; ++i) {
            const auto it = bytes.find(at + static_cast<std::uint32_t>(i));
            out[i] = it == bytes.end() ? 0xCC : it->second;
        }
        return true;
    }
    bool Write(std::uint32_t at, const std::uint8_t* b, std::size_t n) override {
        if (refuse.count(at) != 0) return false;
        ++writes;
        for (std::size_t i = 0; i < n; ++i) bytes[at + static_cast<std::uint32_t>(i)] = b[i];
        return true;
    }
    void Put(std::uint32_t at, const std::vector<std::uint8_t>& b) {
        for (std::size_t i = 0; i < b.size(); ++i) bytes[at + static_cast<std::uint32_t>(i)] = b[i];
    }
    void Put32(std::uint32_t at, std::uint32_t v) { Put(at, {std::uint8_t(v), std::uint8_t(v >> 8), std::uint8_t(v >> 16), std::uint8_t(v >> 24)}); }
    std::vector<std::uint8_t> Get(std::uint32_t at, std::size_t n) {
        std::vector<std::uint8_t> out(n);
        Read(at, out.data(), n);
        return out;
    }
};

// A pattern's bytes with QOL.dll at `base` (its jumps and pointers to base + rva, "@" from memory).
std::vector<std::uint8_t> Expand(std::string_view pattern, std::uint32_t at, std::uint32_t base, FakeMemory& mem) {
    std::vector<std::uint8_t> out;
    for (const Token& t : Parse(pattern)) {
        std::uint32_t v = t.value;
        if (t.kind == 'b') {
            out.push_back(static_cast<std::uint8_t>(v));
            continue;
        }
        if (t.kind == 'J') v = base + t.value - (at + static_cast<std::uint32_t>(out.size()) + 4u);
        if (t.kind == 'P') v = base + t.value;
        if (t.kind == '@') v = Dword(mem.Get(t.value, 4).data());
        for (int k = 0; k < 4; ++k) out.push_back(static_cast<std::uint8_t>(v >> (8 * k)));
    }
    return out;
}

bool Owns(int sw, std::uint32_t at) {
    const SwitchInfo& info = kSwitchInfo[static_cast<std::size_t>(sw)];
    for (const std::uint32_t a : info.own) {
        if (a == at) return true;
    }
    for (const std::uint32_t a : info.shared) {
        if (a == at) return true;
    }
    return false;
}

// The game as QOL leaves it at its start, loaded at `base`, with `on` switched on in QOL.ini (ProDyingBarOverride's second
// choice with `proChoice2`).
FakeMemory Game(std::uint32_t base, std::set<int> on, bool proChoice2 = false, bool unitedTitle = false) {
    FakeMemory mem;
    mem.Put32(kLobbyPointerAt, base + 0xE300);
    mem.Put(base + kUnitedTitleScreen, {static_cast<std::uint8_t>(unitedTitle ? 1 : 0)});
    for (const Site& s : kSites) {
        bool isOn = false;
        for (const int sw : on) isOn = isOn || Owns(sw, s.at);
        std::string_view pattern = s.off.empty() ? s.game : s.off;
        if (unitedTitle && !s.alt.empty()) pattern = s.alt;
        if (isOn) pattern = proChoice2 && !s.qol2.empty() ? s.qol2 : s.qol;
        mem.Put(s.at, Expand(pattern, s.at, base, mem));
    }
    mem.writes = 0;
    return mem;
}

Module Qol(std::uint32_t base = kQolBase, bool known = true) { return Module{base, kQolSize, known}; }

std::vector<std::uint8_t> GameBytes(const Site& s, std::uint32_t base, FakeMemory& mem) {
    return Expand(s.off.empty() ? s.game : s.off, s.at, base, mem);
}

}  // namespace

TEST_CASE("QOL limits: the table: every site's patterns are as long as the game's bytes, each site a switch's", "[qollimits]") {
    std::set<std::uint32_t> seen;
    for (const Site& s : kSites) {
        INFO(std::hex << s.at);
        CHECK(seen.insert(s.at).second);
        CHECK(Length(s.game) > 0);
        CHECK(Length(s.qol) == Length(s.game));
        if (!s.qol2.empty()) CHECK(Length(s.qol2) == Length(s.game));
        if (!s.off.empty()) CHECK(Length(s.off) == Length(s.game));
        if (!s.alt.empty()) CHECK(Length(s.alt) == Length(s.game));
        CHECK(s.alt.empty() == (s.altWhen == 0));
        int owners = 0;
        for (int sw = 0; sw < kSwitches; ++sw) owners += Owns(sw, s.at) ? 1 : 0;
        CHECK(owners >= 1);
    }
    CHECK(kSiteCount == 35);
    for (int sw = 0; sw < kSwitches; ++sw) {
        for (const std::uint32_t at : kSwitchInfo[static_cast<std::size_t>(sw)].own) {
            if (at != 0) CHECK(SiteIndex(at) >= 0);
        }
        for (const std::uint32_t at : kSwitchInfo[static_cast<std::size_t>(sw)].shared) {
            if (at != 0) CHECK(SiteIndex(at) >= 0);
        }
    }
    // The two score branches both RE4 scoring and four-player Mercenaries write are the only shared ones.
    CHECK(Owns(kRe4Scoring, 0x0071C9E9));
    CHECK(Owns(kFourPlayer, 0x0071C9E9));
    CHECK(Owns(kRe4Scoring, 0x007B7509));
    CHECK(Owns(kFourPlayer, 0x007B7509));
    CHECK(Words({kRe4Scoring, kFourPlayer}) == "RE4 scoring and four-player Mercenaries");
    CHECK(Words({kSkipDying, kProDying, kAiCommands}) == "skipping the dying state, the Professional dying time change and the extra partner orders");
    CHECK(KnownVersion(0x6AE65552u, 0x28000u) == "26/10/31");
    CHECK(VersionId(0x6AE65552u, 0x29000u) == "new 6AE65552 29000");
}

TEST_CASE("QOL limits: with no switch of QOL's on, a run holds nothing and writes nothing", "[qollimits]") {
    FakeMemory mem = Game(kQolBase, {});
    for (int sw = 0; sw < kSwitches; ++sw) CHECK(Survey(sw, mem, Qol()).state == State::Off);
    Limiter l;
    const TickReport began = l.Tick(true, mem, Qol());
    CHECK(began.began);
    CHECK(began.taken.empty());
    CHECK(began.failed.empty());
    CHECK(l.Tick(true, mem, Qol()).taken.empty());
    const TickReport ended = l.Tick(false, mem, Qol());
    CHECK(ended.ended);
    CHECK(mem.writes == 0);
}

TEST_CASE("QOL limits: each game switch on alone: the run puts the game's own code back, the end QOL's", "[qollimits]") {
    for (int sw = 0; sw < kSwitches; ++sw) {
        for (const bool choice2 : {false, true}) {
            if (choice2 && sw != kProDying) continue;
            INFO("switch " << kSwitchInfo[static_cast<std::size_t>(sw)].key << (choice2 ? " (its second choice)" : ""));
            FakeMemory mem = Game(kQolBase, {sw}, choice2);
            const auto before = mem.bytes;
            for (int other = 0; other < kSwitches; ++other) CHECK(Survey(other, mem, Qol()).state == (other == sw ? State::On : State::Off));
            Limiter l;
            const TickReport began = l.Tick(true, mem, Qol());
            REQUIRE(began.taken == std::vector<int>{sw});
            CHECK(began.failed.empty());
            for (const Site& s : kSites) {
                INFO(std::hex << s.at);
                const bool mine = Owns(sw, s.at);
                CHECK(l.Held(static_cast<std::size_t>(SiteIndex(s.at))) == mine);
                if (mine) {
                    CHECK(mem.Get(s.at, Length(s.game)) == GameBytes(s, kQolBase, mem));
                } else {
                    CHECK(mem.Get(s.at, Length(s.game)) == Expand(s.off.empty() ? s.game : s.off, s.at, kQolBase, mem));
                }
            }
            CHECK(Survey(sw, mem, Qol()).state == State::Off);  // as QOL with the switch off
            const TickReport mid = l.Tick(true, mem, Qol());
            CHECK_FALSE(mid.began);
            const TickReport ended = l.Tick(false, mem, Qol());
            CHECK(ended.ended);
            CHECK(ended.leftChanged.empty());
            CHECK(mem.bytes == before);  // exactly as QOL had it
        }
    }
}

TEST_CASE("QOL limits: four-player Mercenaries' lobby goes to QOL's own layout for two, not the game's", "[qollimits]") {
    FakeMemory mem = Game(kQolBase, {kFourPlayer});
    const Site& lobby = kSites[static_cast<std::size_t>(SiteIndex(0x00A4B717))];
    CHECK(mem.Get(lobby.at, 1)[0] == 0xE9);
    Limiter l;
    REQUIRE(l.Tick(true, mem, Qol()).taken == std::vector<int>{kFourPlayer});
    const std::vector<std::uint8_t> now = mem.Get(lobby.at, 5);
    CHECK(now[0] == 0x68);
    CHECK(Dword(now.data() + 1) == kQolBase + 0xE300);  // QOL's versus_03_QOL, as with the switch off
}

TEST_CASE("QOL limits: QOL.dll loaded at another base: its jumps and pointers are still its own", "[qollimits]") {
    const std::uint32_t base = 0x6F340000;
    for (const bool known : {true, false}) {
        INFO("known " << known);
        FakeMemory mem = Game(base, {kSkipDying, kRe4Scoring, kFourPlayer});
        const auto before = mem.bytes;
        Limiter l;
        const TickReport began = l.Tick(true, mem, Qol(base, known));
        CHECK(began.taken == std::vector<int>{kSkipDying, kRe4Scoring, kFourPlayer});
        CHECK(mem.Get(0x00B79DAE, 6) == std::vector<std::uint8_t>{0x8B, 0x0D, 0xDC, 0x27, 0x1B, 0x01});
        CHECK(mem.Get(0x0071CDE1, 4) == std::vector<std::uint8_t>{0xC0, 0xBB, 0x0C, 0x01});
        l.Tick(false, mem, Qol(base, known));
        CHECK(mem.bytes == before);
        // Read as if QOL were at its preferred base: its jumps go nowhere of it.
        FakeMemory other = Game(base, {kSkipDying});
        CHECK(Survey(kSkipDying, other, Qol(kQolBase, known)).state == State::Unknown);
    }
}

TEST_CASE("QOL limits: another QOL version: a jump into QOL.dll elsewhere counts as its own, in the checked one it does not", "[qollimits]") {
    FakeMemory mem = Game(kQolBase, {});
    // SkipDyingState's jump to a place of QOL.dll other than this version's.
    const std::uint32_t at = 0x00B79DAE, to = kQolBase + 0x11000;
    mem.Put(at, {0xE9});
    mem.Put32(at + 1, to - (at + 5));
    mem.Put(at + 5, {0x90});
    CHECK(Survey(kSkipDying, mem, Qol(kQolBase, true)).state == State::Unknown);
    CHECK(Survey(kSkipDying, mem, Qol(kQolBase, false)).state == State::On);
    Limiter l;
    CHECK(l.Tick(true, mem, Qol(kQolBase, false)).taken == std::vector<int>{kSkipDying});
    CHECK(mem.Get(at, 6) == std::vector<std::uint8_t>{0x8B, 0x0D, 0xDC, 0x27, 0x1B, 0x01});
    l.Tick(false, mem, Qol(kQolBase, false));
    CHECK(mem.Get(at, 1)[0] == 0xE9);
    CHECK(Dword(mem.Get(at + 1, 4).data()) == to - (at + 5));
}

TEST_CASE("QOL limits: another mod's jump where a switch writes: that switch is left alone and named", "[qollimits]") {
    FakeMemory mem = Game(kQolBase, {kSkipDying, kAiCommands});
    const std::uint32_t at = 0x00B79DAE;
    mem.Put(at, {0xE9});
    mem.Put32(at + 1, 0x30000000u - (at + 5));  // into some other DLL
    const auto before = mem.bytes;
    const SwitchState st = Survey(kSkipDying, mem, Qol());
    CHECK(st.state == State::Unknown);
    CHECK(st.odd == at);
    Limiter l;
    const TickReport began = l.Tick(true, mem, Qol());
    CHECK(began.taken == std::vector<int>{kAiCommands});
    CHECK(began.states[kSkipDying].state == State::Unknown);
    for (std::uint32_t k = 0; k < 6; ++k) CHECK(mem.bytes[at + k] == before.at(at + k));  // untouched
    l.Tick(false, mem, Qol());
    CHECK(mem.bytes == before);
}

TEST_CASE("QOL limits: a switch half on (one site the game's own) is not QOL's doing: left alone", "[qollimits]") {
    FakeMemory mem = Game(kQolBase, {kFourPlayer});
    const Site& s = kSites[static_cast<std::size_t>(SiteIndex(0x00A167C6))];
    mem.Put(s.at, Expand(s.game, s.at, kQolBase, mem));
    const SwitchState st = Survey(kFourPlayer, mem, Qol());
    CHECK(st.state == State::Unknown);
    CHECK(st.odd == s.at);
    Limiter l;
    CHECK(l.Tick(true, mem, Qol()).taken.empty());
    CHECK(mem.writes == 0);
}

TEST_CASE("QOL limits: RE4 scoring and four-player Mercenaries share two branches: held once, put back once", "[qollimits]") {
    SECTION("four-player on, RE4 scoring off: the shared branches go with four-player") {
        FakeMemory mem = Game(kQolBase, {kFourPlayer});
        CHECK(Survey(kRe4Scoring, mem, Qol()).state == State::Off);
        const auto before = mem.bytes;
        Limiter l;
        CHECK(l.Tick(true, mem, Qol()).taken == std::vector<int>{kFourPlayer});
        CHECK(mem.Get(0x0071C9E9, 1)[0] == 0x74);
        CHECK(mem.Get(0x007B7509, 1)[0] == 0x74);
        l.Tick(false, mem, Qol());
        CHECK(mem.bytes == before);
    }
    SECTION("both on") {
        FakeMemory mem = Game(kQolBase, {kRe4Scoring, kFourPlayer});
        const auto before = mem.bytes;
        Limiter l;
        CHECK(l.Tick(true, mem, Qol()).taken == std::vector<int>{kRe4Scoring, kFourPlayer});
        CHECK(mem.Get(0x0071C9E9, 1)[0] == 0x74);
        const TickReport ended = l.Tick(false, mem, Qol());
        CHECK(ended.leftChanged.empty());
        CHECK(mem.bytes == before);
    }
    SECTION("RE4 scoring on: its shared branches QOL's too, or it is not as QOL leaves it") {
        FakeMemory mem = Game(kQolBase, {kRe4Scoring});
        CHECK(Survey(kRe4Scoring, mem, Qol()).state == State::On);
        mem.Put(0x007B7509, {0x74});
        CHECK(Survey(kRe4Scoring, mem, Qol()).state == State::Unknown);
    }
}

TEST_CASE("QOL limits: a site changed during the run by something else is left as it is at the end", "[qollimits]") {
    FakeMemory mem = Game(kQolBase, {kAiCommands});
    Limiter l;
    REQUIRE(l.Tick(true, mem, Qol()).taken == std::vector<int>{kAiCommands});
    mem.Put(0x00C690F3, {0x90});
    const TickReport ended = l.Tick(false, mem, Qol());
    CHECK(ended.leftChanged == std::vector<std::uint32_t>{0x00C690F3});
    CHECK(mem.Get(0x00C690F3, 1)[0] == 0x90);
    CHECK(mem.Get(0x009F0995, 1)[0] == 0xEB);  // the others back as QOL had them
    CHECK(mem.Get(0x00C6928E, 1)[0] == 0xEB);
}

TEST_CASE("QOL limits: a write that fails puts the switch's other sites back as QOL had them", "[qollimits]") {
    FakeMemory mem = Game(kQolBase, {kAiCommands, kSkipDying});
    const auto before = mem.bytes;
    mem.refuse.insert(0x00C6928E);  // the last of its three
    Limiter l;
    const TickReport began = l.Tick(true, mem, Qol());
    CHECK(began.taken == std::vector<int>{kSkipDying});
    CHECK(began.failed == std::vector<int>{kAiCommands});
    CHECK(mem.Get(0x009F0995, 1)[0] == 0xEB);
    CHECK(mem.Get(0x00C690F3, 1)[0] == 0xEB);
    CHECK_FALSE(l.Held(static_cast<std::size_t>(SiteIndex(0x009F0995))));
    l.Tick(false, mem, Qol());
    CHECK(mem.bytes == before);
}

TEST_CASE("QOL limits: the next run holds them again", "[qollimits]") {
    FakeMemory mem = Game(kQolBase, {kSkipDying, kInventoryReloads});
    const auto before = mem.bytes;
    Limiter l;
    for (int run = 0; run < 3; ++run) {
        CHECK(l.Tick(true, mem, Qol()).taken == std::vector<int>{kSkipDying, kInventoryReloads});
        CHECK(mem.Get(0x00C4D8AC, 1)[0] == 0x7E);
        CHECK(l.Holding());
        l.Tick(false, mem, Qol());
        CHECK_FALSE(l.Holding());
        CHECK(mem.bytes == before);
    }
}

TEST_CASE("QOL limits: UnitedTitleScreen's jump on the archives' push is QOL with four players off", "[qollimits]") {
    const Site& s = kSites[static_cast<std::size_t>(SiteIndex(kArchives))];
    SECTION("four players off: off, nothing held, no alarm") {
        FakeMemory mem = Game(kQolBase, {}, false, true);
        CHECK(Survey(kFourPlayer, mem, Qol()).state == State::Off);
        CHECK(Survey(kFourPlayer, mem, Qol(kQolBase, false)).state == State::Off);
        Limiter l;
        const TickReport r = l.Tick(true, mem, Qol());
        CHECK(r.taken.empty());
        CHECK(mem.writes == 0);
    }
    SECTION("four players on: the run puts UnitedTitleScreen's jump there, the end four players' again") {
        FakeMemory mem = Game(kQolBase, {kFourPlayer}, false, true);
        const auto before = mem.bytes;
        Limiter l;
        CHECK(l.Tick(true, mem, Qol()).taken == std::vector<int>{kFourPlayer});
        CHECK(mem.Get(kArchives, 12) == Expand(s.alt, kArchives, kQolBase, mem));
        l.Tick(false, mem, Qol());
        CHECK(mem.bytes == before);
    }
    SECTION("four players on, UnitedTitleScreen off: the game's pushes") {
        FakeMemory mem = Game(kQolBase, {kFourPlayer});
        Limiter l;
        l.Tick(true, mem, Qol());
        CHECK(mem.Get(kArchives, 12) == Expand(s.game, kArchives, kQolBase, mem));
    }
    SECTION("another version: its switch's place not known, the game's pushes") {
        FakeMemory mem = Game(kQolBase, {kFourPlayer}, false, true);
        Limiter l;
        CHECK(l.Tick(true, mem, Qol(kQolBase, false)).taken == std::vector<int>{kFourPlayer});
        CHECK(mem.Get(kArchives, 12) == Expand(s.game, kArchives, kQolBase, mem));
    }
}

TEST_CASE("QOL limits: four players' write failing after RE4 scoring took the shared branches: those back as QOL has them", "[qollimits]") {
    FakeMemory mem = Game(kQolBase, {kRe4Scoring, kFourPlayer});
    const auto before = mem.bytes;
    mem.refuse.insert(0x011329FE);  // four players' last place
    Limiter l;
    const TickReport began = l.Tick(true, mem, Qol());
    CHECK(began.taken == std::vector<int>{kRe4Scoring});
    CHECK(began.failed == std::vector<int>{kFourPlayer});
    CHECK(mem.Get(0x0071C9E9, 1)[0] == 0xEB);  // four players on: QOL's jumps
    CHECK(mem.Get(0x007B7509, 1)[0] == 0xEB);
    CHECK(mem.Get(0x010CBC40, 1)[0] == 0x14);  // RE4 scoring's own: the game's
    CHECK(mem.Get(0x00BF7C43, 1)[0] == 0xBA);  // four players' setup left as QOL had it
    l.Tick(false, mem, Qol());
    CHECK(mem.bytes == before);
}

TEST_CASE("QOL limits: the hold starts and ends only while no stage is up", "[qollimits]") {
    CHECK(HoldNow(false, true, false));         // a run picked in the menus: held at once
    CHECK_FALSE(HoldNow(false, true, true));    // wanted with a stage up (a guest's arena, a test start): waits
    CHECK(HoldNow(true, false, true));          // the run over, its arena still up: still held
    CHECK_FALSE(HoldNow(true, false, false));   // back in the menus: let go
    CHECK(HoldNow(true, true, true));
    CHECK_FALSE(HoldNow(false, false, true));
}

TEST_CASE("QOL limits: the run's held switches, for MOD SETTINGS during the run", "[qollimits]") {
    FakeMemory mem = Game(kQolBase, {kSkipDying, kFourPlayer});
    Limiter l;
    CHECK(l.Taken().empty());
    l.Tick(true, mem, Qol());
    CHECK(l.Taken() == std::vector<int>{kSkipDying, kFourPlayer});
    l.Tick(true, mem, Qol());  // the run goes on: the same
    CHECK(l.Taken() == std::vector<int>{kSkipDying, kFourPlayer});
    l.Tick(false, mem, Qol());
    CHECK(l.Taken().empty());
}

TEST_CASE("QOL limits: MOD SETTINGS' QOL FIXES line", "[qollimits]") {
    Status s;
    s.loaded = true;
    s.read = true;
    s.known = true;
    s.version = "26/10/31";
    SECTION("the checked version, two switches on: LIMITED IN RUNS, naming them") {
        s.on = {kSkipDying, kFourPlayer};
        const Line l = Judge(s);
        CHECK(l.value == "LIMITED IN RUNS");
        CHECK_FALSE(l.problem);
        std::string flat = l.help;
        for (char& c : flat) c = c == '\n' ? ' ' : c;
        CHECK(flat == "In ranked runs these are off: skipping the dying state and four-player Mercenaries. Its fixes stay. "
                      "UNRANKED runs (RUN LENGTH) keep all of it.");
        std::size_t start = 0;
        while (start <= l.help.size()) {  // each line fits the help box
            const std::size_t end = std::min(l.help.find('\n', start), l.help.size());
            CHECK(end - start <= 46);
            start = end + 1;
        }
    }
    SECTION("none on: still LIMITED IN RUNS, saying so") {
        const Line l = Judge(s);
        CHECK(l.value == "LIMITED IN RUNS");
        CHECK_FALSE(l.problem);
        CHECK(l.help.find("None of its game switches") != std::string::npos);
    }
    SECTION("another version: NEW VERSION, no problem while everything was found") {
        s.known = false;
        s.on = {kRe4Scoring};
        const Line l = Judge(s);
        CHECK(l.value == "NEW VERSION");
        CHECK_FALSE(l.problem);
        CHECK(l.help.rfind("A version Rogue was not checked with.", 0) == 0);
    }
    SECTION("a switch left alone: NOT ALL LIMITED (NEW VERSION for another), a problem naming it") {
        s.on = {kSkipDying};
        s.unknown = {kFourPlayer};
        Line l = Judge(s);
        CHECK(l.value == "NOT ALL LIMITED");
        CHECK(l.problem);
        std::string flat = l.help;
        for (char& c : flat) c = c == '\n' ? ' ' : c;
        CHECK(flat.find("four-player Mercenaries could not be turned off") != std::string::npos);
        s.known = false;
        l = Judge(s);
        CHECK(l.value == "NEW VERSION");
        CHECK(l.problem);
    }
    SECTION("its headers unreadable: NOT LIMITED") {
        s.read = false;
        s.known = false;
        const Line l = Judge(s);
        CHECK(l.value == "NOT LIMITED");
        CHECK(l.problem);
    }
}

// The game's own bytes in the table against the game's dump (RM_GAME_DUMP: build\dump\re5dx9_mem.exe, the unpacked image
// from 0x00400000), as scripts/qol_switch_sites.py read them.
TEST_CASE("QOL limits: the game's own bytes are the game's", "[.][qollimits_real]") {
#pragma warning(suppress : 4996)
    const char* path = std::getenv("RM_GAME_DUMP");
    if (path == nullptr) SKIP("RM_GAME_DUMP is not set");
    std::ifstream f(path, std::ios::binary);
    REQUIRE(f.good());
    const std::vector<std::uint8_t> dump((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    FakeMemory none;
    for (const Site& s : kSites) {
        INFO(std::hex << s.at);
        const std::vector<std::uint8_t> game = Expand(s.game, s.at, kQolBase, none);
        const std::size_t off = s.at - 0x00400000u;
        REQUIRE(off + game.size() <= dump.size());
        CHECK(std::vector<std::uint8_t>(dump.begin() + static_cast<std::ptrdiff_t>(off),
                                        dump.begin() + static_cast<std::ptrdiff_t>(off + game.size())) == game);
    }
}
