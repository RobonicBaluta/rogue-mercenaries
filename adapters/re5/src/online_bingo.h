#pragma once

// Project Bingo online (2026-12-25, desk project-bingo-online; the user's answers on https://claude.ai/artifact/P2KyJvVkshUvBDksrEDrPa:
// parts "all", partner "both", climb "either", view "nothing", lobby "chips", extras "browse" + "feat", when "now"): Los
// Iluminados, the Bella Sisters and El Gigante in an online run, "only what both PCs run". The plain rules, no game memory:
// - each PC's word in the lobby (its member value): the version of Project Bingo it runs and the parts it may run online;
// - what both run (Shared): the same version, the parts both may, El Gigante only with V3 on both (V2 cannot share his climb);
// - the lobby's chip and the line under each player, MOD SETTINGS' line, BROWSE HOSTS' tag;
// - the class ids RE5's own enemy message (event 6) carries for the mod's enemies, and a Zealot's weapon across it;
// - the stock classes and weapons a part needs loaded with its stage on both PCs.
// bingo_units.h makes the enemies; online_bingo.inc is the game's side.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rm/common.h"
#include "rm/project_bingo.h"

namespace rmre5::online_bingo {

// ---- the parts as bits (the lobby's value, the intermission view's extras, the readiness pulse) ------------------------
inline constexpr std::uint8_t kCult = 1, kSisters = 2, kGiant = 4, kAll = 7;
// The Zealots among the Majini (rm::bingo::kZealots; the "Los Iluminados on every map" workshop, 2026-12-25): the view's
// extras only, the next arena's part. They are the cult's files: the lobby and the guest's pulse say those (kCult).
inline constexpr std::uint8_t kZealots = 8;

inline std::uint8_t BitOf(std::string_view part) {
    return part == rm::bingo::kCult      ? kCult
           : part == rm::bingo::kSisters ? kSisters
           : part == rm::bingo::kGiant   ? kGiant
           : part == rm::bingo::kZealots ? kZealots
                                         : 0;
}
inline std::string_view PartOf(std::uint8_t bit) {
    return bit == kCult      ? rm::bingo::kCult
           : bit == kSisters ? rm::bingo::kSisters
           : bit == kGiant   ? rm::bingo::kGiant
           : bit == kZealots ? rm::bingo::kZealots
                             : std::string_view();
}
inline rm::StringSet Parts(std::uint8_t bits) {
    rm::StringSet out;
    for (const std::uint8_t b : {kCult, kSisters, kGiant})
        if (bits & b) out.insert(std::string(PartOf(b)));
    return out;
}
inline std::uint8_t Bits(const rm::StringSet& parts) {
    std::uint8_t out = 0;
    for (const std::string& p : parts) out = static_cast<std::uint8_t>(out | BitOf(p));
    return out;
}
// "cult sisters giant"; "zealots"; "none".
inline std::string Names(std::uint8_t bits) {
    std::string out;
    for (const std::uint8_t b : {kCult, kSisters, kGiant, kZealots})
        if (bits & b) out += (out.empty() ? "" : " ") + std::string(PartOf(b));
    return out.empty() ? std::string("none") : out;
}

// ---- each PC's word in the lobby -----------------------------------------------------------------------------------------
// `version`: "V3", "V2", "X" (a version this mod does not know), empty when Project Bingo does not run here. `parts`: what it
// may run online (OnlineParts).
struct Status {
    std::string version;
    std::uint8_t parts = 0;
    bool operator==(const Status&) const = default;
    [[nodiscard]] bool Runs() const { return !version.empty(); }
};

// The short name of a version (bingo_versions.h's names: "V2 \"Build 177\"", "V3"); "X" for one not known.
inline std::string VersionCode(std::string_view name) {
    if (name.empty()) return "X";
    const std::size_t space = name.find(' ');
    std::string code(name.substr(0, space));
    if (code.size() > 4) code = code.substr(0, 4);
    return code;
}

// What of it this PC may run online: what it may run at all (bingounits::Possible), El Gigante only with V3 (V2 has no shared
// climb; another version's Giant is not known), nothing of a version not known.
inline std::uint8_t OnlineParts(std::string_view version, std::uint8_t possible) {
    if (version.empty() || version == "X") return 0;
    std::uint8_t out = static_cast<std::uint8_t>(possible & kAll);
    if (version != "V3") out = static_cast<std::uint8_t>(out & ~kGiant);
    return out;
}

// The member value: "" (not running), "V3:7".
inline std::string Encode(const Status& s) {
    if (!s.Runs()) return {};
    return s.version + ":" + std::to_string(static_cast<unsigned>(s.parts & kAll));
}
// nullopt: malformed (an older build's or another's); a Status that does not run for "".
inline std::optional<Status> Decode(std::string_view v) {
    if (v.empty()) return Status{};
    const std::size_t colon = v.find(':');
    if (colon == std::string_view::npos || colon == 0 || colon > 4 || colon + 2 != v.size()) return std::nullopt;
    const char d = v[colon + 1];
    if (d < '0' || d > '7') return std::nullopt;
    for (std::size_t i = 0; i < colon; ++i) {
        const char c = v[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return std::nullopt;
    }
    return Status{std::string(v.substr(0, colon)), static_cast<std::uint8_t>(d - '0')};
}

// What both PCs run: the same version and the parts both may (each one's OnlineParts already leaves El Gigante to V3).
inline std::uint8_t Shared(const Status& a, const Status& b) {
    if (!a.Runs() || !b.Runs() || a.version != b.version) return 0;
    return static_cast<std::uint8_t>(a.parts & b.parts & kAll);
}

// ---- the lobby's words (the user's "chips": a chip, and a line under each player) -----------------------------------------
// The chip: "PROJECT BINGO V3" when both run some of it; "PROJECT BINGO: NOT THIS RUN" when one of them has it and nothing of it
// can come; "" when neither has it (no chip). `guest` nullopt: no partner yet (the host's own chip as it would be alone).
inline std::string Chip(const Status& host, const std::optional<Status>& guest) {
    if (!guest) return host.Runs() && host.parts ? "PROJECT BINGO " + host.version : std::string();
    if (Shared(host, *guest)) return "PROJECT BINGO " + host.version;
    return host.Runs() || guest->Runs() ? "PROJECT BINGO: NOT THIS RUN" : std::string();
}
// The line under a player: "V3 READY", or what is missing (`other`: the partner's word, nullopt before one).
inline std::string Line(const Status& self, const std::optional<Status>& other) {
    if (!self.Runs()) return other && other->Runs() ? "NOT INSTALLED" : std::string();
    if (self.version == "X") return "UNKNOWN VERSION";
    if (other && other->Runs() && other->version != self.version) return self.version + ", PARTNER " + other->version;
    const std::uint8_t want = self.version == "V3" ? kAll : static_cast<std::uint8_t>(kCult | kSisters);
    const std::uint8_t missing = static_cast<std::uint8_t>(want & ~self.parts);
    if (!missing) return self.version == "V3" ? "V3 READY" : self.version + " READY, NO EL GIGANTE";
    if (missing == kCult) return "NO 4GB PATCH: NO ZEALOTS";
    std::string out = self.version + ":";
    if (missing & kCult) out += " NO ZEALOTS";
    if (missing & kSisters) out += " NO SISTERS";
    if (missing & kGiant) out += " NO EL GIGANTE";
    return out;
}
// MOD SETTINGS' PROJECT BINGO line, after what it says of the mod itself: "ONLINE READY (V3)", or why not. `possible`: what it
// may run at all here; `largeAddress`: the 4GB Patch.
inline std::string SettingsOnline(std::string_view version, std::uint8_t possible, bool largeAddress) {
    if (version.empty()) return {};
    if (version == "X") return "NOT ONLINE (VERSION NOT KNOWN)";
    const std::uint8_t online = OnlineParts(version, possible);
    if (online == kAll) return "ONLINE READY (" + std::string(version) + ")";
    if (version != "V3" && (online & (kCult | kSisters)) == (kCult | kSisters)) return std::string(version) + ": NO EL GIGANTE ONLINE";
    if (!(online & kCult) && !largeAddress) return "NO 4GB PATCH: NO ZEALOTS ONLINE";
    if (!online) return "NOT ONLINE";
    return "ONLINE: " + Names(online);
}
// BROWSE HOSTS' tag on the host's row (the user's "browse"): "BINGO V3" when the host runs some of it online; "".
inline std::string BrowseTag(const Status& host) { return host.Runs() && host.parts ? "BINGO " + host.version : std::string(); }

// ---- who climbed El Gigante (GIANT SLAYERS) -----------------------------------------------------------------------------
// V3's climb record names its rider by RE5's own player slot (0..3, research/re5-engine-map.md "V3's climb record"), the
// numbering of game work's slots (+0x578 the host's, +0x574 this PC's: online_costume::SeatsAtSetup), not the Steam session's
// member numbers (the second read, 2026-12-25). `riders`: a bit per slot.
struct Climbers {
    bool host = false;
    bool guest = false;
};
inline Climbers ClimbersOf(std::uint8_t riders, int hostSlot, int guestSlot) {
    const auto rode = [riders](int slot) { return slot >= 0 && slot <= 3 && ((riders >> slot) & 1u) != 0; };
    if (hostSlot == guestSlot) return {};
    return {rode(hostSlot), rode(guestSlot)};
}

// The host's word as lobby-level digits (Steam's lobby values the search reads are digits only here): the version's number
// times ten plus the parts ("37" V3 with all; "0x" a version not known); "" when it runs none.
inline std::string LobbyDigits(const Status& s) {
    if (!s.Runs()) return {};
    int number = 0;
    if (s.version.size() >= 2 && s.version[0] == 'V') {
        for (std::size_t i = 1; i < s.version.size() && number < 100; ++i) {
            const char c = s.version[i];
            if (c < '0' || c > '9') { number = 0; break; }
            number = number * 10 + (c - '0');
        }
    }
    if (number >= 100) number = 0;
    return std::to_string(number * 10 + (s.parts & kAll));
}
inline Status FromLobbyDigits(std::string_view digits) {
    if (digits.empty() || digits.size() > 3) return {};
    int value = 0;
    for (const char c : digits) {
        if (c < '0' || c > '9') return {};
        value = value * 10 + (c - '0');
    }
    if (value % 10 > kAll) return {};
    const int number = value / 10;
    return Status{number > 0 ? "V" + std::to_string(number) : std::string("X"), static_cast<std::uint8_t>(value % 10)};
}

// ---- RE5's enemy message (event 6) --------------------------------------------------------------------------------------
// The host's dynamic enemy crosses as its class's id (DTI +0x20: packet bytes 0x14, 0x0A..0x0B, 0x15). The mod's own classes
// are copies of the stock ones with their ids, so the partner's game made a plain Majini, Chainsaw Majini or giant from it.
// Its own ones carry these ids instead, none of the game's (its table at 0x012386A0 holds none of them: the dump, 2026-12-25;
// checked again in game before the first use): this mod's receiver makes the mod's class for them, and a game without it
// makes nothing.
inline constexpr std::uint32_t kNetClassBase = 0x7F524200;  // "\x7FRB" and the form's number
inline constexpr std::string_view kForms[] = {rm::bingo::kZealot, rm::bingo::kLeader, rm::bingo::kSisterA, rm::bingo::kSisterB,
                                              rm::bingo::kElGigante};
inline std::uint32_t NetClass(std::string_view form) {
    for (std::size_t i = 0; i < std::size(kForms); ++i)
        if (kForms[i] == form) return kNetClassBase + static_cast<std::uint32_t>(i) + 1u;
    return 0;
}
inline std::string_view FormOf(std::uint32_t id) {
    if (id <= kNetClassBase || id > kNetClassBase + std::size(kForms)) return {};
    return kForms[id - kNetClassBase - 1u];
}
inline std::string_view PartOfForm(std::string_view form) {
    if (form == rm::bingo::kZealot || form == rm::bingo::kLeader) return rm::bingo::kCult;
    if (form == rm::bingo::kSisterA || form == rm::bingo::kSisterB) return rm::bingo::kSisters;
    if (form == rm::bingo::kElGigante) return rm::bingo::kGiant;
    return {};
}
// The packet's class id bytes: +0x14 the top byte, +0x0A..0x0B the middle (little endian), +0x15 the low byte.
inline void PutClass(std::uint8_t* packet, std::uint32_t id) {
    packet[0x14] = static_cast<std::uint8_t>(id >> 24);
    packet[0x0A] = static_cast<std::uint8_t>(id >> 8);
    packet[0x0B] = static_cast<std::uint8_t>(id >> 16);
    packet[0x15] = static_cast<std::uint8_t>(id);
}
inline std::uint32_t ClassIn(const std::uint8_t* packet) {
    return static_cast<std::uint32_t>(packet[0x14]) << 24 | static_cast<std::uint32_t>(packet[0x0B]) << 16 |
           static_cast<std::uint32_t>(packet[0x0A]) << 8 | packet[0x15];
}

// A Zealot's weapon: the mod's scythe (0x52453501) and flail (0x52453502) cross as their low 16 bits, which RE5's receiver
// puts in the item category 0x70000 (0x73501, no weapon of the game's); the partner's copy takes them back.
inline constexpr std::uint32_t kZealotArmHigh = 0x52450000;
inline bool ZealotArm(std::int64_t arm) { return (arm & ~static_cast<std::int64_t>(0xFF)) == 0x52453500; }
inline std::uint32_t RestoreArm(std::uint32_t arm) {
    return (arm & 0xFFFF0000u) == 0x70000u && (arm & 0xFF00u) == 0x3500u ? kZealotArmHigh | (arm & 0xFFFFu) : arm;
}

// ---- what a part needs loaded with its stage (both PCs; solo's UpdatePreloads too) ----------------------------------------
// A Zealot is uEm10's with Nightmares' Majini's moves (uEm14); the scythe and the flail take the game's axe and mace arms
// (0x7015F, 0x70151, 0x70168). The Sisters are uEm22's. El Gigante is his arena's boss (uEm45, loaded as its boss).
// The Zealots among the Majini (kZealots) need the cult's.
inline std::vector<std::string> StageClasses(std::uint8_t bits) {
    std::vector<std::string> out;
    if (bits & (kCult | kSisters | kZealots)) out.push_back("uEm10");
    if (bits & (kCult | kZealots)) out.push_back("uEm14");
    if (bits & kSisters) out.push_back("uEm22");
    return out;
}
inline std::vector<std::int64_t> StageArms(std::uint8_t bits) {
    if (!(bits & (kCult | kZealots))) return {};
    return {0x7015F, 0x70151, 0x70168};
}

}  // namespace rmre5::online_bingo
