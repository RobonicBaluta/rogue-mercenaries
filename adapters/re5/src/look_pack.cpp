#include "look_pack.h"

#include <windows.h>

#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <sstream>
#include <thread>

#include "file_redirect.h"
#include "log.h"
#include "rm/common.h"
#include "rm/costume_looks.h"

namespace rmre5::lookpack {
namespace {

struct Job {
    Paths paths;
    std::string skin;
    std::filesystem::path source;  // the skin's archive
    std::filesystem::path game;    // the game's own archive of its costume slot
};

struct Entry {
    std::string key;  // what it was asked from
    enum class State { Queued, Ready, Failed } state = State::Queued;
    Look look;
};

std::mutex g_mutex;
std::map<std::string, Entry> g_entries;

// Read past every redirect: the game's own archive of a slot a mod skin is worn in is redirected to that mod's.
rm::looks::Bytes ReadAll(const std::filesystem::path& path) {
    fileredirect::PassThrough own;
    std::ifstream in(path, std::ios::binary);
    return in ? rm::looks::Bytes(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()) : rm::looks::Bytes();
}

// The head of an archive: its whole table.
rm::looks::Bytes ReadHead(const std::filesystem::path& path) {
    fileredirect::PassThrough own;
    std::ifstream in(path, std::ios::binary);
    rm::looks::Bytes head(8, 0);
    if (!in.read(reinterpret_cast<char*>(head.data()), 8)) return {};
    const std::size_t want = 8 + static_cast<std::size_t>(head[6] | (head[7] << 8)) * 80;
    if (std::memcmp(head.data(), "ARC\0", 4) != 0) return {};
    head.resize(want);
    if (!in.read(reinterpret_cast<char*>(head.data() + 8), static_cast<std::streamsize>(want - 8))) return {};
    return head;
}

std::string ReadText(const std::filesystem::path& path) {
    fileredirect::PassThrough own;
    std::ifstream in(path, std::ios::binary);
    return in ? std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()) : std::string();
}

std::string FileStamp(const std::filesystem::path& path) {
    fileredirect::PassThrough own;
    std::error_code e1, e2;
    const auto size = std::filesystem::file_size(path, e1);
    const auto time = std::filesystem::last_write_time(path, e2);
    if (e1 || e2) return {};
    return rm::PathText(path) + " " + std::to_string(size) + " " + std::to_string(time.time_since_epoch().count());
}

void Finish(const std::string& skin, const std::string& key, bool ok, Look look) {
    std::lock_guard lock(g_mutex);
    const auto it = g_entries.find(skin);
    if (it == g_entries.end() || it->second.key != key) return;  // asked again from other files meanwhile
    it->second.state = ok ? Entry::State::Ready : Entry::State::Failed;
    it->second.look = std::move(look);
}

void Build(const Job& job, const std::string& key) {
    const auto dir = job.paths.dataDir / L"generated" / L"looks";
    const auto out = dir / std::filesystem::path(job.skin + ".arc");
    const auto stampPath = dir / std::filesystem::path(job.skin + ".stamp");
    const std::string sourceStamp = FileStamp(job.source), gameStamp = FileStamp(job.game);
    if (sourceStamp.empty() || gameStamp.empty()) {
        RM_LOGW("looks: %s: %s is not there; they show in their costume slot's look", job.skin.c_str(),
                rm::PathText(sourceStamp.empty() ? job.source : job.game).c_str());
        Finish(job.skin, key, false, {});
        return;
    }
    const std::string stamp = "v" + std::to_string(rm::looks::kBuilderVersion) + " " + sourceStamp + " | " + gameStamp;
    // The stamp file: the stamp, then the model's and the face's paths (from, to), a line each.
    std::error_code ec;
    if (std::filesystem::is_regular_file(out, ec)) {
        std::istringstream kept(ReadText(stampPath));
        std::string line;
        Look look;
        look.archive = out;
        if (std::getline(kept, line) && line == stamp && std::getline(kept, look.modelFrom) && std::getline(kept, look.modelTo) &&
            std::getline(kept, look.faceFrom) && std::getline(kept, look.faceTo) && !look.modelTo.empty()) {
            RM_LOGI("looks: %s: %s kept (built before from the same files)", job.skin.c_str(), rm::PathText(out).c_str());
            Finish(job.skin, key, true, std::move(look));
            return;
        }
    }
    const DWORD started = GetTickCount();
    const rm::looks::Bytes head = ReadHead(job.game);
    const std::string bodyModel = rm::looks::BodyModelPath(head);
    const std::string faceList = rm::looks::FaceListPath(head);
    if (bodyModel.empty()) {
        RM_LOGW("looks: %s: the game's %s names no body model; they show in their costume slot's look", job.skin.c_str(),
                rm::PathText(job.game).c_str());
        Finish(job.skin, key, false, {});
        return;
    }
    const rm::looks::Bytes source = ReadAll(job.source);
    if (source.empty()) {
        RM_LOGW("looks: %s: %s could not be read; they show in their costume slot's look", job.skin.c_str(), rm::PathText(job.source).c_str());
        Finish(job.skin, key, false, {});
        return;
    }
    std::vector<std::string> log;
    const auto built = rm::looks::BuildLookArchive(source, bodyModel, faceList, job.skin, &log);
    if (!built) {
        RM_LOGW("looks: %s: not built from %s (%s); they show in their costume slot's look", job.skin.c_str(), rm::PathText(job.source).c_str(),
                log.empty() ? "?" : log.back().c_str());
        Finish(job.skin, key, false, {});
        return;
    }
    std::filesystem::create_directories(dir, ec);
    const auto temp = dir / std::filesystem::path(job.skin + ".tmp");
    {
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        file.write(reinterpret_cast<const char*>(built->archive.data()), static_cast<std::streamsize>(built->archive.size()));
        if (!file) {
            RM_LOGW("looks: %s: %s could not be written; they show in their costume slot's look", job.skin.c_str(), rm::PathText(temp).c_str());
            Finish(job.skin, key, false, {});
            return;
        }
    }
    std::filesystem::rename(temp, out, ec);
    if (ec) {
        RM_LOGW("looks: %s: %s could not be put in place (%s)", job.skin.c_str(), rm::PathText(out).c_str(), ec.message().c_str());
        Finish(job.skin, key, false, {});
        return;
    }
    {
        std::ofstream file(stampPath, std::ios::binary | std::ios::trunc);
        file << stamp << "\n" << built->model_from << "\n" << built->model_to << "\n" << built->face_from << "\n" << built->face_to << "\n";
    }
    for (const std::string& line : log) RM_LOGI("looks: %s: %s", job.skin.c_str(), line.c_str());
    RM_LOGI("looks: %s: %s built from %s in %lu ms (%zu bytes)", job.skin.c_str(), rm::PathText(out).c_str(), rm::PathText(job.source).c_str(),
            static_cast<unsigned long>(GetTickCount() - started), built->archive.size());
    Finish(job.skin, key, true, Look{out, built->model_from, built->model_to, built->face_from, built->face_to});
}

}  // namespace

void Request(const Paths& paths, const std::string& skinId, const std::filesystem::path& skinArchive, const std::filesystem::path& classArchive) {
    if (skinId.empty() || skinArchive.empty() || classArchive.empty()) return;
    const std::string key = rm::PathText(skinArchive) + "|" + rm::PathText(classArchive);
    std::lock_guard lock(g_mutex);
    Entry& entry = g_entries[skinId];
    if (entry.key == key) return;
    entry = Entry{key, Entry::State::Queued, {}};
    // A thread of its own each (a match asks for one look, two at most).
    std::thread([job = Job{paths, skinId, skinArchive, classArchive}, key] {
        try {
            Build(job, key);
        } catch (const std::exception& e) {
            RM_LOGW("looks: %s: building faulted (%s); they show in their costume slot's look", job.skin.c_str(), e.what());
            Finish(job.skin, key, false, {});
        }
    }).detach();
}

std::optional<Look> Ready(const std::string& skinId) {
    std::lock_guard lock(g_mutex);
    const auto it = g_entries.find(skinId);
    if (it == g_entries.end() || it->second.state != Entry::State::Ready) return std::nullopt;
    return it->second.look;
}

}  // namespace rmre5::lookpack
