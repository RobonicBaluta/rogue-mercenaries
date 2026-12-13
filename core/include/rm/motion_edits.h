#pragma once

// A loader for your own animation edits (roadmap a-loader-for-your-animation-edits; the user's pick on the Next Improvements
// workshop, A3, 2026-12-10: "The mods folder takes your edited motion lists. The mod ships only what you changed and builds
// the file from the player's own game at start, the same plan your own guns follow").
//
// An edit is one motion list (.lmt) as changed in the RE5 Workbench, by a slot swap or any other tool, kept as the bytes that
// differ from the game's own copy of that list: what it copies from the player's own copy (by offset) and what it adds (the
// changed bytes). The game's copy it was made from and the list it makes are both named by size and SHA-256, so an edit only
// ever goes on the very copy it was made from, and the list it makes is checked before it is used. The file (.rmedit):
//
//   "RMED", version (1 byte), the list's path (varint length, then the bytes), its type (u32), the base's size (u32) and
//   SHA-256 (32 bytes), the result's size (u32) and SHA-256 (32 bytes), the op count (varint), then each op: its kind (1 byte:
//   0 copy, 1 add), its size (varint), then a copy's offset in the base (varint) or an add's bytes.
//
// Integers are little-endian; a varint is 7 bits a byte, low bits first. The file is read as a download from anyone: every
// size and range is checked before it is used, and the ops are what Make writes (a copy of 16 bytes or more, never two adds
// in a row), so a file cannot ask for more ops than a list of 16 MB has room for.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace rm::motionedit {

using Bytes = std::vector<std::uint8_t>;
using Digest = std::array<std::uint8_t, 32>;

inline constexpr std::uint32_t kTypeMotionList = 0x76820D81;  // rMotionList (.lmt)
inline constexpr std::uint8_t kFormatVersion = 1;
/// The largest list an edit makes or reads from: an archive entry's size field (24 bits).
inline constexpr std::size_t kMaxListSize = 0x00FFFFFF;
/// The longest list path: an archive entry's path field (64 bytes with its 0).
inline constexpr std::size_t kMaxPathSize = 63;
inline constexpr std::string_view kExtension = ".rmedit";
/// The shortest copy an edit holds (a shorter run of the game's bytes is added: a copy costs about 7 bytes).
inline constexpr std::size_t kMinCopy = 16;

/// SHA-256 (FIPS 180-4).
Digest Sha256(const std::uint8_t* data, std::size_t size);
inline Digest Sha256(const Bytes& data) { return Sha256(data.data(), data.size()); }
/// The digest in lower-case hex, its first `chars` characters.
std::string Hex(const Digest& digest, std::size_t chars = 64);

struct Op {
    bool copy = false;
    std::uint32_t at = 0;    // a copy's offset in the base; an add's in Edit::added
    std::uint32_t size = 0;  // its length
};

struct Edit {
    std::string list_path;  // as the archives name it: "pawn\pl\pl00\motion\pl00action"
    std::uint32_t type = kTypeMotionList;
    std::uint32_t base_size = 0;
    Digest base{};
    std::uint32_t result_size = 0;
    Digest result{};
    std::vector<Op> ops;
    Bytes added;  // every add's bytes, in order
    // Not in the file: who it is, for the log (the folder's name, or edit.json's "name") and where it was read from.
    std::string name;
    std::string from;
};

/// The edit that makes `edited` from `base` (the game's copy of the list at `list_path`): copies of every run of 16 bytes and
/// more that the base holds anywhere (a list the Workbench saved whole, its motions moved, copies their data still), the rest
/// added. Apply(Make(p, b, e), b) == e for any b and e up to kMaxListSize.
Edit Make(std::string_view list_path, const Bytes& base, const Bytes& edited);
/// The bytes an edit carries of its own (its adds): what sharing it shares.
std::size_t AddedBytes(const Edit& edit);
/// True when more than half of the list it makes is its own bytes: it was not made from that copy (another list named as
/// it, a costume mod's own list against the game's), and sharing it would share a whole list rather than a change.
bool MostlyNew(const Edit& edit);

/// True when `list` is the copy the edit was made from (its size, then its SHA-256).
bool Fits(const Edit& edit, const Bytes& list);
/// The edited list from the copy it was made from; nullopt (and why) when `base` is another copy, an op runs past it, or the
/// list made is not the one the edit names.
std::optional<Bytes> Apply(const Edit& edit, const Bytes& base, std::string* why = nullptr);

/// The edit's file; Read(Write(e)) == e but for name and from.
Bytes Write(const Edit& edit);
/// An edit from its file; nullopt (and why) when it is not one, or it names a size, a range or an op that cannot be.
std::optional<Edit> Read(const Bytes& file, std::string* why = nullptr);

/// What changed between two motion lists ("LMT\0": a count at +6, a pointer a slot from +8, a motion's frame count at its +8),
/// slot by slot: a slot whose pointer or frame count differs.
struct SlotChange {
    int slot = 0;
    std::uint32_t frames_before = 0, frames_after = 0;  // 0: an empty slot
    bool moved = false;                                 // its pointer differs
};
/// Empty when neither is a list this reads, or no slot changed (the edit changed data inside motions: attack timing, sounds).
std::vector<SlotChange> SlotChanges(const Bytes& before, const Bytes& after);
/// "raw slots 10 (86 -> 110 frames), 18 (110 -> 86 frames)"; "no slot points elsewhere or changed length" when none.
std::string DescribeSlots(const std::vector<SlotChange>& changes);
/// True when `data` starts as a motion list ("LMT\0").
bool IsMotionList(const Bytes& data);

/// The list an edited file stands for, from its name: of `leaves` (the game's list names: "pl00action"), the longest the file's
/// stem equals, or starts with followed by '_', '-', ' ', '.' or '(' (the Workbench's "pl00action_events.lmt"); any case. Empty
/// when none.
std::string LeafForFile(std::string_view file_name, const std::vector<std::string>& leaves);

/// Of edits given strongest first (the player's own, then the mod's), the first of each list and copy (the same path, any
/// case, and the same base); one line in `log` for each left out.
std::vector<Edit> Choose(const std::vector<Edit>& edits, std::vector<std::string>* log = nullptr);

/// What a set of edits is, as text (a stamp: a list built with other edits is built again). Empty for none.
std::string Key(const std::vector<Edit>& edits);

}  // namespace rm::motionedit
