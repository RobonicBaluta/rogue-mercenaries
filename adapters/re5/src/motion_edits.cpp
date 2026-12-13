#include "motion_edits.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <optional>
#include <thread>

#include <nlohmann/json.hpp>

#include "file_redirect.h"
#include "log.h"
#include "mod_file_scan.h"
#include "rm/common.h"
#include "rm/costume_looks.h"
#include "rm/inflate.h"

namespace rmre5::motionedits {
namespace {

namespace me = rm::motionedit;
using me::Bytes;
using me::Edit;

std::mutex g_mutex;
bool g_started = false;
Loaded g_loaded;

constexpr std::size_t kMaxEditFile = 64u << 20;  // an edit file is its added bytes and a few per op: never past this

// The whole file, up to `limit` bytes; nullopt when it cannot be read or is larger.
std::optional<Bytes> ReadFile(const std::filesystem::path& path, std::size_t limit) {
    std::ifstream in(modfiles::OpenablePath(path), std::ios::binary | std::ios::ate);
    if (!in) return std::nullopt;
    const std::streamoff size = in.tellg();
    if (size < 0 || static_cast<std::uint64_t>(size) > limit) return std::nullopt;
    Bytes data(static_cast<std::size_t>(size));
    in.seekg(0);
    if (size > 0 && !in.read(reinterpret_cast<char*>(data.data()), size)) return std::nullopt;
    return data;
}

bool WriteFileAtomic(const std::filesystem::path& path, const Bytes& data, std::string* why) {
    const std::filesystem::path temp = modfiles::OpenablePath(path.parent_path() / (path.filename().wstring() + L".tmp"));
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        if (!out) {
            *why = "could not be written";
            return false;
        }
    }
    std::error_code ec;
    std::filesystem::rename(temp, modfiles::OpenablePath(path), ec);
    if (ec) {
        std::filesystem::remove(temp, ec);
        *why = "could not be put in place";
        return false;
    }
    return true;
}

std::string Lower(std::string text) { return modfiles::LowerAscii(std::move(text)); }

std::string Leaf(const std::string& path) {
    const std::size_t at = path.find_last_of("\\/");
    return at == std::string::npos ? path : path.substr(at + 1);
}

// A file's name for the log: its path below the folder it was found in.
std::string Label(const std::filesystem::path& root, const std::filesystem::path& file) {
    const std::filesystem::path rel = modfiles::PlainPath(file).lexically_relative(modfiles::PlainPath(root));
    return rm::PathText(rel.empty() ? file.filename() : rel);
}

// The folder's edit.json, or null.
nlohmann::json EditJson(const std::filesystem::path& folder);

// The edit a file below `root` belongs to: the folder at the top of `root` it is in (the file's own stem when it sits at the
// top), and that edit's edit.json (the file's own folder's, else the edit folder's: a download unpacked a folder deeper).
struct Owner {
    std::string name;
    nlohmann::json json;
};
Owner OwnerOf(const std::filesystem::path& root, const std::filesystem::path& file) {
    const std::filesystem::path rel = modfiles::PlainPath(file).lexically_relative(modfiles::PlainPath(root));
    Owner o;
    o.name = rel.has_parent_path() ? rm::PathText(*rel.begin()) : rm::PathText(file.stem());
    o.json = EditJson(file.parent_path());
    if (!o.json.is_object() && rel.has_parent_path()) o.json = EditJson(root / *rel.begin());
    if (o.json.is_object() && o.json.contains("name") && o.json["name"].is_string() && !o.json["name"].get<std::string>().empty()) {
        o.name = o.json["name"].get<std::string>();
    }
    // One line of plain text (it goes into the log and the moves' stamp file, a line a list).
    for (char& ch : o.name) {
        if (static_cast<unsigned char>(ch) < 0x20 || ch == 0x7F) ch = ' ';
    }
    if (o.name.size() > 80) o.name.resize(80);
    return o;
}

// The list edit.json names for `file` ("lists": {"<file name>": "<list path>"}), or "".
std::string ListNamedFor(const nlohmann::json& json, const std::filesystem::path& file) {
    if (!json.is_object() || !json.contains("lists") || !json["lists"].is_object()) return {};
    const std::string fileName = Lower(rm::PathText(file.filename()));
    for (const auto& [key, value] : json["lists"].items()) {
        if (Lower(key) == fileName && value.is_string()) return value.get<std::string>();
    }
    return {};
}

nlohmann::json EditJson(const std::filesystem::path& folder) {
    const std::optional<Bytes> text = ReadFile(folder / L"edit.json", 1u << 20);
    if (!text) return nullptr;
    nlohmann::json j = nlohmann::json::parse(text->begin(), text->end(), nullptr, false);
    if (j.is_discarded() || !j.is_object()) {
        RM_LOGW("motions: %s is not a JSON object: left out", rm::PathText(modfiles::PlainPath(folder / L"edit.json")).c_str());
        return nullptr;
    }
    return j;
}

// ---- the game's lists (the copies an edit is made against) ----
struct GameList {
    std::filesystem::path archive;
    rm::looks::ListSpan span;
};

Bytes ReadHead(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    Bytes head(8, 0);
    if (!in.read(reinterpret_cast<char*>(head.data()), 8) || std::memcmp(head.data(), "ARC\0", 4) != 0) return {};
    const std::size_t want = 8 + static_cast<std::size_t>(head[6] | (head[7] << 8)) * 80;
    head.resize(want);
    if (!in.read(reinterpret_cast<char*>(head.data() + 8), static_cast<std::streamsize>(want - 8))) return {};
    return head;
}

// Every motion list of the game's own player archives (uPl*.arc): the archives a player is shown in.
std::vector<GameList> ScanGameLists(const Paths& paths) {
    std::vector<GameList> out;
    const std::filesystem::path dir = paths.gameDir / L"nativePC_MT" / L"Image" / L"Archive";
    std::error_code ec;
    std::vector<std::filesystem::path> archives;
    for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        const std::string name = Lower(rm::PathText(it->path().filename()));
        if (name.size() > 7 && name.rfind("upl", 0) == 0 && name.compare(name.size() - 4, 4, ".arc") == 0) archives.push_back(it->path());
    }
    std::sort(archives.begin(), archives.end());
    for (const std::filesystem::path& a : archives) {
        for (const rm::looks::ListSpan& s : rm::looks::ListSpans(ReadHead(a))) out.push_back({a, s});
    }
    return out;
}

std::optional<Bytes> ReadGameList(const GameList& l) {
    std::ifstream in(l.archive, std::ios::binary);
    Bytes packed(l.span.packed);
    in.seekg(static_cast<std::streamoff>(l.span.at));
    if (!in || !in.read(reinterpret_cast<char*>(packed.data()), static_cast<std::streamsize>(packed.size()))) return std::nullopt;
    Bytes out;
    if (!rm::ZlibInflate(packed.data(), packed.size(), out, l.span.size + 1) || out.size() != l.span.size) return std::nullopt;
    return out;
}

// ---- making: an edited list into the bytes you changed ----
void MakeEdits(const Paths& paths, const std::filesystem::path& root) {
    std::vector<std::filesystem::path> files;
    modfiles::WalkFiles(root, 2, [&](const std::filesystem::path& file, int) {
        if (Lower(rm::PathText(file.extension())) == ".lmt") files.push_back(file);
    });
    if (files.empty()) return;
    std::optional<std::vector<GameList>> game;
    for (const std::filesystem::path& file : files) {
        const std::string label = Label(root, file);
        const std::optional<Bytes> edited = ReadFile(file, me::kMaxListSize);
        if (!edited) {
            RM_LOGW("motions: %s could not be read, or is larger than an archive holds (16 MB): left out", label.c_str());
            continue;
        }
        if (!me::IsMotionList(*edited)) {
            RM_LOGW("motions: %s is not a motion list (it does not start with LMT): left out", label.c_str());
            continue;
        }
        const std::filesystem::path out = file.parent_path() / (file.stem().wstring() + std::wstring(me::kExtension.begin(), me::kExtension.end()));
        const me::Digest digest = me::Sha256(*edited);
        // Which list it is: edit.json's word, else its name.
        const std::string wantPath = ListNamedFor(OwnerOf(root, file).json, file);
        if (const std::optional<Bytes> kept = ReadFile(out, kMaxEditFile)) {
            const std::optional<Edit> before = me::Read(*kept);
            if (before && before->result == digest && before->result_size == edited->size() &&
                (wantPath.empty() || Lower(wantPath) == Lower(before->list_path))) {
                RM_LOGI("motions: %s: %s kept (made before from this file)", label.c_str(), rm::PathText(out.filename()).c_str());
                continue;
            }
        }
        if (!game) {
            const DWORD started = GetTickCount();
            game = ScanGameLists(paths);
            RM_LOGI("motions: the game's player archives hold %zu motion lists (looked at in %lu ms)", game->size(),
                    static_cast<unsigned long>(GetTickCount() - started));
        }
        std::vector<const GameList*> candidates;
        std::string leaf;
        if (!wantPath.empty()) {
            for (const GameList& g : *game) {
                if (Lower(g.span.path) == Lower(wantPath)) candidates.push_back(&g);
            }
        } else {
            std::vector<std::string> leaves;
            for (const GameList& g : *game) {
                const std::string l = Leaf(g.span.path);
                if (std::find(leaves.begin(), leaves.end(), l) == leaves.end()) leaves.push_back(l);
            }
            leaf = me::LeafForFile(rm::PathText(file.filename()), leaves);
            for (const GameList& g : *game) {
                if (!leaf.empty() && Lower(Leaf(g.span.path)) == Lower(leaf)) candidates.push_back(&g);
            }
        }
        if (candidates.empty()) {
            if (!wantPath.empty()) {
                RM_LOGW("motions: %s: its edit.json names %s, which no player archive of the game's (uPl*.arc) holds: left out", label.c_str(), wantPath.c_str());
            } else {
                RM_LOGW("motions: %s: its name names no motion list of the game's player archives (name it as the list, pl00action.lmt, or name the "
                        "list in edit.json's \"lists\"): left out",
                        label.c_str());
            }
            continue;
        }
        // Each distinct copy of that list (the same bytes in many archives: one), the one that leaves the fewest bytes your own.
        struct Copy {
            Bytes data;
            me::Digest digest{};
            std::string path, archive;
            int archives = 0;
        };
        std::vector<Copy> copies;
        for (const GameList* c : candidates) {
            std::optional<Bytes> data = ReadGameList(*c);
            if (!data) continue;
            const me::Digest d = me::Sha256(*data);
            const auto same = std::find_if(copies.begin(), copies.end(), [&](const Copy& k) { return k.digest == d && Lower(k.path) == Lower(c->span.path); });
            if (same != copies.end()) {
                ++same->archives;
                continue;
            }
            copies.push_back(Copy{std::move(*data), d, c->span.path, rm::PathText(c->archive.stem()), 1});
        }
        if (copies.empty()) {
            RM_LOGW("motions: %s: the game's copies of %s could not be read: left out", label.c_str(), candidates.front()->span.path.c_str());
            continue;
        }
        const Copy* best = nullptr;
        std::optional<Edit> bestEdit;
        bool unchanged = false;
        for (const Copy& c : copies) {
            if (c.digest == digest && c.data.size() == edited->size()) {
                unchanged = true;
                best = &c;
                break;
            }
            Edit e = me::Make(c.path, c.data, *edited);
            if (!bestEdit || me::AddedBytes(e) < me::AddedBytes(*bestEdit) ||
                (me::AddedBytes(e) == me::AddedBytes(*bestEdit) && e.ops.size() < bestEdit->ops.size())) {
                bestEdit = std::move(e);
                best = &c;
            }
        }
        if (unchanged) {
            RM_LOGI("motions: %s is the game's own %s unchanged (in %s and %d more): nothing to make", label.c_str(), best->path.c_str(), best->archive.c_str(),
                    best->archives - 1);
            continue;
        }
        // Made from another list than the game's copy (a costume mod's own, another character's named as this one): its bytes
        // would be a whole list, and it would go on whoever wears the game's copy.
        if (me::MostlyNew(*bestEdit)) {
            RM_LOGW("motions: %s: %zu of its %zu bytes match no copy of the game's %s (the closest, in %s): it was not made from the game's own list "
                    "(a costume mod's list, or another list named as this one); only the game's own lists can be edited here: left out",
                    label.c_str(), me::AddedBytes(*bestEdit), edited->size(),
                    best->path.c_str(), best->archive.c_str());
            continue;
        }
        // Checked as the game will use it before it is written.
        std::string why;
        const std::optional<Bytes> again = me::Apply(*bestEdit, best->data, &why);
        if (!again || *again != *edited) {
            RM_LOGW("motions: %s: the edit made does not give the file back (%s): left out", label.c_str(), again ? "other bytes" : why.c_str());
            continue;
        }
        const Bytes fileBytes = me::Write(*bestEdit);
        if (!WriteFileAtomic(out, fileBytes, &why)) {
            RM_LOGW("motions: %s: %s %s: left out", label.c_str(), rm::PathText(out.filename()).c_str(), why.c_str());
            continue;
        }
        RM_LOGI("motions: %s made into %s (%zu bytes) from the game's %s (%zu bytes, SHA-256 %s, in %s and %d more%s): %zu of its %zu bytes are yours; %s",
                label.c_str(), rm::PathText(out.filename()).c_str(), fileBytes.size(), best->path.c_str(), best->data.size(),
                me::Hex(best->digest, 8).c_str(), best->archive.c_str(), best->archives - 1,
                copies.size() > 1 ? (", the closest of " + std::to_string(copies.size()) + " copies").c_str() : "", me::AddedBytes(*bestEdit),
                edited->size(), me::DescribeSlots(me::SlotChanges(best->data, *edited)).c_str());
    }
}

// ---- reading: every edit file below a folder ----
std::vector<Edit> ReadEdits(const std::filesystem::path& root, const std::string& from, std::size_t* fullLists) {
    std::vector<Edit> out;
    std::error_code ec;
    if (!std::filesystem::is_directory(modfiles::OpenablePath(root), ec)) return out;
    std::vector<std::filesystem::path> files;
    modfiles::WalkFiles(root, 2, [&](const std::filesystem::path& file, int) {
        const std::string ext = Lower(rm::PathText(file.extension()));
        if (ext == std::string(me::kExtension)) files.push_back(file);
        else if (ext == ".lmt" && fullLists != nullptr) ++*fullLists;
    });
    for (const std::filesystem::path& file : files) {
        const std::string label = Label(root, file);
        const std::optional<Bytes> bytes = ReadFile(file, kMaxEditFile);
        std::string why = "it could not be read";
        std::optional<Edit> edit = bytes ? me::Read(*bytes, &why) : std::nullopt;
        if (!edit) {
            RM_LOGW("motions: %s (%s) left out: %s", label.c_str(), from.c_str(), why.c_str());
            continue;
        }
        // Made from a list still beside it (yours, before you share it): only while it still makes that list. The list put back
        // as the game's, or one that could not be made again, leaves the edit made before it out (the line above says why).
        const std::filesystem::path list = file.parent_path() / (file.stem().wstring() + L".lmt");
        if (std::filesystem::is_regular_file(modfiles::OpenablePath(list), ec)) {
            const std::optional<Bytes> now = ReadFile(list, me::kMaxListSize);
            if (!now || now->size() != edit->result_size || me::Sha256(*now) != edit->result) {
                RM_LOGW("motions: %s (%s) left out: %s beside it is another list now", label.c_str(), from.c_str(), rm::PathText(list.filename()).c_str());
                continue;
            }
        }
        // An edit carries what you changed, not a list: one mostly of its own bytes was made from another list than the game's.
        if (me::MostlyNew(*edit)) {
            RM_LOGW("motions: %s (%s) left out: %zu of the %u bytes of the list it makes are its own, a list of its own rather than an edit of the game's",
                    label.c_str(), from.c_str(), me::AddedBytes(*edit), edit->result_size);
            continue;
        }
        edit->name = OwnerOf(root, file).name;
        edit->from = from + ", " + label;
        out.push_back(std::move(*edit));
    }
    return out;
}

void Publish(std::vector<Edit> edits) {
    auto shared = std::make_shared<const std::vector<Edit>>(std::move(edits));
    std::lock_guard lock(g_mutex);
    g_loaded.key = me::Key(*shared);
    g_loaded.edits = std::move(shared);
}

void Run(const Paths& paths) {
    const fileredirect::PassThrough gameOwn;  // the game's own archives and the files as they are, never a skin's
    const DWORD started = GetTickCount();
    const std::filesystem::path own = paths.modDir / L"mods" / L"Motions";
    const std::filesystem::path shipped = paths.configDir / L"motions";
    std::error_code ec;
    if (std::filesystem::is_directory(own, ec)) MakeEdits(paths, own);
    std::size_t shippedLists = 0;
    std::vector<Edit> all = ReadEdits(own, "yours", nullptr);
    const std::size_t yours = all.size();
    std::vector<Edit> mods = ReadEdits(shipped, "the mod's", &shippedLists);
    if (shippedLists > 0) RM_LOGW("motions: configs\\motions holds %zu whole motion list(s): only .rmedit files are read there", shippedLists);
    all.insert(all.end(), std::make_move_iterator(mods.begin()), std::make_move_iterator(mods.end()));
    std::vector<std::string> log;
    std::vector<Edit> chosen = me::Choose(all, &log);
    for (const std::string& line : log) RM_LOGW("motions: %s", line.c_str());
    std::size_t chosenYours = 0;
    for (const Edit& e : chosen) {
        if (e.from.rfind("yours", 0) == 0) ++chosenYours;
        RM_LOGI("motions: on: \"%s\" (%s): %s, made from a %u-byte copy (SHA-256 %s), %zu bytes of its own; it goes on each player whose costume "
                "holds that copy",
                e.name.c_str(), e.from.c_str(), e.list_path.c_str(), e.base_size, me::Hex(e.base, 8).c_str(), me::AddedBytes(e));
    }
    const std::string summary =
        chosen.empty() ? "no edits on" : std::to_string(chosen.size()) + " edit(s) on, " + std::to_string(chosenYours) + " of them yours";
    RM_LOGI("motions: %s (%zu read from mods\\Motions, %zu from configs\\motions), %lu ms", summary.c_str(), yours, mods.size(),
            static_cast<unsigned long>(GetTickCount() - started));
    Publish(std::move(chosen));
}

}  // namespace

void Start(const Paths& paths) {
    {
        std::lock_guard lock(g_mutex);
        if (g_started) return;
        g_started = true;
    }
    std::thread([paths] {
        try {
            Run(paths);
        } catch (const std::exception& e) {
            RM_LOGW("motions: reading the edits faulted (%s); none are on", e.what());
            Publish({});
        }
    }).detach();
}

Loaded Ready() {
    std::lock_guard lock(g_mutex);
    return g_loaded;
}

}  // namespace rmre5::motionedits
