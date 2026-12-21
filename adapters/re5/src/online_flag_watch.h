#pragma once

// RE5's online flag (game work +0x56C) watched with a hardware write breakpoint (2026-12-21). On the Steam Deck's first online
// run with desktop-rjc1qut, RE5 closed the session on both PCs at once in arena 1's intermission: 20.8 s into the stage's end
// and, after a rejoin, 8.5 s into the reward. Neither PC saw RE5's "end the session" message, and the mod's own traffic was
// fine both ways (`online connection: lost: RE5 no longer says who hosts ... online flag 0`). Ten places in the game clear that
// flag (the dumped exe: 0x0071A26E in the match's code, 0x00785BD7, 0x0078FD1E, 0x007940E2, 0x00794ECD, 0x007953AC, 0x0079547B,
// 0x007989EB, 0x0079943C, 0x00C43B39), so the logs could not say which one did. In an online match of a test build, debug
// register 0 of each of the game's threads watches the flag's byte; the trap names the instruction after the write and the
// code addresses on the writer's stack (online_flag_watch.inc). No game memory here.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>

namespace rmre5::flag_watch {

// Debug register 7's bits for slot 0: L0 (bit 0), G0 (bit 1), R/W0 (bits 16-17), LEN0 (bits 18-19).
constexpr std::uint32_t kSlot0Bits = 0x000F0003u;
// Slot 0 on, watching one byte's writes (R/W0 = 01, LEN0 = 00); the other slots' bits as they were.
constexpr std::uint32_t Dr7Watching(std::uint32_t dr7) { return (dr7 & ~kSlot0Bits) | 0x00010001u; }
// Slot 0 off; the other slots' bits as they were.
constexpr std::uint32_t Dr7Free(std::uint32_t dr7) { return dr7 & ~kSlot0Bits; }
// Slot 0 already watches something else (another tool's): left alone.
constexpr bool Slot0Taken(std::uint32_t dr7, std::uint32_t dr0, std::uint32_t ours) { return (dr7 & 0x3u) != 0 && dr0 != ours; }
// Another watch hit on the same instruction (debug register 6's B1-B3 for a slot debug register 7 has on, or BS, a single
// step): the trap is then left to the next handler too. A slot that is off can still set its B bit, so those do not count.
constexpr bool OthersHit(std::uint32_t dr6, std::uint32_t dr7) {
    for (int slot = 1; slot < 4; ++slot) {
        if ((dr6 & (1u << slot)) != 0 && (dr7 & (3u << (slot * 2))) != 0) return true;
    }
    return (dr6 & 0x4000u) != 0;
}

// Whether a single-step trap on a thread whose slot 0 holds our byte is the watch's: B0 set in debug register 6, or (should
// Wine hand the trap over with debug register 6 empty) no other slot on and no single step, so nothing else could have set it.
// Not claiming our own trap would leave it to the game's handler, which ends the game.
constexpr bool OurTrap(std::uint32_t dr6, std::uint32_t dr7) {
    if ((dr7 & 0x3u) == 0) return false;
    return (dr6 & 0x1u) != 0 || ((dr7 & 0xFCu) == 0 && (dr6 & 0x4000u) == 0);
}

// re5dx9.exe's code (its fixed image; shot_guard.h kCodeBegin/kCodeEnd, crash.cpp's hang watchdog): the stack values kept as
// callers. Its data (.rdata's vtables, .data's globals) left out.
constexpr std::uint32_t kCodeBegin = 0x00401000u;
constexpr std::uint32_t kCodeEnd = 0x00F4A000u;
// How many of the writer's stack words to read: up to `most`, never past its stack's top (`base`, the thread's StackBase).
constexpr std::size_t StackWords(std::uint32_t esp, std::uint32_t base, std::size_t most) {
    return esp >= base ? 0 : std::min<std::size_t>(most, (base - esp) / 4);
}
// More writes than this a second that leave the flag as it was: the watch costs too much (each one a trap; on the Deck a
// round trip through Wine's server) and comes off.
constexpr std::uint32_t kMostSameWritesPerSecond = 2000;

constexpr std::size_t kCallers = 10;
struct Hit {
    std::uint32_t at = 0;      // the instruction after the write (a data breakpoint traps after it)
    std::uint32_t thread = 0;
    int value = -1;            // the flag after the write
    std::array<std::uint32_t, kCallers> callers{};  // code addresses on the writer's stack, nearest first
    std::size_t depth = 0;
};

inline std::string Describe(const Hit& h, bool mainThread) {
    char head[176];
    std::snprintf(head, sizeof head, "RE5's online flag (game work +0x56C) now %d, written just before %08X on %s %u; code on its stack:",
                  h.value, static_cast<unsigned>(h.at), mainThread ? "the game's main thread" : "thread", static_cast<unsigned>(h.thread));
    std::string out = head;
    if (h.depth == 0) out += " none read";
    for (std::size_t i = 0; i < h.depth && i < h.callers.size(); ++i) {
        char a[12];
        std::snprintf(a, sizeof a, " %08X", static_cast<unsigned>(h.callers[i]));
        out += a;
    }
    return out;
}

}  // namespace rmre5::flag_watch
