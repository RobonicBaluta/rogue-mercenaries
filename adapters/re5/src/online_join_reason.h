#pragma once

// A failed join that says why (desk online-2, the Online: The Next Things workshop's o-why, 2026-12-19: "The player sees the
// reason a join or a start failed: THE HOST HAS 0.3.9G, YOU HAVE 0.3.9B (UPDATE IN ROGUE LAUNCHER), THE LOBBY IS FULL, YOUR
// PARTNER HAS NO ROGUE MERCENARIES, NO ANSWER FROM THE HOST. Today most reasons only reach the log."). The words only, with
// no game call, so the tests run them; the adapter shows them on the player's screen where each failure is noticed.

#include <string>
#include <string_view>

#include "rm/launcher.h"

namespace rmre5::joinreason {

// Steam's LobbyEnter_t m_EChatRoomEnterResponse (EChatRoomEnterResponse).
enum EnterResponse : int {
    kEntered = 1,
    kDoesntExist = 2,
    kNotAllowed = 3,
    kFull = 4,
    kError = 5,
    kBanned = 6,
    kLimited = 7,
    kClanDisabled = 8,
    kCommunityBan = 9,
    kMemberBlockedYou = 10,
    kYouBlockedMember = 11,
    kRatelimitExceeded = 15,
};

// Why Steam did not let this player into the lobby (empty: it did, or nothing known).
inline std::string EnterRefused(int response) {
    switch (response) {
        case kEntered:
        case -1: return {};
        case kDoesntExist: return "The lobby is gone: its host left or started.";
        case kFull: return "The lobby is full.";
        case kLimited: return "Steam doesn't let a limited account join lobbies.";
        case kRatelimitExceeded: return "Too many tries: wait a minute and try again.";
        case kMemberBlockedYou:
        case kYouBlockedMember: return "Steam blocks one of you from the other's lobby.";
        case kNotAllowed:
        case kBanned:
        case kCommunityBan:
        case kClanDisabled: return "Steam did not let you into that lobby.";
        default: return "Steam could not enter the lobby (answer " + std::to_string(response) + ").";
    }
}

// Two Rogue versions apart: which one updates. `theirs` the other player's ("the host" or "your partner"), `ours` this one's.
inline std::string VersionsApart(std::string_view who, std::string_view theirs, std::string_view ours) {
    if (theirs.empty() || ours.empty() || theirs == ours) return {};
    const int order = rm::launcher::CompareVersions(theirs, ours);
    std::string text = std::string(who) + " has " + std::string(theirs) + ", you have " + std::string(ours) + ": ";
    text += order > 0 ? "update in Rogue Launcher." : order < 0 ? "they update in Rogue Launcher." : "play the same version.";
    return text;
}

// The same version with other gameplay files or another adapter (a test build, edited configs).
inline std::string FilesApart(std::string_view who) {
    return std::string(who) + " has the same version with other game files (a test build or edited configs): you can't play together.";
}

// A lobby's build value without a rejoin's run after it (online_rejoin::RejoinTag adds "-" and 16 hex digits to the plain
// value, which has two dashes of its own).
inline std::string PlainBuild(std::string_view tag) {
    std::size_t dashes = 0;
    for (std::size_t i = 0; i < tag.size(); ++i)
        if (tag[i] == '-' && ++dashes == 3) return std::string(tag.substr(0, i));
    return std::string(tag);
}

// Whether the host's lobby (its build value) plays with this build's: the words when it doesn't for another reason than the
// version (that one says VersionsApart from the hello), else empty. Nothing known: empty.
inline std::string BuildsApart(std::string_view who, std::string_view theirs, std::string_view ours, bool sameVersion) {
    if (theirs.empty() || ours.empty() || !sameVersion) return {};
    return PlainBuild(theirs) == ours ? std::string() : FilesApart(who);
}

inline constexpr char kNoAnswer[] = "No answer from the host: the join timed out.";
inline constexpr char kSearchNoAnswer[] = "Steam's lobby search did not answer: try again.";
inline constexpr char kPartnerNoMod[] = "Your partner has no Rogue Mercenaries: the arena won't start with them. LEAVE and host again "
                                         "to free the seat.";

// The words a join that failed at RE5's own error dialog shows: Steam's answer when one came, else that the host's game
// did not answer.
inline std::string JoinFailed(int enterResponse) {
    std::string why = EnterRefused(enterResponse);
    return why.empty() ? std::string("The join failed: the host's game did not answer.") : "The join failed. " + why;
}

}  // namespace rmre5::joinreason
