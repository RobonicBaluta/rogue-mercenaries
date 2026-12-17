// The game's controller calls followed wherever another mod sends them (adapters/re5/src/xinput_route.h). A Nexus player,
// 2026-12-17 (desk bug-from-nexus): with RE3Controls (its own xinput1_3.dll) player 2 could not pick a character and the
// split screen said "no controller found"; their log "pads 0": RE3Controls points the game's import slot for XInputGetState
// at itself about three seconds after the window shows, past the export the mod hooked.
#include <catch_amalgamated.hpp>

#include <cstdint>
#include <vector>

#include "../adapters/re5/src/xinput_route.h"

using namespace rmre5::xroute;

namespace {
constexpr std::uintptr_t kExport = 0x54944760, kOurs = 0x10001000, kTheirs = 0x20002000, kOther = 0x30003000;
}

TEST_CASE("the slot as the game has it is left alone", "[compat]") {
    Watch w;
    for (std::uint64_t t = 0; t < 60000; t += 250) {
        CHECK(w.Look(t < 1000 ? 0 : kExport, kExport, kOurs, t) == Act::None);  // empty until the packer fills it
    }
}

TEST_CASE("another mod's function in the slot is gone in front of once it has settled", "[compat]") {
    Watch w;
    CHECK(w.Look(kExport, kExport, kOurs, 0) == Act::None);
    // RE3Controls' write, seen at 4000.
    CHECK(w.Look(kTheirs, kExport, kOurs, 4000) == Act::None);
    CHECK(w.Look(kTheirs, kExport, kOurs, 4000 + kSettleMs - 1) == Act::None);
    CHECK(w.Look(kTheirs, kExport, kOurs, 4000 + kSettleMs) == Act::Take);
    // The write did not go in: the next look asks again.
    CHECK(w.Look(kTheirs, kExport, kOurs, 4250 + kSettleMs) == Act::Take);
    w.Taken();
    for (std::uint64_t t = 8000; t < 60000; t += 250) CHECK(w.Look(kOurs, kExport, kOurs, t) == Act::None);
    CHECK(w.Takes() == 1);
}

TEST_CASE("nothing is followed without the mod's hook on the export (the developer's input hooks off)", "[compat]") {
    Watch w;
    for (std::uint64_t t = 0; t < 30000; t += 250) CHECK(w.Look(kTheirs, 0, kOurs, t) == Act::None);
}

TEST_CASE("a slot that changes again starts its wait over", "[compat]") {
    Watch w;
    CHECK(w.Look(kTheirs, kExport, kOurs, 1000) == Act::None);
    CHECK(w.Look(kOther, kExport, kOurs, 1000 + kSettleMs) == Act::None);
    CHECK(w.Look(kOther, kExport, kOurs, 1000 + 2 * kSettleMs) == Act::Take);
}

TEST_CASE("a mod that keeps putting its own back is left alone in the end, said once", "[compat]") {
    Watch w;
    std::uint64_t t = 0;
    int takes = 0, gaveUp = 0;
    for (int i = 0; i < 40; ++i) {
        w.Look(kTheirs, kExport, kOurs, t);
        t += kSettleMs;
        const Act act = w.Look(kTheirs, kExport, kOurs, t);
        if (act == Act::Take) {
            ++takes;
            w.Taken();
            w.Look(kOurs, kExport, kOurs, t += 250);
        }
        gaveUp += act == Act::GiveUp ? 1 : 0;
        t += 250;
    }
    CHECK(takes == kMaxTakes);
    CHECK(gaveUp == 1);
}

// ---- the calls themselves, through the adapter's own ThroughSlot and ThroughExport: the real XInput, the export the mod
// hooked, RE3Controls' function in front (it asks Windows' XInput), and other mods ----

namespace {

using Fn = int (*)(int);
std::vector<int> g_order;  // who ran: 0 ours (the slot), 1 the real XInput, 2 RE3Controls', 3 a mod that calls what it found,
                           // 4 the hooked export's detour, 5 a mod that asks the hooked export
Chain<Fn>* g_chain = nullptr;
Depth g_depth;
Fn g_inSlot = nullptr;  // what the slot holds
Fn g_found = nullptr;   // what mod 3 found in the slot when it wrote itself in
int g_reads = 0;        // the mod's part: once per poll

int Real(int user) {
    g_order.push_back(1);
    return user + 100;
}
int Read(int result) {
    ++g_reads;
    return result;
}
int Export(int user) {  // the hooked export: its detour
    g_order.push_back(4);
    return ThroughExport(g_depth, &Real, &Read, user);
}
int Ours(int user) {
    g_order.push_back(0);
    return ThroughSlot(g_depth, *g_chain, g_inSlot, &Ours, &Export, &Read, user);
}
int Re3(int user) {  // RE3Controls: Windows' own XInput, never what the slot held
    g_order.push_back(2);
    return Real(user);
}
int Keeps(int user) {  // a mod that calls what it found
    g_order.push_back(3);
    return g_found(user);
}
int AsksExport(int user) {  // a mod that asks the hooked export by its name
    g_order.push_back(5);
    return Export(user);
}

void Start(Chain<Fn>& chain, Fn inSlot) {
    g_chain = &chain;
    g_inSlot = inSlot;
    g_order.clear();
    g_reads = 0;
    g_depth = {};
}

}  // namespace

TEST_CASE("the game's call through the export is read once", "[compat]") {
    Chain<Fn> chain;
    Start(chain, &Export);
    CHECK(g_inSlot(3) == 103);
    CHECK(g_order == std::vector<int>{4, 1});
    CHECK(g_reads == 1);
}

TEST_CASE("the mod's function goes on to the one the slot held, read once", "[compat]") {
    Chain<Fn> chain;
    Start(chain, &Ours);
    CHECK(chain.At(0) == nullptr);
    CHECK(Ours(1) == 101);  // nothing in the chain: the hooked export
    CHECK(g_order == std::vector<int>{0, 4, 1});
    CHECK(g_reads == 1);
    REQUIRE(chain.Add(&Re3));
    REQUIRE(chain.Add(&Re3));  // the same one again (a write tried twice) adds nothing
    CHECK(chain.At(0) == &Re3);
    CHECK(chain.At(1) == nullptr);
    CHECK(chain.At(-1) == nullptr);
    Start(chain, &Ours);
    CHECK(Ours(0) == 100);
    CHECK(g_order == std::vector<int>{0, 2, 1});
    CHECK(g_reads == 1);
    CHECK(g_depth.calls == 0);
    CHECK(g_depth.link == 0);
}

TEST_CASE("a mod in front that asks the hooked export is read once, by the outer call", "[compat]") {
    Chain<Fn> chain;
    REQUIRE(chain.Add(&AsksExport));
    Start(chain, &Ours);
    CHECK(Ours(2) == 102);
    CHECK(g_order == std::vector<int>{0, 5, 4, 1});
    CHECK(g_reads == 1);
}

TEST_CASE("a mod that went in front of ours and calls it does not go round in a circle", "[compat]") {
    Chain<Fn> chain;
    REQUIRE(chain.Add(&Re3));
    g_found = &Ours;  // it found ours in the slot and calls it; ours went in front of it again
    REQUIRE(chain.Add(&Keeps));
    Start(chain, &Ours);
    CHECK(Ours(2) == 102);
    CHECK(g_order == std::vector<int>{0, 3, 0, 2, 1});
    CHECK(g_reads == 1);
    CHECK(g_depth.calls == 0);
    CHECK(g_depth.link == 0);
}

TEST_CASE("a mod that took the slot back and calls ours runs once, not twice", "[compat]") {
    Chain<Fn> chain;
    REQUIRE(chain.Add(&Re3));
    REQUIRE(chain.Add(&Keeps));
    g_found = &Ours;
    Start(chain, &Keeps);  // it is in the slot again, in front of ours (until ours goes back in front, or for good)
    CHECK(g_inSlot(4) == 104);
    CHECK(g_order == std::vector<int>{3, 0, 2, 1});
    CHECK(g_reads == 1);
}

TEST_CASE("the functions followed have an end", "[compat]") {
    Chain<Fn> chain;
    CHECK_FALSE(chain.Add(nullptr));
    for (int i = 0; i < kMaxTakes; ++i) CHECK(chain.Add(i % 2 ? &Re3 : &Keeps));
    CHECK_FALSE(chain.Add(kMaxTakes % 2 ? &Re3 : &Keeps));
    CHECK(chain.At(kMaxTakes) == nullptr);
}
