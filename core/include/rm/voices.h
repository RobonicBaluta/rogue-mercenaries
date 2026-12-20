#pragma once

// Voices: the Merchant in the shops and the announcer in the arenas (desk merchant-x-announcer-voice; Mew's Discord
// suggestion, 2026-12-17: "Add voice lines for the Merchant on the shop when you buy/sell/refine, also add voice line for
// combo/win/arena number/defeat. Similar to what's in Style Run"; the user's answers on the workshop, 2026-12-20,
// https://claude.ai/artifact/W4UzXGamYxhWEEw7bmBQkZ: original voices for both, the back-room courier and Tricell's PA,
// thirteen moments, combos at 10, 25, 50 and 100, Style Run kept for Wesker, the words stamped like Style's; and their
// idea: "a posibility to add more merchants and announcers in shop").
//
// configs\voices.json lists the packs: each is one Merchant or one announcer, with the lines it says (what
// scripts/voices/make_voices.py reads to make its sound files; the game reads only the files). A pack's sounds are
// <game>\RogueMercenaries\sounds\voices\<pack>\<moment>\<take>.wav (16-bit PCM): a moment's takes "1.wav", "2.wav"...,
// a numbered moment's file by its number (arena\05.wav, combo\25.wav, rank\S.wav). The starter of each kind is
// everyone's; the others are bought in the SHOP's VOICES tab for Credits and picked there.
//
// voices.json also says which of those files are heard (the user, 2026-12-20: "can I also take out or deactivate existing
// ones?", Rogue Desk's Voices view): a take its "lines" and "recordings" do not list is not, whatever an older version left
// in the folder; a moment or take in "off_lines" ("combo", "greet/2") is silent till it is taken off that list; a pack with
// "off" is not in the game at all, the one everyone begins with naming who takes its place meanwhile ("off": "stranger").

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

#include "rm/common.h"

namespace rm::voices {

enum class Kind { Merchant, Announcer };

// The workshop's Q5 picks (2026-12-20): the Merchant's six and the announcer's seven.
enum class Moment { Greet, Buy, Sell, Refine, Broke, Leave, Arena, Combo, Boss, Clear, Won, Over, Rank };
inline constexpr int kMomentCount = 13;

/// The moment's folder name ("greet", "arena"...).
std::string_view MomentId(Moment m);
std::optional<Moment> MomentFromId(std::string_view id);
Kind KindOf(Moment m);
/// "merchant", "announcer".
std::string_view KindId(Kind k);
std::optional<Kind> KindFromId(std::string_view id);
/// A moment whose file is named by its number (Arena, Combo, Rank), not by its take.
bool Numbered(Moment m);

struct Pack {
    std::string id;     // "courier", the folder name
    std::string name;   // "The Back-Room Courier"
    std::string who;    // the SHOP's line about it
    std::string color;  // the SHOP square's colour, "#RRGGBB"
    Kind kind = Kind::Merchant;
    std::int64_t price = 0;  // Credits; 0: everyone's
    bool starter = false;    // the one each player hears until they pick another
    bool listed = false;     // voices.json says which files it has (`files`); else whatever its folder holds is heard
    StringSet files;         // "greet/1", "arena/05": the ones listed
    StringSet off;           // "greet/2", or a whole moment, "combo": silent for now

    /// Whether the file `take` of `m` is heard: listed, and neither it nor its moment turned off.
    [[nodiscard]] bool Heard(Moment m, std::string_view take) const;
    /// Nothing of `m` is heard: turned off, or no take of it listed.
    [[nodiscard]] bool Silent(Moment m) const;
};

struct Catalog {
    std::vector<Pack> packs;                     // the ones in the game
    std::vector<std::string> off;                // the ids of those turned off
    int arena_max = 40;                          // arenas 1..arena_max have their own file; past it "endless"
    std::vector<int> combo_marks = {10, 25, 50, 100};  // the chains called (the workshop's Q6 pick)

    [[nodiscard]] const Pack* Find(std::string_view id) const;
    /// The kind's starter (the first marked, else its first free pack); nullptr when it has none.
    [[nodiscard]] const Pack* Starter(Kind k) const;
};

/// configs\voices.json's packs, without those turned off (an unknown kind or a duplicate id is an error; of the lines only
/// which there are: their words are the voice tool's).
Catalog ParseCatalog(const nlohmann::json& json, std::string* error = nullptr);

/// A numbered moment's files in order: arena "01".."40" and "endless", the combo marks, rank "S" and "S_plus"; none for a
/// moment whose files are its takes.
std::vector<std::string> NumberedTakes(const Catalog& c, Moment m);
/// The moment a closer look at the pack plays (the SHOP's "let it speak"): its greeting or its arena, or when that is
/// silent the pack's next moment that is not; nullopt when all are.
std::optional<Moment> SampleMoment(const Pack& p);

/// The arena's file: "01".."40" up to `arena_max`, past it "endless" (the workshop: "past 40 ... 'Endless arena'").
std::string ArenaTake(int arena, int arena_max);
/// The highest mark a chain passed going from `before` to `now` kills (before < mark <= now), else 0.
int ComboMark(int before, int now, const std::vector<int>& marks);
/// The rank's file: "S" or "S_plus" (the workshop's "Rated S!" when the Score climb ends on S or S+); "" below S.
std::string RankTake(char letter, bool plus);

/// Whether a player may pick the pack: free, bought, or everything unlocked.
bool Owns(const Pack& p, const StringSet& owned, bool everything_unlocked);
/// The pack a player hears for `kind`: their pick when they own it, else the kind's starter; nullptr when there is none.
const Pack* Active(const Catalog& c, Kind kind, std::string_view picked, const StringSet& owned, bool everything_unlocked);

/// The words the announcer's line stamps on the HUD ("ARENA 5", "25 COMBO", "RATED S+"); "" for the Merchant's.
std::string StampWords(Moment m, int number, bool plus);

/// Whether a moment speaks at all: a volume of 0 is off; in Style Run the announcer is Wesker's letters alone (the
/// workshop's Q7 answer, "Style stays Wesker's alone"), the Merchant still speaks in its shops.
bool Speaks(Moment m, bool style_run, int volume);

/// The Merchant waits this long between lines, so a buying spree is not a stutter (the workshop's "Decided").
inline constexpr double kMerchantGap = 1.5;
/// MOD SETTINGS' VOICES rows: 0 (off) to 10, 7 by default (a little under the game's voices, like Wesker's calls).
inline constexpr int kVolumeMax = 10;
inline constexpr int kVolumeDefault = 7;
/// A volume's gain on the clip's samples (they peak at about -1 dBFS).
double VolumeGain(int volume);

/// Decides each line as it comes: the Merchant's gap, a shop visit's one greeting, and never the same take twice in a row.
struct Caller {
    double merchant_at = -100.0;  // the Merchant's last line
    long long greeted = -1;       // the shop visit greeted last
    std::array<int, kMomentCount> last{};  // each moment's last take, plus one (0: none yet)

    /// A Merchant line (not the greeting) may play at `now`: none within kMerchantGap of the last.
    [[nodiscard]] bool MerchantReady(double now) const { return now - merchant_at >= kMerchantGap; }
    /// The greeting of shop visit `visit` (a number that grows with each visit): true once a visit.
    bool Greet(long long visit, double now);
    /// The Merchant spoke at `now` (its gap starts again).
    void MerchantSpoke(double now) { merchant_at = now; }
    /// A take of `takes` for `m`, from `roll` (any number): not the last one when there are two or more; -1 when none.
    int Pick(Moment m, int takes, std::uint32_t roll);
};

}  // namespace rm::voices
