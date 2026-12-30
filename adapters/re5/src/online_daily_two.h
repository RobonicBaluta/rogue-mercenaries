// DAILY FOR TWO (2026-12-20, the Online: Next Moves workshop: o-daily "later", D1 "pair": "The day also draws a second
// character and outfit for the partner seat (never the same one). Each of you wears yours and plays the day's perks for
// them." A co-op daily is its own try, apart from the solo one). The host turns it on in ONLINE CO-OP; its lobby publishes
// the day as digits ("20261220", online_sessions SetHostDaily / HostLobbyDaily) and each PC plans the day from its own
// content (the handshake's content hash makes the two the same): the host plays the day's own character and outfit, the
// guest the partner's, each with the day's perks for it, on the day's first map and length, at no Ascension. Each PC
// counts its own try once the first arena starts (RunController::CountCoopDaily) and keeps its own result
// (Profile::coop_daily, banked with the online run). No game pointers: tests/test_daily_two.cpp.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "online_character_pick.h"
#include "rm/content.h"
#include "rm/daily.h"

namespace rmre5::online_daily {

// The lobby's value of a day: its digits ("2026-12-20" -> 20261220), 0 for no day or one that names none.
inline std::uint32_t LobbyValue(std::string_view date) {
    if (!rm::ValidDailyDate(date)) return 0;
    std::uint32_t value = 0;
    for (const char c : date) {
        if (c >= '0' && c <= '9') value = value * 10 + static_cast<std::uint32_t>(c - '0');
    }
    return value;
}

// A lobby value's day ("2026-12-20"), "" for 0 or a value that names no day.
inline std::string DateOf(std::uint64_t value) {
    if (value < 19700101 || value > 99991231) return {};
    const std::string digits = std::to_string(value);
    const std::string date = digits.substr(0, 4) + "-" + digits.substr(4, 2) + "-" + digits.substr(6, 2);
    return rm::ValidDailyDate(date) ? date : std::string();
}

// P1 and P3 share the first pick. A guest without an assigned seat previews the second pick.
inline bool FirstPick(bool host, int runSeat) { return host || runSeat == 2; }

// An arrival or departure before READY can change a guest's pick without changing the day or role.
struct LobbySkinKey {
    std::string day;
    bool host = false;
    std::uint64_t continuation = 0;
    bool first = false;
    bool operator==(const LobbySkinKey&) const = default;
};
class LobbySkinCache {
public:
    template<class Load>
    const std::string& Get(const LobbySkinKey& pick, Load load) {
        if (!key_ || *key_ != pick) {
            skin_ = load(pick.first);
            key_ = pick;
        }
        return skin_;
    }
private:
    std::optional<LobbySkinKey> key_;
    std::string skin_;
};

// The seat a PC plays in the day's run. No pick on a day without a partner.
inline std::optional<OnlinePick> SeatOf(const rm::DailyPlan& plan, bool host) {
    if (!plan.has_partner()) return std::nullopt;
    return host ? OnlinePick{plan.character_id, plan.skin_id} : OnlinePick{plan.partner_character_id, plan.partner_skin_id};
}

// That seat's perks (Style, Supply, Support; empty without the day's fixed perks).
inline const std::vector<std::string>& SeatPerks(const rm::DailyPlan& plan, bool host) {
    return host ? plan.perks : plan.partner_perks;
}

// The costume slot a character's outfit wears in RE5's lobby (-1: no such outfit).
inline int CostumeOf(const rm::Content& content, const OnlinePick& pick) {
    const rm::CharacterDef* def = content.FindCharacter(pick.character);
    const rm::SkinDef* skin = def != nullptr ? rm::FindSkin(*def, pick.skin) : nullptr;
    if (skin == nullptr) return -1;
    return static_cast<int>(skin->costume_index >= 0 ? skin->costume_index : def->costume_index);
}

// The local player's pick at the arena's startup in a day's run: the seat's, when the player's class shows it (the costume
// WearLobbyPick put on). A character this profile has not opened is the day's to lend, as the solo daily's is, so the
// menu's gates (PickOnlineCharacter's) are not asked; the host's session checks the pair against the day
// (HostSession::SetDaily).
inline std::optional<OnlinePick> PickDaily(const rm::Content& content, std::string_view classCharacter, const OnlinePick& seat,
                                           std::string& why) {
    if (classCharacter.empty()) {
        why = "the player's class names no character";
        return std::nullopt;
    }
    if (CostumeOf(content, seat) < 0) {
        why = "the day's " + seat.character + " (" + seat.skin + ") is no outfit of this version";
        return std::nullopt;
    }
    if (!ClassShows(content, classCharacter, seat.character, seat.skin)) {
        why = "the player's class shows " + std::string(classCharacter) + ", not the day's " + seat.character;
        return std::nullopt;
    }
    return seat;
}

// Whether a PC can still play the day's co-op daily (its own try), and the lobby's words when it cannot.
inline constexpr const char* kPlayedNote = "You played today's co-op daily: LEAVE";

// The lobby's chip: "DAILY FOR TWO   20 DEC 2026".
inline std::string Chip(std::string_view date) { return "DAILY FOR TWO   " + rm::DailyLabel(date); }

}  // namespace rmre5::online_daily
