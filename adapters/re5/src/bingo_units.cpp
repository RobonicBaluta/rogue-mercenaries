#include "bingo_units.h"

#include <MinHook.h>
#include <windows.h>

#include <algorithm>
#include <map>
#include <set>
#include <vector>

#include "address_space.h"
#include "bingo_cuts.h"
#include "bingo_plugin.h"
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

// ---- The version whose insides this mod knows (El Gigante's) ----
constexpr std::uint32_t kKnownStamp = 0x6B2021A0;  // V2 "Build 177"
constexpr std::uint32_t kKnownImage = 0x163000;
// Offsets in its module.
constexpr std::uintptr_t kRvaClimbCheck = 0x12D90;     // bool __cdecl(player, seat, giant): may he be climbed now
constexpr std::uintptr_t kRvaParasiteHit = 0x5390;     // its answer to a melee blow at a parasite (thiscall(hit)): the rear one dies
constexpr std::uintptr_t kRvaParasiteTable = 0x120620; // the vtable it gives the parasites; +0x20C is the one above, once bound
constexpr std::uintptr_t kRvaActiveMount = 0x121A1C;   // the climb under way (its record; the Giant is its first word)
constexpr std::uintptr_t kRvaGiantVtable = 0x127B80;   // its Giant's vtable
constexpr std::size_t kParasiteHitSlot = 0x20C;
// The Giant and the parasite on his back (uEm45's fifth part).
constexpr std::size_t kGiantRearPart = 0x1F74;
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
bool g_climbCheckHooked = false;
using ClimbCheckFn = int(__cdecl*)(std::uintptr_t player, unsigned seat, std::uintptr_t giant);
ClimbCheckFn g_origClimbCheck = nullptr;
using ParasiteHitFn = std::uint32_t(__thiscall*)(std::uintptr_t self, std::uintptr_t hit);
ParasiteHitFn g_origParasiteHit = nullptr;

struct Giant {
    std::uintptr_t unit = 0;
    bingocuts::Climbs climbs;
    int parasiteWas = -1;  // its health as last written or read; -1: not seen yet
    bool ending = false;
};
Giant g_giant;

// The fourth climb is refused as the mod itself refuses one: no prompt.
int __cdecl ClimbCheckDetour(std::uintptr_t player, unsigned seat, std::uintptr_t giant) {
    if (giant != 0 && giant == g_giant.unit && !g_giant.climbs.MayClimb()) return 0;
    return g_origClimbCheck(player, seat, giant);
}

// A melee blow at his open back: the mod kills the parasite at once, and him with it. Here it is a hit like any other.
std::uint32_t __fastcall ParasiteHitDetour(std::uintptr_t self, void*, std::uintptr_t hit) {
    if (g_giant.unit != 0 && ReadOr<std::uintptr_t>(self + kPartOwner, 0) == g_giant.unit &&
        ReadOr<std::uint32_t>(self + kPartIndex, 0) == static_cast<std::uint32_t>(kRearIndex))
        return ReadOr<std::uint32_t>(hit + 0x28, 0);
    return g_origParasiteHit(self, hit);
}

void HookClimbCheck() {
    if (g_climbCheckHooked) return;
    g_climbCheckHooked = true;  // once, done or not
    const std::uintptr_t at = Base() + kRvaClimbCheck;
    if (!BytesMatch(at, "53 31 C0 83 EC 18 8B 5C 24 28 85 DB 74 39 BA")) {
        RM_LOGW("bingo: the climb check is not the known code; a fourth climb is not refused (it takes nothing)");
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

// The parasites' table is filled as the mod binds the first one: looked at until it holds the mod's own answer.
void SwapParasiteHit() {
    if (g_origParasiteHit != nullptr) return;
    const std::uintptr_t slot = Base() + kRvaParasiteTable + kParasiteHitSlot;
    const std::uintptr_t own = Base() + kRvaParasiteHit;
    if (ReadOr<std::uintptr_t>(slot, 0) != own) return;
    g_origParasiteHit = reinterpret_cast<ParasiteHitFn>(own);
    const auto mine = reinterpret_cast<std::uintptr_t>(&ParasiteHitDetour);
    if (!SafeStore(slot, mine)) {
        g_origParasiteHit = nullptr;
        return;
    }
    RM_LOGI("bingo: a melee blow at El Gigante's back counts as a hit, not his death");
}

}  // namespace

bool Supported() {
    static bool said = false;
    const bool ok = plugin::Now().module != nullptr && plugin::SetSpawnProfile() != nullptr && plugin::ActorProfile() != nullptr && LookupTarget() != 0;
    if (ok && !said) {
        said = true;
        RM_LOGI("bingo: the mod's class lookup is in place at %08X (image %08X, size %X, %s)", static_cast<unsigned>(LookupTarget()),
                static_cast<unsigned>(Base()), ImageSize(Base()), GiantSupported() ? "the version this mod knows" : "another version: no El Gigante");
    }
    return ok;
}

bool GiantSupported() {
    const std::uintptr_t base = Base();
    if (base == 0) return false;
    const auto nt = base + ReadOr<std::uint32_t>(base + 0x3C, 0);
    return ReadOr<std::uint32_t>(nt + 8, 0) == kKnownStamp && ImageSize(base) == kKnownImage;
}

bool Possible(std::string_view part) {
    if (!Supported() || g_failed.count(part) != 0) return false;
    if (part == rm::bingo::kGiant && !GiantSupported()) return false;
    if (!plugin::MissingArchives(plugin::Now().root, part).empty()) return false;
    return bingomemory::Possible(NeedsOf(part), LimitMb());
}

Ready Prepare(std::string_view part) {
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
    g_ready.insert(name);
    return Ready::Yes;
}

bool InMemory(std::string_view part) { return g_ready.count(part) != 0; }

bool WentWithout() { return g_wentWithout; }

bool LargeAddress() { return LimitMb() >= bingomemory::kPatchedLimitMb; }

std::uintptr_t ClassOf(std::string_view form) {
    for (const Form& f : kForms) {
        if (f.form == form) return g_ready.count(f.part) != 0 ? Ask(f) : 0;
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

void GiantBegin(std::uintptr_t unit, const GiantRules& rules) {
    g_giant = {};
    if (unit == 0 || !GiantSupported()) return;
    if (ReadOr<std::uintptr_t>(unit, 0) != Base() + kRvaGiantVtable) {
        RM_LOGW("bingo: El Gigante %08X does not wear the mod's class (vtable %08X); his Cuts are left to it", static_cast<unsigned>(unit),
                static_cast<unsigned>(ReadOr<std::uintptr_t>(unit, 0)));
        return;
    }
    g_giant.unit = unit;
    g_giant.climbs.rules = {rules.maxHp, rules.share, rules.cuts};
    HookClimbCheck();
}

void GiantEnd() { g_giant = {}; }

GiantNow GiantTick(std::uintptr_t unit) {
    GiantNow now;
    if (unit == 0 || unit != g_giant.unit || g_giant.ending) return now;
    SwapParasiteHit();
    now.cuts = g_giant.climbs.done;
    const std::uintptr_t part = ReadOr<std::uintptr_t>(unit + kGiantRearPart, 0);
    const auto hp = engine::ReadHp(unit);
    if (!hp || hp->hp <= 0 || part == 0 || ReadOr<std::uintptr_t>(part + kPartOwner, 0) != unit ||
        ReadOr<std::uint32_t>(part + kPartIndex, 0) != static_cast<std::uint32_t>(kRearIndex))
        return now;
    const std::uintptr_t mount = ReadOr<std::uintptr_t>(Base() + kRvaActiveMount, 0);
    const bool onBack = mount != 0 && ReadOr<std::uintptr_t>(mount, 0) == unit;
    const int parasite = ReadOr<std::int16_t>(part + re5::off::kHp, 0);
    const int was = g_giant.parasiteWas < 0 ? parasite : g_giant.parasiteWas;
    const bool wasClimbing = g_giant.climbs.climbing;
    const bingocuts::Step s = bingocuts::Tick(g_giant.climbs, onBack, hp->hp, parasite, was);
    int left = parasite;
    if (s.damage > 0) (void)director::Damage(unit, s.damage);
    if (s.finish) {
        // His death by the parasite's (the mod's): its health gone, its counter and flag as the mod's own last Cut leaves them.
        (void)SafeStore(part + re5::off::kHp, static_cast<std::int16_t>(0));
        (void)SafeStore(part + kPartCounter, static_cast<std::int32_t>(-1));
        (void)SafeStore(part + kPartFlags, ReadOr<std::uint32_t>(part + kPartFlags, 0) | 8u);
        g_giant.ending = true;
        RM_LOGI("bingo: a shot at his open back ends El Gigante");
        left = 0;
    } else if (s.parasite >= 0) {
        const auto value = static_cast<std::int16_t>(s.parasite);
        (void)SafeStore(part + re5::off::kHp, value);
        (void)SafeStore(part + re5::off::kHp + 2, value);  // its full health
        (void)SafeStore(part + kPartCounter, static_cast<std::int32_t>(value));
        left = s.parasite;
    }
    g_giant.parasiteWas = left;
    if (onBack && !wasClimbing)
        RM_LOGI("bingo: a climb begins at %d of %d health (%d done before%s)", hp->hp, g_giant.climbs.rules.maxHp, g_giant.climbs.done,
                g_giant.climbs.last ? ", this one may end him" : "");
    if (s.cutDone) RM_LOGI("bingo: Cut %d took %d of his health in %d presses", g_giant.climbs.done, g_giant.climbs.taken, g_giant.climbs.presses);
    now.climbing = g_giant.climbs.climbing;
    now.cutDone = s.cutDone;
    now.cuts = g_giant.climbs.done;
    return now;
}

}  // namespace rmre5::bingounits
