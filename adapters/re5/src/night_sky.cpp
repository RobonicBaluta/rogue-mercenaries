// The night's sky. See night_sky.h and night_sky_math.h.

#include "night_sky.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "log.h"
#include "memory.h"
#include "night_sky_math.h"
#include "rm/common.h"
#include "rm/inflate.h"
#include "textures.h"

namespace rmre5::nightsky {
namespace {

constexpr std::uint32_t kTextureType = 0x241F5DEB;  // rTexture in the archives
constexpr std::size_t kMaxTexture = 32u << 20;

std::mutex g_mutex;
std::filesystem::path g_configDir, g_archiveDir;
bool g_read = false;
Config g_config;
std::string g_want;      // the arena's look now
ULONGLONG g_wantSince = 0;
bool g_told = false;     // what the look found on this stage is logged
bool g_changed = false;  // looked at the next frame, not after the wait
ULONGLONG g_lastLook = 0;

// One of the game's sky pictures this look has (or had) in hand.
struct Taken {
    std::uintptr_t resource = 0;
    std::string path;                      // lower case
    IDirect3DTexture9* texture = nullptr;  // held
    bool dxt1 = true;
    std::vector<Level> original;  // its levels as the game had them
    Target target;
    std::string look;
    bool written = false;
    bool failed = false;
};
std::vector<Taken> g_taken;

// The one picture being made: one at a time, on a thread of its own (a 2048 x 1024 sky takes 8 MB while it is made, and
// the game's memory is small). The thread is let go (never waited for: a game closed while one runs must not hang on it);
// what it made waits in its state until the next frame takes it.
struct JobState {
    std::atomic<bool> done{false};
    Made made;
};
struct Job {
    std::uintptr_t resource = 0;
    IDirect3DTexture9* texture = nullptr;
    std::string path, look;
    std::shared_ptr<JobState> state;
    ULONGLONG since = 0;
};
std::optional<Job> g_job;

// The look's night picture, read from its archive on the job's thread when first needed; let go once no look wants it.
std::mutex g_nightMutex;
std::shared_ptr<const Picture> g_night;
std::string g_nightKey;  // archive|texture of g_night, or of the one that could not be read
bool g_nightFailed = false;
bool g_nightHeld = false;  // a job has run since it was last let go

void ReadConfig() {
    g_read = true;
    const auto file = g_configDir / L"look_skies.json";
    std::ifstream in(file);
    if (!in) {
        RM_LOGW("night sky: no %s; every look keeps the map's own sky", rm::PathText(file).c_str());
        return;
    }
    try {
        g_config = Parse(nlohmann::json::parse(in));
        for (const auto& e : g_config.errors) RM_LOGW("night sky: look_skies.json: %s", e.c_str());
        for (const auto& [id, sky] : g_config.looks) {
            RM_LOGI("night sky: %s: %zu sky pictures from %s's %s", id.c_str(), sky.targets.size(), sky.archive.c_str(), sky.texture.c_str());
        }
    } catch (const std::exception& e) {
        RM_LOGW("night sky: look_skies.json: %s", e.what());
    }
}

// One texture of an MT Framework archive, by its name (case aside): "ARC\0", u16 version, u16 count, 80-byte entries
// (64-byte name, u32 type, u32 packed size, u32 size in its low 24 bits, u32 offset), each a zlib stream.
bool ReadEntry(const std::filesystem::path& file, const std::string& name, std::vector<std::uint8_t>& out) {
    std::ifstream in(file, std::ios::binary);
    char header[8] = {};
    if (!in.read(header, sizeof(header)) || std::memcmp(header, "ARC\0", 4) != 0) return false;
    std::uint16_t count = 0;
    std::memcpy(&count, header + 6, 2);
    const std::string want = Lower(name);
    for (std::uint16_t i = 0; i < count; ++i) {
        char record[80] = {};
        if (!in.read(record, sizeof(record))) return false;
        std::uint32_t type = 0, packed = 0, size = 0, offset = 0;
        std::memcpy(&type, record + 64, 4);
        std::memcpy(&packed, record + 68, 4);
        std::memcpy(&size, record + 72, 4);
        std::memcpy(&offset, record + 76, 4);
        if (type != kTextureType || Lower(std::string(record, strnlen(record, 64))) != want) continue;
        if (packed == 0 || packed > kMaxTexture) return false;
        std::vector<std::uint8_t> data(packed);
        in.seekg(offset);
        if (!in.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(packed))) return false;
        return rm::ZlibInflate(data.data(), data.size(), out, kMaxTexture) && out.size() == (size & 0x00FFFFFFu);
    }
    return false;
}

// On the job's thread.
std::shared_ptr<const Picture> NightPicture(const Sky& sky) {
    std::lock_guard lock(g_nightMutex);
    const std::string key = sky.archive + "|" + sky.texture;
    if (g_nightKey == key && (g_night || g_nightFailed)) return g_night;
    g_nightKey = key;
    g_night.reset();
    g_nightFailed = true;
    const auto file = g_archiveDir / (std::wstring(sky.archive.begin(), sky.archive.end()) + L".arc");
    std::vector<std::uint8_t> tex;
    if (!ReadEntry(file, sky.texture, tex)) {
        RM_LOGW("night sky: %s has no %s that can be read: each map keeps its own sky", rm::PathText(file).c_str(), sky.texture.c_str());
        return nullptr;
    }
    auto picture = std::make_shared<Picture>(DecodeTex(tex));
    if (!picture->Ok()) {
        RM_LOGW("night sky: %s in %s is no DXT1 or DXT5 picture: each map keeps its own sky", sky.texture.c_str(), rm::PathText(file).c_str());
        return nullptr;
    }
    RM_LOGI("night sky: the night picture %s read from %s (%dx%d)", sky.texture.c_str(), rm::PathText(file).c_str(), picture->width, picture->height);
    g_nightFailed = false;
    g_night = std::move(picture);
    return g_night;
}

void DropNightPicture() {
    std::lock_guard lock(g_nightMutex);
    g_night.reset();
    g_nightKey.clear();
    g_nightFailed = false;
}

// A whole level's blocks, read or written (the smallest levels too: a block covers what is under 4 texels).
bool LevelBlocks(IDirect3DTexture9* t, UINT level, bool dxt1, Level* read, const std::vector<std::uint8_t>* write) {
    D3DSURFACE_DESC d{};
    if (!textures::LevelDesc(t, level, d)) return false;
    const std::size_t row = static_cast<std::size_t>(std::max<UINT>(1, (d.Width + 3) / 4)) * BlockBytes(dxt1);
    const std::size_t rows = std::max<UINT>(1, (d.Height + 3) / 4);
    if (write && write->size() != row * rows) return false;
    if (read) {  // before the lock: nothing between it and its unlock may throw
        read->width = static_cast<int>(d.Width);
        read->height = static_cast<int>(d.Height);
        read->blocks.resize(row * rows);
    }
    D3DLOCKED_RECT locked{};
    if (!textures::Lock(t, level, nullptr, write ? 0 : D3DLOCK_READONLY, locked)) return false;
    bool ok = true;
    for (std::size_t i = 0; i < rows && ok; ++i) {
        const std::uintptr_t at = reinterpret_cast<std::uintptr_t>(locked.pBits) + i * static_cast<std::size_t>(locked.Pitch);
        ok = write ? SafeWrite(at, write->data() + i * row, row) : SafeCopy(read->blocks.data() + i * row, at, row);
    }
    textures::Unlock(t, level);
    return ok;
}

// Its levels read and the texture held; false (logged once a path) when it is no picture this can draw.
bool Take(Taken& m) {
    IDirect3DTexture9* t = textures::D3DTextureOf(m.resource);
    D3DSURFACE_DESC desc{};
    static std::vector<std::string> told;
    const auto tell = [&](const char* why) {
        if (std::find(told.begin(), told.end(), m.path) != told.end()) return;
        told.push_back(m.path);
        RM_LOGW("night sky: %s %s; left as it is", m.path.c_str(), why);
    };
    if (!t || !textures::LevelDesc(t, 0, desc)) return false;
    if (desc.Format != D3DFMT_DXT1 && desc.Format != D3DFMT_DXT5) {
        tell("is no DXT1 or DXT5 picture");
        return false;
    }
    if (desc.Pool == D3DPOOL_DEFAULT) {
        tell("can not be written (its pool)");
        return false;
    }
    m.dxt1 = desc.Format == D3DFMT_DXT1;
    const DWORD count = textures::LevelCount(t);
    for (DWORD level = 0; level < count; ++level) {
        Level l;
        if (!LevelBlocks(t, level, m.dxt1, &l, nullptr)) {
            tell("could not be read");
            m.original.clear();
            return false;
        }
        m.original.push_back(std::move(l));
    }
    if (m.original.empty()) return false;
    t->AddRef();
    m.texture = t;
    return true;
}

bool WriteLevels(Taken& m, const std::vector<std::vector<std::uint8_t>>& levels) {
    bool ok = levels.size() == m.original.size();
    for (std::size_t level = 0; ok && level < levels.size(); ++level) ok = LevelBlocks(m.texture, static_cast<UINT>(level), m.dxt1, nullptr, &levels[level]);
    return ok;
}

void GiveBack(Taken& m) {
    if (m.written) {
        bool ok = true;  // each level from the copy kept, as it is (no copy of it made: the game's memory may be short now)
        for (std::size_t level = 0; level < m.original.size(); ++level) {
            ok = LevelBlocks(m.texture, static_cast<UINT>(level), m.dxt1, nullptr, &m.original[level].blocks) && ok;
        }
        RM_LOGI("night sky: %s is the game's own again%s", m.path.c_str(), ok ? "" : " (it could not be written back)");
    }
    if (m.texture) m.texture->Release();
    m.texture = nullptr;
}

// The job's picture, written into its texture if that is still the one it was made for.
void FinishJob() {
    Job job = std::move(*g_job);
    g_job.reset();
    Made made = std::move(job.state->made);
    const auto it = std::find_if(g_taken.begin(), g_taken.end(), [&](const Taken& m) {
        return m.resource == job.resource && m.texture == job.texture && m.path == job.path && m.look == job.look;
    });
    if (it == g_taken.end()) return;  // gone, or the look with it
    if (made.levels.empty()) {
        it->failed = true;
        RM_LOGW("night sky: %s could not be made night: %s", it->path.c_str(), made.how.c_str());
        return;
    }
    const bool ok = WriteLevels(*it, made.levels);
    it->written = true;  // given back whole even when only some levels went in
    if (!ok) it->failed = true;
    RM_LOGI("night sky: %s is %s (%s, %dx%d, %zu levels, %llu ms)%s", it->path.c_str(), it->look.c_str(), made.how.c_str(), it->original.front().width,
            it->original.front().height, it->original.size(), static_cast<unsigned long long>(GetTickCount64() - job.since),
            ok ? "" : ": not every level could be written");
}

void StartJob(const Sky& sky) {
    for (Taken& m : g_taken) {
        if (m.written || m.failed || m.look != g_want) continue;
        Job job;
        job.resource = m.resource;
        job.texture = m.texture;
        job.path = m.path;
        job.look = m.look;
        job.since = GetTickCount64();
        job.state = std::make_shared<JobState>();
        try {
            std::thread([state = job.state, own = m.original, dxt1 = m.dxt1, sky, target = m.target]() {
                Made made;
                try {
                    if (const auto night = NightPicture(sky)) made = MakeNight(own, dxt1, *night, sky, target);
                    else made.how = "the night picture could not be read";
                } catch (const std::exception& e) {
                    made.levels.clear();
                    made.how = e.what();
                } catch (...) {
                    made.levels.clear();
                    made.how = "an unknown error";
                }
                state->made = std::move(made);
                state->done.store(true, std::memory_order_release);
            }).detach();
        } catch (const std::exception& e) {
            m.failed = true;
            RM_LOGW("night sky: %s: no thread to make it on (%s)", m.path.c_str(), e.what());
            return;
        }
        g_nightHeld = true;
        g_job = std::move(job);
        return;
    }
}

}  // namespace

void SetDirectories(const std::filesystem::path& configDir, const std::filesystem::path& gameDir) {
    std::lock_guard lock(g_mutex);
    g_configDir = configDir;
    g_archiveDir = gameDir / L"nativePC_MT" / L"Image" / L"Archive";
}

void Want(const std::string& look) {
    std::lock_guard lock(g_mutex);
    if (look == g_want) return;
    g_want = look;
    g_wantSince = GetTickCount64();
    g_told = false;
    g_changed = true;
}

namespace {

void DrawLocked() {
    if (g_job && g_job->state->done.load(std::memory_order_acquire)) {
        FinishJob();
        g_changed = true;  // the next one at once
    }
    // The night picture's 8 MB back once no picture waits for it (the next stage's read it again).
    if (!g_job && g_nightHeld &&
        std::none_of(g_taken.begin(), g_taken.end(), [](const Taken& m) { return !m.written && !m.failed && m.look == g_want; })) {
        g_nightHeld = false;
        DropNightPicture();
    }
    if (g_want.empty() && g_taken.empty()) return;
    // Looked at twice a second (a stage's pictures load as it does; released with it), at once when the look changed.
    const ULONGLONG now = GetTickCount64();
    if (!g_changed && now - g_lastLook < 500) return;
    g_lastLook = now;
    g_changed = false;
    if (!g_read) ReadConfig();
    const Sky* sky = g_want.empty() ? nullptr : g_config.Of(g_want);
    if (sky == nullptr && g_taken.empty()) return;  // a look of no sky of its own (fog)

    const auto loaded = textures::Find([&](const std::string& lower) {
        if (sky != nullptr && sky->Find(lower) != nullptr) return true;
        return std::any_of(g_taken.begin(), g_taken.end(), [&](const Taken& m) { return m.path == lower; });
    });
    // Gone (released with its stage, or loaded again: the game's own picture again) or no longer this look's: let go, the
    // look's given back.
    for (auto it = g_taken.begin(); it != g_taken.end();) {
        const bool here = std::any_of(loaded.begin(), loaded.end(), [&](const textures::Loaded& l) { return l.resource == it->resource; }) &&
                          textures::D3DTextureOf(it->resource) == it->texture;
        if (!here) {
            if (it->texture) it->texture->Release();
            it = g_taken.erase(it);
        } else if (it->look != g_want) {
            GiveBack(*it);
            it = g_taken.erase(it);
        } else {
            ++it;
        }
    }
    if (sky == nullptr) return;
    for (const textures::Loaded& l : loaded) {
        if (std::any_of(g_taken.begin(), g_taken.end(), [&](const Taken& m) { return m.resource == l.resource; })) continue;
        const Target* target = sky->Find(Lower(l.path));
        if (target == nullptr) continue;
        Taken m;
        m.resource = l.resource;
        m.path = Lower(l.path);
        m.target = *target;
        m.look = g_want;
        if (Take(m)) g_taken.push_back(std::move(m));
    }
    if (!g_job) StartJob(*sky);
    // What the look found on this stage, once (the log says whether the sky changed).
    if (!g_told && now - g_wantSince > 8000 && !g_job) {
        g_told = true;
        std::string found;
        int made = 0;
        for (const Taken& m : g_taken) {
            found += (found.empty() ? "" : ", ") + m.path.substr(m.path.find_last_of('\\') + 1) + (m.written && !m.failed ? "" : " (not made)");
            made += m.written && !m.failed;
        }
        RM_LOGI("night sky: %s on this stage: %d of its %zu sky pictures night%s%s", g_want.c_str(), made, g_taken.size(),
                found.empty() ? "; none of look_skies.json's pictures is loaded here" : ": ", found.c_str());
    }
}

}  // namespace

void OnDraw(IDirect3DDevice9* device) {
    if (!device) return;
    std::lock_guard lock(g_mutex);
    try {
        DrawLocked();
    } catch (const std::exception& e) {  // out of memory, most likely: the sky waits, the mod goes on
        static int told = 0;
        if (told++ < 3) RM_LOGW("night sky: %s", e.what());
    }
}

}  // namespace rmre5::nightsky
