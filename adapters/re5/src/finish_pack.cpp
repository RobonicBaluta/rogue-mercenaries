#include "finish_pack.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <thread>

#include "log.h"
#include "rm/common.h"

namespace rmre5::finishpack {
namespace {

struct Job {
    Paths paths;
    std::string id;
    std::filesystem::path source;
    std::string baseModel;
    rm::gunfinish::Paint paint;
};

struct Entry {
    std::string key;  // what it was asked from (the source, the base model path, the paint)
    enum class State { Queued, Ready, Failed } state = State::Queued;
    std::filesystem::path archive;
    std::string modelPath;
};

std::mutex g_mutex;
std::map<std::string, Entry> g_entries;

std::string ReadText(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return in ? std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()) : std::string();
}

// What the archive is built from: the builders' versions, the paint, the base model path and the game archive's path, size
// and time.
std::string Stamp(const Job& job) {
    std::error_code e1, e2;
    const auto size = std::filesystem::file_size(job.source, e1);
    const auto time = std::filesystem::last_write_time(job.source, e2);
    if (e1 || e2) return {};
    return "v" + std::to_string(rm::gunfinish::kFinishVersion) + "." + std::to_string(rm::gunmodel::kBuilderVersion) + " " + PaintKey(job.paint) +
           " " + job.baseModel + " " + rm::PathText(job.source) + " " + std::to_string(size) + " " + std::to_string(time.time_since_epoch().count());
}

void Finish(const std::string& id, const std::string& key, bool ok, const std::filesystem::path& archive, const std::string& modelPath) {
    std::lock_guard lock(g_mutex);
    const auto it = g_entries.find(id);
    if (it == g_entries.end() || it->second.key != key) return;  // asked again with another look meanwhile
    it->second.state = ok ? Entry::State::Ready : Entry::State::Failed;
    it->second.archive = archive;
    it->second.modelPath = modelPath;
}

void Build(const Job& job, const std::string& key) {
    const auto dir = job.paths.dataDir / L"generated" / L"finish";
    const auto out = dir / std::filesystem::path(job.id + ".arc");
    const auto stampPath = dir / std::filesystem::path(job.id + ".stamp");
    const std::string modelPath = rm::gunmodel::BesideModelPath(job.id, job.baseModel);
    const std::string stamp = Stamp(job);
    if (stamp.empty()) {
        RM_LOGW("finish: %s: the game's archive %s is not there; the gun keeps its own look", job.id.c_str(), rm::PathText(job.source).c_str());
        Finish(job.id, key, false, {}, {});
        return;
    }
    std::error_code ec;
    if (std::filesystem::is_regular_file(out, ec) && ReadText(stampPath) == stamp) {
        RM_LOGI("finish: %s: %s kept (built before from the same file and look)", job.id.c_str(), rm::PathText(out).c_str());
        Finish(job.id, key, true, out, modelPath);
        return;
    }
    rm::gunmodel::Bytes source;
    {
        std::ifstream in(job.source, std::ios::binary);
        if (in) source.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    if (source.empty()) {
        RM_LOGW("finish: %s: %s could not be read; the gun keeps its own look", job.id.c_str(), rm::PathText(job.source).c_str());
        Finish(job.id, key, false, {}, {});
        return;
    }
    const DWORD started = GetTickCount();
    std::vector<std::string> log;
    const auto built = rm::gunfinish::BuildFinishArchive(source, job.baseModel, job.id, job.paint, &log);
    if (!built) {
        RM_LOGW("finish: %s: not built (%s); the gun keeps its own look", job.id.c_str(), log.empty() ? "?" : log.back().c_str());
        Finish(job.id, key, false, {}, {});
        return;
    }
    std::filesystem::create_directories(dir, ec);
    const auto temp = dir / std::filesystem::path(job.id + ".tmp");
    {
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        file.write(reinterpret_cast<const char*>(built->archive.data()), static_cast<std::streamsize>(built->archive.size()));
        if (!file) {
            RM_LOGW("finish: %s: %s could not be written; the gun keeps its own look", job.id.c_str(), rm::PathText(temp).c_str());
            Finish(job.id, key, false, {}, {});
            return;
        }
    }
    std::filesystem::rename(temp, out, ec);
    if (ec) {
        RM_LOGW("finish: %s: %s could not be put in place (%s)", job.id.c_str(), rm::PathText(out).c_str(), ec.message().c_str());
        Finish(job.id, key, false, {}, {});
        return;
    }
    {
        std::ofstream file(stampPath, std::ios::binary | std::ios::trunc);
        file << stamp;
    }
    for (const std::string& line : log) RM_LOGI("finish: %s: %s", job.id.c_str(), line.c_str());
    RM_LOGI("finish: %s: %s built in %lu ms (%zu bytes)", job.id.c_str(), rm::PathText(out).c_str(), static_cast<unsigned long>(GetTickCount() - started),
            built->archive.size());
    Finish(job.id, key, true, out, built->model_path);
}

}  // namespace

std::string PaintKey(const rm::gunfinish::Paint& paint) {
    char head[80];
    std::snprintf(head, sizeof head, "p%d s%.3f h%.3f r%08X", static_cast<int>(paint.pattern), paint.scale, paint.shine, paint.seed);
    // A crate drop's wear (rm/crates.h): none for a season finish, so its stamp stays as it was (its archive kept).
    if (paint.wear > 0.0f) std::snprintf(head + std::strlen(head), sizeof head - std::strlen(head), " w%.3f", paint.wear);
    std::string key = head;
    if (paint.ink) key += " print1/" + std::to_string(paint.ink->stamp);
    for (const rm::gunfinish::Stop& s : paint.ramp) {
        char stop[32];
        std::snprintf(stop, sizeof stop, ",%.3f:%06X", s.at, s.rgb);
        key += stop;
    }
    return key;
}

void Request(const Paths& paths, const std::string& id, const std::filesystem::path& gameArchive, const std::string& baseModelPath,
             const rm::gunfinish::Paint& paint) {
    if (id.empty() || gameArchive.empty() || baseModelPath.empty()) return;
    const std::string key = rm::PathText(gameArchive) + "|" + baseModelPath + "|" + PaintKey(paint);
    std::lock_guard lock(g_mutex);
    Entry& entry = g_entries[id];
    if (entry.key == key) return;
    entry = Entry{key, Entry::State::Queued, {}, {}};
    // A thread of its own each (two players wear a few finishes at most).
    std::thread([job = Job{paths, id, gameArchive, baseModelPath, paint}, key] {
        try {
            Build(job, key);
        } catch (const std::exception& e) {
            RM_LOGW("finish: %s: building faulted (%s); the gun keeps its own look", job.id.c_str(), e.what());
            Finish(job.id, key, false, {}, {});
        }
    }).detach();
}

std::filesystem::path Ready(const std::string& id) {
    std::lock_guard lock(g_mutex);
    const auto it = g_entries.find(id);
    return it != g_entries.end() && it->second.state == Entry::State::Ready ? it->second.archive : std::filesystem::path();
}

std::string ModelPath(const std::string& id) {
    std::lock_guard lock(g_mutex);
    const auto it = g_entries.find(id);
    return it != g_entries.end() && it->second.state == Entry::State::Ready ? it->second.modelPath : std::string();
}

}  // namespace rmre5::finishpack
