#include "music.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <optional>
#include <random>

#include "log.h"
#include "memory.h"
#include "rm/music.h"

namespace rmre5::music {
namespace {

struct List {
    const wchar_t* file;  // its file, under nativePC_MT
    std::vector<rm::music::StreamEntry> entries;
};

std::array<List, 2> g_lists = {List{L"sound\\bgm\\st_bgm.stq", {}}, List{L"sound\\bgm_dc\\st_bgm_dc.stq", {}}};
bool g_loaded = false;
std::filesystem::path g_game;  // ...\nativePC_MT
std::filesystem::path g_dataDir;
std::string g_theme;  // its path, lower case
bool g_themeRead = false;
std::uint64_t Seed() { return (static_cast<std::uint64_t>(std::random_device{}()) << 32) | std::random_device{}(); }
rm::music::Rotation g_rotation{Seed()};      // the arenas
rm::music::Rotation g_bossRotation{Seed()};  // the boss arenas, when they have more than one
rm::music::Rotation g_menuRotation{Seed()};  // the menus' slots
int g_opensLogged = 0;
double g_armedAt = -1.0e9;  // when the last arena's track was chosen

// What MOD SETTINGS and the profile say (the last Tick's).
rm::music::Catalog g_catalog;
rm::StringSet g_owned;
rm::music::Setting g_setting;
std::filesystem::path g_musicDir;
std::string g_configKey;  // changes with the three

// The game's own menu tracks the menus' slots are (the user's runs, 2026-11-22 to 12-04: bgm003 opens at the title menu,
// where the Rogue menu opens before a run; bgm007 at the stage screen, where it opens between arenas and after a run;
// bgm008, the results screen's, stays the game's: a few seconds, then bgm007).
constexpr const char* kTitleMenuTrack = "sound\\bgm\\oto\\bgm\\bgm\\bgm003";
constexpr const char* kStageScreenTrack = "sound\\bgm\\oto\\bgm\\bgm\\bgm007";
constexpr const char* kGameOwn = "@game";  // in the menus' pool: the slot's own track

// The next arena's track waits until the track in the theme's place no longer plays (the user's crashes,
// 2026-11-22 21:16 and 21:32: swapped as the match was ending, and again 2 s after its end, the playing
// track, well into it, got a shorter one's length and loop points under it; the game's decoders faulted
// (0x00455DC0, 0x00670500, 0x00454F88) 0.4 s later). It plays on after the match until the results
// screen's music (bgm008, about 5 s on), then the stage screen's (bgm007), then the next match's theme
// (about 1.7 s after that): the swap is made 1 s after the first other track the game opens once the
// match is over, or at the second; given up (the last track then plays again, its file and numbers
// together) if the next match is on first; made anyway 30 s after the match with none opened.
struct Pending {
    bool on = false;
    std::string pick;    // the theme's own path: the theme
    bool sawEnd = false; // the match it was armed in is over
    int others = 0;      // other tracks opened since
    double otherAt = -1.0;
};
Pending g_pending;
bool g_inMatch = false;
double g_matchOverAt = -1.0e9;

// A track that can play in a slot: one of the game's (by its path, lower case) or an album's (rm::music::TrackKey).
struct Source {
    std::string key;
    rm::music::StreamEntry entry;  // its numbers (an album track's from its file)
    std::filesystem::path file;
    std::string label;             // for the log
    bool album = false;
    std::string title, composer, albumTitle;
};
std::map<std::string, Source> g_albumSources;  // read once each (by key and file)

// An entry of the game's lists another track can play in.
struct Slot {
    const char* name;
    std::string path;      // its entry (lower case)
    int list = -1;
    std::size_t index = 0;
    // What plays in it (none: its own track).
    bool on = false;
    std::string track;     // the source's key
    std::string label;
    std::wstring tail, target;
    bool hasNumbers = false;
    rm::music::StreamEntry numbers;  // what its entry holds in memory now (its own while off)
    std::vector<std::uintptr_t> infos;  // the info blocks holding its numbers
    bool openedSinceSearch = false;     // its track was opened (an info block may have been made) since the last search
};
enum SlotId { kTheme = 0, kTitleMenu = 1, kStageScreen = 2 };
std::array<Slot, 3> g_slots = {Slot{"the Mercenaries theme", {}}, Slot{"the title menu", kTitleMenuTrack}, Slot{"the stage screen", kStageScreenTrack}};

// What the tracks take in the game's memory (the user's runs, 2026-11-22, "themes don't loop"): every copy of the list
// (the file as it is on disk: per entry its path's offset, size, length, channels, loop start, loop end; three of them in
// a match, the list's resource one of them) and every info block holding a slot's numbers as length, channels, size,
// loop start, loop end (one for the theme). With these the first arena's track looped. A search by the theme's loop
// points alone had also found the mod's own data (its parsed list, its locals on the stack) and changed it, which broke
// the later arenas: these are found by their layout, which none of the mod's has.
std::array<std::vector<std::uintptr_t>, 2> g_copies;  // per list, each copy's first entry
std::array<bool, 2> g_searched = {false, false};
constexpr std::size_t kRecord = 0x18;

// The menus' slots: changed at the first stream of the session (before any menu track has played) and in each match
// once its own track has played a few seconds (the menus' tracks have given way).
bool g_menuTrackOpened = false;
bool g_menusSet = false;            // at the session's start
double g_themeOpenedAt = -1.0;      // in this match
bool g_menusSwappedThisMatch = false;

std::string Lower(std::string s) {
    for (char& c : s) c = c == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string Narrow(const std::wstring& w) {
    std::string out;
    for (wchar_t c : w) out += c < 0x80 ? static_cast<char>(c) : '?';
    return out;
}

void LoadLists() {
    if (g_loaded) return;
    g_loaded = true;
    wchar_t exe[MAX_PATH] = {};
    if (GetModuleFileNameW(nullptr, exe, MAX_PATH) == 0) return;
    g_game = std::filesystem::path(exe).parent_path() / "nativePC_MT";
    for (List& l : g_lists) {
        std::ifstream in(g_game / l.file, std::ios::binary);
        if (!in) {
            RM_LOGI("music: no %s", Narrow(l.file).c_str());
            continue;
        }
        std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        std::string error;
        l.entries = rm::music::ParseStreamList(bytes, &error);
        // Its bytes go before the memory is given back: the search would take a freed copy for the game's.
        std::fill(bytes.begin(), bytes.end(), std::uint8_t{0});
        int battle = 0;
        for (const auto& e : l.entries) battle += rm::music::IsBattleTrack(e) ? 1 : 0;
        RM_LOGI("music: %s, %zu tracks, %d battle tracks%s%s", Narrow(l.file).c_str(), l.entries.size(), battle, error.empty() ? "" : ": ",
                error.c_str());
    }
}

// The Mercenaries theme: s_bgm020, opened as every match starts, on its maps and the campaign areas
// alike (the user's run, 2026-11-22: bgm008 at the results screen, bgm007 at the stage screen,
// s_bgm020 0.2 s after the match was detected and 2 s before its arena began). <data>\music_theme.txt
// names another (its stream's path, no extension).
constexpr const char* kDefaultTheme = "sound\\bgm\\oto\\bgm\\s_bgm\\s_bgm020";

struct Found {
    int list = -1;
    std::size_t index = 0;
    [[nodiscard]] const rm::music::StreamEntry& entry() const { return g_lists[static_cast<std::size_t>(list)].entries[index]; }
};

std::optional<Found> FindEntry(const std::string& lowerPath) {
    for (std::size_t l = 0; l < g_lists.size(); ++l) {
        const auto& entries = g_lists[l].entries;
        for (std::size_t i = 0; i < entries.size(); ++i) {
            if (Lower(entries[i].path) == lowerPath) return Found{static_cast<int>(l), i};
        }
    }
    return std::nullopt;
}

void ReadTheme() {
    if (g_themeRead || g_dataDir.empty()) return;
    g_themeRead = true;
    g_theme = kDefaultTheme;
    std::ifstream in(g_dataDir / L"music_theme.txt");
    std::string line;
    if (in && std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (!line.empty()) g_theme = Lower(line);
    }
    RM_LOGI("music: the Mercenaries theme is %s%s", g_theme.c_str(), g_theme == kDefaultTheme ? "" : " (music_theme.txt)");
    g_slots[kTheme].path = g_theme;
}

// Each slot's entry in the lists, once they are read.
void ResolveSlots() {
    for (Slot& s : g_slots) {
        if (s.list >= 0 || s.path.empty()) continue;
        if (const auto f = FindEntry(s.path)) {
            s.list = f->list;
            s.index = f->index;
            if (!s.hasNumbers) {
                s.numbers = f->entry();
                s.hasNumbers = true;
            }
        }
    }
}

const rm::music::StreamEntry& Own(const Slot& s) { return g_lists[static_cast<std::size_t>(s.list)].entries[s.index]; }

bool FileExists(const std::filesystem::path& p) {
    const DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

// An album track's numbers, from its file (read once).
std::optional<Source> AlbumSource(const std::string& key) {
    if (const auto it = g_albumSources.find(key); it != g_albumSources.end()) return it->second;
    std::string albumId, trackId;
    if (!rm::music::SplitTrackKey(key, albumId, trackId)) return std::nullopt;
    const rm::music::Album* album = g_catalog.Find(albumId);
    const rm::music::AlbumTrack* track = album != nullptr ? album->FindTrack(trackId) : nullptr;
    if (track == nullptr) return std::nullopt;
    const std::filesystem::path file = TrackFile(g_musicDir, *album, *track);
    std::ifstream in(file, std::ios::binary | std::ios::ate);
    if (!in) {
        RM_LOGW("music: %s has no file (%s)", key.c_str(), rm::PathText(file).c_str());
        return std::nullopt;
    }
    const std::streamoff size = in.tellg();
    const std::size_t want = 65536;
    std::vector<std::uint8_t> head(static_cast<std::size_t>(std::min<std::streamoff>(size, want)));
    std::vector<std::uint8_t> tail(head.size());
    in.seekg(0);
    in.read(reinterpret_cast<char*>(head.data()), static_cast<std::streamsize>(head.size()));
    in.seekg(size - static_cast<std::streamoff>(tail.size()));
    in.read(reinterpret_cast<char*>(tail.data()), static_cast<std::streamsize>(tail.size()));
    rm::music::OggInfo info;
    std::string error;
    if (!in || !rm::music::ProbeOgg(head, tail, info, &error)) {
        RM_LOGW("music: %s is not a stream the game can play (%s)", key.c_str(), error.c_str());
        return std::nullopt;
    }
    if (info.rate != 48000 || info.channels != 2) {
        RM_LOGW("music: %s is %u Hz, %d channels; the game's slots want 48000 Hz stereo (scripts/music_pack.py makes it so)", key.c_str(),
                static_cast<unsigned>(info.rate), info.channels);
        return std::nullopt;
    }
    Source s;
    s.key = key;
    s.entry = rm::music::EntryFor(info, static_cast<std::uint32_t>(size), *track, key);
    s.file = file;
    s.album = true;
    s.title = track->title;
    s.composer = album->composer;
    s.albumTitle = album->title;
    s.label = album->title + ": " + track->title;
    RM_LOGI("music: %s, %.1f s, loops %.2f-%.2f s, %lld bytes", s.label.c_str(), s.entry.length / 48000.0, s.entry.loop_start / 48000.0,
            s.entry.loop_end / 48000.0, static_cast<long long>(size));
    g_albumSources[key] = s;
    return s;
}

std::optional<Source> SourceOf(const std::string& key) {
    if (rm::music::IsTrackKey(key)) return AlbumSource(key);
    const auto f = FindEntry(key);
    if (!f) return std::nullopt;
    Source s;
    s.key = key;
    s.entry = f->entry();
    s.file = g_game / (f->entry().path + ".sngw");
    s.label = f->entry().Leaf();
    if (!FileExists(s.file)) return std::nullopt;
    return s;
}

std::uint32_t At(std::uintptr_t a) { return ReadOr<std::uint32_t>(a, 0xDEADBEEFu); }

// An entry's path field: its offset in the file, or (a list made ready) a pointer to its path.
bool PathFieldIs(std::uint32_t v, const rm::music::StreamEntry& e) {
    if (v == e.path_offset) return true;
    return v >= 0x10000 && v < 0x7FFF0000 && Lower(ReadCString(v, 80)) == Lower(e.path);
}

bool RecordIs(std::uintptr_t record, const rm::music::StreamEntry& e, bool numbers) {
    if (!PathFieldIs(At(record), e)) return false;
    return !numbers || (At(record + 4) == e.size && At(record + 8) == e.length);
}

bool IsSlotIndex(int list, std::size_t index) {
    for (const Slot& s : g_slots) {
        if (s.list == list && s.index == index) return true;
    }
    return false;
}

// A copy of list `l` in memory whose first entry is at `first`: its first, second and last entries as on disk (those
// that are no slot's), and each slot's entry by its path (its numbers may be a track's).
bool ListCopyAt(std::uintptr_t first, int list) {
    const auto& e = g_lists[static_cast<std::size_t>(list)].entries;
    if (e.size() < 3) return false;
    for (const std::size_t i : {std::size_t{0}, std::size_t{1}, e.size() - 1}) {
        if (!IsSlotIndex(list, i) && !RecordIs(first + i * kRecord, e[i], true)) return false;
    }
    for (const Slot& s : g_slots) {
        if (s.list == list && !RecordIs(first + s.index * kRecord, e[s.index], false)) return false;
    }
    return true;
}

// An info block holding one track's numbers (length, channels, size, loop start, loop end).
bool InfoHolds(std::uintptr_t at, const rm::music::StreamEntry& e) {
    return At(at) == e.length && At(at + 4) == e.channels && At(at + 8) == e.size && At(at + 12) == e.loop_start && At(at + 16) == e.loop_end;
}

void WriteRecord(std::uintptr_t first, std::size_t index, const rm::music::StreamEntry& v) {
    const std::uintptr_t r = first + index * kRecord;
    SafeStore<std::uint32_t>(r + 4, v.size);
    SafeStore<std::uint32_t>(r + 8, v.length);
    SafeStore<std::uint32_t>(r + 12, v.channels);
    SafeStore<std::uint32_t>(r + 16, v.loop_start);
    SafeStore<std::uint32_t>(r + 20, v.loop_end);
}

void WriteInfo(std::uintptr_t at, const rm::music::StreamEntry& v) {
    SafeStore<std::uint32_t>(at, v.length);
    SafeStore<std::uint32_t>(at + 4, v.channels);
    SafeStore<std::uint32_t>(at + 8, v.size);
    SafeStore<std::uint32_t>(at + 12, v.loop_start);
    SafeStore<std::uint32_t>(at + 16, v.loop_end);
}

std::string Hex(std::uintptr_t a) {
    char text[12];
    std::snprintf(text, sizeof(text), "%08X", static_cast<unsigned>(a));
    return std::string(text);
}

// Every copy of list `list` and every info block holding one of its slots' numbers (their own, or what they were given),
// in the process's own writable memory.
void FindGameCopies(int list) {
    const auto& e = g_lists[static_cast<std::size_t>(list)].entries;
    if (e.empty()) return;
    auto& copies = g_copies[static_cast<std::size_t>(list)];
    copies.clear();
    g_searched[static_cast<std::size_t>(list)] = true;
    // The numbers to look for: each of this list's slots, its own and what it holds now.
    struct Want {
        Slot* slot;
        rm::music::StreamEntry numbers;
    };
    std::vector<Want> wants;
    for (Slot& s : g_slots) {
        if (s.list != list) continue;
        s.infos.clear();
        s.openedSinceSearch = false;
        wants.push_back({&s, Own(s)});
        if (s.hasNumbers && (s.numbers.length != Own(s).length || s.numbers.size != Own(s).size)) wants.push_back({&s, s.numbers});
    }
    const DWORD started = GetTickCount();
    std::size_t scanned = 0;
    constexpr std::size_t kChunk = 0x10000, kOverlap = 0x20;
    std::vector<std::uint8_t> buf(kChunk + kOverlap);
    const auto own = reinterpret_cast<std::uintptr_t>(buf.data());
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    std::uintptr_t at = reinterpret_cast<std::uintptr_t>(si.lpMinimumApplicationAddress);
    const std::uintptr_t top = reinterpret_cast<std::uintptr_t>(si.lpMaximumApplicationAddress);
    const auto add = [](std::vector<std::uintptr_t>& v, std::uintptr_t a) {
        if (v.size() < 16 && std::find(v.begin(), v.end(), a) == v.end()) v.push_back(a);
    };
    while (at < top) {
        MEMORY_BASIC_INFORMATION mbi{};
        if (VirtualQuery(reinterpret_cast<LPCVOID>(at), &mbi, sizeof(mbi)) == 0) break;
        const std::uintptr_t base = reinterpret_cast<std::uintptr_t>(mbi.BaseAddress);
        const std::uintptr_t end = base + mbi.RegionSize;
        const DWORD prot = mbi.Protect & 0xFF;
        const bool writable = prot == PAGE_READWRITE || prot == PAGE_EXECUTE_READWRITE;
        if (mbi.State == MEM_COMMIT && mbi.Type == MEM_PRIVATE && writable && (mbi.Protect & PAGE_GUARD) == 0) {
            for (std::uintptr_t chunk = base; chunk < end; chunk += kChunk) {
                const std::size_t n = static_cast<std::size_t>(std::min<std::uintptr_t>(kChunk + kOverlap, end - chunk));
                if (chunk + n > own && chunk < own + buf.size()) continue;  // the search's own buffer
                if (!SafeCopy(buf.data(), chunk, n)) continue;
                scanned += n;
                for (std::size_t o = 4; o + 20 <= n; o += 4) {
                    std::uint32_t d = 0;
                    std::memcpy(&d, buf.data() + o, 4);
                    if (d == e[0].size) {
                        std::uint32_t len = 0, path = 0;
                        std::memcpy(&len, buf.data() + o + 4, 4);
                        std::memcpy(&path, buf.data() + o - 4, 4);
                        if (len == e[0].length && PathFieldIs(path, e[0]) && ListCopyAt(chunk + o - 4, list)) add(copies, chunk + o - 4);
                    }
                    for (const Want& w : wants) {
                        if (d != w.numbers.length) continue;
                        std::uint32_t v[4] = {};
                        std::memcpy(v, buf.data() + o + 4, 16);
                        if (v[0] == w.numbers.channels && v[1] == w.numbers.size && v[2] == w.numbers.loop_start && v[3] == w.numbers.loop_end)
                            add(w.slot->infos, chunk + o);
                    }
                }
            }
        }
        at = end;
    }
    std::string where;
    for (const std::uintptr_t a : copies) where += " list " + Hex(a);
    for (const Want& w : wants) {
        for (const std::uintptr_t a : w.slot->infos) {
            const std::string item = " info " + Hex(a) + " (" + w.slot->name + ")";
            if (where.find(item) == std::string::npos) where += item;
        }
    }
    RM_LOGI("music: %zu copies of %s in %zu MB of the game's memory (%lu ms):%s", copies.size(), Narrow(g_lists[static_cast<std::size_t>(list)].file).c_str(),
            scanned >> 20, GetTickCount() - started, where.c_str());
}

// Slot `s` takes `v`'s numbers in every copy and info block known; false when one is gone (looked for again).
bool WriteSlot(Slot& s, const rm::music::StreamEntry& v) {
    bool all = true;
    for (const std::uintptr_t first : g_copies[static_cast<std::size_t>(s.list)]) {
        if (ListCopyAt(first, s.list)) {
            WriteRecord(first, s.index, v);
        } else {
            all = false;
        }
    }
    for (const std::uintptr_t info : s.infos) {
        if (InfoHolds(info, s.numbers) || InfoHolds(info, Own(s))) {
            WriteInfo(info, v);
        } else {
            all = false;
        }
    }
    s.numbers = v;
    s.hasNumbers = true;
    return all;
}

// The copies and info blocks known still there, else looked for again: also when a slot's track was opened since the
// last search and none of its info blocks is known (the game makes one as it first plays a track, and keeps it). The
// search only reads, so it is made whenever that is so, a slot's track playing or not; the writes wait for their moment.
bool EnsureCopies(int list) {
    auto& copies = g_copies[static_cast<std::size_t>(list)];
    bool fine = g_searched[static_cast<std::size_t>(list)] && !copies.empty();
    for (const std::uintptr_t first : copies) fine = fine && ListCopyAt(first, list);
    for (const Slot& s : g_slots) {
        if (s.list != list) continue;
        for (const std::uintptr_t info : s.infos) fine = fine && (InfoHolds(info, s.numbers) || InfoHolds(info, Own(s)));
        if (s.openedSinceSearch && s.infos.empty()) fine = false;
    }
    if (!fine) FindGameCopies(list);
    return !copies.empty();
}

void Restore(Slot& s) {
    if (!s.on || s.list < 0) return;
    EnsureCopies(s.list);
    WriteSlot(s, Own(s));  // its own numbers, from the file on disk
    RM_LOGI("music: %s plays its own track again (it played %s)", s.name, s.label.c_str());
    s.on = false;
    s.track.clear();
    s.label.clear();
    s.tail.clear();
    s.target.clear();
}

bool Apply(Slot& s, const Source& src) {
    if (s.list < 0) return false;
    if (!rm::music::FitsThemeSlot(Own(s), src.entry)) {
        RM_LOGW("music: %s has %u channels, %s %u: it cannot play there", src.label.c_str(), static_cast<unsigned>(src.entry.channels), s.name,
                static_cast<unsigned>(Own(s).channels));
        return false;
    }
    if (!FileExists(src.file)) return false;
    if (!EnsureCopies(s.list)) {
        RM_LOGW("music: no copy of %s's list in memory", s.name);
        return false;
    }
    WriteSlot(s, src.entry);
    s.on = true;
    s.track = src.key;
    s.label = src.label;
    const std::string tail = Lower(Own(s).path) + ".sngw";
    s.tail = fileredirect::NormaliseTail(std::wstring(tail.begin(), tail.end()));
    s.target = src.file.wstring();
    return true;
}

// `pick` (a game path, an album key, or the slot's own) into slot `s`, its own track when it cannot.
void PlayIn(Slot& s, const std::string& pick) {
    if (s.list < 0) return;
    if (pick.empty() || pick == kGameOwn || pick == s.path) {
        if (s.on) Restore(s);
        return;
    }
    if (s.on && s.track == pick) return;
    const auto src = SourceOf(pick);
    if (!src || !Apply(s, *src)) {
        Restore(s);
        RM_LOGW("music: %s could not play in %s's place; its own track plays", pick.c_str(), s.name);
        return;
    }
    RM_LOGI("music: %s plays %s (%.0f s; %zu list copies, %zu info blocks)", s.name, src->label.c_str(), src->entry.length / 48000.0,
            g_copies[static_cast<std::size_t>(s.list)].size(), s.infos.size());
}

rm::music::Pools CurrentPools() {
    return rm::music::PoolsFor(rm::music::Effective(g_setting, g_catalog, g_owned), g_catalog, g_owned);
}

// The menus' slots, at a moment none of their tracks plays.
void SetMenus(const char* when) {
    LoadLists();
    ResolveSlots();
    const rm::music::Pools pools = CurrentPools();
    std::vector<std::string> pool = pools.menu;
    if (pools.menu_game || pool.empty()) pool.push_back(kGameOwn);
    g_menuRotation.SetPool(pool);
    const bool gameOnly = pool.size() == 1 && pool[0] == kGameOwn;
    if (gameOnly && !g_slots[kTitleMenu].on && !g_slots[kStageScreen].on) return;
    RM_LOGI("music: the menus' tracks %s (%zu in their turns)", when, pool.size());
    for (const SlotId id : {kTitleMenu, kStageScreen}) PlayIn(g_slots[static_cast<std::size_t>(id)], gameOnly ? std::string(kGameOwn) : g_menuRotation.Next());
}

void ApplyPick(const std::string& pick) {
    Slot& theme = g_slots[kTheme];
    if (theme.list < 0) return;
    if (pick == g_theme) {
        Restore(theme);
        RM_LOGI("music: this arena plays the Mercenaries theme");
        return;
    }
    PlayIn(theme, pick);
    if (theme.on && theme.track == pick) RM_LOGI("music: this arena plays %s in the theme's place", theme.label.c_str());
}

}  // namespace

std::filesystem::path TrackFile(const std::filesystem::path& musicDir, const rm::music::Album& album, const rm::music::AlbumTrack& track) {
    return musicDir / rm::PathFromText(album.id) / rm::PathFromText(track.file);
}

void Tick(const Context& c) {
    if (!c.dataDir.empty()) g_dataDir = c.dataDir;
    if (c.catalog != nullptr && c.owned != nullptr) {
        std::string key = rm::music::SettingText(c.setting) + "|" + std::to_string(c.catalog->albums.size()) + "|" + rm::PathText(c.musicDir);
        for (const std::string& id : *c.owned) key += "," + id;
        if (key != g_configKey) {
            g_configKey = key;
            g_catalog = *c.catalog;
            g_owned = *c.owned;
            g_setting = c.setting;
            g_musicDir = c.musicDir;
            g_albumSources.clear();
            const auto eff = rm::music::Effective(g_setting, g_catalog, g_owned);
            RM_LOGI("music: MUSIC is %s (plays as %s), %zu of %zu albums owned", rm::music::SettingText(g_setting).c_str(),
                    rm::music::SettingText(eff).c_str(), g_owned.size(), g_catalog.albums.size());
        }
    }
    const auto opens = fileredirect::TakeStreamOpens();
    if (!opens.empty()) {
        LoadLists();
        ReadTheme();
        ResolveSlots();
    }
    const Slot& themeSlot = g_slots[kTheme];
    for (const std::wstring& w : opens) {
        std::string path = Lower(Narrow(w));
        const std::size_t sound = path.find("sound\\");
        if (sound != std::string::npos) path = path.substr(sound);
        if (path.size() > 5 && path.compare(path.size() - 5, 5, ".sngw") == 0) path.resize(path.size() - 5);
        const auto f = FindEntry(path);
        const bool theTheme = f && themeSlot.list == f->list && themeSlot.index == f->index;
        const Slot* slot = nullptr;
        for (const Slot& s : g_slots) {
            if (f && s.list == f->list && s.index == f->index) slot = &s;
        }
        if (g_opensLogged++ < 120) {
            RM_LOGI("music: the game opens %s (%s%s)", path.c_str(), !f ? "in no list" : f->entry().Loops() ? "loops" : "once",
                    slot != nullptr && slot->on ? (", read as " + slot->label).c_str() : "");
        }
        if (slot == &g_slots[kTitleMenu] || slot == &g_slots[kStageScreen]) g_menuTrackOpened = true;
        for (Slot& s : g_slots) {
            if (&s == slot) s.openedSinceSearch = true;
        }
        if (theTheme && c.inMatch && g_themeOpenedAt < 0.0) g_themeOpenedAt = c.now;
        // Another track of the lists after the match: the one in the theme's place is giving way.
        if (f && !theTheme && g_pending.on && g_pending.sawEnd && !c.inMatch) {
            if (g_pending.others++ == 0) g_pending.otherAt = c.now;
        }
    }
    // The menus' slots at the session's first stream (the title logo, before any menu track has played).
    if (!opens.empty() && !g_menusSet && !g_menuTrackOpened) {
        g_menusSet = true;
        SetMenus("set as the game starts");
    }
    // Between matches only: the armed track once the one in the theme's place has given way, the theme's
    // own numbers back once no run is on (two minutes after the last arena was armed).
    if (c.inMatch && !g_inMatch) {
        g_themeOpenedAt = -1.0;
        g_menusSwappedThisMatch = false;
        if (g_pending.on && g_pending.sawEnd) {
            RM_LOGW("music: the match began before %s could be swapped in; the theme as it is", g_pending.pick.c_str());
            g_pending = {};
        }
    }
    if (!c.inMatch && g_inMatch) {
        g_matchOverAt = c.now;
        if (g_pending.on) g_pending.sawEnd = true;
    }
    g_inMatch = c.inMatch;
    if (c.inMatch) {
        // In a match whose own track has played 5 s: the menus' tracks are long over.
        if (!g_menusSwappedThisMatch && g_themeOpenedAt >= 0.0 && c.now - g_themeOpenedAt >= 5.0) {
            g_menusSwappedThisMatch = true;
            g_menusSet = true;
            SetMenus("set in the match");
        }
        return;
    }
    const bool givenWay = g_pending.others >= 2 || (g_pending.otherAt >= 0.0 && c.now - g_pending.otherAt >= 1.0);
    if (g_pending.on && g_pending.sawEnd && (givenWay || c.now - g_matchOverAt >= 30.0)) {
        const std::string pick = g_pending.pick;
        const int others = g_pending.others;
        g_pending = {};
        RM_LOGI("music: %.1f s after the match, %d other tracks opened: the swap", c.now - g_matchOverAt, others);
        ApplyPick(pick);
    }
    if (g_slots[kTheme].on && !c.inRun && c.now - g_armedAt > 120.0) Restore(g_slots[kTheme]);
}

void NextArena(double now, const std::string& bossTrack) {
    g_armedAt = now;
    LoadLists();
    ReadTheme();
    ResolveSlots();
    const Slot& themeSlot = g_slots[kTheme];
    if (g_theme.empty() || themeSlot.list < 0) {
        if (!g_theme.empty()) RM_LOGW("music: the theme %s is in no list; the music stays", g_theme.c_str());
        g_pending = {true, g_theme, false};
        return;
    }
    const rm::music::StreamEntry& themeEntry = Own(themeSlot);
    const rm::music::Pools pools = CurrentPools();
    std::vector<std::string> pool;
    if (pools.theme) pool.push_back(g_theme);
    std::vector<std::string> known;  // every track of the lists, for a boss's
    for (const List& l : g_lists) {
        for (const rm::music::StreamEntry& e : l.entries) {
            known.push_back(Lower(e.path));
            if (pools.battle && rm::music::IsBattleTrack(e) && rm::music::FitsThemeSlot(themeEntry, e) && FileExists(g_game / (e.path + ".sngw")))
                pool.push_back(Lower(e.path));
        }
    }
    for (const std::string& key : pools.arena) {
        if (SourceOf(key)) pool.push_back(key);
    }
    if (pool.empty()) pool.push_back(g_theme);  // an album whose files are missing: the theme
    g_rotation.SetPool(pool);
    // A boss's arena: the campaign's track for it (Content Roadmap round 3, 2026-12-01) and/or an album's boss songs.
    std::vector<std::string> bossPool;
    if (!bossTrack.empty()) {
        if (pools.boss_campaign) {
            std::string boss = rm::music::FindTrack(known, bossTrack);
            const auto entry = boss.empty() ? std::nullopt : FindEntry(boss);
            if (!entry || !FileExists(g_game / (entry->entry().path + ".sngw"))) {
                RM_LOGW("music: the boss's track %s is in no list or has no file", bossTrack.c_str());
            } else if (!rm::music::FitsThemeSlot(themeEntry, entry->entry())) {
                RM_LOGI("music: the boss's track %s has %u channels, the theme %u: it cannot play in the theme's place", bossTrack.c_str(),
                        static_cast<unsigned>(entry->entry().channels), static_cast<unsigned>(themeEntry.channels));
            } else {
                bossPool.push_back(boss);
            }
        }
        for (const std::string& key : pools.boss) {
            if (SourceOf(key)) bossPool.push_back(key);
        }
    }
    std::string pick;
    if (!bossPool.empty()) {
        g_bossRotation.SetPool(bossPool);
        pick = g_bossRotation.Next();
        RM_LOGI("music: the next arena is a boss's (%s): it plays %s (%zu tracks for bosses; swapped once no track plays)", bossTrack.c_str(),
                pick.c_str(), bossPool.size());
    } else {
        pick = g_rotation.Next();
        RM_LOGI("music: the next arena plays %s (%zu tracks take turns; swapped once no track plays)",
                pick == g_theme ? "the Mercenaries theme" : pick.c_str(), pool.size());
    }
    g_pending = {true, pick, false};
    if (!g_inMatch) {
        // From the menus: nothing of the theme plays.
        g_pending = {};
        ApplyPick(pick);
    }
}

std::vector<fileredirect::Redirect> Redirects() {
    std::vector<fileredirect::Redirect> out;
    for (const Slot& s : g_slots) {
        if (s.on) out.push_back(fileredirect::Redirect{s.tail, s.target});
    }
    return out;
}

std::string RedirectKey() {
    std::string key;
    for (const Slot& s : g_slots) key += s.on ? Narrow(s.target) + ";" : std::string(";");
    return key;
}

std::optional<AlbumPlaying> ArenaAlbumTrack() {
    const Slot& s = g_slots[kTheme];
    if (!s.on || !rm::music::IsTrackKey(s.track)) return std::nullopt;
    const auto src = AlbumSource(s.track);
    if (!src) return std::nullopt;
    return AlbumPlaying{s.track, src->title, src->composer, src->albumTitle};
}

}  // namespace rmre5::music
