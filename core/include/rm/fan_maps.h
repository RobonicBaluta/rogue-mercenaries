// Fan-made maps as arenas of their own (desk fan-made-maps-in-a-mods-maps-folder; the New Maps and Arenas workshop, 2026-12-15:
// "Each fan map is its own arena beside the stage it replaces, spawn points from its own files"). A fan map is a Mercenaries
// stage's archive made over (s401.arc: the Mines), which its maker means to take that stage's place. Here it stays in the
// player's own mods\Maps folder, and the run map has both: the adapter has the game read the maker's file in the arenas where
// it plays. What the director needs of a map comes from that file: its walk mesh (rNavigationMesh) says where one can stand,
// its enemy sets (rLayout soft\merce\sNNN_emNN) where the maker's own enemies come from. No Windows here: the tests run it.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "rm/economy.h"

namespace rm::fanmaps {

// The keys a fan map can have on a run's map: between the Mercenaries stages (0..7) and the campaign's (100 and up), under
// El Gigante's own (EconomyConfig::ProjectBingo::Giant, 92).
inline constexpr int kFirstKey = 40;
inline constexpr int kLastKey = 91;
inline constexpr int kStages = 8;  // s400..s407

using Point = std::array<double, 3>;

/// A file read in pieces: an archive can be 600 MB, and its map is a few hundred KB of it.
struct File {
    std::uint64_t size = 0;
    std::function<bool(std::uint64_t at, std::uint8_t* out, std::size_t bytes)> read;
};

/// The Mercenaries stage a file stands in for by its name ("S401.arc": 1; any case); -1: none ("s401Sub.arc", "s100.arc").
int StageOfFile(std::string_view file_name);

/// What an archive takes once loaded, from its own table.
struct Weight {
    double file_mb = 0.0;
    double textures_mb = 0.0;  // Direct3D's
    double heap_mb = 0.0;      // the rest: the game's Resource heap
};

/// One polygon of a walk mesh.
struct Face {
    std::vector<Point> corners;
    std::vector<int> links;  // the polygons one can walk (or climb) to from it
    Point middle{};
    double steep = 0.0;      // degrees: a ladder or a wall to climb stands near 90
    int piece = -1;          // the floor it is part of: what one walks without climbing (-1: too steep to stand on)
    int joined = -1;         // ... with the climbs
};

struct Placed {
    std::string unit_class;
    Point at{};
};

/// A fan map's own archive, read.
struct Found {
    int stage = -1;
    Weight weight;
    std::vector<Face> mesh;
    std::vector<Placed> enemies;  // its Mercenaries sets', each place once
    std::vector<Point> objects;   // where its other sets put something (pickups, crates, doors): a player gets there
    int hourglasses = 0;          // its own Bonus Time pickups
};

/// Reads `file` as the archive of Mercenaries stage `stage`; nullopt (and why) when it is none, or has no walk mesh.
std::optional<Found> Read(const File& file, int stage, std::string* why = nullptr);

/// The walk mesh in an rNavigationMesh's bytes, its pieces found; empty when it is none.
std::vector<Face> ReadMesh(const std::vector<std::uint8_t>& bytes);
/// What an rLayout (XFS) places: each set record's class and position; empty when it is none.
std::vector<Placed> ReadLayout(const std::vector<std::uint8_t>& bytes);

/// The floor at (x, z) nearest the height y, within `reach` of it: the face and its height there.
struct Ground {
    int face = -1;
    double y = 0.0;
};
std::optional<Ground> GroundAt(const std::vector<Face>& mesh, const Point& at, double reach);

/// Where a map's enemies and chests go.
struct Arena {
    std::vector<Point> points;          // the maker's own places first, then the floor's, spread out
    std::vector<Point> special_points;  // of those, the ones a big enemy can walk from
    std::vector<Point> chests;
    std::string main_class;             // the Majini the maker filled it with: "uEm10", "uEm12" or "uEm14" ("" none of them)
    int own = 0;                        // how many points are the maker's
};
inline constexpr int kPoints = 24;
inline constexpr int kChests = 8;
/// The floor fills in only near something the maker placed: a mesh also covers roads that end at a wall nobody sees.
/// nullopt (and why) when the map has too little floor for an arena.
std::optional<Arena> Lay(const Found& map, std::string* why = nullptr);

/// A map ready for the content.
struct Entry {
    std::string id;     // "fan_the_alleyway"
    std::string name;
    std::string maker;  // "" not known
    int key = -1;
    int stage = -1;     // the Mercenaries stage it is made over
    Arena arena;
    int hourglasses = 0;
    bool cult = false;  // Los Iluminados' home (an RE4 map)
};
/// maps.json's text with the entries added (MapDef::fan): each fights the enemies of the Mercenaries stage whose Majini its maker
/// used, the stage's own first. The text as it was when it is no maps.json.
std::string AddMaps(const std::string& maps_json, const std::vector<Entry>& entries);

/// The name and maker a download says itself (the mod managers' modinfo.ini: "name=", "author="); empty fields when it says none.
struct Info {
    std::string name;
    std::string maker;
};
Info ReadInfo(std::string_view modinfo);
/// A name as the menus can show it: no "STAGE |" in front, no letters the game's font lacks, no download's number and date
/// behind, not longer than a menu's row. Empty when nothing is left of it.
std::string ShownName(std::string_view name);
/// Which of economy.json's fan maps a file is: by its download's folder or page number in `below` (its path under mods\Maps),
/// or by the name it gives itself. nullptr: none of them.
const EconomyConfig::FanMaps::Known* Recognise(const EconomyConfig::FanMaps& maps, std::string_view below, std::string_view own_name);
/// What a map's file is called and known by: the same whatever else is in mods\Maps, now or later. One the mod does not know has the
/// name its download gives it (else its folder's), and its stage's number in its id.
struct Named {
    std::string id, name, maker;  // maker "": not said
    bool cult = false;
};
Named NameOf(const EconomyConfig::FanMaps& maps, int stage, std::string_view below, const Info& info);
/// `name`, with its stage's number behind it when `taken` has one like it: the menus and the run's records go by the name.
std::string ToldApart(const std::string& name, int stage, const std::set<std::string>& taken);
/// Whether a game limited to 2 GB of memory has room for it.
bool FitsPlainGame(const EconomyConfig::FanMaps& maps, const Weight& weight);

/// "fan_" and the text's letters and digits.
std::string IdOf(std::string_view text);

/// A map's key, the same every time: `keys` (id to key) is kept by the adapter. A new id takes the first free one; -1 when none
/// is left. A map taken out keeps its key: a saved run or a map picture never means another map.
int KeyOf(std::map<std::string, int>& keys, const std::string& id);

}  // namespace rm::fanmaps
