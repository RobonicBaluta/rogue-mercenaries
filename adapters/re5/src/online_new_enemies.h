#pragma once

// The new enemies online (2026-12-23, desk new-enemies-online, the "Online: the same run as solo" workshop's X: "Shield, Bomber,
// Brute, Runner and Leech variants, plaga forms, the Shrieker, the Executioner, mods-folder enemies and big ones breaking in,
// copied to the partner's PC"). The host's run plans them as solo's (rm::PlanPlagas, PlanVariants, PlanEnemyMods, PlanBreakIns,
// the run's guests). What they need loaded on both PCs crosses as Extras:
// - the host's intermission view, once the vote is settled (View::extras): what the next arena brings, which both PCs add to the
//   stage's loads (UpdatePreloads) and the mod's look (UpdateModRedirects, on a PC whose mods folder has it);
// - the guest's readiness pulse (arena_wire::Message::loads): what its PC holds in memory now, of every class Extras can name
//   and every variant's weapon;
// - the host's spawns (Check): a class from another stage, a plaga form or a variant's weapon only when both PCs hold it. A
//   carrier's plaga type itself crosses in RE5's own enemy message (event 6: unit +0x1F8C, packet byte 0x1A, research/
//   re5-engine-map.md), the variants' looks and tricks in the heartbeat's units block (arena_wire ArenaUnits).
// Plain data and the content, no game memory.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "majini_look.h"
#include "online_bingo.h"
#include "online_extras.h"
#include "rm/content.h"
#include "rm/run_controller.h"

namespace rmre5::online_new_enemies {

// Every class an arena's extras can bring, sorted (the same list on both PCs: economy.json is in the handshake's content hash):
// the run's travelling guests, the big ones breaking in, the plaga forms and the mods folder enemies' bases. Past kMaxClasses
// none would ever be held, so none is made online.
inline std::vector<std::string> Classes(const rm::Content& content) {
    const rm::EconomyConfig& eco = content.economy();
    std::set<std::string> all;
    for (const auto& [cls, home] : eco.run_rosters.guests) all.insert(cls);
    for (const std::string& cls : eco.break_ins.classes) all.insert(cls);
    for (const auto& form : eco.plagas.forms) all.insert(form.unit_class);
    for (const auto& mod : eco.enemy_mods) all.insert(mod.bases.begin(), mod.bases.end());
    all.erase(std::string());
    std::vector<std::string> out(all.begin(), all.end());
    if (out.size() > kMaxClasses) out.resize(kMaxClasses);
    return out;
}

inline int IndexOf(const std::vector<std::string>& list, std::string_view cls) {
    const auto it = std::find(list.begin(), list.end(), cls);
    return it == list.end() ? -1 : static_cast<int>(it - list.begin());
}

inline bool HasClass(const Extras& e, const std::vector<std::string>& list, std::string_view cls) {
    const int i = IndexOf(list, cls);
    return i >= 0 && (e.classes >> i) & 1u;
}

inline int VariantIndex(const rm::Content& content, std::string_view id) {
    const auto& kinds = content.economy().variants.kinds;
    for (std::size_t i = 0; i < kinds.size() && i < kMaxVariants; ++i)
        if (kinds[i].id == id) return static_cast<int>(i);
    return -1;
}

inline int ModIndex(const rm::Content& content, std::string_view id) {
    const auto& mods = content.economy().enemy_mods;
    for (std::size_t i = 0; i < mods.size() && i < kMaxMods; ++i)
        if (mods[i].id == id) return static_cast<int>(i) + 1;
    return 0;
}

inline const rm::EconomyConfig::EnemyMod* ModOf(const rm::Content& content, std::uint8_t mod) {
    const auto& mods = content.economy().enemy_mods;
    return mod >= 1 && mod <= mods.size() && mod <= kMaxMods ? &mods[mod - 1] : nullptr;
}

// The plaga form's class of a carrier's type (economy.json's plagas.forms; "" for none).
inline std::string PlagaClass(const rm::Content& content, int type) {
    for (const auto& form : content.economy().plagas.forms)
        if (form.type == type) return form.unit_class;
    return {};
}

// A variant's weapon (its "arm" field), or -1 for none (the Brute, the Runner, the Leech).
inline std::int64_t VariantArm(const rm::EconomyConfig::Variants::Kind& kind) {
    for (const auto& [field, value] : kind.fields)
        if (field == "arm") return static_cast<std::int64_t>(value);
    return -1;
}

// What the run's node now brings (after the vote, the next arena's): its plaga forms, its variants, its guests, its big one
// breaking in and its enemy from the mods folder (a heavy one's base comes as its champion or break-in, already a class here).
inline Extras Planned(const rm::Content& content, const rm::RunController& run) {
    Extras e;
    const std::vector<std::string> list = Classes(content);
    const auto add = [&](std::string_view cls) {
        if (const int i = IndexOf(list, cls); i >= 0) e.classes |= 1u << i;
    };
    for (const int type : run.PlannedPlagas()) add(PlagaClass(content, type));
    for (const std::string& id : run.PlannedVariants())
        if (const int i = VariantIndex(content, id); i >= 0) e.variants = static_cast<std::uint8_t>(e.variants | (1u << i));
    for (const std::string& cls : run.PlannedGuests()) add(cls);
    if (const auto big = run.PlannedBreakIn()) add(big->unit_class);
    // A "?" stop's big one for the next arena (Hunted's hunter, The Executioner's Promise's "Slip away"): named before the vote.
    if (const std::string& hunter = run.state().stop_next.break_in_class; !hunter.empty()) add(hunter);
    if (const auto* mod = run.PlannedModEnemy()) e.mod = static_cast<std::uint8_t>(ModIndex(content, mod->id));
    // Project Bingo's part (desk project-bingo-online): both PCs read it into memory for the arena, with its stock classes.
    e.bingo = online_bingo::BitOf(run.PlannedBingo());
    return e;
}

// What Extras ask to be loaded: their classes, their variants' weapons and their mod.
struct Loads {
    std::vector<std::string> classes;
    std::vector<std::int64_t> arms;
    const rm::EconomyConfig::EnemyMod* mod = nullptr;
};
inline Loads LoadsOf(const rm::Content& content, const Extras& e) {
    Loads out;
    const std::vector<std::string> list = Classes(content);
    for (std::size_t i = 0; i < list.size(); ++i)
        if ((e.classes >> i) & 1u) out.classes.push_back(list[i]);
    const auto& kinds = content.economy().variants.kinds;
    for (std::size_t i = 0; i < kinds.size() && i < kMaxVariants; ++i)
        if ((e.variants >> i) & 1u)
            if (const std::int64_t arm = VariantArm(kinds[i]); arm > 0) out.arms.push_back(arm);
    out.mod = ModOf(content, e.mod);
    // Project Bingo's part: the game's classes and weapons its enemies are built on (its own archives are the mod's to read).
    for (const std::string& cls : online_bingo::StageClasses(e.bingo))
        if (std::find(out.classes.begin(), out.classes.end(), cls) == out.classes.end()) out.classes.push_back(cls);
    for (const std::int64_t arm : online_bingo::StageArms(e.bingo))
        if (std::find(out.arms.begin(), out.arms.end(), arm) == out.arms.end()) out.arms.push_back(arm);
    return out;
}

// What this PC holds now: each class of Classes() whose archive is in memory (`classLoaded(name)`), each variant whose weapon
// is (`armLoaded(arm)`, every form the game may turn it into; a variant without one always), and the arena's mod when its
// look is worn here (`modWorn`, Extras::mod's number or 0), Project Bingo's parts in memory here (`bingo`, its bits) and the
// Kijuju looks this PC dresses the host's copies in (`looks`, majini_look.h DressedLooks).
template <class ClassLoaded, class ArmLoaded>
Extras Held(const rm::Content& content, ClassLoaded classLoaded, ArmLoaded armLoaded, std::uint8_t modWorn, std::uint8_t bingo = 0,
            std::uint8_t looks = 0) {
    Extras e;
    const std::vector<std::string> list = Classes(content);
    for (std::size_t i = 0; i < list.size(); ++i)
        if (classLoaded(list[i])) e.classes |= 1u << i;
    const auto& kinds = content.economy().variants.kinds;
    for (std::size_t i = 0; i < kinds.size() && i < kMaxVariants; ++i) {
        const std::int64_t arm = VariantArm(kinds[i]);
        if (arm <= 0 || armLoaded(arm)) e.variants = static_cast<std::uint8_t>(e.variants | (1u << i));
    }
    e.mod = ModOf(content, modWorn) != nullptr ? modWorn : 0;
    e.bingo = static_cast<std::uint8_t>(bingo & kBingoBits);
    e.looks = static_cast<std::uint8_t>(looks & kLookBits);
    return e;
}

// What both PCs hold: the classes, variants, Project Bingo's parts and Kijuju looks each holds (the mod is each PC's own look:
// the host's).
inline Extras Both(const Extras& host, const Extras& guest) {
    return {host.classes & guest.classes, static_cast<std::uint8_t>(host.variants & guest.variants), host.mod,
            static_cast<std::uint8_t>(host.bingo & guest.bingo), static_cast<std::uint8_t>(host.looks & guest.looks)};
}

// Whether the host may make a spawn as the director asked for it online. `both`: what both PCs hold (Both); nullopt while the
// partner's PC has said nothing yet (an older pulse, or none). `stageClasses`: the loaded map's own classes, which both PCs load
// with the stage as before. A class of Classes() from elsewhere needs both PCs to hold it; a carrier's plaga its form; a
// variant its weapon (a variant without one needs nothing); a Kijuju look both PCs to dress it (Extras::looks).
struct Allow {
    bool unit = true;     // false: the class cannot come (the director takes it as unavailable here)
    bool plaga = true;    // false: it comes without its plaga (type 0)
    bool variant = true;  // false: it comes as a plain one of its class (no variant, its weapon the class's own)
    bool look = true;     // false: a Kijuju look comes as its plain fighter on both PCs (SpawnSpec::lookCrosses)
    bool operator==(const Allow&) const = default;
};
inline Allow Check(const rm::Content& content, const std::optional<Extras>& both, const std::set<std::string>& stageClasses,
                   std::string_view cls, int plaga, std::string_view variant) {
    Allow a;
    const std::vector<std::string> list = Classes(content);
    const Extras held = both.value_or(Extras{});
    if (IndexOf(list, cls) >= 0 && !stageClasses.count(std::string(cls))) a.unit = HasClass(held, list, cls);
    if (plaga > 0) {
        const std::string form = PlagaClass(content, plaga);
        a.plaga = !form.empty() && HasClass(held, list, form);
    }
    if (!variant.empty()) {
        const int i = VariantIndex(content, variant);
        const auto& kinds = content.economy().variants.kinds;
        a.variant = i >= 0 && (VariantArm(kinds[static_cast<std::size_t>(i)]) <= 0 || ((held.variants >> i) & 1u));
    }
    if (const std::uint8_t bit = LookBit(cls)) a.look = (held.looks & bit) != 0;
    return a;
}

// The host's verdict on one spawn: Check against what both PCs hold, once the guest's PC has said so for this arena (`fresh`: a
// pulse came after the arena began; the one before may be the last map's). A class that needs the guest's word and has none yet
// waits (`wait`: tried again shortly) rather than leave the arena; so does a Kijuju look the host dresses itself (rather than
// come plain; one the host cannot dress has nothing to wait for).
struct Verdict {
    Allow allow;
    bool wait = false;
    const char* lookWhy = "";  // why a Kijuju look comes plain on both PCs (allow.look false), for the host's log
};
inline Verdict Gate(const rm::Content& content, const Extras& host, const std::optional<Extras>& guest, bool fresh,
                    const std::set<std::string>& stageClasses, std::string_view cls, int plaga, std::string_view variant) {
    const std::optional<Extras> both = fresh && guest ? std::optional<Extras>(Both(host, *guest)) : std::nullopt;
    Verdict v{Check(content, both, stageClasses, cls, plaga, variant), false};
    const bool hostDresses = (host.looks & LookBit(cls)) != 0;
    v.wait = (!v.allow.unit || (!v.allow.look && hostDresses)) && !both;
    if (!v.allow.look)
        v.lookWhy = !hostDresses ? "this PC does not dress it itself (its table, its hooks or its loads)"
                    : !both      ? "the partner's PC has said nothing of what it holds in this arena"
                                 : "the partner's PC does not dress it (its lookup not the mod's, or the look's archive not in memory there)";
    return v;
}

// An online Duo stage loads its own set data's enemies with it, not its roster (a campaign area's roster loads as solo's does):
// its Kijuju looks (maps.json "look": the Town Majini in the campaign's clothes, Public Assembly's men) load besides on both PCs,
// with their profiles' weapons (2026-12-28, desk next-things-for-online R). Their fighters come with them (resources.cpp
// AddLookFighters); a carrier's plaga is the host's gate's (Gate). Empty for a stage without them.
inline Loads StageLooks(const rm::Content& content, int stage) {
    Loads out;
    const rm::MapDef* map = content.FindMapByStage(stage);
    if (map == nullptr) return out;
    const auto addArm = [&](std::int64_t arm) {
        if (arm > 0 && std::find(out.arms.begin(), out.arms.end(), arm) == out.arms.end()) out.arms.push_back(arm);
    };
    for (const rm::MapEnemy& e : map->roster) {
        if (!e.look || e.offline || e.weight <= 0.0) continue;
        if (std::find(out.classes.begin(), out.classes.end(), e.unit_class) == out.classes.end()) out.classes.push_back(e.unit_class);
        for (const std::int64_t arm : e.arms) addArm(arm);
        for (const rm::EnemyProfile& p : e.profiles)
            for (const auto& [field, value] : p.fields)
                if (field == "arm") addArm(static_cast<std::int64_t>(value));
    }
    return out;
}

// The classes a stage loads with its own enemies on both PCs, as maps.json has them (online: no offline-only one; a Duo stage's
// Kijuju looks by StageLooks), and the Town Majini (every online arena makes it); for Check's `stageClasses`.
inline std::set<std::string> StageClasses(const rm::Content& content, int stage) {
    std::set<std::string> out{"uEm10"};
    if (const rm::MapDef* map = content.FindMapByStage(stage))
        for (const rm::MapEnemy& e : map->roster)
            if (!e.offline) out.insert(e.unit_class);
    return out;
}

// Whether the next arena on the map already loaded (the same stage again: online keeps it loaded) must load it again for its
// extras: a class, a plaga form or a variant's weapon the map's own enemies do not bring. Both PCs decide it from the same view
// (the host from its run, the guest from the host's view of it), so both travel or neither. A mod's look alone does not.
inline bool NeedsLoad(const rm::Content& content, const Extras& e, int stage) {
    std::set<std::string> classes = StageClasses(content, stage);
    std::set<std::int64_t> arms;
    if (const rm::MapDef* map = content.FindMapByStage(stage)) {
        for (const rm::MapEnemy& enemy : map->roster) {
            if (enemy.offline) continue;
            arms.insert(enemy.arms.begin(), enemy.arms.end());
            for (const rm::EnemyProfile& p : enemy.profiles) {
                for (const auto& [field, value] : p.fields) {
                    if (field == "arm") arms.insert(static_cast<std::int64_t>(value));
                    if (field == "plaga") classes.insert(PlagaClass(content, static_cast<int>(value)));
                }
            }
        }
    }
    const Loads loads = LoadsOf(content, e);
    return std::any_of(loads.classes.begin(), loads.classes.end(), [&](const std::string& c) { return !classes.count(c); }) ||
           std::any_of(loads.arms.begin(), loads.arms.end(), [&](std::int64_t a) { return !arms.count(a); });
}

// Within this content's lists (a bit past them is a malformed message).
inline bool Fits(const rm::Content& content, const Extras& e) {
    const std::size_t classes = Classes(content).size();
    const std::size_t kinds = std::min(content.economy().variants.kinds.size(), kMaxVariants);
    return (classes >= 32 || (e.classes >> classes) == 0) && (kinds >= 8 || (e.variants >> kinds) == 0) &&
           (e.mod == 0 || ModOf(content, e.mod) != nullptr) && e.bingo <= kBingoBits && e.looks <= kLookBits;
}

// The placement fields the host's spawn keeps online. RE5's own enemy message (event 6) carries a dynamic enemy's class, its
// weapon's low 16 bits, its plaga type (packet byte 0x1A) and its look (unit +0x1930, one byte), not the rest of its descriptor,
// so the host makes it with these alone and both PCs build the same enemy:
// - its carrier's plaga (`plaga`: what the host's gate left it, 0 for none);
// - the look its profile names (maps.json "montage"). The descriptor's apply sets it on the unit (0x00CCDD61, through the setter
//   0x0084DBF0), and the uEm10 look initializer the host runs before announcing (0x0085DAE0) draws a look only for -1, so the
//   named one is kept and crosses. The megaphone Majini (uEm21, one look: em2100) has montage 0 in every placement of the game's;
//   online it was drawn at random (1, 8, ...) and came headless on both PCs (2026-12-24, MrPatriot's "Megaphone Majini Is Kinda
//   Headless Online"). The last one named wins, as in the descriptor; one past the wire's byte (0..254, 255 the unset sentinel)
//   is left to the draw.
inline rm::SpawnFields OnlinePlacementFields(const rm::SpawnFields& fields, int plaga) {
    rm::SpawnFields out;
    if (plaga > 0) out.emplace_back("plaga", static_cast<double>(plaga));
    std::optional<double> look;
    for (const auto& [name, value] : fields)
        if (name == "montage") look = value;
    if (look && *look >= 0.0 && *look <= 254.0) out.emplace_back("montage", *look);
    return out;
}

// The log's line of Extras ("uEm0d uEm23 variants shield,brute mod shrieker kijuju looks uEm1d"; "none").
inline std::string Line(const rm::Content& content, const Extras& e) {
    std::string out;
    const Loads loads = LoadsOf(content, e);
    for (const std::string& cls : loads.classes) out += (out.empty() ? "" : " ") + cls;
    std::string kinds;
    const auto& list = content.economy().variants.kinds;
    for (std::size_t i = 0; i < list.size() && i < kMaxVariants; ++i)
        if ((e.variants >> i) & 1u) kinds += (kinds.empty() ? "" : ",") + list[i].id;
    if (!kinds.empty()) out += (out.empty() ? "variants " : " variants ") + kinds;
    if (loads.mod != nullptr) out += (out.empty() ? "mod " : " mod ") + loads.mod->id;
    if (e.bingo) out += (out.empty() ? "project bingo " : " project bingo ") + online_bingo::Names(e.bingo);
    std::string looks;
    for (const char* look : kLooks)
        if (e.looks & LookBit(look)) looks += (looks.empty() ? "" : ",") + std::string(look);
    if (!looks.empty()) out += (out.empty() ? "kijuju looks " : " kijuju looks ") + looks;
    return out.empty() ? std::string("none") : out;
}

}  // namespace rmre5::online_new_enemies
