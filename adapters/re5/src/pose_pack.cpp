#include "pose_pack.h"

#include <windows.h>

#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <thread>

#include "log.h"
#include "rm/common.h"

namespace rmre5::posepack {
namespace {

// Raised when what the archive holds changes.
constexpr int kPoseVersion = 2;  // 2: one archive a list (the Taunts workshop, 2026-12-29)

struct Entry {
    std::string key;  // what it was asked from (the source, the list)
    enum class State { Queued, Ready, Failed } state = State::Queued;
    std::filesystem::path archive;
};

std::mutex g_mutex;
std::map<std::string, Entry> g_entries;

std::string ReadText(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return in ? std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()) : std::string();
}

void Finish(const std::string& id, const std::string& key, bool ok, const std::filesystem::path& archive) {
    std::lock_guard lock(g_mutex);
    const auto it = g_entries.find(id);
    if (it == g_entries.end() || it->second.key != key) return;
    it->second.state = ok ? Entry::State::Ready : Entry::State::Failed;
    it->second.archive = archive;
}

void Build(const Paths& paths, const rm::crates::Pose& pose, const std::filesystem::path& source, const std::string& key) {
    const auto dir = paths.dataDir / L"generated" / L"pose";
    const std::string name = rm::crates::PoseArchiveName(pose);
    const auto out = dir / std::filesystem::path(name + ".arc");
    const auto stampPath = dir / std::filesystem::path(name + ".stamp");
    std::error_code e1, e2;
    const auto size = std::filesystem::file_size(source, e1);
    const auto time = std::filesystem::last_write_time(source, e2);
    if (e1 || e2) {
        RM_LOGW("pose: %s: the game's archive %s is not there; the character's own taunt plays", name.c_str(), rm::PathText(source).c_str());
        Finish(name, key, false, {});
        return;
    }
    const std::string stamp = "v" + std::to_string(kPoseVersion) + " " + pose.list + " " + rm::PathText(source) + " " + std::to_string(size) + " " +
                              std::to_string(time.time_since_epoch().count());
    std::error_code ec;
    if (std::filesystem::is_regular_file(out, ec) && ReadText(stampPath) == stamp) {
        RM_LOGI("pose: %s: %s kept (built before from the same file)", name.c_str(), rm::PathText(out).c_str());
        Finish(name, key, true, out);
        return;
    }
    rm::fx::Bytes bytes;
    {
        std::ifstream in(source, std::ios::binary);
        if (in) bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    const DWORD started = GetTickCount();
    const auto built = bytes.empty() ? std::nullopt : rm::crates::BuildPoseArchive(bytes, pose);
    if (!built) {
        RM_LOGW("pose: %s: %s holds no motion list %s here; the character's own taunt plays", name.c_str(), rm::PathText(source).c_str(),
                pose.list.c_str());
        Finish(name, key, false, {});
        return;
    }
    std::filesystem::create_directories(dir, ec);
    const auto temp = dir / std::filesystem::path(name + ".tmp");
    {
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        file.write(reinterpret_cast<const char*>(built->data()), static_cast<std::streamsize>(built->size()));
        if (!file) {
            RM_LOGW("pose: %s: %s could not be written; the character's own taunt plays", name.c_str(), rm::PathText(temp).c_str());
            Finish(name, key, false, {});
            return;
        }
    }
    std::filesystem::rename(temp, out, ec);
    if (ec) {
        RM_LOGW("pose: %s: %s could not be put in place (%s)", name.c_str(), rm::PathText(out).c_str(), ec.message().c_str());
        Finish(name, key, false, {});
        return;
    }
    {
        std::ofstream file(stampPath, std::ios::binary | std::ios::trunc);
        file << stamp;
    }
    RM_LOGI("pose: %s: %s built in %lu ms (%zu bytes, %s as %s)", name.c_str(), rm::PathText(out).c_str(),
            static_cast<unsigned long>(GetTickCount() - started), built->size(), pose.list.c_str(), rm::crates::PoseListPath(pose).c_str());
    Finish(name, key, true, out);
}

}  // namespace

void Request(const Paths& paths, const rm::crates::Pose& pose) {
    if (pose.id.empty() || pose.archive.empty() || pose.list.empty()) return;
    const auto source = paths.gameDir / L"nativePC_MT" / L"Image" / L"Archive" / std::filesystem::path(pose.archive + ".arc");
    const std::string key = rm::PathText(source) + "|" + pose.list;
    const std::string name = rm::crates::PoseArchiveName(pose);  // taunts of one list share it
    std::lock_guard lock(g_mutex);
    Entry& entry = g_entries[name];
    if (entry.key == key) return;
    entry = Entry{key, Entry::State::Queued, {}};
    std::thread([paths, pose, source, key] {
        try {
            Build(paths, pose, source, key);
        } catch (const std::exception& e) {
            RM_LOGW("pose: %s: building faulted (%s); the character's own taunt plays", rm::crates::PoseArchiveName(pose).c_str(), e.what());
            Finish(rm::crates::PoseArchiveName(pose), key, false, {});
        }
    }).detach();
}

std::filesystem::path Ready(const rm::crates::Pose& pose) {
    std::lock_guard lock(g_mutex);
    const auto it = g_entries.find(rm::crates::PoseArchiveName(pose));
    return it != g_entries.end() && it->second.state == Entry::State::Ready ? it->second.archive : std::filesystem::path();
}

}  // namespace rmre5::posepack
