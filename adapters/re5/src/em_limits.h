#pragma once

// Enhanced Movement limited in Rogue runs (the "Enhanced Movement in runs" workshop, https://claude.ai/artifact/5Az4uLtpqPjQiEgTJM8z5P;
// the user, 2026-12-23: "I saw that enhanced movement has dodge and weapon fire rate, damage, all stats changes, that shouldn't be
// the case, we either cap so EM users can't use stuff like dodging and stuff like that or we stop support altogether, but I'd
// prefer first thing"). Their answers: in every Rogue run, solo and online, from the first arena to the end screen, its dodge, its
// gun numbers (fire rate, damage, range, reload), its movement and running speed changes and its drone camera are off; moving
// while shooting stays; the story, the game's own Mercenaries and its menus keep all of it. A new EM version starts as usual and
// is limited as far as its switches are found; MOD SETTINGS says LIMITED IN RUNS (NEW VERSION for one Rogue was not checked with).
//
// How: Rogue holds EM's own switches for the run, in EM's memory, and puts the player's values back when the run ends. They are
// found by the shape of the code that uses them, not by address, so a version that moves them is still limited (3.5 and 4.0 read
// statically, 2026-12-23; both have every shape below but the drone's, which 3.5 does not have):
//   - the gun changes' master switch ([Weapons] Enabled): each of its six gun stubs tests EM's General switch, then this one,
//     then the gun's multiplier against 1.0 before it multiplies the game's number; off, the game's own numbers;
//   - the dodge switch ([General] DodgeEnabled): EM's "Restore dodge settings" sets it to 1, the recharge to 60 s, the key to 9;
//   - the movement speed ([KeyboardMouse] / [Controller] MovementPercent, one block a device, 0x28 apart): read as the device's
//     multiplier where EM moves the player; 100 is EM's standard speed;
//   - the running speed (RunSpeedPercent, one a device): picked by device, then read as a number; 100 the standard;
//   - the drone (4.0's F8): its switch byte, flipped with the two values its toggle clears.
// EM's settings file is never left with Rogue's values: EM's writes to it go through Rogue while a run holds the switches and for
// a moment after (its import of WritePrivateProfileStringW), and the player's own values go in their place (FileValue); then the
// file is checked once, and a run's value found there with the player's own another is put right (FileFix; also where the import
// could not be taken).
//
// A version-independent block on EM's dodge was left out on purpose: besides the game's dodge picker (0x00B6CEF0), four game
// functions request the avoid actions themselves (0x00B5E720, 0x00B5E840, 0x00B5E960, 0x00B5EA80, in two callback tables), so a
// rule "only the picker may start a dodge" would refuse some of the game's own dodges.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rmre5::emlimits {

// ---- the code shapes ----------------------------------------------------------------------------------------------

/// A byte pattern: hex bytes, `??` any byte, `@` four bytes taken (an address EM's code names).
struct Pattern {
    std::vector<int> bytes;          // -1: any byte
    std::vector<std::size_t> takes;  // where each taken address starts
};

inline Pattern ParsePattern(std::string_view text) {
    Pattern p;
    std::size_t i = 0;
    while (i < text.size()) {
        if (text[i] == ' ') {
            ++i;
            continue;
        }
        if (text[i] == '@') {
            p.takes.push_back(p.bytes.size());
            for (int k = 0; k < 4; ++k) p.bytes.push_back(-1);
            ++i;
            continue;
        }
        if (text[i] == '?') {
            p.bytes.push_back(-1);
            i += text.substr(i, 2) == "??" ? 2 : 1;
            continue;
        }
        const std::string hex(text.substr(i, 2));
        p.bytes.push_back(static_cast<int>(std::strtoul(hex.c_str(), nullptr, 16)));
        i += 2;
    }
    return p;
}

inline std::uint32_t Dword(const std::uint8_t* at) {
    return static_cast<std::uint32_t>(at[0]) | static_cast<std::uint32_t>(at[1]) << 8 | static_cast<std::uint32_t>(at[2]) << 16 |
           static_cast<std::uint32_t>(at[3]) << 24;
}

/// Every place in [code, code + size) the pattern fits: the addresses it takes there, in order.
inline std::vector<std::vector<std::uint32_t>> FindAll(const std::uint8_t* code, std::size_t size, const Pattern& p) {
    std::vector<std::vector<std::uint32_t>> out;
    if (p.bytes.empty() || size < p.bytes.size()) return out;
    const int first = p.bytes[0];
    for (std::size_t at = 0; at + p.bytes.size() <= size; ++at) {
        if (first >= 0 && code[at] != first) continue;
        bool fits = true;
        for (std::size_t k = 1; k < p.bytes.size() && fits; ++k) fits = p.bytes[k] < 0 || code[at + k] == p.bytes[k];
        if (!fits) continue;
        std::vector<std::uint32_t> took;
        for (const std::size_t t : p.takes) took.push_back(Dword(code + at + t));
        out.push_back(std::move(took));
    }
    return out;
}

// cmp [general],0; je; cmp [master],0; je; mov edx,[esp+0xC]; and edx,0xFF; cmp edx,0x50; jae; cmp [edx*4+multipliers],1.0f
inline constexpr std::string_view kGunsShape =
    "83 3D @ 00 74 ?? 83 3D @ 00 74 ?? 8B 54 24 0C 81 E2 FF 00 00 00 83 FA 50 73 ?? 81 3C 95 @ 00 00 80 3F";
// mov [dodge],1; mov [recharge],60; mov [key],9 (its "Restore dodge settings")
inline constexpr std::string_view kDodgeShape = "C7 05 @ 01 00 00 00 C7 05 @ 3C 00 00 00 C7 05 @ 09 00 00 00";
// mov eax,[keyboard]; cmp eax,[controller]; je; mov ecx,<reg>; call <device>; lea eax,[eax+eax*4]; mov eax,[eax*8+keyboard];
// movd xmm0,eax; por xmm0,[...] (the percent read as a number)
inline constexpr std::string_view kMoveShape = "A1 @ 3B 05 @ 74 ?? 89 ?? E8 ?? ?? ?? ?? 8D 04 80 8B 04 C5 @ 66 0F 6E C0 66 0F EB 05";
// mov eax,controller; mov ecx,keyboard; (up to three movss loads); cmovne ecx,eax; movss xmm0,[ecx]
inline constexpr std::string_view kRunHead = "B8 @ B9 @";
inline constexpr std::string_view kRunLoad = "F3 0F 10 ?? ?? ?? ?? ??";
inline constexpr std::string_view kRunTail = "0F 45 C8 F3 0F 10 01";
// xor byte [drone],1; mov ebx,1; mov [a],0; mov [b],0 (its F8)
inline constexpr std::string_view kDroneShape = "80 35 @ 01 BB 01 00 00 00 C7 05 @ 00 00 00 00 C7 05 @ 00 00 00 00";

/// Where EM keeps what a run limits (0: not found).
struct Layout {
    std::uint32_t guns = 0;   // [Weapons] Enabled (int, 0/1)
    std::uint32_t dodge = 0;  // [General] DodgeEnabled (int, 0/1)
    std::uint32_t moveKeyboard = 0, movePad = 0;  // MovementPercent (int)
    std::uint32_t runKeyboard = 0, runPad = 0;    // RunSpeedPercent (int)
    std::uint32_t drone = 0, droneA = 0, droneB = 0;  // the drone's switch (byte) and the two values its toggle clears
};

/// The single answer every match gives (all of them the same), or nothing.
inline std::optional<std::vector<std::uint32_t>> OneAnswer(const std::vector<std::vector<std::uint32_t>>& found) {
    if (found.empty()) return std::nullopt;
    for (const auto& f : found) {
        if (f != found.front()) return std::nullopt;
    }
    return found.front();
}

/// EM's switches in its code. `isData(address)`: the address lies in the module's writable data (each taken address must).
template <class IsData>
Layout FindLayout(const std::uint8_t* code, std::size_t size, IsData isData) {
    Layout l;
    const auto allData = [&](const std::vector<std::uint32_t>& v) {
        for (const std::uint32_t a : v) {
            if (!isData(a)) return false;
        }
        return true;
    };
    // The guns: every stub names the same General and master switches (each its own multipliers).
    {
        const auto found = FindAll(code, size, ParsePattern(kGunsShape));
        bool same = !found.empty();
        for (const auto& f : found) same = same && f[0] == found.front()[0] && f[1] == found.front()[1] && allData(f);
        if (same && found.front()[0] != found.front()[1]) l.guns = found.front()[1];
    }
    if (const auto d = OneAnswer(FindAll(code, size, ParsePattern(kDodgeShape))); d && allData(*d)) l.dodge = (*d)[0];
    if (const auto m = OneAnswer(FindAll(code, size, ParsePattern(kMoveShape)));
        m && allData(*m) && (*m)[0] == (*m)[2] && (*m)[1] == (*m)[0] + 0x28) {
        l.moveKeyboard = (*m)[0];
        l.movePad = (*m)[1];
    }
    {
        std::vector<std::vector<std::uint32_t>> found;
        std::string shape(kRunHead);
        for (int loads = 0; loads <= 3; ++loads) {
            for (auto& f : FindAll(code, size, ParsePattern(shape + " " + std::string(kRunTail)))) found.push_back(std::move(f));
            shape += " " + std::string(kRunLoad);
        }
        if (const auto r = OneAnswer(found); r && allData(*r) && (*r)[0] != (*r)[1]) {
            l.runPad = (*r)[0];
            l.runKeyboard = (*r)[1];
        }
    }
    if (const auto d = OneAnswer(FindAll(code, size, ParsePattern(kDroneShape))); d && allData(*d)) {
        l.drone = (*d)[0];
        l.droneA = (*d)[1];
        l.droneB = (*d)[2];
    }
    return l;
}

// ---- its version ---------------------------------------------------------------------------------------------------

/// The versions Rogue was checked with, by their DLL's link time and image size (its PE header): "4.0", "3.5", or "" (new).
inline std::string_view KnownVersion(std::uint32_t linkTime, std::uint32_t imageSize) {
    if (linkTime == 0x6B06F98Cu && imageSize == 0xABB000u) return "4.0";  // 2026-11-25
    if (linkTime == 0x6AE78921u && imageSize == 0xAC9000u) return "3.5";
    return {};
}

/// The name the note remembers: the known version's, or "new <link time>" for one Rogue was not checked with.
inline std::string VersionId(std::uint32_t linkTime, std::uint32_t imageSize) {
    if (const std::string_view known = KnownVersion(linkTime, imageSize); !known.empty()) return std::string(known);
    char buf[40];
    std::snprintf(buf, sizeof(buf), "new %08X %X", static_cast<unsigned>(linkTime), static_cast<unsigned>(imageSize));
    return buf;
}

// ---- holding them for a run ----------------------------------------------------------------------------------------

/// EM's memory as the limiter reads and writes it (the adapter's guarded reads; a map in the tests).
struct Memory {
    virtual ~Memory() = default;
    virtual bool Read32(std::uint32_t at, std::int32_t& out) = 0;
    virtual bool Write32(std::uint32_t at, std::int32_t value) = 0;
    virtual bool Read8(std::uint32_t at, std::uint8_t& out) = 0;
    virtual bool Write8(std::uint32_t at, std::uint8_t value) = 0;
};

enum Setting : int { kDodge, kGuns, kMoveKeyboard, kMovePad, kRunKeyboard, kRunPad, kSettings };

/// The player's words for each (the log, the note, MOD SETTINGS).
inline constexpr std::array<std::string_view, kSettings> kSettingNames = {"dodge", "gun changes", "keyboard movement speed",
                                                                          "controller movement speed", "keyboard running speed",
                                                                          "controller running speed"};

/// Where each is in EM's settings file (RE5EnhancedMovement.ini beside its DLL).
struct FileKey {
    std::string_view section, key;
};
inline constexpr std::array<FileKey, kSettings> kFileKeys = {{{"General", "DodgeEnabled"},
                                                              {"Weapons", "Enabled"},
                                                              {"KeyboardMouse", "MovementPercent"},
                                                              {"Controller", "MovementPercent"},
                                                              {"KeyboardMouse", "RunSpeedPercent"},
                                                              {"Controller", "RunSpeedPercent"}}};

struct Slot {
    std::uint32_t at = 0;
    std::int32_t limited = 0;     // its value in a run
    std::int32_t lo = 0, hi = 0;  // a sane value of EM's (anything else: not what this is, left alone)
    bool held = false;            // the run holds it
    std::int32_t own = 0;         // the player's own value, put back when the run ends
    bool fileCheck = false;       // held in a run since EM's settings file was last checked (FileFix)
    bool fileKnown = false;       // what the file had when the run took hold of it was read (NoteFileBefore)
    std::optional<std::int32_t> fileBefore;  // and that was (nothing: the key was not there)
};

/// What a tick did, for the log.
struct TickReport {
    bool began = false;            // the run took hold of the switches this tick
    bool ended = false;            // and let go of them
    std::vector<int> taken;        // the settings it holds (on began)
    std::vector<int> insane;       // found, but with a value EM would not have: left alone
    std::vector<int> changedBack;  // changed during the run (EM's menu): held again, the player's new value kept for after
    bool droneOff = false;         // the drone was on: turned off
    std::vector<int> leftChanged;  // at the end: changed meanwhile by something else, left as it was
    std::vector<int> checkFile;    // the grace after a run is over: EM's settings file is checked for these (FileFix)
    std::vector<int> readFile;     // the run took hold of these: what EM's settings file has for them is noted (NoteFileBefore)
};

class Limiter {
public:
    Limiter() = default;
    explicit Limiter(const Layout& l) : layout_(l) {
        slots_[kDodge] = {l.dodge, 0, 0, 1};
        slots_[kGuns] = {l.guns, 0, 0, 1};
        slots_[kMoveKeyboard] = {l.moveKeyboard, 100, 1, 1000};
        slots_[kMovePad] = {l.movePad, 100, 1, 1000};
        slots_[kRunKeyboard] = {l.runKeyboard, 100, 1, 1000};
        slots_[kRunPad] = {l.runPad, 100, 1, 1000};
    }

    [[nodiscard]] bool Found(int s) const { return slots_[static_cast<std::size_t>(s)].at != 0; }
    [[nodiscard]] bool DroneFound() const { return layout_.drone != 0; }
    [[nodiscard]] bool Holding() const { return holding_; }
    [[nodiscard]] const Slot& SlotOf(int s) const { return slots_[static_cast<std::size_t>(s)]; }

    /// Ticks after a run's end during which EM's writes to its settings file are still watched: a save of EM's that read the
    /// run's values just before the end can reach the file just after it. Then the file is checked (checkFile, FileFix).
    static constexpr int kGraceTicks = 120;

    /// Once a frame: `inRun` while a Rogue run is on (solo or online, this PC's player).
    TickReport Tick(bool inRun, Memory& mem) {
        TickReport r;
        if (inRun && !holding_) {
            holding_ = true;
            grace_ = 0;  // a check still owed waits for this run's end (fileCheck stays)
            r.began = true;
            for (int s = 0; s < kSettings; ++s) {
                Slot& slot = slots_[static_cast<std::size_t>(s)];
                slot.held = false;
                std::int32_t v = 0;
                if (slot.at == 0 || !mem.Read32(slot.at, v)) continue;
                if (v < slot.lo || v > slot.hi) {
                    r.insane.push_back(s);
                    continue;
                }
                slot.own = v;
                slot.held = mem.Write32(slot.at, slot.limited);
                if (slot.held) {
                    // The file as it was before: read once per check (a run that starts during the grace keeps the first
                    // run's note, as its file may hold that run's value by now).
                    if (!slot.fileCheck) {
                        slot.fileKnown = false;
                        slot.fileBefore.reset();
                        r.readFile.push_back(s);
                    }
                    slot.fileCheck = true;
                    r.taken.push_back(s);
                }
            }
        } else if (!inRun && !holding_ && grace_ > 0) {
            if (--grace_ == 0) {
                for (int s = 0; s < kSettings; ++s) {
                    Slot& slot = slots_[static_cast<std::size_t>(s)];
                    if (!slot.fileCheck) continue;
                    slot.fileCheck = false;
                    r.checkFile.push_back(s);
                }
            }
        } else if (inRun) {
            for (int s = 0; s < kSettings; ++s) {
                Slot& slot = slots_[static_cast<std::size_t>(s)];
                std::int32_t v = 0;
                if (!slot.held || !mem.Read32(slot.at, v) || v == slot.limited) continue;
                if (v >= slot.lo && v <= slot.hi) slot.own = v;
                (void)mem.Write32(slot.at, slot.limited);
                r.changedBack.push_back(s);
            }
        } else if (holding_) {
            holding_ = false;
            grace_ = kGraceTicks;
            r.ended = true;
            for (int s = 0; s < kSettings; ++s) {
                Slot& slot = slots_[static_cast<std::size_t>(s)];
                if (!slot.held) continue;
                slot.held = false;
                std::int32_t v = 0;
                if (!mem.Read32(slot.at, v)) continue;
                if (v == slot.limited) {
                    (void)mem.Write32(slot.at, slot.own);
                } else {
                    r.leftChanged.push_back(s);
                }
            }
        }
        // The drone: off for the whole run, as its own F8 turns it off (the byte flipped, the two values cleared). Not put back.
        std::uint8_t drone = 0;
        if (inRun && layout_.drone != 0 && mem.Read8(layout_.drone, drone) && drone == 1) {
            (void)mem.Write8(layout_.drone, 0);
            if (layout_.droneA != 0) (void)mem.Write32(layout_.droneA, 0);
            if (layout_.droneB != 0) (void)mem.Write32(layout_.droneB, 0);
            r.droneOff = true;
        }
        return r;
    }

    /// What EM's settings file gets in place of `value` for [section] key while the run holds that setting (or in the grace
    /// after it, for one the run held): the player's own value. Nothing: written as EM gives it (not one of them, not held, or
    /// a value the player chose in EM's menu meanwhile, which is then theirs for after the run). A value the player picks in
    /// EM's menu during a run that is the run's own (a speed set back to 100, the dodge turned off) cannot be told from Rogue's:
    /// their value from before the run comes back after it.
    std::optional<std::string> FileValue(std::string_view section, std::string_view key, std::string_view value) {
        if (!holding_ && grace_ == 0) return std::nullopt;
        const int s = SettingOf(section, key);
        if (s < 0) return std::nullopt;
        Slot& slot = slots_[static_cast<std::size_t>(s)];
        if (holding_ ? !slot.held : !slot.fileCheck) return std::nullopt;
        const std::optional<std::int32_t> v = Number(value);
        if (v && *v != slot.limited) {
            if (*v >= slot.lo && *v <= slot.hi) slot.own = *v;
            return std::nullopt;
        }
        return std::to_string(slot.own);
    }

    /// When the run took hold of setting `s` (readFile): what EM's settings file had for it (nothing: the key was not there).
    void NoteFileBefore(int s, std::optional<std::int32_t> inFile) {
        Slot& slot = slots_[static_cast<std::size_t>(s)];
        slot.fileKnown = true;
        slot.fileBefore = inFile;
    }

    /// After a run (checkFile): what EM's settings file should get for setting `s`, given what it has (`inFile`, nothing when
    /// the key is not there). The run's value there with the player's own another: theirs. Nothing: the file is right, or had
    /// the run's value already before the run (a choice of EM's menu it never saved is not the run's doing: left as it is).
    [[nodiscard]] std::optional<std::int32_t> FileFix(int s, std::optional<std::int32_t> inFile) const {
        const Slot& slot = slots_[static_cast<std::size_t>(s)];
        if (slot.at == 0 || !inFile || *inFile != slot.limited || slot.own == slot.limited) return std::nullopt;
        if (slot.fileKnown && slot.fileBefore == slot.limited) return std::nullopt;
        return slot.own;
    }

    /// The setting a key of EM's settings file is (-1: none of them).
    static int SettingOf(std::string_view section, std::string_view key) {
        if (Same(key, "DodgeEnabled")) return kDodge;
        if (Same(section, "Weapons") && Same(key, "Enabled")) return kGuns;
        const bool keyboard = Same(section, "KeyboardMouse"), pad = Same(section, "Controller");
        if (Same(key, "MovementPercent")) return keyboard ? kMoveKeyboard : pad ? kMovePad : -1;
        if (Same(key, "RunSpeedPercent")) return keyboard ? kRunKeyboard : pad ? kRunPad : -1;
        return -1;
    }

private:
    static bool Same(std::string_view a, std::string_view b) {
        if (a.size() != b.size()) return false;
        for (std::size_t i = 0; i < a.size(); ++i) {
            const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
            if (lower(a[i]) != lower(b[i])) return false;
        }
        return true;
    }
    static std::optional<std::int32_t> Number(std::string_view text) {
        while (!text.empty() && text.front() == ' ') text.remove_prefix(1);
        while (!text.empty() && text.back() == ' ') text.remove_suffix(1);
        if (text.empty() || text.size() > 10) return std::nullopt;
        bool minus = false;
        if (text.front() == '-') {
            minus = true;
            text.remove_prefix(1);
        }
        if (text.empty()) return std::nullopt;
        std::int64_t v = 0;
        for (const char c : text) {
            if (c < '0' || c > '9') return std::nullopt;
            v = v * 10 + (c - '0');
        }
        return static_cast<std::int32_t>(minus ? -v : v);
    }

    Layout layout_;
    std::array<Slot, kSettings> slots_{};
    bool holding_ = false;
    int grace_ = 0;  // ticks left of the grace after a run (kGraceTicks)
};

/// What could not be found, in the player's words ("its dodge, its drone"); "" when all of it was. The drone only counts for a
/// version that should have one (`droneExpected`: 4.0 and anything new; 3.5 has none).
inline std::string NotFound(const Limiter& l, bool droneExpected) {
    std::vector<std::string> parts;
    if (!l.Found(kDodge)) parts.emplace_back("its dodge");
    if (!l.Found(kGuns)) parts.emplace_back("its gun changes");
    if (!l.Found(kMoveKeyboard) || !l.Found(kRunKeyboard)) parts.emplace_back("its speed");
    if (droneExpected && !l.DroneFound()) parts.emplace_back("its drone");
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) out += (i == 0 ? "" : i + 1 == parts.size() ? " and " : ", ") + parts[i];
    return out;
}

// ---- the adapter's side (em_limits.cpp) ---------------------------------------------------------------------------

/// What MOD SETTINGS and the run's note say of it.
struct State {
    bool loaded = false;   // EM's DLL is in the game (its code read)
    std::string version;   // VersionId: "4.0", "3.5", "new <link time> <size>"
    bool known = false;    // a version Rogue was checked with
    std::string notFound;  // NotFound: what of it a run cannot limit ("" none)
    bool hasDrone = false;  // its drone switch was found (4.0 on)
    bool holding = false;   // a run holds its switches now
};

/// Once a frame from the mod's tick (`inRun`: this PC's player is in a Rogue run, solo or online, until its end screen is
/// left): reads EM the first time it is there, then holds its switches during runs and puts the player's values back after.
TickReport Drive(bool inRun);
State Current();

}  // namespace rmre5::emlimits
