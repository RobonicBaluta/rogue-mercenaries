#pragma once

// QOL Fixes (QOL.dll, "Resident Evil 5 - QOL", the version of 26/10/31; Enhanced Movement 4.0 shows its settings) held off in
// Rogue runs as Enhanced Movement is (em_limits.h). The "Enhanced Movement in runs" workshop
// (https://claude.ai/artifact/5Az4uLtpqPjQiEgTJM8z5P), answered 2026-12-23: QOL's game switches "Off in runs"; the user,
// 2026-12-24: "whatever I said in the questionnaire goes". The user sent its download for this (E:\Descargas, "RE5 QOL 261031.zip").
//
// QOL reads QOL.ini once, at the game's start (GetPrivateProfileStringW), and writes its changes straight into the game's code
// then, the game's thread suspended; nothing of it reads a switch again. So a run puts the game's own bytes back where one of its
// game switches changed them, and QOL's bytes back after the run. Read statically (2026-12-24; scripts/qol_switch_sites.py runs
// its two startup functions, 0x100066F0 and 0x100010E0, in an emulator over the game's dump with every switch off and with each
// on, and prints what each one writes):
//   SkipDyingState           a jump in the player's dying handler (0x00B79CE0): outside the campaign it returns before the
//                            dying state (EM's own words: "This changes gameplay, rather than only hiding the dying HUD")
//   ProDyingBarOverride      the dying bar's length on Professional (0x00B65170), one of two choices
//   DisableInventoryReloads  the inventory's reload drop refused
//   ExtraAICommands          three branches of the partner's orders
//   RE4MercsScoring          the Mercenaries score table and its bonuses (the game's own score; Rogue's boards do not read it)
//   FourPlayerMercs          the Mercenaries setup (four players present: the flow Rogue's autopilot drives each arena), the
//                            players counted, the both-down and dying checks, the HUD and the lobby for four
// The rest of QOL stays in runs: its fixes, its look, its controls, its unlocks, its aim while reloading.
//
// A site is QOL's when its bytes are the ones QOL writes, its jumps and pointers going into QOL.dll wherever it was loaded (in the
// version Rogue was checked with, to the very places; in another one, anywhere in it). A switch whose sites are all as QOL leaves
// them with the switch off is off. One with a site that is neither (another mod's jump, another QOL's) is left alone, and said so.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "plugin_mods.h"

namespace rmre5::qollimits {

// ---- where its switches write ----------------------------------------------------------------------------------------

/// One place in the game a switch of QOL's writes. Patterns are hex bytes, "J:<rva>" a jump's or call's four bytes going to
/// QOL.dll + rva, "P:<rva>" a pointer to QOL.dll + rva, "@<address>" the four bytes at that address of the game (a pointer into
/// QOL.dll that QOL itself put there).
struct Site {
    std::uint32_t at;
    std::string_view game;       // the game's own bytes
    std::string_view qol;        // QOL's with the switch on
    std::string_view qol2 = {};  // another choice of QOL's ("" none)
    std::string_view off = {};   // QOL's with the switch off, when not the game's own: what a run puts there ("" the game's)
    std::string_view alt = {};   // QOL's with the switch off and another of its switches on, whose byte is at QOL.dll + altWhen
    std::uint32_t altWhen = 0;   // (the checked version: a run puts `alt` there while that byte is not 0; another, `off`)
};

inline constexpr Site kSites[] = {
    {0x00717065, "E8 16 BE 52 00", "EB 07 90 90 90"},
    {0x0071C9E9, "74", "EB"},
    {0x0071CDB4, "75 31", "90 90"},
    {0x0071CDE1, "C0 BB 0C 01", "P:104E8"},
    {0x007227EF, "7E", "EB"},
    {0x0072443F, "74 04", "90 90"},
    {0x00785E58, "A1 A4 40 23 01 8B 88 2C 04 01 00", "BA 01 00 00 00 EB 0D 90 90 90 90"},
    {0x0078799E, "FF FF FF FF", "00 00 00 00"},
    {0x007B7509, "74", "EB"},
    // The Mercenaries archives ("MerceResource", "Merce2Resource"). UnitedTitleScreen (its byte at +0x24742) puts its own jump
    // on the second push (Merce2TitleResource loaded too); four-player Mercenaries' jumps go over both.
    {0x007D4EB5, "68 B8 45 F6 00 EB 13 68 98 45 F6 00", "E9 J:104DC EB 13 E9 J:104D0", {}, {}, "68 B8 45 F6 00 EB 13 E9 J:24288", 0x24742},
    {0x007E95EE, "39 5A 58 74 54", "E9 J:102D4"},
    {0x009F0995, "75", "EB"},
    {0x009F8F7B, "8B 80 2C 04 01 00", "E9 J:10450 90"},
    {0x00A13B70, "83 78 58 01 8D AE 28 06 00 00", "E9 J:10424 90 90 90 90 90"},
    {0x00A158AB, "83 78 58 01 75 05", "E9 J:10400 90"},
    {0x00A167C6, "83 78 58 01", "EB 04 90 90"},
    {0x00A168E5, "8B 8A 2C 04 01 00", "EB 0A 90 90 90 90"},
    // The lobby's layout for four: with the switch off QOL names its own there instead (the same pointer it puts at 0x00A4B314).
    {0x00A4B717, "68 74 9D FA 00", "E9 J:102F8", {}, "68 @00A4B314"},
    {0x00A4B98A, "B9 09 00 00 00", "E9 J:10350"},
    {0x00A4C1F0, "A1 A4 40 23 01", "56 8B F1 EB 0F"},
    {0x00A4C80A, "8B 86 A4 05 00 00", "E9 J:10484 90"},
    {0x00A4CAFB, "8B 86 A4 05 00 00", "E9 J:1031C 90"},
    {0x00A4DB5D, "83 79 58 01 75 E9", "E9 J:10384 90"},
    {0x00A4DD89, "6A 60 68 3C A3 FA 00", "E9 J:103B8 90 90"},
    {0x00B651FA, "8B 82 2C 04 01 00", "EB 1B 90 90 90 90", "EB 11 90 90 90 90"},
    {0x00B79DAE, "8B 0D DC 27 1B 01", "E9 J:0FD28 90"},
    {0x00B79FA2, "39 59 58 74 3A", "E9 J:102B0"},
    {0x00BF7C43, "8B 0D A4 40 23 01 8B 91 2C 04 01 00 C7 82 34 06 00 00 01 00 00 00 A1 A4 40 23 01 8B 88 2C 04 01 00",
     "BA 01 00 00 00 89 90 34 06 00 00 89 90 38 06 00 00 89 90 3C 06 00 00 89 90 20 06 00 00 EB 18 90 90"},
    {0x00BF8044, "7D 7F BF 00 AC 7F", "C9 77 BF 00 EF 77"},
    {0x00C4D8AC, "7E", "EB"},
    {0x00C690F3, "75", "EB"},
    {0x00C6928E, "75", "EB"},
    {0x010CBC40, "14", "00"},
    {0x0113289A, "7E", "AB"},
    {0x011329FE, "7E", "AB"},
};
inline constexpr std::size_t kSiteCount = std::size(kSites);

enum Switch : int { kSkipDying, kProDying, kInventoryReloads, kAiCommands, kRe4Scoring, kFourPlayer, kSwitches };

/// A switch: its key in QOL.ini, the player's words, its sites (0 ends) and the sites another switch writes too (held with
/// it, not counted for whether it is on: RE4MercsScoring and FourPlayerMercs both turn two score branches into jumps).
struct SwitchInfo {
    std::string_view key;
    std::string_view words;
    std::array<std::uint32_t, 22> own;
    std::array<std::uint32_t, 2> shared;
};
inline constexpr std::array<SwitchInfo, kSwitches> kSwitchInfo = {{
    {"SkipDyingState", "skipping the dying state", {0x00B79DAE}, {}},
    {"ProDyingBarOverride", "the Professional dying time change", {0x00B651FA}, {}},
    {"DisableInventoryReloads", "no reloads from the inventory", {0x00C4D8AC}, {}},
    {"ExtraAICommands", "the extra partner orders", {0x009F0995, 0x00C690F3, 0x00C6928E}, {}},
    {"RE4MercsScoring", "RE4 scoring", {0x0071CDB4, 0x0071CDE1, 0x007227EF, 0x0072443F, 0x010CBC40}, {0x0071C9E9, 0x007B7509}},
    {"FourPlayerMercs",
     "four-player Mercenaries",
     {0x00717065, 0x00785E58, 0x0078799E, 0x007D4EB5, 0x007E95EE, 0x009F8F7B, 0x00A13B70, 0x00A158AB, 0x00A167C6, 0x00A168E5,
      0x00A4B717, 0x00A4B98A, 0x00A4C1F0, 0x00A4C80A, 0x00A4CAFB, 0x00A4DB5D, 0x00A4DD89, 0x00B79FA2, 0x00BF7C43, 0x00BF8044,
      0x0113289A, 0x011329FE},
     {0x0071C9E9, 0x007B7509}},
}};

inline int SiteIndex(std::uint32_t at) {
    for (std::size_t i = 0; i < kSiteCount; ++i) {
        if (kSites[i].at == at) return static_cast<int>(i);
    }
    return -1;
}

// ---- reading a site ----------------------------------------------------------------------------------------------------

/// QOL.dll where the game loaded it.
struct Module {
    std::uint32_t base = 0, size = 0;
    bool known = false;  // the version Rogue was checked with: its jumps and pointers go to the very places above
    [[nodiscard]] bool Holds(std::uint32_t a) const { return base != 0 && a >= base && a - base < size; }
};

/// The game's memory as the limiter reads and writes it (the adapter's guarded copies; a map in the tests).
struct Memory {
    virtual ~Memory() = default;
    virtual bool Read(std::uint32_t at, std::uint8_t* out, std::size_t n) = 0;
    /// Code or data: the page made writable for it and the processor's copy of the code refreshed.
    virtual bool Write(std::uint32_t at, const std::uint8_t* bytes, std::size_t n) = 0;
};

struct Token {
    char kind = 'b';  // 'b' a byte, 'J' a jump's four bytes, 'P' a pointer's, '@' the four bytes at `value`
    std::uint32_t value = 0;
    [[nodiscard]] std::size_t Size() const { return kind == 'b' ? 1 : 4; }
};

inline std::vector<Token> Parse(std::string_view text) {
    std::vector<Token> out;
    std::size_t i = 0;
    while (i < text.size()) {
        if (text[i] == ' ') {
            ++i;
            continue;
        }
        std::size_t end = text.find(' ', i);
        if (end == std::string_view::npos) end = text.size();
        const std::string word(text.substr(i, end - i));
        Token t;
        if (word.size() > 2 && (word[0] == 'J' || word[0] == 'P') && word[1] == ':') {
            t.kind = word[0];
            t.value = static_cast<std::uint32_t>(std::strtoul(word.c_str() + 2, nullptr, 16));
        } else if (word.size() > 1 && word[0] == '@') {
            t.kind = '@';
            t.value = static_cast<std::uint32_t>(std::strtoul(word.c_str() + 1, nullptr, 16));
        } else {
            t.value = static_cast<std::uint32_t>(std::strtoul(word.c_str(), nullptr, 16));
        }
        out.push_back(t);
        i = end;
    }
    return out;
}

inline std::size_t Length(std::string_view pattern) {
    std::size_t n = 0;
    for (const Token& t : Parse(pattern)) n += t.Size();
    return n;
}

inline std::uint32_t Dword(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) | static_cast<std::uint32_t>(p[1]) << 8 | static_cast<std::uint32_t>(p[2]) << 16 |
           static_cast<std::uint32_t>(p[3]) << 24;
}

/// Whether `bytes` (read at `at`) are `pattern`.
inline bool Fits(std::string_view pattern, std::uint32_t at, const std::vector<std::uint8_t>& bytes, const Module& qol, Memory& mem) {
    if (pattern.empty()) return false;
    std::size_t k = 0;
    for (const Token& t : Parse(pattern)) {
        if (k + t.Size() > bytes.size()) return false;
        if (t.kind == 'b') {
            if (bytes[k] != t.value) return false;
        } else {
            const std::uint32_t v = Dword(bytes.data() + k);
            std::uint32_t target = v;
            if (t.kind == 'J') target = at + static_cast<std::uint32_t>(k) + 4u + v;
            if (t.kind == '@') {
                std::uint8_t there[4] = {};
                if (!mem.Read(t.value, there, 4) || Dword(there) != v) return false;
            }
            if (!qol.Holds(target)) return false;
            if (qol.known && t.kind != '@' && target != qol.base + t.value) return false;
        }
        k += t.Size();
    }
    return k == bytes.size();
}

/// A pattern's bytes at `at` (nullopt: a pointer at "@" not into QOL.dll, or a jump or pointer of QOL's own in a version Rogue
/// was not checked with, whose places are not known).
inline std::optional<std::vector<std::uint8_t>> Bytes(std::string_view pattern, std::uint32_t at, const Module& qol, Memory& mem) {
    std::vector<std::uint8_t> out;
    for (const Token& t : Parse(pattern)) {
        if (t.kind == 'b') {
            out.push_back(static_cast<std::uint8_t>(t.value));
            continue;
        }
        std::uint32_t v = 0;
        if (t.kind == '@') {
            std::uint8_t there[4] = {};
            if (!mem.Read(t.value, there, 4) || !qol.Holds(Dword(there))) return std::nullopt;
            v = Dword(there);
        } else {
            if (!qol.known) return std::nullopt;
            v = qol.base + t.value;
            if (t.kind == 'J') v -= at + static_cast<std::uint32_t>(out.size()) + 4u;
        }
        for (int k = 0; k < 4; ++k) out.push_back(static_cast<std::uint8_t>(v >> (8 * k)));
    }
    return out;
}

/// What a run puts at a site: QOL's bytes with the site's switch off (the other switch's of `alt` when its byte says on).
inline std::optional<std::vector<std::uint8_t>> OffBytes(const Site& s, const Module& qol, Memory& mem) {
    if (!s.alt.empty() && qol.known && s.altWhen != 0) {
        std::uint8_t on = 0;
        if (!mem.Read(qol.base + s.altWhen, &on, 1)) return std::nullopt;
        if (on != 0) return Bytes(s.alt, s.at, qol, mem);
    }
    return Bytes(s.off.empty() ? s.game : s.off, s.at, qol, mem);
}

enum class Seen { Off, On, Other };

/// What a site has now: QOL's with its switch off (the game's own, mostly), QOL's with it on, or something else.
inline Seen Look(const Site& s, Memory& mem, const Module& qol, std::vector<std::uint8_t>* now = nullptr) {
    std::vector<std::uint8_t> bytes(Length(s.game));
    if (!mem.Read(s.at, bytes.data(), bytes.size())) return Seen::Other;
    if (now != nullptr) *now = bytes;
    if (Fits(s.off.empty() ? s.game : s.off, s.at, bytes, qol, mem)) return Seen::Off;
    if (!s.alt.empty() && Fits(s.alt, s.at, bytes, qol, mem)) return Seen::Off;
    if (Fits(s.qol, s.at, bytes, qol, mem) || (!s.qol2.empty() && Fits(s.qol2, s.at, bytes, qol, mem))) return Seen::On;
    return Seen::Other;
}

enum class State { Off, On, Unknown };

struct SwitchState {
    State state = State::Off;
    std::uint32_t odd = 0;  // Unknown: the first site that was neither QOL's nor the game's (or on where the rest is off)
};

/// Whether a switch is on in the game now: all its own sites QOL's (its shared ones too), all off, or neither.
inline SwitchState Survey(int sw, Memory& mem, const Module& qol) {
    const SwitchInfo& info = kSwitchInfo[static_cast<std::size_t>(sw)];
    int on = 0, off = 0;
    std::uint32_t odd = 0;
    for (const std::uint32_t at : info.own) {
        if (at == 0) break;
        const int i = SiteIndex(at);
        const Seen seen = i < 0 ? Seen::Other : Look(kSites[static_cast<std::size_t>(i)], mem, qol);
        if (seen == Seen::On) ++on;
        if (seen == Seen::Off) ++off;
        if (seen == Seen::Other && odd == 0) odd = at;
    }
    if (odd == 0 && on == 0) return {State::Off, 0};
    if (odd == 0 && off == 0) {
        for (const std::uint32_t at : info.shared) {
            if (at == 0) continue;
            const int i = SiteIndex(at);
            if (i < 0 || Look(kSites[static_cast<std::size_t>(i)], mem, qol) != Seen::On) return {State::Unknown, at};
        }
        return {State::On, 0};
    }
    if (odd == 0) {  // some on, some off: not as QOL leaves them
        for (const std::uint32_t at : info.own) {
            const int i = SiteIndex(at);
            if (at != 0 && i >= 0 && Look(kSites[static_cast<std::size_t>(i)], mem, qol) == Seen::Off) return {State::Unknown, at};
        }
    }
    return {State::Unknown, odd};
}

// ---- holding them for a run --------------------------------------------------------------------------------------------

/// What a tick did, for the log.
struct TickReport {
    bool began = false;                       // the run took hold this tick
    bool ended = false;                       // and let go
    std::vector<int> taken;                   // the switches it holds off (on began)
    std::vector<SwitchState> states;          // every switch's state when the run began (on began)
    std::vector<int> failed;                  // on, but a write failed: put back as QOL had it, not held
    std::vector<std::uint32_t> leftChanged;   // at the end: a site changed meanwhile by something else, left as it was
};

class Limiter {
public:
    [[nodiscard]] bool Holding() const { return holding_; }
    [[nodiscard]] bool Held(std::size_t site) const { return held_[site].held; }
    /// The switches this run holds off (empty between runs).
    [[nodiscard]] const std::vector<int>& Taken() const { return taken_; }

    /// Once a frame: `inRun` while a ranked Rogue run is on (this PC's player, solo or online).
    TickReport Tick(bool inRun, Memory& mem, const Module& qol) {
        TickReport r;
        if (inRun && !holding_) {
            holding_ = true;
            r.began = true;
            taken_.clear();
            // Every switch read before any is taken: RE4 scoring and four players share two places.
            for (int sw = 0; sw < kSwitches; ++sw) r.states.push_back(Survey(sw, mem, qol));
            for (int sw = 0; sw < kSwitches; ++sw) {
                if (r.states[static_cast<std::size_t>(sw)].state != State::On) continue;
                if (Take(sw, mem, qol)) {
                    r.taken.push_back(sw);
                    taken_.push_back(sw);
                } else {
                    r.failed.push_back(sw);
                }
            }
            // A switch left on (a write failed) keeps the places it shares as QOL has them with it on, even where the other
            // switch took them: RE4 scoring off and four players on is QOL's own jump in both.
            for (const int sw : r.failed) {
                for (const std::uint32_t at : kSwitchInfo[static_cast<std::size_t>(sw)].shared) {
                    const int i = at == 0 ? -1 : SiteIndex(at);
                    if (i < 0) continue;
                    Hold& h = held_[static_cast<std::size_t>(i)];
                    if (h.held && mem.Write(at, h.saved.data(), h.saved.size())) h.held = false;
                }
            }
        } else if (!inRun && holding_) {
            holding_ = false;
            r.ended = true;
            taken_.clear();
            for (std::size_t i = 0; i < kSiteCount; ++i) {
                Hold& h = held_[i];
                if (!h.held) continue;
                h.held = false;
                std::vector<std::uint8_t> now(h.put.size());
                if (!mem.Read(kSites[i].at, now.data(), now.size()) || now != h.put ||
                    !mem.Write(kSites[i].at, h.saved.data(), h.saved.size())) {
                    r.leftChanged.push_back(kSites[i].at);
                }
            }
        }
        return r;
    }

private:
    struct Hold {
        bool held = false;
        std::vector<std::uint8_t> saved;  // QOL's bytes, put back after the run
        std::vector<std::uint8_t> put;    // what the run wrote
    };

    // A switch's sites (its shared ones too) to what QOL has with the switch off. False: a write failed (those written put back).
    bool Take(int sw, Memory& mem, const Module& qol) {
        const SwitchInfo& info = kSwitchInfo[static_cast<std::size_t>(sw)];
        std::vector<std::uint32_t> places(info.own.begin(), info.own.end());
        places.insert(places.end(), info.shared.begin(), info.shared.end());
        std::vector<std::size_t> mine;  // not held yet (a shared one another switch took is held already)
        for (const std::uint32_t at : places) {
            const int i = at == 0 ? -1 : SiteIndex(at);
            if (i >= 0 && !held_[static_cast<std::size_t>(i)].held) mine.push_back(static_cast<std::size_t>(i));
        }
        std::vector<std::size_t> done;
        for (const std::size_t i : mine) {
            const Site& s = kSites[i];
            std::vector<std::uint8_t> now;
            const std::optional<std::vector<std::uint8_t>> put = OffBytes(s, qol, mem);
            const bool ok = Look(s, mem, qol, &now) == Seen::On && put && put->size() == now.size() && mem.Write(s.at, put->data(), put->size());
            if (!ok) {
                for (const std::size_t d : done) {
                    (void)mem.Write(kSites[d].at, held_[d].saved.data(), held_[d].saved.size());
                    held_[d].held = false;
                }
                return false;
            }
            held_[i] = {true, now, *put};
            done.push_back(i);
        }
        return true;
    }

    std::array<Hold, kSiteCount> held_{};
    std::vector<int> taken_;
    bool holding_ = false;
};

// ---- its version ---------------------------------------------------------------------------------------------------------

/// The version Rogue was checked with, by its DLL's link time and image size: "26/10/31" (the date QOL's own strings give it,
/// "QOL 26/10/31"), or "" (another).
inline std::string_view KnownVersion(std::uint32_t linkTime, std::uint32_t imageSize) {
    if (linkTime == 0x6AE65552u && imageSize == 0x28000u) return "26/10/31";
    return {};
}

inline std::string VersionId(std::uint32_t linkTime, std::uint32_t imageSize) {
    if (const std::string_view known = KnownVersion(linkTime, imageSize); !known.empty()) return std::string(known);
    char buf[40];
    std::snprintf(buf, sizeof(buf), "new %08X %X", static_cast<unsigned>(linkTime), static_cast<unsigned>(imageSize));
    return buf;
}

/// The switches named, in the player's words ("RE4 scoring and four-player Mercenaries").
inline std::string Words(const std::vector<int>& switches) {
    std::string out;
    for (std::size_t i = 0; i < switches.size(); ++i) {
        out += (i == 0 ? "" : i + 1 == switches.size() ? " and " : ", ") +
               std::string(kSwitchInfo[static_cast<std::size_t>(switches[i])].words);
    }
    return out;
}

// ---- the adapter's side (qol_limits.cpp) -----------------------------------------------------------------------------------

/// What MOD SETTINGS and the run's note say of it.
struct Status {
    bool loaded = false;      // QOL.dll is in the game
    bool read = false;        // and its headers could be read (false: nothing of it is limited)
    std::string version;      // VersionId
    bool known = false;       // the version Rogue was checked with
    std::vector<int> on;      // the switches on in the game now (QOL.ini); during a run the ones it holds off
    std::vector<int> unknown; // switches not limited: a site neither QOL's nor the game's (during a run: or a write failed)
    bool holding = false;     // a run holds them now
};

/// MOD SETTINGS' line for it, after "QOL FIXES   " (the MODS tab, while QOL.dll is in the game; the workshop's "notice: both",
/// a note in the run and the MODS line).
struct Line {
    std::string value;
    std::string help;
    bool problem = false;  // something Rogue could not limit
};

inline Line Judge(const Status& s) {
    Line l;
    const std::string newer = s.known ? "" : "A version Rogue was not checked with. ";
    if (!s.read) {
        l.value = "NOT LIMITED";
        l.problem = true;
        l.help = pluginmods::WrapHelp("Its file could not be read: its game switches stay as its QOL.ini says, in runs too. Send the "
                                      "adapter.log from the logs folder.",
                                      46);
    } else if (!s.unknown.empty()) {
        l.value = s.known ? "NOT ALL LIMITED" : "NEW VERSION";
        l.problem = true;
        l.help = pluginmods::WrapHelp(newer + "In Rogue runs " + Words(s.unknown) +
                                          " could not be turned off. Send the adapter.log from the logs folder.",
                                      46);
    } else {
        l.value = s.known ? "LIMITED IN RUNS" : "NEW VERSION";
        if (s.on.empty()) {
            l.help = pluginmods::WrapHelp(newer + "None of its game switches are on in QOL.ini. One turned on is off in ranked runs; "
                                                  "its fixes stay.",
                                          46);
        } else {
            l.help = pluginmods::WrapHelp(newer + "In ranked runs these are off: " + Words(s.on) +
                                              ". Its fixes stay. UNRANKED runs (RUN LENGTH) keep all of it.",
                                          46);
        }
    }
    return l;
}

/// Whether the limiter holds this frame: what is wanted (a ranked run, Rogue's online menus) once no stage is up, else as it was.
/// In a stage the game's units and cockpits run on its worker threads through these places, and four players' are the arena's
/// set-up: a run's hold starts in the menus before its first arena and ends once its last is gone.
inline bool HoldNow(bool held, bool wanted, bool stageUp) { return stageUp ? held : wanted; }

/// Once a frame from the mod's tick (`inRun`: a ranked Rogue run of this PC's player, as Enhanced Movement's).
TickReport Drive(bool inRun);
/// Looks at the game's code again (MOD SETTINGS): which switches are on, which could not be read.
Status Current();

}  // namespace rmre5::qollimits
