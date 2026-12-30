#include "rm/costume_looks.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <map>

#include "arc_entries.h"
#include "rm/chris_hook.h"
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

std::vector<LookFrom> LookSources(const std::vector<LookWearer>& players) {
    const std::vector<bool> own = OwnLooks(players);
    std::vector<LookFrom> out(players.size(), LookFrom::Slot);
    for (std::size_t i = 0; i < players.size(); ++i) {
        if (!own[i]) continue;
        if (players[i].here) {
            out[i] = LookFrom::Skin;
            continue;
        }
        for (std::size_t j = 0; j < i; ++j) {
            if (players[j].skin.empty() || players[j].costume != players[i].costume) continue;
            if (players[j].mod && players[j].here) out[i] = LookFrom::GameSlot;  // the slot's first wearer, in a mod here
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

namespace {
// "<letter><8 hex>" under pawn\pl\rm\: the skin id's FNV-1a.
std::string SkinFolder(char letter, std::string_view skin_id) {
    std::uint32_t h = 2166136261u;  // FNV-1a
    for (const char ch : skin_id) {
        h ^= static_cast<std::uint8_t>(ch);
        h *= 16777619u;
    }
    char code[16];
    std::snprintf(code, sizeof(code), "%c%08x", letter, static_cast<unsigned>(h));
    return kFolderRoot + std::string(code);
}
}  // namespace

std::string LookFolder(std::string_view skin_id) { return SkinFolder('l', skin_id); }

std::vector<ListSpan> ListSpans(const Bytes& archive_head) {
    std::vector<ListSpan> out;
    for (const arc::Entry& e : arc::Table(archive_head)) {
        if (e.type == kTypeMotionList) out.push_back({e.path, e.at, e.packed, e.size});
    }
    return out;
}

Bytes ListsArchive(const std::vector<ListSpan>& spans, const std::vector<Bytes>& packed) {
    if (spans.size() != packed.size() || spans.size() > 0xFFFF) return {};
    Bytes out{'A', 'R', 'C', 0, 7, 0, static_cast<std::uint8_t>(spans.size() & 0xFF), static_cast<std::uint8_t>(spans.size() >> 8)};
    const auto put = [&out](std::uint32_t v) {
        for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>((v >> (8 * i)) & 0xFF));
    };
    std::size_t at = 8 + spans.size() * arc::kEntrySize;
    for (std::size_t i = 0; i < spans.size(); ++i) {
        const ListSpan& s = spans[i];
        if (s.path.size() >= arc::kPathSize || packed[i].size() != s.packed || s.size > arc::kSizeMask) return {};
        Bytes name(arc::kPathSize, 0);
        std::memcpy(name.data(), s.path.data(), s.path.size());
        out.insert(out.end(), name.begin(), name.end());
        put(kTypeMotionList);
        put(static_cast<std::uint32_t>(s.packed));
        put(static_cast<std::uint32_t>(s.size));
        put(static_cast<std::uint32_t>(at));
        at += s.packed;
    }
    for (const Bytes& p : packed) out.insert(out.end(), p.begin(), p.end());
    return out;
}

std::string MovesArchiveName(std::string_view skin_id) { return "rmMoves_" + std::string(skin_id); }

std::string MovesFolder(std::string_view skin_id) { return SkinFolder('m', skin_id); }

namespace {
// A motion list's data (inflated) and its digest (FNV-1a 64 over it): what two archives' lists are compared by.
struct ListData {
    std::string path, lower;
    std::uint64_t digest = 0;
    std::size_t size = 0;
    Bytes data;
};
// Every motion list of the archive, read; nullopt when it is no archive or a list does not read (a name for `log` in `bad`).
std::optional<std::vector<ListData>> ReadLists(const Bytes& archive, std::string* bad) {
    if (archive.size() < 8 || std::memcmp(archive.data(), "ARC\0", 4) != 0) {
        if (bad) *bad = "no archive";
        return std::nullopt;
    }
    std::vector<ListData> out;
    for (const arc::Entry& e : arc::Table(archive)) {
        if (e.type != kTypeMotionList) continue;
        std::optional<Bytes> data = arc::Data(archive, e);
        if (!data) {
            if (bad) *bad = e.path;
            return std::nullopt;
        }
        std::uint64_t h = 1469598103934665603ull;
        for (const std::uint8_t b : *data) {
            h ^= b;
            h *= 1099511628211ull;
        }
        out.push_back({e.path, arc::Lower(e.path), h, data->size(), std::move(*data)});
    }
    return out;
}
}  // namespace

std::optional<MovesArchive> BuildMovesArchive(const Bytes& own, const std::vector<Bytes>& others, std::string_view skin_id,
                                              std::vector<std::string>* log, const std::vector<motionedit::Edit>* edits) {
    const auto say = [log](std::string line) {
        if (log != nullptr) log->push_back(std::move(line));
    };
    std::string bad;
    std::optional<std::vector<ListData>> mine = ReadLists(own, &bad);
    if (!mine) {
        say("the skin's archive: " + bad + " does not read");
        return std::nullopt;
    }
    // Each other archive's lists by lower-case path: their digests and sizes.
    std::map<std::string, std::vector<std::pair<std::uint64_t, std::size_t>>> theirs;
    for (std::size_t i = 0; i < others.size(); ++i) {
        std::optional<std::vector<ListData>> lists = ReadLists(others[i], &bad);
        if (!lists) {
            say("another player's archive (" + std::to_string(i + 1) + "): " + bad + " does not read");
            return std::nullopt;
        }
        for (const ListData& l : *lists) theirs[l.lower].emplace_back(l.digest, l.size);
    }
    MovesArchive out;
    const std::string folder = MovesFolder(skin_id);
    std::vector<fx::ArcEntry> entries;
    std::map<std::string, int> leaves;  // lower-case leaf -> times taken
    std::string copied;
    for (std::size_t n = 0; n < mine->size(); ++n) {
        ListData& l = (*mine)[n];
        // Its copy's name from the skin's archive alone (a leaf numbered by its place among all of the archive's lists of that
        // leaf; the n-th list when too long), whichever lists differ: one name always holds one list of the skin.
        const std::string leaf(arc::Leaf(l.path));
        const int taken = leaves[arc::Lower(leaf)]++;
        std::string to = folder + "\\" + (taken == 0 ? leaf : leaf + "_" + std::to_string(taken));
        if (to.size() >= arc::kPathSize) to = folder + "\\l" + std::to_string(n);
        // Your edit of this list, when one was made from this very copy: the list it makes is this player's.
        std::string editedBy;
        if (edits != nullptr) {
            const motionedit::Edit* fit = nullptr;
            bool named = false;
            for (const motionedit::Edit& e : *edits) {
                if (arc::Lower(e.list_path) != l.lower) continue;
                named = true;
                if (motionedit::Fits(e, l.data)) {
                    fit = &e;
                    break;
                }
            }
            if (fit != nullptr) {
                std::string why;
                std::optional<Bytes> made = motionedit::Apply(*fit, l.data, &why);
                if (made) {
                    l.data = std::move(*made);
                    editedBy = fit->name;
                } else {
                    say("the edit \"" + fit->name + "\" could not be put on " + l.path + ": " + why);
                }
            } else if (named) {
                say(l.path + " here is another copy (" + std::to_string(l.size) + " bytes, SHA-256 " + motionedit::Hex(motionedit::Sha256(l.data), 8) +
                    ") than any edit of it was made from: it stays as it is");
            }
        }
        int hook = -1;
        if (chris_hook::Outfit(skin_id) && l.lower == chris_hook::kAction) {
            hook = chris_hook::Polish(l.data);
            if (hook >= 0) {
                to += chris_hook::Suffix(hook);
                say("heavy Hook in slot " + std::to_string(hook) + ", original travel and events");
            } else {
                say("heavy Hook skipped on a custom action list");
            }
        }
        if (!editedBy.empty()) out.edited[to] = editedBy;
        if (editedBy.empty() && hook < 0) {
            const auto it = theirs.find(l.lower);
            if (it == theirs.end()) continue;  // no other player's archive holds it: the game's one copy is this one
            const bool differs = std::any_of(it->second.begin(), it->second.end(),
                                             [&l](const std::pair<std::uint64_t, std::size_t>& d) { return d.first != l.digest || d.second != l.size; });
            if (!differs) continue;
        }
        copied += (copied.empty() ? "" : ", ") + l.path + " -> " + to + (editedBy.empty() ? "" : " (your edit \"" + editedBy + "\")");
        out.lists.emplace_back(l.path, to);
        entries.push_back(fx::ArcEntry{to, kTypeMotionList, std::move(l.data)});
    }
    if (entries.empty()) {
        say("no motion list of the skin's differs from the other players' at the same path");
        return out;
    }
    out.archive = fx::WriteArchive(entries);
    if (out.archive.empty()) {
        say("the archive could not be written (an entry too large)");
        return std::nullopt;
    }
    say(std::to_string(entries.size()) + " motion list(s) of its own: " + copied);
    return out;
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
