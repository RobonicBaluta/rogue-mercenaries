#include "beside_pack.h"

#include <windows.h>

#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <thread>

#include "log.h"
#include "rm/common.h"
#include "rm/gun_models.h"

namespace rmre5::besidepack {
namespace {

struct Job {
    Paths paths;
    std::string named;
    std::filesystem::path source;
    std::string baseModel;
};

struct Entry {
    std::string key;  // what it was asked from (the source and the base model path)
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

// What the archive is built from: the builder's version, the base model path and the mod archive's path, size and time.
std::string Stamp(const Job& job) {
    std::error_code e1, e2;
    const auto size = std::filesystem::file_size(job.source, e1);
    const auto time = std::filesystem::last_write_time(job.source, e2);
    if (e1 || e2) return {};
    return "v" + std::to_string(rm::gunmodel::kBuilderVersion) + " " + job.baseModel + " " + rm::PathText(job.source) + " " + std::to_string(size) +
           " " + std::to_string(time.time_since_epoch().count());
}

void Finish(const std::string& named, const std::string& key, bool ok, const std::filesystem::path& archive, const std::string& modelPath) {
    std::lock_guard lock(g_mutex);
    const auto it = g_entries.find(named);
    if (it == g_entries.end() || it->second.key != key) return;  // asked again from another file meanwhile
    it->second.state = ok ? Entry::State::Ready : Entry::State::Failed;
    it->second.archive = archive;
    it->second.modelPath = modelPath;
}

void Build(const Job& job, const std::string& key) {
    const auto dir = job.paths.dataDir / L"generated" / L"beside";
    const auto out = dir / std::filesystem::path(job.named + ".arc");
    const auto stampPath = dir / std::filesystem::path(job.named + ".stamp");
    const std::string modelPath = rm::gunmodel::BesideModelPath(job.named, job.baseModel);
    const std::string stamp = Stamp(job);
    if (stamp.empty()) {
        RM_LOGW("beside: %s: its mod's archive %s is not there; it looks like its base gun", job.named.c_str(), rm::PathText(job.source).c_str());
        Finish(job.named, key, false, {}, {});
        return;
    }
    std::error_code ec;
    if (std::filesystem::is_regular_file(out, ec) && ReadText(stampPath) == stamp) {
        RM_LOGI("beside: %s: %s kept (built before from the same file)", job.named.c_str(), rm::PathText(out).c_str());
        Finish(job.named, key, true, out, modelPath);
        return;
    }
    rm::gunmodel::Bytes source;
    {
        std::ifstream in(job.source, std::ios::binary);
        if (in) source.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    if (source.empty()) {
        RM_LOGW("beside: %s: %s could not be read; it looks like its base gun", job.named.c_str(), rm::PathText(job.source).c_str());
        Finish(job.named, key, false, {}, {});
        return;
    }
    const DWORD started = GetTickCount();
    std::vector<std::string> log;
    const auto built = rm::gunmodel::BuildBesideArchive(source, job.baseModel, job.named, &log);
    if (!built) {
        RM_LOGW("beside: %s: not built (%s); it looks like its base gun", job.named.c_str(), log.empty() ? "?" : log.back().c_str());
        Finish(job.named, key, false, {}, {});
        return;
    }
    std::filesystem::create_directories(dir, ec);
    const auto temp = dir / std::filesystem::path(job.named + ".tmp");
    {
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        file.write(reinterpret_cast<const char*>(built->archive.data()), static_cast<std::streamsize>(built->archive.size()));
        if (!file) {
            RM_LOGW("beside: %s: %s could not be written; it looks like its base gun", job.named.c_str(), rm::PathText(temp).c_str());
            Finish(job.named, key, false, {}, {});
            return;
        }
    }
    std::filesystem::rename(temp, out, ec);
    if (ec) {
        RM_LOGW("beside: %s: %s could not be put in place (%s)", job.named.c_str(), rm::PathText(out).c_str(), ec.message().c_str());
        Finish(job.named, key, false, {}, {});
        return;
    }
    {
        std::ofstream file(stampPath, std::ios::binary | std::ios::trunc);
        file << stamp;
    }
    for (const std::string& line : log) RM_LOGI("beside: %s: %s", job.named.c_str(), line.c_str());
    RM_LOGI("beside: %s: %s built in %lu ms (%zu bytes)", job.named.c_str(), rm::PathText(out).c_str(),
            static_cast<unsigned long>(GetTickCount() - started), built->archive.size());
    Finish(job.named, key, true, out, built->model_path);
}

}  // namespace

void Request(const Paths& paths, const std::string& namedId, const std::filesystem::path& modArchive, const std::string& baseModelPath) {
    if (namedId.empty() || modArchive.empty() || baseModelPath.empty()) return;
    const std::string key = rm::PathText(modArchive) + "|" + baseModelPath;
    std::lock_guard lock(g_mutex);
    Entry& entry = g_entries[namedId];
    if (entry.key == key) return;
    entry = Entry{key, Entry::State::Queued, {}, {}};
    // A thread of its own each (a run asks for one or two uniques at a time).
    std::thread([job = Job{paths, namedId, modArchive, baseModelPath}, key] {
        try {
            Build(job, key);
        } catch (const std::exception& e) {
            RM_LOGW("beside: %s: building faulted (%s); it looks like its base gun", job.named.c_str(), e.what());
            Finish(job.named, key, false, {}, {});
        }
    }).detach();
}

std::filesystem::path Ready(const std::string& namedId) {
    std::lock_guard lock(g_mutex);
    const auto it = g_entries.find(namedId);
    return it != g_entries.end() && it->second.state == Entry::State::Ready ? it->second.archive : std::filesystem::path();
}

std::string ModelPath(const std::string& namedId) {
    std::lock_guard lock(g_mutex);
    const auto it = g_entries.find(namedId);
    return it != g_entries.end() && it->second.state == Entry::State::Ready ? it->second.modelPath : std::string();
}

}  // namespace rmre5::besidepack
