#pragma once

// Two players in one costume slot, each in their own look (2026-12-07, the user after an online match of Piers, a mod in
// S.T.A.R.S. Barry's costume slot 16, with Barry: "the one that selected barry see 2 barry's and the one that selected Piers
// sees 2 Piers's"). A costume slot is one class and one archive (uPl06BarryNormal.arc): the game loads one body model for it
// (pawn\pl\pl1c\model\pl1c00), and a mod skin's archive stands in for the game's, so one machine shows that slot one way.
// The first player of a slot on a machine (its own player online, player 1 on a split screen) wears the slot's archive; a
// later player there in another skin wears its own look: a copy of that skin's body model, the textures it names and its
// face's motion list, from that skin's archive (the mod's, or the game's own for the game's skin), each renamed under
// "pawn\pl\rm\l<8 hex>\" (the model's 64-byte texture fields to match), loaded beside the slot's archive and put on that
// player's body.

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "rm/motion_edits.h"

namespace rm::looks {

using Bytes = std::vector<std::uint8_t>;

inline constexpr std::uint32_t kTypeModel = 0x58A15856;       // rModel (.mod)
inline constexpr std::uint32_t kTypeTexture = 0x241F5DEB;     // rTexture (.tex)
inline constexpr std::uint32_t kTypeMotionList = 0x76820D81;  // rMotionList (.lmt)
/// Raised when what BuildLookArchive makes changes (a look built before is built again).
inline constexpr int kBuilderVersion = 1;

/// One player a machine shows: their skin and the game costume slot it is worn in (-1: none known), whether it is a mod's skin
/// and whether this machine has its archive (a mod skin's mod in its mods folder; the game's own skins are always here).
struct LookWearer {
    std::string skin;
    std::int64_t costume = -1;
    bool mod = false;
    bool here = true;
};

/// For each player (in the order their looks are given: the machine's own player first), whether they wear their own look:
/// an earlier player wears the same costume slot in another skin. The first of a slot wears the slot's archive; the same skin
/// twice is one look.
std::vector<bool> OwnLooks(const std::vector<LookWearer>& players);

/// Where a player's look comes from on this machine (2026-12-28, online: two mod skins in one costume slot, the partner's mod
/// not in this mods folder, showed the partner in this PC's player's mod).
enum class LookFrom {
    Slot,      // the slot's archive as the game loads it: the slot's first wearer, or a player who has no look of their own here
    Skin,      // their own look, built from their skin's archive (OwnLooks, and this machine has it)
    GameSlot,  // their own look built from the game's own class archive of the slot: their skin's mod is not here and the slot's
               // first wearer is a mod skin that is (the slot shows that mod: they show in the game's costume instead)
};

/// For each player, where their look comes from (OwnLooks' players, then whether this machine has their archive).
std::vector<LookFrom> LookSources(const std::vector<LookWearer>& players);

/// The class archive the game loads for costume slot `costume` ("uPl06BarryNormal" for 16; the 18 Mercenaries costumes);
/// empty for any other.
std::string CostumeArchive(std::int64_t costume);

/// From a costume class's own archive (its head is enough: the whole table): the body model's path, its first model under
/// "pawn\pl\" (else under "pawn\"; the archives also hold effect models under "effect\"), and its face's motion list (the
/// first under a "\face\" folder). Empty when none.
std::string BodyModelPath(const Bytes& archive_head);
std::string FaceListPath(const Bytes& archive_head);

/// The name a skin's own look loads by ("Image\Archive\<name>.arc"): "rmLook_<skin id>".
std::string LookArchiveName(std::string_view skin_id);
/// The folder of its renamed files: "pawn\pl\rm\l<8 hex>" (a hash of the skin id, so every renamed path fits its field).
std::string LookFolder(std::string_view skin_id);

struct LookArchive {
    Bytes archive;           // the textures renamed, the face's list, then the model (rm::fx::WriteArchive's)
    std::string model_from;  // the body model's path as the slot's class loads it
    std::string model_to;    // its copy's (LookFolder + its last part)
    std::string face_from;   // the face's motion list as the class loads it ("" when the skin's archive holds none)
    std::string face_to;     // its copy's
    int textures_renamed = 0;  // the model's textures the skin's archive holds, copied and renamed with it
    int textures_kept = 0;     // the others, named as they were (another archive's)
};

/// The skin's own look from its archive (`source`: the mod's, or the game's own for the game's skin): the model at
/// `body_model_path` (any case) and the textures it names that the archive holds, and the motion list at `face_list_path` when
/// it holds one, renamed under LookFolder(skin_id). One line per step in `log`; nullopt when the archive holds no such model,
/// it is no model this reads, or an entry is broken.
std::optional<LookArchive> BuildLookArchive(const Bytes& source, std::string_view body_model_path, std::string_view face_list_path,
                                            std::string_view skin_id, std::vector<std::string>* log);

// ---- Each player's own motion lists (2026-12-13, Discord "P2 Claire's Melee Attacks Change Based on What Character P1 is
// Using", Mr.Worlds' split screen: Claire Ultimate, a mod over Jill BSAA (slot 6) with melee ported from Mercenaries 3D, kicked
// as Jill as player 2 whenever player 1 played Battle Suit Jill (slot 7)). A costume archive names its motion lists by the
// character, not the costume: both of Jill's hold pawn\pl\pl01\motion\pl02action and pawn\pl\pl02\face\face; Chris's five
// pl00action (Heavy Metal's and Warrior's not BSAA's); Chris's, Wesker's, Josh's and Barry's pl00damage (Barry's his own);
// Sheva's five pl01action (Fairy Tale's and Business's not BSAA's); and a mod keeps those paths for moves of its own (Claire's
// melee, the Piers pack's "Custom Melee"). The game keeps one list a path, from the first archive to load it, so two players
// whose archives hold one path with different lists both play the same one. Each such player gets their own archive's lists
// that differ, renamed under "pawn\pl\rm\m<8 hex>\", loaded with the stage and put in their motion slots.

/// Raised when what BuildMovesArchive makes changes.
inline constexpr int kMovesBuilderVersion = 1;

/// Where an archive's motion lists lie, from its head (the whole table): each one's path, offset, packed and full size.
struct ListSpan {
    std::string path;
    std::size_t at = 0, packed = 0, size = 0;
};
std::vector<ListSpan> ListSpans(const Bytes& archive_head);

/// An archive of only the motion lists `spans` names, each from its packed bytes (`packed`, in the same order): what the
/// builder compares and copies from in place of a whole costume archive (30 MB and more; the lists are 3 or 4 of it). Empty
/// when the two do not match.
Bytes ListsArchive(const std::vector<ListSpan>& spans, const std::vector<Bytes>& packed);

/// The name the skin's own lists load by ("Image\Archive\<name>.arc"): "rmMoves_<skin id>".
std::string MovesArchiveName(std::string_view skin_id);
/// The folder of its copies: "pawn\pl\rm\m<8 hex>" (the look's hash, another letter).
std::string MovesFolder(std::string_view skin_id);

struct MovesArchive {
    Bytes archive;  // the copies (empty when no list differs)
    std::vector<std::pair<std::string, std::string>> lists;  // each copy: the path as the class loads it, its own
    std::map<std::string, std::string> edited;  // each copy carrying an edit (rm/motion_edits.h): its path -> the edit's name
};

/// The skin's own lists: those of `own` (its archive, or ListsArchive of it) that one of `others` (the archives the other
/// players are shown in) holds at the same path (any case) with other data, copied under MovesFolder(skin_id) (a name taken
/// twice gets a number). No list in `lists` when none differs. One line in `log` for what was copied; nullopt when an
/// archive is no archive or one of its lists does not read.
///
/// With `edits` (the loader for your own animation edits, rm/motion_edits.h): a list of `own` that an edit was made from (its
/// path, any case, its size and SHA-256) is that edit's list, copied whether or not another player's differs; a list another
/// copy of which an edit was made from stays as it is (a line in `log` says so). Another player's lists are compared as their
/// archives hold them.
std::optional<MovesArchive> BuildMovesArchive(const Bytes& own, const std::vector<Bytes>& others, std::string_view skin_id,
                                              std::vector<std::string>* log, const std::vector<motionedit::Edit>* edits = nullptr);

}  // namespace rm::looks
