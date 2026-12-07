#include "rm/costume_looks.h"

#include <array>
#include <cstdio>
#include <cstring>
#include <map>

#include "arc_entries.h"
#include "rm/effects.h"

namespace rm::looks {
namespace {

constexpr const char* kFolderRoot = "pawn\\pl\\rm\\";

bool StartsWith(std::string_view text, std::string_view prefix) { return text.size() >= prefix.size() && text.compare(0, prefix.size(), prefix) == 0; }

// The first entry of `type` whose lower-case path `pick` takes; "" none.
template <typename Pick>
std::string FirstPath(const Bytes& head, std::uint32_t type, Pick pick) {
    for (const arc::Entry& e : arc::Table(head)) {
        if (e.type == type && pick(arc::Lower(e.path))) return e.path;
    }
    return {};
}

}  // namespace

std::vector<bool> OwnLooks(const std::vector<LookWearer>& players) {
    std::vector<bool> out(players.size(), false);
    for (std::size_t i = 0; i < players.size(); ++i) {
        if (players[i].skin.empty() || players[i].costume < 0) continue;
        for (std::size_t j = 0; j < i; ++j) {
            if (players[j].skin.empty() || players[j].costume != players[i].costume) continue;
            out[i] = players[j].skin != players[i].skin;  // the slot's first wearer decides
            break;
        }
    }
    return out;
}

std::string CostumeArchive(std::int64_t costume) {
    // Slots 0..17 as the game's costume table and the mod skins' archives name them (characters.json).
    static constexpr std::array<const char*, 18> kArchives = {
        "uPl00ChrisNormal",  "uPl00ChrisCos1",  "uPl00ChrisCos2",   "uPl01ShebaNormal", "uPl01ShebaCos2",     "uPl01ShebaCos1",
        "uPl02JillCos1",     "uPl02JillCos2",   "uPl03WeskerCos1",  "uPl03WeskerCos2",  "uPl00ChrisCos4",     "uPl01ShebaCos4",
        "uPl04JoshCos2",     "uPl05ExcellaNormal", "uPl00ChrisCos3", "uPl01ShebaCos3",  "uPl06BarryNormal",   "uPl07RebeccaNormal",
    };
    if (costume < 0 || costume >= static_cast<std::int64_t>(kArchives.size())) return {};
    return kArchives[static_cast<std::size_t>(costume)];
}

std::string BodyModelPath(const Bytes& archive_head) {
    const auto underModel = [](const std::string& p) { return p.find("\\model\\") != std::string::npos; };
    std::string path = FirstPath(archive_head, kTypeModel, [&](const std::string& p) { return StartsWith(p, "pawn\\pl\\") && underModel(p); });
    if (path.empty()) path = FirstPath(archive_head, kTypeModel, [&](const std::string& p) { return StartsWith(p, "pawn\\") && underModel(p); });
    return path;
}

std::string FaceListPath(const Bytes& archive_head) {
    return FirstPath(archive_head, kTypeMotionList, [](const std::string& p) { return p.find("\\face\\") != std::string::npos; });
}

std::string LookArchiveName(std::string_view skin_id) { return "rmLook_" + std::string(skin_id); }

std::string LookFolder(std::string_view skin_id) {
    std::uint32_t h = 2166136261u;  // FNV-1a
    for (const char ch : skin_id) {
        h ^= static_cast<std::uint8_t>(ch);
        h *= 16777619u;
    }
    char code[16];
    std::snprintf(code, sizeof(code), "l%08x", static_cast<unsigned>(h));
    return kFolderRoot + std::string(code);
}

std::optional<LookArchive> BuildLookArchive(const Bytes& source, std::string_view body_model_path, std::string_view face_list_path,
                                            std::string_view skin_id, std::vector<std::string>* log) {
    const auto say = [log](std::string line) {
        if (log != nullptr) log->push_back(std::move(line));
    };
    const std::vector<arc::Entry> table = arc::Table(source);
    if (table.empty()) {
        say("the skin's file is no archive this reads");
        return std::nullopt;
    }
    if (body_model_path.empty()) {
        say("no body model path to look for");
        return std::nullopt;
    }
    const arc::Entry* modelEntry = arc::Find(table, body_model_path, kTypeModel);
    if (modelEntry == nullptr) {
        say("no model at " + std::string(body_model_path) + " in the skin's archive");
        return std::nullopt;
    }
    std::optional<Bytes> model = arc::Data(source, *modelEntry);
    if (!model || !arc::IsModel(*model)) {
        say("the model at " + modelEntry->path + " could not be read");
        return std::nullopt;
    }
    LookArchive out;
    const std::string folder = LookFolder(skin_id);
    out.model_from = std::string(body_model_path);
    out.model_to = folder + "\\" + std::string(arc::Leaf(body_model_path));
    std::vector<fx::ArcEntry> entries;
    // Each texture of the archive the model names, by its lower-case path: its new path (one copy however often it is named).
    std::map<std::string, std::string> renamed;
    std::map<std::string, std::string> taken;  // lower-case new path -> the lower-case source it holds
    const std::uint32_t count = arc::U32(model->data() + arc::kModelTextureCount);
    const std::uint32_t tableAt = arc::U32(model->data() + arc::kModelTextureTable);
    for (std::uint32_t i = 0; i < count; ++i) {
        char* field = reinterpret_cast<char*>(model->data() + tableAt + i * arc::kPathSize);
        const std::string path(field, strnlen(field, arc::kPathSize));
        const arc::Entry* tex = arc::Find(table, path, kTypeTexture);
        if (tex == nullptr) {
            ++out.textures_kept;  // another archive's (a shared one): as it is
            continue;
        }
        const std::string key = arc::Lower(path);
        auto it = renamed.find(key);
        if (it == renamed.end()) {
            // Its last part; another texture of that name from another folder takes a number, and one too long for its
            // field a short name of its own.
            std::string to = folder + "\\" + std::string(arc::Leaf(path));
            for (int n = 1; n < 1000; ++n) {
                const auto holder = taken.find(arc::Lower(to));
                if (to.size() < arc::kPathSize && (holder == taken.end() || holder->second == key)) break;
                const std::string number = std::to_string(n);
                const std::string leaf(arc::Leaf(path));
                to = folder + "\\" + (leaf.size() + number.size() + 1 + folder.size() + 1 < arc::kPathSize ? leaf + "_" + number : "t" + number);
            }
            std::optional<Bytes> data = arc::Data(source, *tex);
            if (!data) {
                say("the texture " + tex->path + " could not be read");
                return std::nullopt;
            }
            taken[arc::Lower(to)] = key;
            it = renamed.emplace(key, to).first;
            entries.push_back(fx::ArcEntry{to, kTypeTexture, std::move(*data)});
        }
        std::memset(field, 0, arc::kPathSize);
        std::memcpy(field, it->second.data(), it->second.size());
        ++out.textures_renamed;
    }
    if (!face_list_path.empty()) {
        if (const arc::Entry* face = arc::Find(table, face_list_path, kTypeMotionList)) {
            std::optional<Bytes> data = arc::Data(source, *face);
            if (!data) {
                say("the face's motion list " + face->path + " could not be read");
                return std::nullopt;
            }
            out.face_from = std::string(face_list_path);
            out.face_to = folder + "\\" + std::string(arc::Leaf(face_list_path));
            entries.push_back(fx::ArcEntry{out.face_to, kTypeMotionList, std::move(*data)});
        } else {
            say("no face motion list at " + std::string(face_list_path) + " in the skin's archive: the slot's own face moves it");
        }
    }
    entries.push_back(fx::ArcEntry{out.model_to, kTypeModel, std::move(*model)});
    out.archive = fx::WriteArchive(entries);
    if (out.archive.empty()) {
        say("the archive could not be written (an entry too large)");
        return std::nullopt;
    }
    say(modelEntry->path + " -> " + out.model_to + ", " + std::to_string(renamed.size()) + " textures with it (" +
        std::to_string(out.textures_renamed) + " fields)" +
        (out.textures_kept > 0 ? ", " + std::to_string(out.textures_kept) + " kept as named" : std::string()) +
        (out.face_to.empty() ? std::string() : ", the face " + out.face_from + " -> " + out.face_to));
    return out;
}

}  // namespace rm::looks
