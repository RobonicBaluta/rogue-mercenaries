// Enhanced Movement beside Project Bingo (adapters/re5/src/em_bingo_chain.h; the user, 2026-12-19: "Enhanced movement
// doesn't work with bingo project, something we can do?"). Both mods turn the same three game calls to their own function
// and each writes only over the game's own call; here a pretend game and two pretend mods that check and write as they do.
#include <catch_amalgamated.hpp>

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "../adapters/re5/src/bingo_versions.h"
#include "../adapters/re5/src/em_bingo_chain.h"

using namespace rmre5::embingo;

namespace {

constexpr Range kBingo{0x68000000, 0x68169000};
constexpr Range kEm{0x10000000, 0x10130000};
constexpr std::uintptr_t kBingoMessage = 0x6800BC10;  // _gigante_prompt_message
constexpr std::uintptr_t kBingoCamera = 0x68024230;   // @update_mount_view@12
constexpr std::uintptr_t kEmMessage = 0x10060E60;
constexpr std::uintptr_t kEmCamera = 0x1007CF20;
constexpr std::uintptr_t kMessage = 0x007D6C80, kCamera = 0x00837D30;

std::uintptr_t BingoFn(std::size_t i) { return kSites[i].callee == kMessage ? kBingoMessage : kBingoCamera; }
std::uintptr_t EmFn(std::size_t i) { return kSites[i].callee == kMessage ? kEmMessage : kEmCamera; }

// The three calls as the game has them, the reaches of Bingo's functions, and what the watch wrote.
struct Game {
    std::uint8_t op[kSiteCount];
    std::uint32_t rel[kSiteCount];
    std::map<std::uintptr_t, std::uintptr_t> reach;  // the game's function -> where Bingo's reach of it goes
    std::vector<std::string> notes;
    int siteWrites = 0;

    Game() {
        for (std::size_t i = 0; i < kSiteCount; ++i) {
            op[i] = kCallOpcode;
            rel[i] = RelTo(kSites[i].at, kSites[i].callee);
        }
        reach[kMessage] = kMessage;
        reach[kCamera] = kCamera;
    }
    std::uintptr_t Holds(std::size_t i) const { return TargetOf(kSites[i].at, rel[i]); }
    // A mod's patch: only over the game's own call (both mods check the five bytes first).
    bool Patch(std::size_t i, std::uintptr_t fn) {
        if (op[i] != kCallOpcode || Holds(i) != kSites[i].callee) return false;
        rel[i] = RelTo(kSites[i].at, fn);
        return true;
    }
    int PatchAll(std::uintptr_t (*fn)(std::size_t)) {
        int n = 0;
        for (std::size_t i = 0; i < kSiteCount; ++i) n += Patch(i, fn(i)) ? 1 : 0;
        return n;
    }
    bool reachesFail = false;  // the reaches' page could not be written (all or none, as em_bingo_chain.cpp writes them)

    void Look(Arbiter& a, EmWord em, std::uint32_t ms) {
        Seen now[kSiteCount];
        for (std::size_t i = 0; i < kSiteCount; ++i) now[i] = Classify(kSites[i], op[i], rel[i], kBingo, kEm);
        const Plan p = a.Step(now, em, ms, [this](std::uintptr_t callee, std::uintptr_t to) {
            if (reachesFail) return false;
            reach[callee] = to;
            return true;
        });
        for (const SiteWrite& w : p.sites) {
            if (rel[w.site] != w.from) continue;  // the compare-and-swap
            rel[w.site] = w.to;
            ++siteWrites;
        }
        notes.insert(notes.end(), p.notes.begin(), p.notes.end());
    }
    // What the game's call at `i` runs, in order, down to the game's own function.
    std::vector<std::uintptr_t> Path(std::size_t i) const {
        std::vector<std::uintptr_t> out{Holds(i)};
        if (kBingo.Has(out.back())) out.push_back(reach.at(kSites[i].callee));
        if (kEm.Has(out.back())) out.push_back(kSites[i].callee);
        return out;
    }
    bool Noted(const std::string& text) const {
        for (const std::string& n : notes) {
            if (n.find(text) != std::string::npos) return true;
        }
        return false;
    }
};

using Path = std::vector<std::uintptr_t>;

}  // namespace

TEST_CASE("a call's distance and its target, both ways, wrapping as the CPU does", "[compat]") {
    for (std::uintptr_t target : {std::uintptr_t{0x007D6C80}, std::uintptr_t{0x6800BC10}, std::uintptr_t{0x10060E60}, std::uintptr_t{0x00400000}}) {
        for (const Site& s : kSites) CHECK(TargetOf(s.at, RelTo(s.at, target)) == target);
    }
    CHECK(RelTo(0x007DE1CF, 0x007D6C80) == 0xFFFF8AACu);  // the game's bytes: E8 AC 8A FF FF
    CHECK(RelTo(0x00842911, 0x00837D30) == 0xFFFF541Au);  // E8 1A 54 FF FF
    CHECK(RelTo(0x007DC758, 0x007D6C80) == 0xFFFFA523u);  // E8 23 A5 FF FF

    const Site& s = kSites[0];
    CHECK(Classify(s, 0xE8, RelTo(s.at, s.callee), kBingo, kEm).holder == Holder::Game);
    CHECK(Classify(s, 0xE8, RelTo(s.at, kBingoMessage), kBingo, kEm).holder == Holder::Bingo);
    CHECK(Classify(s, 0xE8, RelTo(s.at, kEmMessage), kBingo, kEm).holder == Holder::Em);
    CHECK(Classify(s, 0xE8, RelTo(s.at, 0x20000000), kBingo, kEm).holder == Holder::Other);  // a third mod
    CHECK(Classify(s, 0xE9, RelTo(s.at, kBingoMessage), kBingo, kEm).holder == Holder::Other);  // a jump, or still packed
    CHECK(Classify(s, 0xE9, RelTo(s.at, kBingoMessage), kBingo, kEm).target == 0);
}

TEST_CASE("Bingo patches first (taroataro's starts): its calls wait for Enhanced Movement's check, then both chain", "[compat]") {
    Game g;
    Arbiter a(true);
    g.Look(a, EmWord::Checking, 0);
    CHECK(g.siteWrites == 0);  // nothing to do yet
    REQUIRE(g.PatchAll(BingoFn) == 3);  // ~3 s after the start
    g.Look(a, EmWord::Checking, 3000);
    for (std::size_t i = 0; i < kSiteCount; ++i) CHECK(g.Holds(i) == kSites[i].callee);  // the game's again for the check
    CHECK(g.Noted("until Enhanced Movement has checked"));
    // Without the watch this is where it found Bingo's calls and turned itself off.
    REQUIRE(g.PatchAll(EmFn) == 3);  // ~6.5 s
    g.Look(a, EmWord::Checking, 6500);  // its calls are left alone while it is still turning on what it hooked
    for (std::size_t i = 0; i < kSiteCount; ++i) CHECK(g.Holds(i) == EmFn(i));
    g.Look(a, EmWord::Checked, 7000);  // its log says its hooks are installed
    CHECK(a.stage() == Stage::Watch);
    CHECK(a.chained() == 3);
    CHECK(g.reach[kMessage] == kEmMessage);
    CHECK(g.reach[kCamera] == kEmCamera);
    CHECK(g.Path(0) == Path{kBingoMessage, kEmMessage, kMessage});
    CHECK(g.Path(1) == Path{kBingoMessage, kEmMessage, kMessage});
    CHECK(g.Path(2) == Path{kBingoCamera, kEmCamera, kCamera});
    CHECK(g.Noted("the game -> Project Bingo 6800BC10 -> Enhanced Movement 10060E60 -> the game's 007D6C80"));
    // Settled: further looks write nothing.
    const int writes = g.siteWrites;
    for (std::uint32_t ms = 8000; ms < 20000; ms += 1000) g.Look(a, EmWord::Checked, ms);
    CHECK(g.siteWrites == writes);
}

TEST_CASE("Bingo patching again while it waits: given back each time", "[compat]") {
    Game g;
    Arbiter a(true);
    REQUIRE(g.PatchAll(BingoFn) == 3);
    g.Look(a, EmWord::Checking, 100);
    REQUIRE(g.PatchAll(BingoFn) == 3);
    g.Look(a, EmWord::Checking, 200);
    for (std::size_t i = 0; i < kSiteCount; ++i) CHECK(g.Holds(i) == kSites[i].callee);
    REQUIRE(g.PatchAll(EmFn) == 3);
    g.Look(a, EmWord::Checked, 300);
    CHECK(a.chained() == 3);
}

TEST_CASE("Enhanced Movement hooks first: its calls go back to the game's for Bingo's check, then both chain", "[compat]") {
    Game g;
    Arbiter a(true);
    REQUIRE(g.PatchAll(EmFn) == 3);
    g.Look(a, EmWord::Checked, 2000);
    CHECK(a.stage() == Stage::HoldForBingo);
    for (std::size_t i = 0; i < kSiteCount; ++i) CHECK(g.Holds(i) == kSites[i].callee);
    g.Look(a, EmWord::Checked, 2500);
    CHECK(a.stage() == Stage::HoldForBingo);  // still waiting for it
    REQUIRE(g.PatchAll(BingoFn) == 3);        // its check passes now
    g.Look(a, EmWord::Checked, 3000);
    CHECK(a.stage() == Stage::Watch);
    CHECK(a.chained() == 3);
    CHECK(g.Path(0) == Path{kBingoMessage, kEmMessage, kMessage});
    CHECK(g.Path(2) == Path{kBingoCamera, kEmCamera, kCamera});
}

TEST_CASE("Enhanced Movement first and Bingo never patches: after the wait it keeps its calls", "[compat]") {
    Game g;
    Arbiter a(true);
    REQUIRE(g.PatchAll(EmFn) == 3);
    g.Look(a, EmWord::Checked, 1000);
    REQUIRE(a.stage() == Stage::HoldForBingo);
    g.Look(a, EmWord::Checked, 1000 + kBingoWaitMs - 1);
    CHECK(a.stage() == Stage::HoldForBingo);
    g.Look(a, EmWord::Checked, 1000 + kBingoWaitMs);
    CHECK(a.stage() == Stage::Watch);
    CHECK(a.chained() == 0);
    for (std::size_t i = 0; i < kSiteCount; ++i) CHECK(g.Path(i) == Path{EmFn(i), kSites[i].callee});
    CHECK(g.reach[kMessage] == kMessage);  // Bingo's reaches untouched
    CHECK(g.Noted("Enhanced Movement keeps them"));
}

TEST_CASE("Bingo had its go before (one call of its seen): no wait for the calls it did not take", "[compat]") {
    Game g;
    Arbiter a(true);
    REQUIRE(g.Patch(2, kBingoCamera));  // only the camera (its message calls refused, say)
    g.Look(a, EmWord::Checking, 3000);
    REQUIRE(g.PatchAll(EmFn) == 3);
    g.Look(a, EmWord::Checked, 7000);
    CHECK(a.stage() == Stage::Watch);  // no 20 s wait
    CHECK(a.chained() == 1);
    CHECK(g.Path(0) == Path{kEmMessage, kMessage});
    CHECK(g.Path(1) == Path{kEmMessage, kMessage});
    CHECK(g.Path(2) == Path{kBingoCamera, kEmCamera, kCamera});
    CHECK(g.reach[kMessage] == kMessage);
}

TEST_CASE("Enhanced Movement turns itself off: Bingo gets its calls back, alone", "[compat]") {
    Game g;
    Arbiter a(true);
    REQUIRE(g.PatchAll(BingoFn) == 3);
    g.Look(a, EmWord::Checking, 3000);
    g.Look(a, EmWord::Off, 6500);  // its log: hook install failed
    CHECK(a.stage() == Stage::Watch);
    CHECK(a.chained() == 0);
    for (std::size_t i = 0; i < kSiteCount; ++i) CHECK(g.Path(i) == Path{BingoFn(i), kSites[i].callee});
    CHECK(g.reach[kCamera] == kCamera);
    CHECK(g.Noted("Enhanced Movement turned itself off"));
}

TEST_CASE("Enhanced Movement hooks, then takes its calls back (a later step of its failed): nothing chained to it", "[compat]") {
    for (const EmWord word : {EmWord::Off, EmWord::Checked}) {  // its log says so, or the watch stopped waiting for it
        Game g;
        Arbiter a(true);
        REQUIRE(g.PatchAll(BingoFn) == 3);
        g.Look(a, EmWord::Checking, 3000);
        REQUIRE(g.PatchAll(EmFn) == 3);
        g.Look(a, EmWord::Checking, 6400);  // seen between its writes and its rollback
        for (std::size_t i = 0; i < kSiteCount; ++i) g.rel[i] = RelTo(kSites[i].at, kSites[i].callee);
        g.Look(a, word, 7000);
        CHECK(a.stage() == Stage::Watch);
        CHECK(a.chained() == 0);
        CHECK(g.reach[kMessage] == kMessage);
        CHECK(g.reach[kCamera] == kCamera);
        for (std::size_t i = 0; i < kSiteCount; ++i) CHECK(g.Path(i) == Path{BingoFn(i), kSites[i].callee});
    }
}

TEST_CASE("Bingo without the camera's call (SharedView 0) and Enhanced Movement's taken back: the camera's stays the game's", "[compat]") {
    for (const EmWord word : {EmWord::Off, EmWord::Checked}) {
        Game g;
        Arbiter a(true);
        REQUIRE(g.Patch(0, kBingoMessage));
        REQUIRE(g.Patch(1, kBingoMessage));
        g.Look(a, EmWord::Checking, 3000);
        REQUIRE(g.PatchAll(EmFn) == 3);
        g.Look(a, EmWord::Checking, 6400);
        for (std::size_t i = 0; i < kSiteCount; ++i) g.rel[i] = RelTo(kSites[i].at, kSites[i].callee);
        g.Look(a, word, 7000);
        CHECK(g.Path(2) == Path{kCamera});  // not Enhanced Movement's call written back after it took it away
        CHECK(g.Path(0) == Path{kBingoMessage, kMessage});
        CHECK(g.Path(1) == Path{kBingoMessage, kMessage});
    }
}

TEST_CASE("Enhanced Movement off with a call of its left where Bingo never was: left as it is; Bingo's back over the others", "[compat]") {
    Game g;
    Arbiter a(true);
    REQUIRE(g.Patch(0, kBingoMessage));
    REQUIRE(g.Patch(1, kBingoMessage));
    g.Look(a, EmWord::Checking, 3000);
    REQUIRE(g.PatchAll(EmFn) == 3);
    g.Look(a, EmWord::Checking, 6400);
    g.rel[1] = RelTo(kSites[1].at, kMessage);  // its rollback put back one message call, not the other or the camera's
    g.Look(a, EmWord::Off, 7000);
    CHECK(a.chained() == 0);
    CHECK(g.reach[kMessage] == kMessage);
    CHECK(g.Path(0) == Path{kBingoMessage, kMessage});
    CHECK(g.Path(1) == Path{kBingoMessage, kMessage});
    CHECK(g.Path(2) == Path{kEmCamera, kCamera});
}

TEST_CASE("Bingo's reaches cannot be written: not chained, each call to one of the two, said", "[compat]") {
    Game g;
    g.reachesFail = true;
    Arbiter a(true);
    REQUIRE(g.PatchAll(BingoFn) == 3);
    g.Look(a, EmWord::Checking, 3000);
    REQUIRE(g.PatchAll(EmFn) == 3);
    g.Look(a, EmWord::Checked, 7000);
    CHECK(a.stage() == Stage::Watch);
    CHECK(a.chained() == 0);
    CHECK(g.reach[kMessage] == kMessage);
    for (std::size_t i = 0; i < kSiteCount; ++i) CHECK(g.Path(i) == Path{EmFn(i), kSites[i].callee});
    CHECK(g.Noted("not chained (Project Bingo's reaches of it could not be written)"));
    CHECK_FALSE(g.Noted("the game -> Project Bingo"));
}

TEST_CASE("its word in the same look as Bingo's patch: one write per call, Bingo keeps them", "[compat]") {
    Game g;
    Arbiter a(true);
    REQUIRE(g.PatchAll(BingoFn) == 3);
    g.Look(a, EmWord::Checked, 500);  // never given back, never written twice
    CHECK(g.siteWrites == 0);
    for (std::size_t i = 0; i < kSiteCount; ++i) CHECK(g.Holds(i) == BingoFn(i));
}

TEST_CASE("a Bingo whose reaches are not known: hands off, the two mods as they would be without the watch", "[compat]") {
    {
        Game g;  // Bingo first: Enhanced Movement finds its calls and turns itself off, as before
        Arbiter a(false);
        REQUIRE(g.PatchAll(BingoFn) == 3);
        g.Look(a, EmWord::Checking, 3000);
        CHECK(g.PatchAll(EmFn) == 0);
        g.Look(a, EmWord::Off, 7000);
        CHECK(g.siteWrites == 0);
        for (std::size_t i = 0; i < kSiteCount; ++i) CHECK(g.Path(i) == Path{BingoFn(i), kSites[i].callee});
        CHECK(g.Noted("not known for this version"));
    }
    {
        Game g;  // Enhanced Movement first: its calls are not given back for Bingo
        Arbiter a(false);
        REQUIRE(g.PatchAll(EmFn) == 3);
        g.Look(a, EmWord::Checked, 2000);
        CHECK(a.stage() == Stage::Watch);
        CHECK(g.siteWrites == 0);
        for (std::size_t i = 0; i < kSiteCount; ++i) CHECK(g.Path(i) == Path{EmFn(i), kSites[i].callee});
        CHECK(g.reach[kMessage] == kMessage);
    }
}

TEST_CASE("one game function, two functions of Enhanced Movement's: not chained, its calls stay its own", "[compat]") {
    Game g;
    Arbiter a(true);
    REQUIRE(g.PatchAll(BingoFn) == 3);
    g.Look(a, EmWord::Checking, 3000);
    REQUIRE(g.Patch(0, kEmMessage));
    REQUIRE(g.Patch(1, kEmMessage + 0x100));
    REQUIRE(g.Patch(2, kEmCamera));
    g.Look(a, EmWord::Checked, 7000);
    CHECK(a.chained() == 1);
    CHECK(g.Path(0) == Path{kEmMessage, kMessage});
    CHECK(g.Path(1) == Path{kEmMessage + 0x100, kMessage});
    CHECK(g.reach[kMessage] == kMessage);
    CHECK(g.Path(2) == Path{kBingoCamera, kEmCamera, kCamera});
}

TEST_CASE("a call Bingo had but Enhanced Movement leaves alone: not chained through it, Bingo's alone", "[compat]") {
    Game g;
    Arbiter a(true);
    REQUIRE(g.PatchAll(BingoFn) == 3);
    g.Look(a, EmWord::Checking, 3000);
    REQUIRE(g.Patch(0, kEmMessage));  // an Enhanced Movement that hooks one message call of the two
    REQUIRE(g.Patch(2, kEmCamera));
    g.Look(a, EmWord::Checked, 7000);
    // Bingo's one reach would send its second call through Enhanced Movement's function it never asked for.
    CHECK(g.reach[kMessage] == kMessage);
    CHECK(g.Path(0) == Path{kEmMessage, kMessage});
    CHECK(g.Path(1) == Path{kBingoMessage, kMessage});
    CHECK(g.Path(2) == Path{kBingoCamera, kEmCamera, kCamera});
}

TEST_CASE("a third mod's call and code not unpacked yet are never written", "[compat]") {
    Game g;
    Arbiter a(true);
    for (std::size_t i = 0; i < kSiteCount; ++i) g.op[i] = 0x3C;  // still packed
    g.Look(a, EmWord::Checking, 0);
    CHECK(g.siteWrites == 0);
    Game fresh;
    for (std::size_t i = 0; i < kSiteCount; ++i) g.op[i] = fresh.op[i];  // unpacked
    g.rel[2] = RelTo(kSites[2].at, 0x20000000);  // a third mod has the camera's call
    REQUIRE(g.PatchAll(BingoFn) == 2);
    g.Look(a, EmWord::Checking, 3000);
    REQUIRE(g.PatchAll(EmFn) == 2);
    g.Look(a, EmWord::Checked, 7000);
    CHECK(a.chained() == 2);
    CHECK(g.Holds(2) == 0x20000000);
    CHECK(g.reach[kCamera] == kCamera);
    CHECK(g.Path(0) == Path{kBingoMessage, kEmMessage, kMessage});
}

TEST_CASE("after it settled: a call another mod changes is left alone, said once", "[compat]") {
    Game g;
    Arbiter a(true);
    REQUIRE(g.PatchAll(BingoFn) == 3);
    g.Look(a, EmWord::Checking, 3000);
    REQUIRE(g.PatchAll(EmFn) == 3);
    g.Look(a, EmWord::Checked, 7000);
    REQUIRE(a.chained() == 3);
    g.rel[2] = RelTo(kSites[2].at, kCamera);  // someone put the game's call back
    const int writes = g.siteWrites;
    const std::size_t noted = g.notes.size();
    g.Look(a, EmWord::Checked, 8000);
    g.Look(a, EmWord::Checked, 9000);
    CHECK(g.siteWrites == writes);
    CHECK(g.notes.size() == noted + 1);
    CHECK(g.Noted("was changed after"));
    CHECK(g.Holds(2) == kCamera);
}

TEST_CASE("Project Bingo's known versions: their reaches of the two game functions", "[compat]") {
    namespace bv = rmre5::bingoversions;
    for (const bv::Version& v : bv::kKnown) {
        INFO(v.name);
        std::set<std::uintptr_t> at{v.messageReach};
        for (std::uintptr_t r : v.cameraReaches) at.insert(r);
        CHECK(at.size() == 5);
        for (std::uintptr_t r : at) {
            CHECK(r >= 0x1000);
            CHECK(r + 5 <= v.image);
            CHECK(((0x68000000 + r + 1) & 63) <= 60);  // its imm32 within one cache line: one atomic swap (base 64 KB aligned)
        }
    }
    // Each the game's offset of its function (`add eax, imm32` on the base it read).
    CHECK(bv::kMessageLookup - bv::kGameBase == 0x3D6C80);
    CHECK(bv::kCameraUpdate - bv::kGameBase == 0x437D30);
    CHECK(kSites[0].callee == bv::kMessageLookup);
    CHECK(kSites[2].callee == bv::kCameraUpdate);
    for (const Site& s : kSites) CHECK(((s.at + 1) & 63) <= 60);  // the calls' distances too
}
