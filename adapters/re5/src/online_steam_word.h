#pragma once

// Steam's word that the partner is gone, against the partner's game still talking (2026-12-23, MrPatriot's "Seemingly Timed
// Disconnection Between Players": twice, 82 and 112 s into arena 1, the host's RE5 removed the guest by itself while the guest's
// game had spoken 47 ms before; the host's Steam lobby lost the guest in the same half second while the guest's own Steam still
// listed both for 10 s more: the guest's Steam (Proton) lost Steam's servers, not the link between the two games).
//
// RE5 removes a member on two Steam callbacks (NetworkSessionManagerSteam, build 11465250):
//   OnLobbyChatUpdate (0x00414420): state 2 (Left) -> 0x004144E0, the member's removal; 1 (Entered) adds; 4 (Disconnected) nothing.
//   OnP2PSessionConnectFail (0x00414650): closes Steam's channel to that user, then error 1..3 -> 0x004144E0; 4 (timeout) sends
//     Steam's 6-byte hello again and keeps the member. (Steam's current headers say 1 and 3 are never sent any more.)
// With two players, removing the partner leaves fewer than two: the online flag (game work +0x56C) goes to 0 and the match ends.
//
// While the partner's game spoke in the last 3 seconds of a session a Rogue pair shares, such a word is held. A word of the
// partner's that arrives 1.5 s or more after it (sent after Steam's word: the link alive) keeps the session; the word stays
// held. RE5 gets it as it came once the partner's game has been silent for 15 seconds (the drop it would have made, then): no
// word after it at all, or the link dies later. Both games say they are there each second while they share the session
// (steam_word.cpp, net_probe's "RMV1"), so the screens between arenas, where nothing else is said for a while, are not silence;
// 15 s leaves room for a slow load that stops the game's thread. Steam's "entered" for that player again: while RE5 still has
// the player (no member removed since the "left" was held), both are forgotten (RE5 would give the same player a second slot);
// once RE5 removed one meanwhile (a real leave, then a rejoin), RE5 gets the "left" first, then the "entered", in their order.
// No game memory here: steam_word.cpp hooks the two callbacks and calls RE5's own handler.
#include <array>
#include <cstddef>
#include <cstdint>

namespace rmre5::online_steam_word {

enum class Kind : std::uint8_t { LobbyUpdate, P2PFail };

inline constexpr std::uint32_t kRecentMs = 3000;  // the partner's game spoke this recently: its link lives
inline constexpr std::uint32_t kProofMs = 1500;   // a word received this long after Steam's was sent after it
inline constexpr std::uint32_t kSilentMs = 15000; // the partner's game silent this long since: RE5 gets Steam's word

inline constexpr std::uint32_t kLobbyEntered = 1; // EChatMemberStateChange: Entered 1, Left 2, Disconnected 4, Kicked 8, Banned 16
inline constexpr std::uint32_t kLobbyLeft = 2;

// The callbacks' data as Steam lays them out (8-byte packing on Windows): what RE5's handlers read of them.
inline constexpr std::size_t kLobbyUpdateSize = 28;  // lobby, user changed, user making the change (8 each), state (4)
inline constexpr std::size_t kP2PFailSize = 9;       // remote user (8), error (1)
inline constexpr std::size_t kDataSize = 32;

// Whether RE5's handler would remove a member for this word (value: the lobby update's state, the P2P error).
constexpr bool Removes(Kind kind, std::uint32_t value) {
    return kind == Kind::LobbyUpdate ? value == kLobbyLeft : value >= 1 && value <= 3;
}

// The word as it comes: hold it (true) or let RE5 have it now. paired: a Rogue pair shares RE5's live session. lastWord:
// GetTickCount of the partner's last message, 0 never. trip: RE5's ready lobby for a trip's next match runs: never held,
// as a partner whose game leaves then is gone (2026-12-23, lobby 109775244189015183: the guest's game gave the match up and
// left; the host held Steam's word, loaded the arena with the guest frozen in it and stopped 4 s later on "a different
// arena"). Only the lobby: the screens before it and the load after are near-silent, and there the hold stays. A stuck
// arena's reload (online_stuck.inc) arms the same replay, so its lobby gets Steam's word at once too.
constexpr bool Hold(bool paired, Kind kind, std::uint32_t value, std::uint32_t now, std::uint32_t lastWord, bool trip = false) {
    return paired && !trip && Removes(kind, value) && lastWord != 0 && now - lastWord <= kRecentMs;
}

enum class Step : std::uint8_t {
    Wait,    // nothing new
    Keep,    // the partner spoke after Steam's word: the session stays (said once; the word stays held while it talks)
    PassOn,  // the partner's game silent for kSilentMs: RE5 gets Steam's word now
    Forget,  // RE5's session is gone or another one: nobody left to remove
};

constexpr bool After(std::uint32_t a, std::uint32_t b) { return static_cast<std::int32_t>(a - b) > 0; }

// A held word, each tick. sameSession: RE5's session (and the object whose callback it was) is still the one that got the word.
constexpr Step Judge(std::uint32_t heldAt, std::uint32_t now, std::uint32_t lastWord, bool sameSession, bool kept) {
    if (!sameSession) return Step::Forget;
    const std::uint32_t lastSign = lastWord && After(lastWord, heldAt) ? lastWord : heldAt;
    if (static_cast<std::int32_t>(now - lastSign) >= static_cast<std::int32_t>(kSilentMs)) return Step::PassOn;
    if (!kept && lastWord && static_cast<std::int32_t>(lastWord - heldAt) >= static_cast<std::int32_t>(kProofMs)) return Step::Keep;
    return Step::Wait;
}

struct Word {
    Kind kind = Kind::LobbyUpdate;
    std::uint32_t value = 0;        // the lobby update's state, the P2P error
    std::uint64_t user = 0;         // whom it is about (compared, never logged)
    std::uint32_t at = 0;           // GetTickCount when it came (the first of its repeats)
    std::uintptr_t self = 0;        // the object RE5's callback ran on
    std::uintptr_t table = 0;       // its vtable then (still there before RE5's handler runs on it later)
    std::uintptr_t session = 0;     // RE5's session then (net_probe's live session handle)
    std::uint32_t repeats = 0;      // the same word again while held
    std::uint32_t mark = 0;         // the caller's count of RE5's member removals when it was held
    bool kept = false;              // the partner spoke after it
    std::array<std::uint8_t, kDataSize> data{};  // the callback's data, for RE5's handler
};

enum class Taken : std::uint8_t { New, Repeat, Full };

// The words held now: a few at most (one per kind and user; the same word again only counts).
class Holder {
public:
    static constexpr std::size_t kMost = 4;

    // Full: no room (the caller lets RE5 have it now).
    Taken Take(const Word& word) {
        for (std::size_t i = 0; i < count_; ++i) {
            Word& held = words_[i];
            if (held.kind == word.kind && held.user == word.user && held.self == word.self && held.session == word.session) {
                ++held.repeats;
                held.value = word.value;
                held.data = word.data;
                return Taken::Repeat;
            }
        }
        if (count_ == kMost) return Taken::Full;
        words_[count_++] = word;
        return Taken::New;
    }

    // Steam says the player entered again: the held "left" for them leaves the holder (true when there was one, into out).
    bool TakeBack(std::uint64_t user, std::uintptr_t session, Word& out) {
        std::size_t kept = 0;
        bool found = false;
        for (std::size_t i = 0; i < count_; ++i) {
            const Word& held = words_[i];
            if (!found && held.kind == Kind::LobbyUpdate && held.user == user && held.session == session) {
                out = held;
                found = true;
            } else {
                words_[kept++] = held;
            }
        }
        count_ = kept;
        return found;
    }

    // Each tick: onStep(word, step) for every held word whose step is not Wait. PassOn and Forget leave the holder first, so
    // onStep may call RE5's handler (which may raise another callback) without the holder changing under it; Keep stays.
    template <class SessionCheck, class OnStep>
    void Tick(std::uint32_t now, std::uint32_t lastWord, SessionCheck&& sameSession, OnStep&& onStep) {
        std::array<Word, kMost> done{};
        std::array<Step, kMost> steps{};
        std::size_t doneCount = 0, kept = 0;
        for (std::size_t i = 0; i < count_; ++i) {
            Word& word = words_[i];
            const Step step = Judge(word.at, now, lastWord, sameSession(word), word.kept);
            if (step == Step::Keep) word.kept = true;
            if (step == Step::Wait || step == Step::Keep) words_[kept++] = word;
            if (step != Step::Wait) {
                done[doneCount] = word;
                steps[doneCount++] = step;
            }
        }
        count_ = kept;
        for (std::size_t i = 0; i < doneCount; ++i) onStep(done[i], steps[i]);
    }

    std::size_t Count() const { return count_; }
    void Clear() { count_ = 0; }

private:
    std::array<Word, kMost> words_{};
    std::size_t count_ = 0;
};

}  // namespace rmre5::online_steam_word
