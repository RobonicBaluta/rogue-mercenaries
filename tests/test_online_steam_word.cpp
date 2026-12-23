// Steam's word that the partner is gone, against the partner's game still talking (2026-12-23, MrPatriot's report "Seemingly
// Timed Disconnection Between Players": the host's RE5 removed the guest 82 and 112 s into arena 1 while the guest's game had
// spoken 47 ms before).
#include <catch_amalgamated.hpp>

#include <functional>
#include <vector>

#include "../adapters/re5/src/online_steam_word.h"

namespace sw = rmre5::online_steam_word;
using sw::Kind;
using sw::Step;
using sw::Taken;

namespace {
constexpr std::uint64_t kPartner = 0x1100001000000AAull;

sw::Word Left(std::uint32_t at, std::uint64_t user = kPartner) {
    sw::Word word;
    word.kind = Kind::LobbyUpdate;
    word.value = sw::kLobbyLeft;
    word.user = user;
    word.at = at;
    word.self = 0x10000;
    word.session = 0x20000;
    word.data[24] = static_cast<std::uint8_t>(sw::kLobbyLeft);
    return word;
}
sw::Word P2P(std::uint32_t error, std::uint32_t at, std::uint64_t user = kPartner) {
    sw::Word word = Left(at, user);
    word.kind = Kind::P2PFail;
    word.value = error;
    return word;
}

bool SameSession(const sw::Word& word) { return word.session == 0x20000; }

struct Seen {
    std::vector<Step> steps;
    std::vector<std::uint32_t> repeats;
    void operator()(const sw::Word& word, Step step) {
        steps.push_back(step);
        repeats.push_back(word.repeats);
    }
};
}  // namespace

TEST_CASE("Steam's word: RE5 removes the partner only on a lobby Left or a P2P error 1 to 3", "[online][online_steam_word]") {
    CHECK(sw::Removes(Kind::LobbyUpdate, sw::kLobbyLeft));
    CHECK_FALSE(sw::Removes(Kind::LobbyUpdate, sw::kLobbyEntered));
    CHECK_FALSE(sw::Removes(Kind::LobbyUpdate, 4));   // Disconnected: RE5's handler does nothing with it
    CHECK_FALSE(sw::Removes(Kind::LobbyUpdate, 8));
    CHECK_FALSE(sw::Removes(Kind::P2PFail, 0));
    CHECK(sw::Removes(Kind::P2PFail, 1));
    CHECK(sw::Removes(Kind::P2PFail, 2));
    CHECK(sw::Removes(Kind::P2PFail, 3));
    CHECK_FALSE(sw::Removes(Kind::P2PFail, 4));       // a timeout: RE5 says hello again and keeps the member
}

TEST_CASE("Steam's word: held only in a Rogue pair's session while the partner's game still talks", "[online][online_steam_word]") {
    const std::uint32_t now = 1'000'000;
    // MrPatriot's first try: the guest's last word 47 ms before RE5 removed it.
    CHECK(sw::Hold(true, Kind::LobbyUpdate, sw::kLobbyLeft, now, now - 47));
    CHECK(sw::Hold(true, Kind::P2PFail, 3, now, now - 1750));
    CHECK(sw::Hold(true, Kind::LobbyUpdate, sw::kLobbyLeft, now, now - sw::kRecentMs));
    // The partner already silent: its game is gone, RE5 drops it at once as before.
    CHECK_FALSE(sw::Hold(true, Kind::LobbyUpdate, sw::kLobbyLeft, now, now - sw::kRecentMs - 1));
    CHECK_FALSE(sw::Hold(true, Kind::LobbyUpdate, sw::kLobbyLeft, now, 0));
    // No Rogue pair on RE5's session (its own modes, another game's lobby): untouched.
    CHECK_FALSE(sw::Hold(false, Kind::LobbyUpdate, sw::kLobbyLeft, now, now - 47));
    // Words RE5 does not remove a member on pass straight through.
    CHECK_FALSE(sw::Hold(true, Kind::P2PFail, 4, now, now - 47));
    CHECK_FALSE(sw::Hold(true, Kind::LobbyUpdate, sw::kLobbyEntered, now, now - 47));
    CHECK_FALSE(sw::Hold(true, Kind::LobbyUpdate, 4, now, now - 47));
    // A trip between arenas: never held (2026-12-23, lobby 109775244189015183: the guest's game left while the next arena
    // loaded, 187 ms after its last word).
    CHECK(sw::Hold(true, Kind::LobbyUpdate, sw::kLobbyLeft, now, now - 187, false));
    CHECK_FALSE(sw::Hold(true, Kind::LobbyUpdate, sw::kLobbyLeft, now, now - 187, true));
    CHECK_FALSE(sw::Hold(true, Kind::P2PFail, 3, now, now - 187, true));
}

TEST_CASE("Steam's word: the partner's word after it keeps the session; one still on its way does not", "[online][online_steam_word]") {
    const std::uint32_t at = 5'000'000;
    // A message already on its way when Steam spoke proves nothing about the link after it.
    CHECK(sw::Judge(at, at + 200, at + 150, true, false) == Step::Wait);
    CHECK(sw::Judge(at, at + 1200, at + 1000, true, false) == Step::Wait);
    CHECK(sw::Judge(at, at + 1600, at + sw::kProofMs - 1, true, false) == Step::Wait);
    // The partner's pulse a second and a half later: sent after Steam's word, the link lives.
    CHECK(sw::Judge(at, at + 1600, at + sw::kProofMs, true, false) == Step::Keep);
    CHECK(sw::Judge(at, at + 2100, at + 2050, true, false) == Step::Keep);
    // Said once: a kept word waits while the partner talks.
    CHECK(sw::Judge(at, at + 2100, at + 2050, true, true) == Step::Wait);
    CHECK(sw::Judge(at, at + 600'000, at + 599'000, true, true) == Step::Wait);
}

TEST_CASE("Steam's word: RE5 gets it once the partner's game has been silent for fifteen seconds", "[online][online_steam_word]") {
    const std::uint32_t at = 5'000'000, last = at - 47;
    // No word after it at all: fifteen seconds after Steam's word.
    CHECK(sw::Judge(at, at + sw::kSilentMs - 1, last, true, false) == Step::Wait);
    CHECK(sw::Judge(at, at + sw::kSilentMs, last, true, false) == Step::PassOn);
    // A word on its way at +200, then nothing: fifteen seconds after that one.
    CHECK(sw::Judge(at, at + sw::kSilentMs + 199, at + 200, true, false) == Step::Wait);
    CHECK(sw::Judge(at, at + sw::kSilentMs + 200, at + 200, true, false) == Step::PassOn);
    // Kept, and the link dies a minute later: fifteen seconds after the partner's last word.
    CHECK(sw::Judge(at, at + 60'000 + sw::kSilentMs - 1, at + 60'000, true, true) == Step::Wait);
    CHECK(sw::Judge(at, at + 60'000 + sw::kSilentMs, at + 60'000, true, true) == Step::PassOn);
    // The tick resumed late (the window was away): the proof came but the link is dead now.
    CHECK(sw::Judge(at, at + 30'000, at + 2000, true, false) == Step::PassOn);
    CHECK(sw::Judge(at, at + 30'000, at + 2000, true, true) == Step::PassOn);
    // RE5's session gone or another one: nothing to remove, and its callback's object may be gone.
    CHECK(sw::Judge(at, at + 100, last, false, false) == Step::Forget);
    CHECK(sw::Judge(at, at + sw::kSilentMs + 1, at + 3000, false, true) == Step::Forget);
}

TEST_CASE("Steam's word: GetTickCount turning over in the middle", "[online][online_steam_word]") {
    const std::uint32_t at = 0xFFFFFF00u;
    CHECK(sw::Hold(true, Kind::LobbyUpdate, sw::kLobbyLeft, 0x00000010u, 0xFFFFFFF0u));
    CHECK(sw::Judge(at, at + 1000, at + 500, true, false) == Step::Wait);
    CHECK(sw::Judge(at, at + 1600, at + sw::kProofMs, true, false) == Step::Keep);
    CHECK(sw::Judge(at, at + sw::kSilentMs, at - 47, true, false) == Step::PassOn);
    CHECK(sw::Judge(at, at + 9000, at + 4000, true, true) == Step::Wait);
}

TEST_CASE("Steam's word: the holder keeps one per word and says each outcome once", "[online][online_steam_word]") {
    sw::Holder holder;
    const std::uint32_t at = 7'000'000;
    REQUIRE(holder.Take(Left(at)) == Taken::New);
    // Steam says it again a second later: the same word, its first time kept.
    REQUIRE(holder.Take(Left(at + 1000)) == Taken::Repeat);
    CHECK(holder.Count() == 1);
    // The guest's game spoke 47 ms before, then nothing: at the first word's 15 seconds RE5 gets it.
    Seen seen;
    holder.Tick(at + sw::kSilentMs - 1, at - 47, SameSession, std::ref(seen));
    CHECK(seen.steps.empty());
    holder.Tick(at + sw::kSilentMs, at - 47, SameSession, std::ref(seen));
    CHECK(seen.steps == std::vector<Step>{Step::PassOn});
    CHECK(seen.repeats == std::vector<std::uint32_t>{1});
    CHECK(holder.Count() == 0);

    // MrPatriot's case as it should go: Steam's "left" while the guest talks, its pulses go on, the arena goes on.
    seen = {};
    REQUIRE(holder.Take(Left(at)) == Taken::New);
    REQUIRE(holder.Take(P2P(2, at + 300)) == Taken::New);
    for (std::uint32_t t = 1000; t <= 120'000; t += 1000) holder.Tick(at + t + 10, at + t, SameSession, std::ref(seen));
    CHECK(seen.steps == std::vector<Step>{Step::Keep, Step::Keep});  // once each, at the first pulse 1.5 s after
    CHECK(holder.Count() == 2);
    // The arena's end: the results and the shop say little, but both games say they are there each second; then a slow load
    // that stops the guest's game for 12 s; then the next arena's pulses.
    std::uint32_t last = at + 120'000;
    for (std::uint32_t t = 121'000; t <= 180'000; t += 1000) holder.Tick(at + t + 10, last = at + t, SameSession, std::ref(seen));
    for (std::uint32_t t = 180'100; t <= 192'000; t += 100) holder.Tick(at + t, last, SameSession, std::ref(seen));
    last = at + 192'100;
    for (std::uint32_t t = 193'000; t <= 240'000; t += 1000) holder.Tick(at + t + 10, last = at + t, SameSession, std::ref(seen));
    CHECK(seen.steps == std::vector<Step>{Step::Keep, Step::Keep});
    CHECK(holder.Count() == 2);
    // Then the guest's game stops for good: fifteen seconds later RE5 gets both words.
    seen = {};
    holder.Tick(at + 240'000 + sw::kSilentMs - 1, at + 240'000, SameSession, std::ref(seen));
    CHECK(seen.steps.empty());
    holder.Tick(at + 240'000 + sw::kSilentMs, at + 240'000, SameSession, std::ref(seen));
    CHECK(seen.steps == std::vector<Step>{Step::PassOn, Step::PassOn});
    CHECK(holder.Count() == 0);
}

TEST_CASE("Steam's word: 'entered' again takes the held 'left' back; no room past four; another session forgets", "[online][online_steam_word]") {
    sw::Holder holder;
    const std::uint32_t at = 9'000'000;
    REQUIRE(holder.Take(Left(at)) == Taken::New);
    REQUIRE(holder.Take(P2P(2, at)) == Taken::New);
    sw::Word back;
    CHECK_FALSE(holder.TakeBack(kPartner + 1, 0x20000, back));  // another player
    CHECK_FALSE(holder.TakeBack(kPartner, 0x30000, back));      // another session
    // Kept or not, the caller decides: kept, both are forgotten; never kept, RE5 gets the "left" first.
    holder.Tick(at + 2000, at + 1900, SameSession, [](const sw::Word&, Step) {});
    REQUIRE(holder.TakeBack(kPartner, 0x20000, back));
    CHECK(back.kind == Kind::LobbyUpdate);
    CHECK(back.kept);
    CHECK(back.data[24] == sw::kLobbyLeft);
    CHECK(holder.Count() == 1);                                 // the P2P word stays
    CHECK_FALSE(holder.TakeBack(kPartner, 0x20000, back));
    REQUIRE(holder.Take(Left(at + 3000)) == Taken::New);
    REQUIRE(holder.TakeBack(kPartner, 0x20000, back));
    CHECK_FALSE(back.kept);

    // RE5's handler raising another callback from onStep: the holder takes it and the tick goes on.
    holder.Clear();
    REQUIRE(holder.Take(Left(at, 1)) == Taken::New);
    REQUIRE(holder.Take(Left(at, 2)) == Taken::New);
    std::vector<Step> steps;
    holder.Tick(at + sw::kSilentMs, at - 47, SameSession, [&](const sw::Word& word, Step step) {
        steps.push_back(step);
        if (word.user == 1) CHECK(holder.Take(Left(at + sw::kSilentMs, 9)) == Taken::New);
    });
    CHECK(steps == std::vector<Step>{Step::PassOn, Step::PassOn});
    CHECK(holder.Count() == 1);

    holder.Clear();
    for (std::uint64_t user = 1; user <= sw::Holder::kMost; ++user) REQUIRE(holder.Take(Left(at, user)) == Taken::New);
    CHECK(holder.Take(Left(at, 99)) == Taken::Full);
    Seen seen;
    holder.Tick(at + 100, at - 47, [](const sw::Word&) { return false; }, std::ref(seen));
    CHECK(seen.steps == std::vector<Step>(sw::Holder::kMost, Step::Forget));
    CHECK(holder.Count() == 0);
}
