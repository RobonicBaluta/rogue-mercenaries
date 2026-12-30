#include "bingo_units.h"

#include <MinHook.h>
#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <utility>
#include <vector>

#include "address_space.h"
#include "bingo_cuts.h"
#include "bingo_plugin.h"
#include "bingo_versions.h"
#include "director.h"
#include "engine.h"
#include "log.h"
#include "memory.h"
#include "re5_layout.h"
#include "resource_heap.h"
#include "rm/project_bingo.h"

namespace rmre5::bingounits {

namespace {

namespace plugin = bingoplugin;
using bingomemory::Needs;
using bingomemory::Room;
using bingomemory::Verdict;

// ---- The versions whose insides this mod knows (El Gigante's): bingo_versions.h ----
using Version = bingoversions::Version;
// Its "a place this far from the map's middle is nonsense" (Version::farLimit; float, squared: 1e10 = 1 km), read by 40 of
// its tests of a place or a direction in V2 and V3 alike: the Giant's player and walk-mesh pieces (no target and no route: his
// Wait every 350 ms), his climb's zone, the mount, the Cut, hits, the Sisters' and the Zealots' moves. The Savanna's fight is
// 2.4 km out (2026-12-17).
constexpr float kFarLimitWide = 1e12f;  // 10 km: every stage of the game, and still far short of a wild value
constexpr std::size_t kParasiteHitSlot = 0x20C;
constexpr std::size_t kMayHurtSlot = 0x204;  // the mod leaves the game's own there (kFnEm45MayHurt)
// The Giant: his parasites (uEm45's five parts, 0 to 3 on his front and 4 on his back), what shooting him lowers until he
// kneels, and his actions while he is down: kneeling, the parasites out, their end, his back open.
constexpr std::size_t kGiantParts = 0x1F64;
constexpr std::size_t kGiantRearPart = 0x1F74;
constexpr std::size_t kGiantKneel = 0x1F50;
constexpr int kActKneel = 0x17, kActParasites = 0x1A, kActParasitesGone = 0x19, kActOpen = 0x1B;
constexpr std::uint32_t kGiantDown = 1u, kGiantStaggered = 4u;  // of his own flags, where a parasite has its own (kPartFlags)
constexpr double kKneelByItself = 0.3;                          // a hit has brought him down by then
constexpr double kKneelAgain = 0.5;
constexpr float kKneelKept = 60000.0f;  // more than one hit takes; the game's own starts at 20,000
constexpr int kFrontParts = 4;
constexpr int kPartActDie = 4;
constexpr std::size_t kHitAmount = 0x28, kHitLive = 0x48, kHitAttack = 0xA4;
constexpr std::uint32_t kPartOut = 1u, kPartDead = 2u, kPartDying = 8u;
constexpr std::size_t kPartOwner = 0x18;
constexpr std::size_t kPartIndex = 0x1F58;
constexpr std::size_t kPartCounter = 0x1F50;
constexpr std::size_t kPartFlags = 0x1BB4;
constexpr int kRearIndex = 4;

std::uintptr_t Base() { return reinterpret_cast<std::uintptr_t>(plugin::Now().module); }

std::uint32_t ImageSize(std::uintptr_t base) {
    const auto nt = base + ReadOr<std::uint32_t>(base + 0x3C, 0);
    return ReadOr<std::uint32_t>(nt + 0x50, 0);
}

std::uint32_t Stamp(std::uintptr_t base) {
    const auto nt = base + ReadOr<std::uint32_t>(base + 0x3C, 0);
    return ReadOr<std::uint32_t>(nt + 8, 0);
}

// The version running, if this mod knows its insides (by its header); null for any other.
const Version* Known() {
    const std::uintptr_t base = Base();
    return base != 0 ? bingoversions::Find(Stamp(base), ImageSize(base)) : nullptr;
}

// Where the version running keeps `what`, in its module; 0 when this mod does not know the version.
std::uintptr_t At(std::uintptr_t Version::*what) {
    const Version* v = Known();
    return v != nullptr ? Base() + v->*what : 0;
}

// ---- The class lookup ----
using LookupFn = std::uintptr_t(__cdecl*)(const char* name, std::uintptr_t base);

// What the set spawn's lookup call goes to: the mod's, or 0 while it is the game's (or anything else's).
std::uintptr_t LookupTarget() {
    const std::uintptr_t base = Base();
    if (base == 0 || ReadOr<std::uint8_t>(re5::addr::kCallSpawnClassLookup, 0) != 0xE8) return 0;
    const std::uintptr_t to = re5::addr::kCallSpawnClassLookup + 5 + ReadOr<std::uint32_t>(re5::addr::kCallSpawnClassLookup + 1, 0);
    return to >= base && to < base + ImageSize(base) ? to : 0;
}

// Its lookup reads the set's placement record from EDI (the set spawn holds it there): none here.
__declspec(noinline) std::uintptr_t CallLookup(std::uintptr_t fn, const char* which, std::uintptr_t under) {
    std::uintptr_t result = 0;
    __try {
        __asm {
            push edi
            mov eax, fn
            mov ecx, which
            mov edx, under
            xor edi, edi
            push edx
            push ecx
            call eax
            add esp, 8
            pop edi
            mov result, eax
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
    return result;
}

struct Form {
    std::string_view form;
    std::string_view part;
    const char* name;
    int profile;  // Re4SetSpawnProfile while it is asked: a Zealot's robes (6 black, 8 wine red); 0: as it is
};
constexpr Form kForms[] = {
    {rm::bingo::kZealot, rm::bingo::kCult, "uEm10a", 6},
    {rm::bingo::kLeader, rm::bingo::kCult, "uEm10a", 8},
    {rm::bingo::kSisterA, rm::bingo::kSisters, "uEm22a", 0},
    {rm::bingo::kSisterB, rm::bingo::kSisters, "uEm22b", 0},
    {rm::bingo::kElGigante, rm::bingo::kGiant, "uEm45a", 0},
};

std::uintptr_t Ask(const Form& f) {
    const std::uintptr_t fn = LookupTarget();
    if (fn == 0) return 0;
    const auto set = f.profile != 0 ? plugin::SetSpawnProfile() : nullptr;
    const int before = set != nullptr ? set(f.profile) : 0;
    const std::uintptr_t dti = CallLookup(fn, f.name, re5::addr::kDtiLookupUnitBase);
    if (set != nullptr) set(before);
    return dti;
}

// ---- Memory ----
const Needs& NeedsOf(std::string_view part) {
    static std::map<std::string, Needs, std::less<>> known;
    if (const auto it = known.find(part); it != known.end()) return it->second;
    Needs needs;
    for (const plugin::Archive& a : plugin::kArchiveList) {
        if (part != a.part) continue;
        const std::wstring path = plugin::Now().root + L"\\" + std::wstring(plugin::kArchives) + a.path;
        const HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;
        std::vector<std::uint8_t> head(bingomemory::kHeaderBytes);
        DWORD got = 0;
        LARGE_INTEGER size{};
        if (GetFileSizeEx(h, &size) && ReadFile(h, head.data(), static_cast<DWORD>(head.size()), &got, nullptr) && got == head.size()) {
            const std::size_t table = bingomemory::Entries(head.data()) * bingomemory::kEntryBytes;
            head.resize(bingomemory::kHeaderBytes + table);
            if (table > 0 && ReadFile(h, head.data() + bingomemory::kHeaderBytes, static_cast<DWORD>(table), &got, nullptr) && got == table)
                (void)bingomemory::Add(needs, head.data(), head.size(), static_cast<std::uint64_t>(size.QuadPart));
        }
        CloseHandle(h);
    }
    return known.emplace(std::string(part), needs).first->second;
}

double LimitMb() {
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    return static_cast<double>(reinterpret_cast<std::uintptr_t>(si.lpMaximumApplicationAddress)) / bingomemory::kMb + 1.0;
}

Room RoomNow() {
    const addrspace::Usage u = addrspace::Read();
    const resourceheap::Numbers h = resourceheap::Read();
    return Room{static_cast<double>(u.limitMb), static_cast<double>(u.freeMb), static_cast<double>(u.largestFreeMb), h.sizeMb, h.largestFreeMb, h.sessionPeakMb};
}

std::set<std::string, std::less<>> g_ready;
std::set<std::string, std::less<>> g_failed;
bool g_wentWithout = false;

// ---- El Gigante ----
// Two at most: his Nightmare's pair (the Nightmare El Gigante workshop, 2026-12-23: "two"), each with a fight of his own; one
// otherwise. His hits arrive as his own update runs, which need not be the thread of our tick.
constexpr int kGiants = 2;
std::recursive_mutex g_giantLock;
std::array<std::atomic<std::uintptr_t>, kGiants> g_giantUnits{};
bool g_climbCheckHooked = false;
using ClimbCheckFn = int(__cdecl*)(std::uintptr_t player, unsigned seat, std::uintptr_t giant);
ClimbCheckFn g_origClimbCheck = nullptr;
using ParasiteHitFn = std::uint32_t(__thiscall*)(std::uintptr_t self, std::uintptr_t hit);
ParasiteHitFn g_origParasiteHit = nullptr;
using MayHurtFn = std::uint32_t(__thiscall*)(std::uintptr_t self, std::uint32_t region, std::uint32_t amount);

double Seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct Giant {
    std::uintptr_t unit = 0;
    bingocuts::Climbs climbs;
    bingocuts::Shooting shooting;
    int parasiteWas = -1;        // the rear one's health as last written or read; -1: not seen yet
    bool down = false;           // on his knees or open
    bool cut = false;            // a climb cut him since he went down
    bool cutting = false;        // the damage under way is a press of the Cut
    bool parasitesDie = false;   // a flash or a blast reached them
    bool parasiteTold = false;   // the log has a refused death
    double knelt = -100.0;       // when he was brought down
    double began = 0.0;
    double nextKneel = 0.0;      // when he is brought down from here next, should no hit do it
    bool mayHurtOurs = false;    // his answer to a hit is ours (SwapMayHurt); without it his knees stay the game's
    std::uint32_t weapon = 0;    // of the hit under way (bingocuts::WeaponOf)
    int hits = 0;                // ... that counted, in this round
    double waitSince = -1.0;     // standing in his Wait since (up, no climb); -1: not now
    double lastTick = 0.0;       // GiantTick's last: a pause (no ticks) begins the wait's measure again
    bool stallTold = false;      // the log has why he stands (TellStall), once a fight
    bool flameTold = false;      // the log has the flame on a parasite, once a fight
    double openSince = -1.0;     // his back open (kActOpen) since; -1: not now
    bool openClimbed = false;    // ... and a climb began meanwhile
    int groundTaken = 0;         // ... and his health taken from the ground meanwhile (bingocuts::Ground)
    bool groundTold = false;     // ... and the log has its first
    int counterWas = -1;         // the counter of the parasite on his back as last written or read; -1: not seen yet
    bool emptied = false;        // the last Cut from the ground emptied that parasite: Project Bingo's death is his
    bool emptiedWaits = false;   // ... and the mod waits for it (once a fight)
    double emptiedFor = 0.0;     // ... so long, in ticks' time (a pause is none)
    double emptiedLast = 0.0;    // ... its last tick
    bool backHit = false;        // a hit or the flame reached that parasite since the last tick (what it lost is no reset of the game's)
    bool backRocket = false;     // ... and one of them a rocket's
    bool openWas = false;        // his back open, its parasite out and alive, on the last tick
    bool oddTold = false;        // the log has a drop too big for hits (once a fight)
    std::uint8_t riders = 0;     // the players who climbed him, by their index (bit per player 0..3; GiantNow::riders)
};
std::array<Giant, kGiants> g_giants;
// The climb's record (Version::activeMount, its _mount_claim: "mount179 claimed actor=%p rider=%u local=%u route=%u"): the
// rider's player index at +0x12C (0..3), for a climb of this PC's player and of the partner's alike (V3, read statically
// 2026-12-25: _mount_claim.isra.0 rva 0x1B570 stores its ecx, checked <= 3, there).
constexpr std::size_t kMountRider = 0x12C;
// V3's _validate_gigante_cut (+0x10370), read only for the local rider's prompt.
constexpr std::size_t kMountPlayer = 0x34, kMountPhase = 0x38, kMountPresses = 0x40;
constexpr std::size_t kMotionLayer0Flags = 0x388;
// Separate from the host's fight slots. The guest observes V3's own checks on its copy.
std::array<bingoprompt::Watch, kGiants> g_onlineGiants;  // under g_giantLock
bool g_onlineCutSeen = false;  // one log per mount, from V3's own count
// The mod's climb check asked and answered yes while his back is open (ClimbCheckDetour; told as it closes, GiantTick).
std::array<std::atomic<unsigned>, kGiants> g_climbAsked{}, g_climbAllowed{};

// The slot of the giant `unit` is (any thread, no lock); -1: none of ours.
int SlotOf(std::uintptr_t unit) {
    if (unit == 0) return -1;
    for (int i = 0; i < kGiants; ++i) {
        if (g_giantUnits[static_cast<std::size_t>(i)].load(std::memory_order_relaxed) == unit) return i;
    }
    return -1;
}

bool AnyGiant() {
    return std::any_of(g_giantUnits.begin(), g_giantUnits.end(), [](const auto& u) { return u.load(std::memory_order_relaxed) != 0; });
}

// ---- The other waits while one is climbed (the Nightmare El Gigante workshop, 2026-12-23: "waits") ----
// While a player is on one giant's back, Project Bingo's choice of a player (Version::selectPlayer) answers none for the other:
// every one of its callers then does nothing (no route, no steering, no attack, no punch), so he stands where he is. The
// giant held (0: none); a plain word the detour reads (written on our tick, read on the game's: one aligned load).
volatile std::uintptr_t g_heldGiant = 0;
std::uintptr_t g_origSelectPlayer = 0;  // MinHook's way on to its own
bool g_selectTried = false;

__declspec(naked) void SelectPlayerDetour() {
    __asm {
        test eax, eax
        jz pass
        cmp eax, dword ptr [g_heldGiant]
        jne pass
        xor eax, eax
        ret
    pass:
        jmp dword ptr [g_origSelectPlayer]
    }
}

// Once, when a second giant begins (a lone one's fight stays as it was): for a version known, its code as expected.
void HookSelectPlayer() {
    if (std::exchange(g_selectTried, true)) return;
    const Version* v = Known();
    const std::uintptr_t at = At(&Version::selectPlayer);
    if (v == nullptr || v->selectPlayer == 0 || !BytesMatch(at, v->selectPlayerBytes)) {
        RM_LOGW("bingo: its choice of a player is not the known code; while one El Gigante is climbed the other is not held");
        return;
    }
    const auto target = reinterpret_cast<void*>(at);
    MH_STATUS s = MH_CreateHook(target, reinterpret_cast<void*>(&SelectPlayerDetour), reinterpret_cast<void**>(&g_origSelectPlayer));
    if (s == MH_OK) s = MH_EnableHook(target);
    if (s == MH_OK) {
        RM_LOGI("bingo: its choice of a player hooked (%08X): while one El Gigante is climbed the other stands", static_cast<unsigned>(at));
    } else {
        RM_LOGW("bingo: its choice of a player could not be hooked (%s); while one El Gigante is climbed the other is not held", MH_StatusToString(s));
    }
}

// The giant on whose back a player is now (`mounted`, 0 none): the other of ours is held, or none.
void Hold(std::uintptr_t mounted) {
    std::uintptr_t held = 0;
    if (const int m = SlotOf(mounted); m >= 0 && g_origSelectPlayer != 0) {
        for (int k = 0; k < kGiants; ++k) {
            const std::uintptr_t u = g_giantUnits[static_cast<std::size_t>(k)].load(std::memory_order_relaxed);
            if (k != m && u != 0) held = u;
        }
    }
    const std::uintptr_t was = g_heldGiant;
    if (was == held) return;
    g_heldGiant = held;
    if (held != 0) {
        RM_LOGI("bingo: El Gigante %08X is climbed: %08X stands where he is till the climb ends", static_cast<unsigned>(mounted),
                static_cast<unsigned>(held));
    } else {
        RM_LOGI("bingo: the climb is over: El Gigante %08X comes on again", static_cast<unsigned>(was));
    }
}

int GiantAction(std::uintptr_t unit) { return ReadOr<std::int32_t>(unit + re5::off::kCharActionRequest, -1); }
bool DownAction(int a) { return a == kActKneel || a == kActParasites || a == kActParasitesGone || a == kActOpen; }

// One climb each time he is down: the next is refused as the mod itself refuses one, no prompt.
int __cdecl ClimbCheckDetour(std::uintptr_t player, unsigned seat, std::uintptr_t giant) {
    const int i = SlotOf(giant);
    if (i >= 0) {
        std::lock_guard lock(g_giantLock);
        const Giant& g = g_giants[static_cast<std::size_t>(i)];
        if (g.cut && !g.climbs.climbing) return 0;
    }
    const int yes = g_origClimbCheck(player, seat, giant);
    if (player && giant) {
        std::lock_guard lock(g_giantLock);
        for (auto& watch : g_onlineGiants) {
            if (watch.unit == giant) watch.See(player, seat, yes != 0, Seconds());
        }
    }
    if (i >= 0 && GiantAction(giant) == kActOpen) {
        g_climbAsked[static_cast<std::size_t>(i)].fetch_add(1, std::memory_order_relaxed);
        if (yes != 0) g_climbAllowed[static_cast<std::size_t>(i)].fetch_add(1, std::memory_order_relaxed);
    }
    return yes;
}

// A blow at his open back: the mod kills the parasite at once (a melee blow, a rocket), and him with it. Here it is a hit
// like any other, and never more than the parasite can take: the climb is what cuts him.
std::uint32_t __fastcall ParasiteHitDetour(std::uintptr_t self, void*, std::uintptr_t hit) {
    if (SlotOf(ReadOr<std::uintptr_t>(self + kPartOwner, 0)) >= 0 &&
        ReadOr<std::uint32_t>(self + kPartIndex, 0) == static_cast<std::uint32_t>(kRearIndex))
        return std::min<std::uint32_t>(ReadOr<std::uint32_t>(hit + kHitAmount, 0), 1000u);
    return g_origParasiteHit(self, hit);
}

// The game's own: lowers what is left until he kneels by the hit's damage and says no, his health is not for shots. With
// its answer yes the hit goes on to his health (hooks_combat.cpp's SubHp, GiantTakes), and only that decides when he kneels:
// the game's far hits never bring him down, and its amounts are not the run's.
std::uint32_t __fastcall GiantMayHurtDetour(std::uintptr_t self, void*, std::uint32_t region, std::uint32_t amount) {
    const auto own = reinterpret_cast<MayHurtFn>(re5::addr::kFnEm45MayHurt);
    const int i = SlotOf(self);
    if (i < 0) return own(self, region, amount);
    std::lock_guard lock(g_giantLock);
    (void)SafeStore(self + kGiantKneel, kKneelKept);
    (void)own(self, region, amount);  // his parasites' own staggers
    (void)SafeStore(self + kGiantKneel, g_giants[static_cast<std::size_t>(i)].shooting.Kneels() ? 0.0f : kKneelKept);
    return 1;
}

void HookClimbCheck() {
    if (g_climbCheckHooked) return;
    g_climbCheckHooked = true;  // once, done or not
    const Version* v = Known();
    const std::uintptr_t at = At(&Version::climbCheck);
    if (v == nullptr || !BytesMatch(at, v->climbCheckBytes)) {
        RM_LOGW("bingo: the climb check is not the known code; a second climb while he is down is not refused");
        return;
    }
    const auto target = reinterpret_cast<void*>(at);
    MH_STATUS s = MH_CreateHook(target, reinterpret_cast<void*>(&ClimbCheckDetour), reinterpret_cast<void**>(&g_origClimbCheck));
    if (s == MH_OK) s = MH_EnableHook(target);
    if (s == MH_OK) {
        RM_LOGI("bingo: El Gigante's climb check hooked");
    } else {
        RM_LOGW("bingo: El Gigante's climb check could not be hooked (%s)", MH_StatusToString(s));
    }
}

// The slot of the mod's table for its Giant that answers for a hit: the game's own function there (its code as expected).
bool SwapMayHurt() {
    static bool told = false;
    const std::uintptr_t table = At(&Version::giantVtable);
    if (table == 0) return false;
    const std::uintptr_t slot = table + kMayHurtSlot;
    const auto mine = reinterpret_cast<std::uintptr_t>(&GiantMayHurtDetour);
    const auto now = ReadOr<std::uintptr_t>(slot, 0);
    if (now == mine) return true;
    const bool known = now == re5::addr::kFnEm45MayHurt && engine::Caps().em45MayHurt;
    const bool done = known && SafeStore(slot, mine);
    if (std::exchange(told, true)) return done;
    if (done) {
        RM_LOGI("bingo: shots take El Gigante's health and bring him down");
    } else {
        RM_LOGW("bingo: El Gigante's answer to a hit is not the known code (%08X): shots take nothing, he kneels as in the mod itself", static_cast<unsigned>(now));
    }
    return done;
}

// Down without a hit: the game's brain looks at his gauge only on an update in which a bullet, a blade or a blast reached him
// (kEnemyWasHit, cleared each update), and an element's flame, a burn or a skill is none. The action it would pick, by itself.
void BringDown(std::uintptr_t unit) {
    if ((ReadOr<std::uint32_t>(unit + kPartFlags, 0) & (kGiantDown | kGiantStaggered)) != 0) return;  // as the brain asks
    const auto actions = ReadOr<std::uintptr_t>(unit + re5::off::kCharActionData, 0);
    const auto kneel = actions != 0 ? ReadOr<std::uintptr_t>(actions + 4u * static_cast<unsigned>(kActKneel), 0) : 0;
    const std::string name = kneel != 0 ? engine::ClassName(kneel) : std::string();
    const bool started = !name.empty() && engine::StartAction(unit, kActKneel, name.c_str());
    RM_LOGI("bingo: no hit brought El Gigante down, so he kneels from here (%s): %s", name.c_str(), started ? "started" : "refused");
}

// The parasites' table is filled as the mod binds the first one: looked at until it holds the mod's own answer.
void SwapParasiteHit() {
    if (g_origParasiteHit != nullptr) return;
    const std::uintptr_t table = At(&Version::parasiteTable), own = At(&Version::parasiteHit);
    if (table == 0 || own == 0) return;
    const std::uintptr_t slot = table + kParasiteHitSlot;
    if (ReadOr<std::uintptr_t>(slot, 0) != own) return;
    g_origParasiteHit = reinterpret_cast<ParasiteHitFn>(own);
    const auto mine = reinterpret_cast<std::uintptr_t>(&ParasiteHitDetour);
    if (!SafeStore(slot, mine)) {
        g_origParasiteHit = nullptr;
        return;
    }
    RM_LOGI("bingo: a melee blow at El Gigante's back counts as a hit, not his death");
}

// ---- His brain (the user, 2026-12-17, on the Savanna: "El gigante doesn't walk around") ----
// There his brain never took its first step (his Move as he comes): he stood in the Wait his class starts in, while his own
// actions ran (a kneel, its end). His brain is a unit of its own (uEmIntel45, re5_layout.h kFnEnemyBrainUpdate), moved by
// the game apart from him. Its class's move counts the game's moves of his brain; his own move (the mod's table) moves it
// itself once the game has not for kBrainStill of his own moves and it has never begun (then each time the game leaves it
// still again), and stops when the game moves it.
constexpr std::size_t kMoveSlot = 0x18;  // a unit's move
constexpr std::size_t kBrainMode = 0x14, kBrainStep = 0x15, kBrainThink = 0x1C, kBrainRequest = 0x28, kBrainTarget = 0x2C;
constexpr std::size_t kBrainDistSq = 0x260, kBrainSkip = 0x270, kBrainSkipLeft = 0x274, kBrainLastAction = 0x284;
constexpr std::size_t kUnitState = 4, kUnitFrozen = 0x1031, kUnitFrozenKept = 0x18D8, kUnitWaitDone = 0x1BA0, kUnitTarget = 0x1BA4;
constexpr int kBrainStill = 30;     // his own moves without one of his brain's (half a second)
constexpr double kStallTold = 4.0;  // seconds up in his Wait before the log says why
// Project Bingo's death after the parasite on his back is emptied takes 16 s at most (its C5 fall falls back at 16 s, its
// cleanup 3 s after the hold); past this the mod does what its fallback does (GiantTick).
constexpr double kEmptiedDeath = 30.0;
// More than this lost by the parasite on his back in one tick is no hits' (a blow at it is 1,000 at most, ParasiteHitDetour,
// a few in a tick): a value of the game's, never counted.
constexpr int kGroundTickMost = 10000;
using MoveFn = void(__thiscall*)(std::uintptr_t self);
// Each giant's (by his slot):
std::array<std::atomic<std::uintptr_t>, kGiants> g_giantBrains{};
std::array<std::atomic<std::uint32_t>, kGiants> g_giantFights{};  // GiantBegin's count: a new fight, even at the same address
std::array<std::atomic<std::uint32_t>, kGiants> g_brainMoves{};   // the game's moves of his brain
std::array<std::atomic<std::uint32_t>, kGiants> g_brainDriven{};  // the mod's
std::array<std::atomic<bool>, kGiants> g_brainDriving{};
std::atomic<MoveFn> g_origGiantMove{nullptr};
bool g_brainCounted = false;  // uEmIntel45's move is ours (once a session)

void __fastcall BrainMoveDetour(std::uintptr_t self, void*) {
    if (self != 0) {
        for (int i = 0; i < kGiants; ++i) {
            const auto k = static_cast<std::size_t>(i);
            if (self == g_giantBrains[k].load(std::memory_order_relaxed)) g_brainMoves[k].fetch_add(1, std::memory_order_relaxed);
        }
    }
    reinterpret_cast<MoveFn>(re5::addr::kFnEm45BrainMove)(self);
}

bool MoveBrain(std::uintptr_t brain) {
    __try {
        reinterpret_cast<MoveFn>(re5::addr::kFnEnemyBrainUpdate)(brain);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The game's thread that moves him: one move of his brain for each of his own, the game's or this one, never both.
void __fastcall GiantMoveDetour(std::uintptr_t self, void*) {
    const MoveFn own = g_origGiantMove.load(std::memory_order_relaxed);
    if (own != nullptr) own(self);
    const int i = SlotOf(self);
    if (i < 0 || !g_brainCounted) return;
    const auto k = static_cast<std::size_t>(i);
    // This thread's own record of each slot's fight (only his move writes it), begun again with each fight.
    struct Record {
        std::uint32_t fight = 0;
        std::uint32_t seen = 0;
        int still = 0;
        bool failed = false;
        bool drove = false;  // this fight: the game has left his brain still before, so it may again
        int told = 0;
    };
    static std::array<Record, kGiants> records;
    Record& r = records[k];
    const std::uint32_t moves = g_brainMoves[k].load(std::memory_order_relaxed);
    if (const std::uint32_t now = g_giantFights[k].load(std::memory_order_relaxed); r.fight != now) {
        r = Record{};
        r.fight = now;
        r.seen = moves;
    }
    const std::uintptr_t brain = g_giantBrains[k].load(std::memory_order_relaxed);
    if (brain == 0 || r.failed || ReadOr<std::uintptr_t>(self + re5::off::kEnemyBrain, 0) != brain) return;
    if (moves != r.seen) {
        r.seen = moves;
        r.still = 0;
        if (g_brainDriving[k].exchange(false) && r.told < 4) RM_LOGI("bingo: the game moves El Gigante's brain again; the mod leaves it to the game");
        return;
    }
    if (!g_brainDriving[k].load(std::memory_order_relaxed)) {
        // At first only a brain that never began (on the Village the game's first move begins it at once); then whenever the game
        // leaves it still again.
        if (++r.still < kBrainStill || (!r.drove && ReadOr<std::uint8_t>(brain + kBrainMode, 0xFF) != 0)) return;
        g_brainDriving[k] = true;
        if (r.told++ < 4)
            RM_LOGI("bingo: the game has not moved El Gigante's brain in %d of his moves (%s, brain %08X): the mod moves it with him", r.still,
                    r.drove ? "again" : "it never began", static_cast<unsigned>(brain));
        r.drove = true;
    }
    if (MoveBrain(brain)) {
        g_brainDriven[k].fetch_add(1, std::memory_order_relaxed);
        return;
    }
    r.failed = true;
    g_brainDriving[k] = false;
    RM_LOGW("bingo: El Gigante's brain faulted as the mod moved it; left to the game for this fight");
}

// uEmIntel45's move, in the game's own table: the game's moves of his brain counted, everyone else's as before.
void CountBrainMoves() {
    static bool tried = false;
    if (std::exchange(tried, true)) return;
    const auto mine = reinterpret_cast<std::uintptr_t>(&BrainMoveDetour);
    unsigned char bytes[sizeof(mine)];
    std::memcpy(bytes, &mine, sizeof(bytes));
    g_brainCounted = engine::Caps().em45Brain && BytesMatch(re5::addr::kFnEm45BrainMove, "E9 BB 85 FB FF") &&
                     engine::WriteCode(re5::addr::kVtEmIntel45 + kMoveSlot, "D0 AC 9A 00", bytes, sizeof(bytes));
    if (g_brainCounted) {
        RM_LOGI("bingo: El Gigante's brain's moves are counted (the mod moves it should the game not)");
    } else {
        RM_LOGW("bingo: El Gigante's brain is not the known code; it is left to the game");
    }
}

// His own move, in the mod's table: the game's uEnemy move, or the mod's own.
bool SwapGiantMove() {
    static bool told = false;
    const std::uintptr_t table = At(&Version::giantVtable);
    if (table == 0) return false;
    const std::uintptr_t slot = table + kMoveSlot;
    const auto mine = reinterpret_cast<std::uintptr_t>(&GiantMoveDetour);
    const auto now = ReadOr<std::uintptr_t>(slot, 0);
    if (now == mine) return true;
    const bool known = now == re5::addr::kFnEnemyMove || (now >= Base() && now < Base() + ImageSize(Base()));
    bool done = false;
    if (known && g_brainCounted) {
        g_origGiantMove = reinterpret_cast<MoveFn>(now);
        done = SafeStore(slot, mine);
    }
    if (std::exchange(told, true)) return done;
    if (done) {
        RM_LOGI("bingo: El Gigante's move is ours (%08X): his brain moves with him should the game not move it", static_cast<unsigned>(now));
    } else if (g_brainCounted) {
        RM_LOGW("bingo: El Gigante's move is not a known one (%08X); his brain is left to the game", static_cast<unsigned>(now));
    }
    return done;
}

// ---- His draw, one part at a time (Discord #bug-reports "Random Crash", MrPatriot, 2026-12-25) ----
// The game draws a model's parts on several threads at once and asks the model for each part's shader values (table +0x64,
// the game's 0x00830B70: the skinning palette from the joints at +0x318). Project Bingo's Giant has its own there
// (Version::giantDraw, _gigante_palette): once he falls (its "shrink" pose) or an arm pose is on, it puts a copy of his joints
// of its own at +0x318 for the game's call and the real ones back after. It reads the real ones before it takes its busy flag,
// so a part drawn on one thread can take another thread's copy for his joints and put it back for good: his joints are then
// Project Bingo's static record, and as the stage closes the game frees that as its own block and dies (re5dx9.exe+0xA7F60
// writing 0xB3946100, a count of 0x47BE2E4B read from the record before; the Second El Gigante, 2.5 minutes after he fell).
// Its Zealots' scythes do the same swap under one lock of its own around the whole call (_scythe_palette_lock); its Giant's
// gets the same here: one part at a time, every giant of its (the table is one for all, the partner's copies included).
constexpr std::size_t kDrawSlot = 0x64;
constexpr std::size_t kJoints = 0x318;
using DrawFn = void(__thiscall*)(std::uintptr_t self, std::uintptr_t draw, std::uintptr_t arg);
std::atomic<DrawFn> g_bingoDraw{nullptr};  // its _gigante_palette, which the call goes on to
SRWLOCK g_drawLock = SRWLOCK_INIT;
std::atomic<std::uintptr_t> g_moduleLow{0}, g_moduleHigh{0};  // its module, where its copy of his joints lies
std::atomic<std::uint32_t> g_draws{0};                         // his parts drawn through the lock (GiantEnd tells and starts again)
std::atomic<std::uint32_t> g_drawsLeftOnCopy{0};               // ... after which his joints were still its copy
std::atomic<bool> g_leftOnCopyTold{false};

// The game's render threads, for each part of a giant of Project Bingo's: no two at once. Should his joints still be its copy
// after its call (nothing else of its writes them), the log says so once.
void __fastcall GiantDrawDetour(std::uintptr_t self, void*, std::uintptr_t draw, std::uintptr_t arg) {
    const DrawFn own = g_bingoDraw.load(std::memory_order_acquire);
    AcquireSRWLockExclusive(&g_drawLock);
    __try {
        own(self, draw, arg);
        const std::uintptr_t joints = *reinterpret_cast<const std::uintptr_t*>(self + kJoints);
        g_draws.fetch_add(1, std::memory_order_relaxed);
        if (joints >= g_moduleLow.load(std::memory_order_relaxed) && joints < g_moduleHigh.load(std::memory_order_relaxed)) {
            g_drawsLeftOnCopy.fetch_add(1, std::memory_order_relaxed);
            if (!g_leftOnCopyTold.exchange(true))
                RM_LOGW("bingo: El Gigante %08X's joints are left on Project Bingo's copy (%08X) after a draw, one at a time: the stage's "
                        "end may fault on them", static_cast<unsigned>(self), static_cast<unsigned>(joints));
        }
    } __finally {
        ReleaseSRWLockExclusive(&g_drawLock);
    }
}

// The slot of its Giant's table that draws him: ours, going on to its own. Whenever a giant is made (ClassOf), when his archives
// are read (Prepare), on each of his ticks and once a second (GuardDraw: its own spawns of him too, outside the mod's runs), as
// its table is filled when his archives are read (its _prepare_gigante copies the game's table whole again).
bool GuardGiantDraw() {
    static bool told = false, warned = false;
    const std::uintptr_t table = At(&Version::giantVtable), own = At(&Version::giantDraw);
    if (table == 0 || own == 0) return false;
    const std::uintptr_t slot = table + kDrawSlot;
    const auto mine = reinterpret_cast<std::uintptr_t>(&GiantDrawDetour);
    const auto now = ReadOr<std::uintptr_t>(slot, 0);
    if (now == mine) return true;
    // Its table not filled yet (his archives not read this session), or the game's own there (its swap left out): no copy.
    if (now == 0 || now == re5::addr::kFnModelPartShader) return false;
    if (now != own) {
        if (!std::exchange(warned, true))
            RM_LOGW("bingo: El Gigante's draw is not the known one (%08X, its own %08X): left as it is", static_cast<unsigned>(now),
                    static_cast<unsigned>(own));
        return false;
    }
    g_moduleLow = Base();
    g_moduleHigh = Base() + ImageSize(Base());
    g_bingoDraw.store(reinterpret_cast<DrawFn>(own), std::memory_order_release);
    const bool done = SafeStore(slot, mine);
    if (done && !std::exchange(told, true))
        RM_LOGI("bingo: El Gigante's parts are drawn one at a time (%08X): Project Bingo's copy of his joints for his pose is put back "
                "before the next", static_cast<unsigned>(own));
    if (!done && !std::exchange(warned, true))
        RM_LOGW("bingo: El Gigante's draw could not be made ours (its table %08X): left as it is", static_cast<unsigned>(table));
    return done;
}

// What his draws did since the last time (the arena's end): the log's proof.
void TellDraws() {
    const std::uint32_t draws = g_draws.exchange(0), left = g_drawsLeftOnCopy.exchange(0);
    if (draws == 0) return;
    if (left == 0) {
        RM_LOGI("bingo: El Gigante's parts drawn one at a time this arena: %u; his joints were his own after each", draws);
    } else {
        RM_LOGW("bingo: El Gigante's parts drawn one at a time this arena: %u; his joints were Project Bingo's copy after %u of them", draws, left);
    }
}

// Once a fight, when he has stood in his Wait for kStallTold seconds: what his brain, he and the game say.
void TellStall(std::uintptr_t unit, double seconds, std::size_t k) {
    const auto brain = ReadOr<std::uintptr_t>(unit + re5::off::kEnemyBrain, 0);
    const auto app = ReadOr<std::uintptr_t>(re5::addr::kGameRoot, 0);
    const auto word = [app](std::size_t at) { return app != 0 ? ReadOr<std::uint32_t>(app + at, 0) : 0u; };
    RM_LOGW("bingo: El Gigante has stood in his Wait %.1f s: brain %08X (table %08X, state %u) mode %u step %u think %d request %d "
            "target %08X dist2 %.0f skip %u/%d last %d; moves by the game %u, by the mod %u (%s%s); his state %u, frozen %u (kept %08X), "
            "wait done %u, target %08X; app %08X, requests %08X %08X %08X %08X",
            seconds, static_cast<unsigned>(brain), static_cast<unsigned>(ReadOr<std::uintptr_t>(brain, 0)),
            ReadOr<std::uint32_t>(brain + kUnitState, 0) & 7u, ReadOr<std::uint8_t>(brain + kBrainMode, 0),
            ReadOr<std::uint8_t>(brain + kBrainStep, 0), ReadOr<std::int32_t>(brain + kBrainThink, -1),
            ReadOr<std::int32_t>(brain + kBrainRequest, -1), static_cast<unsigned>(ReadOr<std::uintptr_t>(brain + kBrainTarget, 0)),
            static_cast<double>(ReadOr<float>(brain + kBrainDistSq, -1.0f)), ReadOr<std::uint8_t>(brain + kBrainSkip, 0),
            ReadOr<std::int32_t>(brain + kBrainSkipLeft, 0), ReadOr<std::int32_t>(brain + kBrainLastAction, -1),
            g_brainMoves[k].load(), g_brainDriven[k].load(), g_brainCounted ? "counted" : "not counted",
            g_brainDriving[k].load() ? ", moving it" : "", ReadOr<std::uint32_t>(unit + kUnitState, 0) & 7u,
            ReadOr<std::uint8_t>(unit + kUnitFrozen, 0), ReadOr<std::uint32_t>(unit + kUnitFrozenKept, 0),
            ReadOr<std::uint8_t>(unit + kUnitWaitDone, 0), static_cast<unsigned>(ReadOr<std::uintptr_t>(unit + kUnitTarget, 0)),
            word(re5::off::kAppFlags), word(re5::off::kAppFlags + 4), word(re5::off::kAppFlags + 8), word(re5::off::kAppFlags + 12),
            word(re5::off::kAppFlags + 16));
}

}  // namespace

namespace {

bool KnownVersion() { return Known() != nullptr; }

// Its enemies act anywhere on a map, not only within 1 km of its middle (Version::farLimit). Once, for a version known.
void WidenReach() {
    static bool done = false;
    const std::uintptr_t at = At(&Version::farLimit);
    if (done || at == 0) return;
    done = true;
    unsigned char wide[4];
    std::memcpy(wide, &kFarLimitWide, sizeof(wide));
    if (engine::WriteCode(at, "F9 02 15 50", wide, sizeof(wide))) {
        RM_LOGI("bingo: its enemies act up to 10 km from a map's middle (it allowed 1 km; the Savanna's fight is 2.4 km out)");
    } else {
        RM_LOGW("bingo: its reach from a map's middle is not the known 1 km (%08X): far from it, El Gigante stands and cannot be climbed",
                ReadOr<std::uint32_t>(at, 0));
    }
}

}  // namespace

bool Supported() {
    static bool said = false;
    const bool ok = plugin::Now().module != nullptr && plugin::SetSpawnProfile() != nullptr && plugin::ActorProfile() != nullptr && LookupTarget() != 0;
    if (ok && !said) {
        said = true;
        const Version* v = Known();
        RM_LOGI("bingo: the mod's class lookup is in place at %08X (image %08X, size %X, stamp %08X: %s%s)", static_cast<unsigned>(LookupTarget()),
                static_cast<unsigned>(Base()), ImageSize(Base()), Stamp(Base()), v != nullptr ? v->name : "another version",
                GiantSupported() ? ", a version this mod knows" : v != nullptr ? ", El Gigante's hit is not the game's known code" : ": no El Gigante");
        WidenReach();
    }
    return ok;
}

bool GiantSupported() {
    // Without the game's own answer to a hit he could not be brought down as his rules want it (SwapMayHurt).
    return KnownVersion() && engine::Caps().em45MayHurt;
}

void GuardDraw() {
    if (plugin::Now().module != nullptr) (void)GuardGiantDraw();
}

// The Zealots among the Majini (rm::bingo::kZealots) are the cult's files: each of these asks for those.
bool Possible(std::string_view part) {
    part = rm::bingo::FilesOf(part);
    if (!Supported() || g_failed.count(part) != 0) return false;
    if (part == rm::bingo::kGiant && !GiantSupported()) return false;
    if (!plugin::MissingArchives(plugin::Now().root, part).empty()) return false;
    return bingomemory::Possible(NeedsOf(part), LimitMb());
}

Ready Prepare(std::string_view part) {
    part = rm::bingo::FilesOf(part);
    if (g_ready.count(part) != 0) return Ready::Yes;
    if (!Supported() || (part == rm::bingo::kGiant && !GiantSupported())) return Ready::NotThere;
    if (g_failed.count(part) != 0) return Ready::Failed;
    const std::string name(part);
    if (const auto missing = plugin::MissingArchives(plugin::Now().root, part); !missing.empty()) {
        RM_LOGW("bingo: %s: %zu of its archives are not there, the first %ls", name.c_str(), missing.size(), missing.front().c_str());
        g_failed.insert(name);
        return Ready::Failed;
    }
    const Needs& needs = NeedsOf(part);
    const Room room = RoomNow();
    const Verdict v = bingomemory::Judge(needs, room);
    RM_LOGI("bingo: %s needs a %.0f MB file read, %.0f MB of textures, %.0f MB in the resource heap (one of %.1f); there are %.0f of %.0f MB free "
            "(largest %.0f), the heap %.0f MB with %.0f at its fullest (largest free %.0f): %s",
            name.c_str(), needs.biggestFileMb, needs.texturesMb, needs.heapMb, needs.biggestInHeapMb, room.freeMb, room.limitMb,
            room.largestFreeMb, room.heapMb, room.heapPeakMb, room.heapLargestMb,
            v == Verdict::Fits ? "it fits" : v == Verdict::NeedsPatch ? "it needs the 4GB Patch" : "no room");
    if (v != Verdict::Fits) {
        g_wentWithout = true;
        return v == Verdict::NeedsPatch ? Ready::NeedsPatch : Ready::NoRoom;
    }
    const DWORD start = GetTickCount();
    bool all = true;
    for (const Form& f : kForms) {
        if (f.part != part) continue;
        const std::uintptr_t dti = Ask(f);
        RM_LOGI("bingo: %s (%s) is class %08X", std::string(f.form).c_str(), f.name, static_cast<unsigned>(dti));
        all = all && dti != 0;
    }
    const Room after = RoomNow();
    RM_LOGI("bingo: %s %s in %lu ms; %.0f MB free now (largest %.0f), the heap's largest free %.0f MB%s%s", name.c_str(), all ? "read" : "NOT read",
            GetTickCount() - start, after.freeMb, after.largestFreeMb, after.heapLargestMb, plugin::Complaint().empty() ? "" : "; it says: ",
            plugin::Complaint().c_str());
    if (!all) {
        g_failed.insert(name);
        return Ready::Failed;
    }
    if (part == rm::bingo::kGiant) (void)GuardGiantDraw();  // its table filled as his archives were read
    g_ready.insert(name);
    return Ready::Yes;
}

bool InMemory(std::string_view part) { return g_ready.count(rm::bingo::FilesOf(part)) != 0; }

bool WentWithout() { return g_wentWithout; }

bool LargeAddress() { return LimitMb() >= bingomemory::kPatchedLimitMb; }

std::string VersionName() {
    if (plugin::Now().module == nullptr) return {};
    const Version* v = Known();
    return v != nullptr ? std::string(v->name) : std::string("?");
}

std::pair<std::uintptr_t, std::uintptr_t> CodeRange() {
    const std::uintptr_t base = Base();
    if (base == 0) return {0, 0};
    const std::uint32_t size = ImageSize(base);
    return {base, size != 0 ? base + size : 0};
}

std::uintptr_t ClassOf(std::string_view form) {
    for (const Form& f : kForms) {
        if (f.form != form) continue;
        const std::uintptr_t dti = g_ready.count(f.part) != 0 ? Ask(f) : 0;
        // Every giant of its is made by this, on this PC and on the partner's (its copies of the host's): his draw first.
        if (dti != 0 && f.part == rm::bingo::kGiant) (void)GuardGiantDraw();
        return dti;
    }
    return 0;
}

int Profile(std::uintptr_t unit) {
    const auto fn = plugin::ActorProfile();
    if (fn == nullptr || unit == 0) return 0;
    __try {
        return fn(reinterpret_cast<void*>(unit));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

namespace {

// The slot's fight over: nothing of it is read or written again (its memory may be another unit's by now).
void EndSlot(int i) {
    const auto k = static_cast<std::size_t>(i);
    const std::uintptr_t unit = g_giantUnits[k].load(std::memory_order_relaxed);
    g_giantUnits[k] = 0;
    g_giantBrains[k] = 0;
    g_brainDriving[k] = false;
    g_giants[k] = {};
    if (unit != 0 && g_heldGiant == unit) g_heldGiant = 0;
}

// A slot whose giant is in no fight now: free, or his class gone from that memory, or dead.
bool SlotFree(int i) {
    const std::uintptr_t unit = g_giantUnits[static_cast<std::size_t>(i)].load(std::memory_order_relaxed);
    if (unit == 0) return true;
    const auto hp = engine::ReadHp(unit);
    return ReadOr<std::uintptr_t>(unit, 0) != At(&Version::giantVtable) || !hp || hp->hp <= 0;
}

}  // namespace

void GiantBegin(std::uintptr_t unit, const GiantRules& rules) {
    if (unit == 0 || !GiantSupported()) return;
    if (ReadOr<std::uintptr_t>(unit, 0) != At(&Version::giantVtable)) {
        RM_LOGW("bingo: El Gigante %08X does not wear the mod's class (vtable %08X); his fight is left to it", static_cast<unsigned>(unit),
                static_cast<unsigned>(ReadOr<std::uintptr_t>(unit, 0)));
        return;
    }
    std::lock_guard lock(g_giantLock);
    // His own slot again (a new fight at the same address), else a free one; a giant beside one still in his fight keeps the
    // other's (his Nightmare's second).
    int i = SlotOf(unit);
    for (int k = 0; k < kGiants && i < 0; ++k) {
        if (SlotFree(k)) i = k;
    }
    if (i < 0) {
        RM_LOGW("bingo: El Gigante %08X: two are in their fights already; his is left to the mod", static_cast<unsigned>(unit));
        return;
    }
    EndSlot(i);
    const auto k = static_cast<std::size_t>(i);
    Giant& g = g_giants[k];
    const bingocuts::Rules r{rules.maxHp, rules.shot, rules.cut, rules.kneel, rules.retry, rules.parasite};
    g.unit = unit;
    g.climbs.rules = r;
    g.shooting.Begin(r);
    g.began = Seconds();
    g_giantBrains[k] = ReadOr<std::uintptr_t>(unit + re5::off::kEnemyBrain, 0);
    g_brainDriving[k] = false;
    g_giantFights[k].fetch_add(1, std::memory_order_relaxed);
    g_giantUnits[k] = unit;
    HookClimbCheck();
    g.mayHurtOurs = SwapMayHurt();
    CountBrainMoves();
    (void)SwapGiantMove();
    (void)GuardGiantDraw();
    // Two in their fights: the other waits while one is climbed (a lone one's fight stays as it was).
    const bool two = std::all_of(g_giantUnits.begin(), g_giantUnits.end(), [](const auto& u) { return u.load(std::memory_order_relaxed) != 0; });
    if (two) HookSelectPlayer();
    const auto marks = bingocuts::Marks(r);
    RM_LOGI("bingo: El Gigante %08X%s: %d health, %.0f of damage until he kneels, then a climb; again after %.0f when it is missed; "
            "marks at %.0f%% %.0f%%",
            static_cast<unsigned>(unit), two ? " (the second of two)" : "", rules.maxHp, g.shooting.need, g.shooting.need * rules.retry,
            marks[0] * 100.0, marks[1] * 100.0);
}

void GiantEnd() {
    std::lock_guard lock(g_giantLock);
    for (int i = 0; i < kGiants; ++i) EndSlot(i);
    g_onlineGiants = {};
    g_onlineCutSeen = false;
    g_heldGiant = 0;
    TellDraws();
}

void WatchOnlineGiant(std::uintptr_t unit, bool second) {
    const Version* v = Known();
    if (!unit || !v || std::string_view(v->name) != "V3" || ReadOr<std::uintptr_t>(unit, 0) != Base() + v->giantVtable) return;
    std::lock_guard lock(g_giantLock);
    HookClimbCheck();
    g_onlineGiants[second ? 1 : 0] = {unit};
}

bingoprompt::Cue OnlineGiantPrompt(std::uintptr_t local, int seat) {
    using bingoprompt::Cue;
    if (!local || seat < 0 || seat > 3 || ReadOr<std::int16_t>(local + re5::off::kHp, 0) <= re5::off::kPlayerDownAtHp) return Cue::None;
    std::lock_guard lock(g_giantLock);
    const Version* v = Known();
    if (!v || std::string_view(v->name) != "V3") return Cue::None;
    const auto mount = ReadOr<std::uintptr_t>(Base() + v->activeMount, 0);
    bingoprompt::Mount rider;
    if (mount) {
        rider = {ReadOr<std::uintptr_t>(mount, 0), ReadOr<std::uintptr_t>(mount + kMountPlayer, 0),
                 ReadOr<unsigned>(mount + kMountRider, 4), ReadOr<unsigned>(mount + kMountPhase, 0),
                 ReadOr<std::uint16_t>(mount + kMountPresses, 0xFFFF)};
    } else {
        g_onlineCutSeen = false;
    }
    Cue cue = Cue::None;
    const double now = Seconds();
    for (auto& watch : g_onlineGiants) {
        const auto unit = watch.unit;
        if (!unit || ReadOr<std::uintptr_t>(unit, 0) != Base() + v->giantVtable ||
            ReadOr<std::int16_t>(unit + re5::off::kHp, 0) <= 0 || GiantAction(unit) != kActOpen) {
            watch.player = 0;
            continue;
        }
        const int i = SlotOf(unit);
        // The exposed motion itself, before it ends (V3 +0x12B92). A kneel alone is never a climb.
        const bool window = (i < 0 || !g_giants[static_cast<std::size_t>(i)].cut) &&
                            ReadOr<std::uint16_t>(unit + re5::off::kMotionLayer0Id, 0) == 0x19 &&
                            (ReadOr<std::uint8_t>(unit + kMotionLayer0Flags, 4) & 4) == 0;
        const Cue here = watch.For(local, seat, now, window, mount ? &rider : nullptr);
        // The fight's "presses" are inferred from parasite HP. This count is the actual QTE,
        // including a guest's presses once V3 has applied them on the host.
        if (rider.unit == unit && rider.rider < 4 && rider.phase == 5 && rider.presses > 0 && rider.presses <= bingocuts::kPresses &&
            !std::exchange(g_onlineCutSeen, true)) {
            RM_LOGI("online bingo: El Gigante Cut accepted by V3 for %s slot %u (%u presses)",
                    rider.player == local && rider.rider == static_cast<unsigned>(seat) ? "local" : "partner", rider.rider, rider.presses);
        }
        if (here == Cue::Cut || here == Cue::Climb || cue == Cue::None) cue = here;
    }
    return cue;
}

// By his class too: his memory may be another unit's by now.
bool IsGiant(std::uintptr_t unit) {
    const std::uintptr_t table = At(&Version::giantVtable);
    return unit != 0 && table != 0 && SlotOf(unit) >= 0 && ReadOr<std::uintptr_t>(unit, 0) == table;
}

bool GiantWaits(std::uintptr_t unit) {
    if (!IsGiant(unit)) return false;
    std::lock_guard lock(g_giantLock);
    const int i = SlotOf(unit);
    return i >= 0 && unit == g_giants[static_cast<std::size_t>(i)].unit && g_giants[static_cast<std::size_t>(i)].shooting.Kneels();
}

std::array<float, 4> GiantMarks(std::uintptr_t unit) {
    const int i = SlotOf(unit);
    if (i < 0) return {-1.0f, -1.0f, -1.0f, -1.0f};
    std::lock_guard lock(g_giantLock);
    return bingocuts::Marks(g_giants[static_cast<std::size_t>(i)].climbs.rules);
}

void GiantHitBegins(std::uintptr_t self, std::uintptr_t hit) {
    if (!AnyGiant() || self == 0 || hit == 0 || ReadOr<std::uint8_t>(hit + kHitLive, 0) == 0) return;
    int i = SlotOf(self);
    const bool body = i >= 0;
    if (!body) i = SlotOf(ReadOr<std::uintptr_t>(self + kPartOwner, 0));
    if (i < 0) return;
    const auto k = static_cast<std::size_t>(i);
    const std::uintptr_t his = g_giantUnits[k].load(std::memory_order_relaxed);
    const std::uint32_t weapon = bingocuts::WeaponOf(ReadOr<std::uint32_t>(hit + kHitAttack, 0));
    std::lock_guard lock(g_giantLock);
    Giant& g = g_giants[k];
    if (body) g.weapon = weapon;
    else if (ReadOr<std::uint32_t>(self + kPartIndex, 0) == static_cast<std::uint32_t>(kRearIndex)) {
        g.backHit = true;
        if (bingocuts::IsRocket(weapon)) g.backRocket = true;
    }
    if (g.parasitesDie || !bingocuts::KillsParasites(weapon)) return;
    const int action = GiantAction(his);
    if ((action != kActKneel && action != kActParasites) || !bingocuts::CountsForLater(Seconds() - g.knelt)) return;
    g.parasitesDie = true;
    RM_LOGI("bingo: a blast or a flash (item %03X) reaches El Gigante %08X's parasites: both die", weapon, static_cast<unsigned>(his));
}

void GiantHitEnds() {
    if (!AnyGiant()) return;
    std::lock_guard lock(g_giantLock);
    for (Giant& g : g_giants) g.weapon = 0;
}

GiantTaken GiantTakes(std::uintptr_t unit, int damage) {
    std::lock_guard lock(g_giantLock);
    const int i = SlotOf(unit);
    if (i < 0) return {damage, damage};
    Giant& g = g_giants[static_cast<std::size_t>(i)];
    if (unit != g.unit || g.cutting) return {damage, damage};
    const auto hp = engine::ReadHp(unit);
    if (!hp || hp->hp <= 0) return {0, 0};
    const auto t = g.shooting.Take(damage, hp->hp, bingocuts::IsRocket(g.weapon));
    if (t.counted > 0) ++g.hits;
    if (t.kneels) {
        g.knelt = Seconds();
        (void)SafeStore(unit + kGiantKneel, 0.0f);
        RM_LOGI("bingo: El Gigante %08X is brought down at %d of %d health after %.0f s and %d hits (the last took %d%s)",
                static_cast<unsigned>(unit), hp->hp - t.health, g.climbs.rules.maxHp, g.knelt - g.began, g.hits, damage,
                bingocuts::IsRocket(g.weapon) ? ", a rocket" : "");
    }
    return {t.health, t.counted};
}

namespace {

// A parasite's own death, its counter spent: false while the game refuses it (its flags as they were, asked again).
bool KillPart(std::uintptr_t part, std::uint32_t flags) {
    (void)SafeStore(part + kPartCounter, static_cast<std::int32_t>(-1));
    (void)SafeStore(part + kPartFlags, flags | kPartDying);
    const bool started = engine::StartAction(part, kPartActDie, "cEm4502ActDie", true);
    if (!started) (void)SafeStore(part + kPartFlags, flags);  // any shot kills it meanwhile
    return started;
}

// The parasites on his front, while they are out: few shots each, and all of them gone once a flash or a blast reached them.
void TendParasites(std::uintptr_t unit, Giant& g) {
    for (int i = 0; i < kFrontParts; ++i) {
        const std::uintptr_t part = ReadOr<std::uintptr_t>(unit + kGiantParts + 4u * static_cast<unsigned>(i), 0);
        if (part == 0 || ReadOr<std::uintptr_t>(part + kPartOwner, 0) != unit) continue;
        const auto flags = ReadOr<std::uint32_t>(part + kPartFlags, 0);
        if ((flags & kPartOut) == 0 || (flags & (kPartDead | kPartDying)) != 0) continue;
        if (g.parasitesDie) {
            const bool started = KillPart(part, flags);
            if (started || !g.parasiteTold) RM_LOGI("bingo: parasite %d dies (%s)", i, started ? "its own death" : "refused, asked again");
            g.parasiteTold = !started;
        } else if (ReadOr<std::int32_t>(part + kPartCounter, 0) > g.climbs.rules.parasite) {
            (void)SafeStore(part + kPartCounter, static_cast<std::int32_t>(g.climbs.rules.parasite));
        }
    }
}

}  // namespace

int GiantPartTakes(std::uintptr_t part, int amount) {
    if (part == 0) return -1;
    const std::uintptr_t his = ReadOr<std::uintptr_t>(part + kPartOwner, 0);
    const int slot = SlotOf(his);
    if (slot < 0 || part == his) return -1;
    std::lock_guard lock(g_giantLock);
    Giant& g = g_giants[static_cast<std::size_t>(slot)];
    if (his != g.unit) return -1;
    int index = -1;
    for (int i = 0; i <= kRearIndex && index < 0; ++i) {
        if (ReadOr<std::uintptr_t>(his + kGiantParts + 4u * static_cast<unsigned>(i), 0) == part) index = i;
    }
    if (index < 0) return -1;
    const auto flags = ReadOr<std::uint32_t>(part + kPartFlags, 0);
    if (index == kRearIndex) {
        // His back open and nobody on it: the flame lowers its counter as a shot does, and GiantTick cuts him from the ground
        // by what it lost (never the parasite's death: that is the Cut's). Closed, climbed or cut already: nothing.
        if ((flags & kPartOut) == 0 || (flags & (kPartDead | kPartDying)) != 0 || GiantAction(his) != kActOpen || g.climbs.climbing ||
            g.cut || g.emptied)
            return 0;
        const int counter = ReadOr<std::int32_t>(part + kPartCounter, 0);
        const int take = std::clamp(amount, 0, std::max(0, counter - 1));
        if (take > 0) {
            (void)SafeStore(part + kPartCounter, static_cast<std::int32_t>(counter - take));
            g.backHit = true;
        }
        return take;
    }
    // One hidden in him takes nothing, as from a shot.
    if (index >= kFrontParts || (flags & kPartOut) == 0 || (flags & (kPartDead | kPartDying)) != 0) return 0;
    const int counter = ReadOr<std::int32_t>(part + kPartCounter, 0);
    const int take = std::clamp(amount, 0, std::max(counter, 0));
    if (counter - amount > 0) {
        (void)SafeStore(part + kPartCounter, static_cast<std::int32_t>(counter - amount));
        if (!std::exchange(g.flameTold, true))
            RM_LOGI("bingo: the flame reaches parasite %d: %d of its counter left after %d", index, counter - amount, amount);
        return take;
    }
    const bool started = KillPart(part, flags);
    if (started || !g.parasiteTold) RM_LOGI("bingo: parasite %d dies in the flame (%s)", index, started ? "its own death" : "refused, asked again");
    g.parasiteTold = !started;
    g.flameTold = true;
    return take;
}

GiantNow GiantTick(std::uintptr_t unit) {
    GiantNow now;
    std::lock_guard lock(g_giantLock);
    const int slot = SlotOf(unit);
    if (slot < 0) return now;
    const auto k = static_cast<std::size_t>(slot);
    Giant& g = g_giants[k];
    if (unit != g.unit) return now;
    const auto hp = engine::ReadHp(unit);
    if (!hp || hp->hp <= 0 || !IsGiant(unit)) {
        RM_LOGI("bingo: El Gigante %08X's fight is over after %d climbs that cut (%s)", static_cast<unsigned>(unit), g.climbs.done,
                hp && IsGiant(unit) ? "he is dead" : "he is gone");
        now.cuts = g.climbs.done;
        now.riders = g.riders;
        EndSlot(slot);
        return now;
    }
    SwapParasiteHit();
    g.mayHurtOurs = SwapMayHurt();
    if (const auto brain = ReadOr<std::uintptr_t>(unit + re5::off::kEnemyBrain, 0); brain != 0) g_giantBrains[k] = brain;
    (void)SwapGiantMove();
    (void)GuardGiantDraw();
    // Whose back a player is on: this one's climb (below), and the other held meanwhile (Hold).
    const std::uintptr_t mountAt = At(&Version::activeMount);
    const std::uintptr_t mount = mountAt != 0 ? ReadOr<std::uintptr_t>(mountAt, 0) : 0;
    const std::uintptr_t mounted = mount != 0 ? ReadOr<std::uintptr_t>(mount, 0) : 0;
    Hold(mounted);
    now.cuts = g.climbs.done;
    if (g.emptiedWaits) {
        const double t = Seconds();
        if (t - g.emptiedLast < 0.5) g.emptiedFor += t - g.emptiedLast;
        g.emptiedLast = t;
    }
    if (g.emptiedWaits && g.emptiedFor >= kEmptiedDeath) {
        // Project Bingo's death never came after the last Cut from the ground (its clip refused, or he got up first): its own
        // last resort, his health to 0 (gigante_finish's "native cleanup handoff"), so the arena does not wait on him at 1.
        g.emptiedWaits = false;
        RM_LOGW("bingo: %.0f s after the last Cut from the ground he still has %d health (action %02X): his health is set to 0, as "
                "Project Bingo's own fallback does",
                kEmptiedDeath, hp->hp, GiantAction(unit));
        (void)SafeStore(unit + re5::off::kHp, static_cast<std::int16_t>(0));
        return now;
    }
    const std::uintptr_t part = ReadOr<std::uintptr_t>(unit + kGiantRearPart, 0);
    if (part == 0 || ReadOr<std::uintptr_t>(part + kPartOwner, 0) != unit ||
        ReadOr<std::uint32_t>(part + kPartIndex, 0) != static_cast<std::uint32_t>(kRearIndex))
        return now;
    const bool onBack = mounted == unit;
    const int parasite = ReadOr<std::int16_t>(part + re5::off::kHp, 0);
    const int was = g.parasiteWas < 0 ? parasite : g.parasiteWas;
    const bool wasClimbing = g.climbs.climbing;
    const int action = GiantAction(unit);
    // His back open, nobody on it, no Cut yet while he is down: what shots and the flame took from its parasite cuts him from
    // the ground (bingocuts::Ground; the user, 2026-12-17). A shot lowers its health by the run's damage and its counter by the
    // game's (the flame its counter, GiantPartTakes); Project Bingo copies the counter to its health while his back is open, so
    // the greater of the two is what it lost.
    const int counter = ReadOr<std::int32_t>(part + kPartCounter, 0);
    const auto partFlags = ReadOr<std::uint32_t>(part + kPartFlags, 0);
    const bool open = action == kActOpen && (partFlags & kPartOut) != 0 && (partFlags & (kPartDead | kPartDying)) == 0;
    // Only what a hit took, and only once it was open and out a tick already: no value the game gives it as it comes out.
    const bool backHit = std::exchange(g.backHit, false);
    const bool backRocket = std::exchange(g.backRocket, false);
    bingocuts::GroundStep ground;
    if (open && g.openWas && backHit && !onBack && !g.climbs.climbing && !g.cut && !g.emptied) {
        const int byHealth = std::max(0, was - parasite);
        const int byCounter = g.counterWas > 0 && counter >= 0 ? std::max(0, g.counterWas - counter) : 0;
        int lost = std::max(byHealth, byCounter);
        if (lost > kGroundTickMost) {
            if (!std::exchange(g.oddTold, true))
                RM_LOGW("bingo: the parasite on his open back lost %d in one tick (health %d -> %d, counter %d -> %d): a value of the "
                        "game's, not hits; not counted",
                        lost, was, parasite, g.counterWas, counter);
            lost = 0;
        }
        if (lost > 0 || backRocket) ground = bingocuts::Ground(g.climbs, hp->hp, lost, backRocket);
        if (ground.damage > 0) {
            g.cutting = true;
            (void)director::Damage(unit, ground.damage);
            g.cutting = false;
            g.groundTaken += ground.damage;
            if (!std::exchange(g.groundTold, true) || backRocket)
                RM_LOGI("bingo: hits at his open back cut him from the ground: %d of his health for %d of the parasite's%s (%d of %d left%s)",
                        ground.damage, lost, backRocket ? ", a rocket" : "", hp->hp - ground.damage, g.climbs.rules.maxHp,
                        g.climbs.Last(hp->hp) ? ", this Cut may end him" : "");
        }
        if (ground.cutDone) {
            g.cut = true;
            RM_LOGI("bingo: Cut %d from the ground: %d of %d health left", g.climbs.done, hp->hp - ground.damage, g.climbs.rules.maxHp);
        }
    }
    const bingocuts::Step s = bingocuts::Tick(g.climbs, onBack, hp->hp - ground.damage, parasite, was);
    int left = parasite;
    if (s.damage > 0) {
        g.cutting = true;
        (void)director::Damage(unit, s.damage);
        g.cutting = false;
    }
    if (s.parasite >= 0) {
        const auto value = static_cast<std::int16_t>(s.parasite);
        (void)SafeStore(part + re5::off::kHp, value);
        (void)SafeStore(part + re5::off::kHp + 2, value);  // its full health
        left = s.parasite;
    }
    // Shots at it lower its counter and leave its health alone: full again each tick, or they would add up to its death.
    if (left > 0 && (ReadOr<std::uint32_t>(part + kPartFlags, 0) & (kPartDead | kPartDying)) == 0 && ReadOr<std::int32_t>(part + kPartCounter, 0) != left)
        (void)SafeStore(part + kPartCounter, static_cast<std::int32_t>(left));
    if (ground.kills) {
        // The last Cut from the ground: the parasite emptied, as under the last press; Project Bingo's own death ends him.
        g.emptied = true;
        if (!std::exchange(g.emptiedWaits, true)) {
            g.emptiedFor = 0.0;
            g.emptiedLast = Seconds();
        }
        (void)SafeStore(part + re5::off::kHp, static_cast<std::int16_t>(0));
        left = 0;
        RM_LOGI("bingo: the last Cut from the ground: the parasite on his back is emptied at his %d health, his death is Project Bingo's",
                hp->hp - ground.damage);
    }
    g.parasiteWas = left;
    g.counterWas = ReadOr<std::int32_t>(part + kPartCounter, -1);
    g.openWas = open && !ground.kills;
    if (onBack && !wasClimbing) {
        const auto rider = ReadOr<std::uint32_t>(mount + kMountRider, 0xFFFFFFFFu);
        if (rider <= 3) g.riders = static_cast<std::uint8_t>(g.riders | (1u << rider));
        RM_LOGI("bingo: a climb begins on %08X at %d of %d health (%d done before%s), the rider player %u", static_cast<unsigned>(unit), hp->hp,
                g.climbs.rules.maxHp, g.climbs.done, g.climbs.last ? ", this one may end him" : "", static_cast<unsigned>(rider));
    }
    if (s.cutDone) {
        g.cut = true;
        RM_LOGI("bingo: Cut %d took %d of his health in %d presses", g.climbs.done, g.climbs.taken, g.climbs.presses);
    }
    const bool down = DownAction(action);
    if (down && !g.down) {
        g.down = true;
        g.knelt = Seconds();
        RM_LOGI("bingo: El Gigante %08X is down (action %02X)", static_cast<unsigned>(unit), action);
    }
    if (g.down) TendParasites(unit, g);
    // His back open: how the climb was answered meanwhile, each time it closes (a climb is offered only now, near his back).
    if (action == kActOpen) {
        if (g.openSince < 0.0) {
            g.openSince = Seconds();
            g.openClimbed = false;
            g.groundTaken = 0;
            g.groundTold = false;
            g_climbAsked[k].store(0, std::memory_order_relaxed);
            g_climbAllowed[k].store(0, std::memory_order_relaxed);
        }
        if (g.climbs.climbing) g.openClimbed = true;
    } else if (g.openSince >= 0.0) {
        float at[3];
        for (int n = 0; n < 3; ++n) at[n] = ReadOr<float>(unit + re5::off::kUnitPosition + 4u * static_cast<unsigned>(n), 0.0f);
        RM_LOGI("bingo: his back was open %.1f s (then action %02X): the climb asked %u times, allowed %u, %s; %d of his health from the "
                "ground; he stands %.0f m from the map's middle",
                Seconds() - g.openSince, action, g_climbAsked[k].load(), g_climbAllowed[k].load(),
                g.openClimbed || g.climbs.climbing ? "a climb began" : "no climb", g.groundTaken,
                std::sqrt(static_cast<double>(at[0]) * at[0] + static_cast<double>(at[1]) * at[1] + static_cast<double>(at[2]) * at[2]) / 100.0);
        g.openSince = -1.0;
    }
    // Up, no climb, and in his Wait (or none yet) too long: why, once a fight. A gap in the ticks (a pause, the shop) is no wait.
    // One held while the other is climbed stands on purpose.
    const bool ticking = Seconds() - g.lastTick < 0.5;
    g.lastTick = Seconds();
    if (!down && !g.climbs.climbing && (action == 0 || action == -1) && ticking && g_heldGiant != unit) {
        if (g.waitSince < 0.0) {
            g.waitSince = Seconds();
        } else if (!g.stallTold && Seconds() - g.waitSince >= kStallTold) {
            g.stallTold = true;
            TellStall(unit, Seconds() - g.waitSince, k);
        }
    } else {
        g.waitSince = -1.0;
    }
    if (!down && g.down && !g.climbs.climbing) {
        g.shooting.Rise(g.cut);
        if (g.cut) g.climbs.NextRound();
        RM_LOGI("bingo: El Gigante %08X is up again after %.1f s (action %02X), %s: %.0f of damage until he kneels", static_cast<unsigned>(unit),
                Seconds() - g.knelt, action, g.cut ? "cut" : "no climb", g.shooting.need);
        g.down = g.cut = g.parasitesDie = g.emptied = false;
        g.hits = 0;
        g.began = Seconds();
    }
    if (!g.down && g.mayHurtOurs) {
        const bool kneels = g.shooting.Kneels();
        (void)SafeStore(unit + kGiantKneel, kneels ? 0.0f : kKneelKept);
        if (kneels && Seconds() >= std::max(g.nextKneel, g.knelt + kKneelByItself)) {
            g.nextKneel = Seconds() + kKneelAgain;
            BringDown(unit);
        }
    }
    now.climbing = g.climbs.climbing;
    now.cutDone = s.cutDone || ground.cutDone;  // a Cut, a climb's or the ground's
    now.cuts = g.climbs.done;
    now.riders = g.riders;
    return now;
}

}  // namespace rmre5::bingounits
