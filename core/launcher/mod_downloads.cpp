#include "rm/mod_downloads.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>

#include <nlohmann/json.hpp>

namespace rm::moddl {

namespace {

using nlohmann::json;

std::string Lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

bool EndsWithNoCase(std::string_view s, std::string_view tail) {
    return s.size() >= tail.size() && Lower(s.substr(s.size() - tail.size())) == Lower(tail);
}

std::string BaseName(std::string_view rel) {
    const std::size_t cut = rel.find_last_of("/\\");
    return std::string(cut == std::string_view::npos ? rel : rel.substr(cut + 1));
}

std::string Str(const json& j, const char* key) {
    if (!j.is_object()) return {};
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}

std::uint64_t U64(const json& j, const char* key) {
    if (!j.is_object()) return 0;
    const auto it = j.find(key);
    if (it == j.end() || !it->is_number()) return 0;
    if (it->is_number_unsigned()) return it->get<std::uint64_t>();
    if (it->is_number_integer()) return it->get<std::int64_t>() > 0 ? static_cast<std::uint64_t>(it->get<std::int64_t>()) : 0;
    const double d = it->get<double>();
    return d > 0 ? static_cast<std::uint64_t>(d) : 0;
}

int Int(const json& j, const char* key) { return static_cast<int>(U64(j, key)); }

json Parse(const std::string& text) { return json::parse(text, nullptr, false, true); }

std::string Key(Kind k, std::string_view folder) { return std::string(KindName(k)) + ":" + Lower(folder); }

void AddSizes(Need& n, const json& f) {
    std::vector<std::uint64_t> sizes;
    if (const std::uint64_t s = U64(f, "size")) sizes.push_back(s);
    if (f.contains("sizes") && f["sizes"].is_array())
        for (const auto& s : f["sizes"])
            if (s.is_number() && s.get<double>() > 0) sizes.push_back(s.get<std::uint64_t>());
    for (const std::uint64_t s : sizes)
        if (std::find(n.sizes.begin(), n.sizes.end(), s) == n.sizes.end()) n.sizes.push_back(s);
}

const char* kSkins = "RogueMercenaries/mods/Skins/";
const char* kEnemies = "RogueMercenaries/mods/Enemies/";

}  // namespace

const char* KindName(Kind k) {
    switch (k) {
        case Kind::Skin: return "skin";
        case Kind::Enemy: return "enemy";
        case Kind::Bingo: return "bingo";
        case Kind::Movement: return "movement";
    }
    return "skin";
}

std::uint64_t Download::Bytes() const {
    if (size) return size;
    if (kb) return kb * 1024;
    std::uint64_t b = 0;
    std::vector<std::string> counted;
    for (const auto& l : looks)
        for (const auto& n : l.needs) {
            const std::string name = Lower(n.name);
            if (n.sizes.empty() || std::find(counted.begin(), counted.end(), name) != counted.end()) continue;
            counted.push_back(name);
            b += n.sizes.front();
        }
    return b;
}

int List::Find(std::string_view id) const {
    const std::string want = Lower(id);
    for (std::size_t i = 0; i < items.size(); ++i)
        if (Lower(items[i].Id()) == want || Lower(items[i].folder) == want) return static_cast<int>(i);
    return -1;
}

List Read(const std::string& characters, const std::string& economy, const std::string& downloads) {
    List out;
    const json c = Parse(characters), e = Parse(economy), d = Parse(downloads);
    if (!c.is_object() || !c.contains("characters") || !c["characters"].is_array()) {
        out.error = "characters.json could not be read";
        return out;
    }
    if (!d.is_object() || !d.contains("downloads") || !d["downloads"].is_array()) {
        out.error = "downloads.json could not be read";
        return out;
    }
    if (const int g = Int(d, "nexus_game_id")) out.nexusGameId = g;
    const std::string nexusGame = Str(d, "nexus_game").empty() ? std::string("residentevil5goldedition") : Str(d, "nexus_game");
    out.nexusGame = nexusGame;
    std::map<std::string, std::size_t> at;
    auto add = [&](Kind k, const std::string& folder, const json& mod, const std::string& rel) -> Download& {
        const std::string key = Key(k, folder);
        if (const auto it = at.find(key); it != at.end()) return out.items[it->second];
        Download dl;
        dl.kind = k;
        dl.folder = folder;
        dl.rel = rel;
        dl.title = Str(mod, "name");
        dl.author = Str(mod, "author");
        dl.page = Str(mod, "url");
        dl.get = dl.page;
        dl.host = dl.page.find("nexusmods.com") != std::string::npos ? "Nexus Mods" : "its maker's post";
        at[key] = out.items.size();
        out.items.push_back(std::move(dl));
        return out.items.back();
    };

    // The costumes, by character (characters.json's skins with a mod): one download per drop folder.
    for (const auto& ch : c["characters"]) {
        if (!ch.is_object() || !ch.contains("skins") || !ch["skins"].is_array()) continue;
        const std::string who = Str(ch, "short_name").empty() ? Str(ch, "name") : Str(ch, "short_name");
        for (const auto& s : ch["skins"]) {
            if (!s.is_object() || !s.contains("mod") || !s["mod"].is_object()) continue;
            const json& mod = s["mod"];
            const std::string folder = Str(mod, "drop_folder");
            if (folder.empty()) continue;
            Download& dl = add(Kind::Skin, folder, mod, kSkins + folder);
            Look look;
            look.who = who;
            look.whoId = Str(ch, "id");
            look.name = Str(s, "name");
            if (mod.contains("portrait")) look.portrait = Str(mod["portrait"], "file");
            if (mod.contains("files") && mod["files"].is_array()) {
                for (const auto& f : mod["files"]) {
                    Need n;
                    n.name = Str(f, "name");
                    if (n.name.empty()) continue;
                    AddSizes(n, f);
                    if (!n.sizes.empty()) look.bytes += n.sizes.front();
                    look.needs.push_back(std::move(n));
                }
            }
            dl.looks.push_back(std::move(look));
        }
    }
    // The enemy mods (economy.json's enemy_mods), then Project Bingo.
    if (e.is_object() && e.contains("enemy_mods") && e["enemy_mods"].is_array()) {
        for (const auto& m : e["enemy_mods"]) {
            if (!m.is_object() || !m.contains("mod") || !m["mod"].is_object()) continue;
            const std::string folder = Str(m["mod"], "drop_folder");
            if (folder.empty()) continue;
            Download& dl = add(Kind::Enemy, folder, m["mod"], kEnemies + folder);
            Look look;
            look.name = Str(m, "name");
            dl.looks.push_back(std::move(look));
        }
    }
    if (e.is_object() && e.contains("project_bingo") && e["project_bingo"].is_object() && e["project_bingo"].contains("mod")) {
        const json& mod = e["project_bingo"]["mod"];
        const std::string folder = Str(mod, "drop_folder");
        if (!folder.empty()) {
            Download& dl = add(Kind::Bingo, folder, mod, kEnemies + folder);
            dl.dll = Str(mod, "plugin").empty() ? std::string("re4_enemies.dll") : Str(mod, "plugin");
            Look look;
            look.name = "RE4 Enemies";
            dl.looks.push_back(std::move(look));
        }
    }

    // Where each one comes from (downloads.json).
    for (const auto& line : d["downloads"]) {
        if (!line.is_object()) continue;
        const std::string kind = Str(line, "kind"), folder = Str(line, "folder");
        if (folder.empty()) continue;
        Kind k = Kind::Skin;
        if (kind == "enemy") k = Kind::Enemy;
        else if (kind == "bingo") k = Kind::Bingo;
        // Older launchers assume every "movement" line is the base mod. They skip this new kind.
        else if (kind == "movement" || kind == "movement_addon") k = Kind::Movement;
        else if (kind != "skin") continue;
        Download* dl = nullptr;
        if (const auto it = at.find(Key(k, folder)); it != at.end()) dl = &out.items[it->second];
        else if (k == Kind::Movement) {
            if (kind == "movement_addon" && Str(line, "plugin").empty()) continue;
            dl = &add(k, folder, line, "RogueMercenaries/mods/" + folder);
            dl->needsEm = kind == "movement_addon";
            dl->dll = dl->needsEm ? Str(line, "plugin") : "RE5EnhancedMovement.dll";
            Look look;
            look.name = Str(line, "name");
            dl->looks.push_back(std::move(look));
        } else {
            continue;
        }
        dl->file = Str(line, "file");
        dl->archive = Str(line, "archive");
        dl->sha256 = Lower(Str(line, "sha256"));
        dl->size = U64(line, "size");
        dl->kb = U64(line, "kb");
        if (line.contains("nexus") && line["nexus"].is_object()) {
            const json& n = line["nexus"];
            dl->nexusMod = Int(n, "mod");
            dl->nexusFile = Int(n, "file");
            if (n.contains("known") && n["known"].is_array())
                for (const auto& id : n["known"])
                    if (id.is_number_integer()) dl->known.push_back(id.get<int>());
            if (dl->page.find("nexusmods.com") == std::string::npos)
                dl->page = "https://www.nexusmods.com/" + nexusGame + "/mods/" + std::to_string(dl->nexusMod);
            dl->get = NexusFileUrl(dl->page, dl->nexusFile);
            dl->host = "Nexus Mods";
        } else if (line.contains("forum") && line["forum"].is_object()) {
            if (!Str(line["forum"], "get").empty()) dl->get = Str(line["forum"], "get");
            dl->host = Str(line["forum"], "host").empty() ? std::string("its maker's post") : Str(line["forum"], "host");
        }
    }
    return out;
}

bool IsArchiveName(std::string_view name) {
    return EndsWithNoCase(name, ".zip") || EndsWithNoCase(name, ".rar") || EndsWithNoCase(name, ".7z");
}

bool IsPartialName(std::string_view name) {
    for (const char* tail : {".crdownload", ".part", ".partial", ".download", ".opdownload", ".tmp"})
        if (EndsWithNoCase(name, tail)) return true;
    return false;
}

namespace {

std::string FileWords(const Download& d) { return d.file.empty() ? d.title : d.file; }

Verdict CheckNeeds(const Download& d, const std::vector<Need>& needs, const std::vector<FileSeen>& files) {
    for (const auto& n : needs) {
        const std::string want = Lower(n.name);
        bool named = false, sized = false;
        std::uint64_t other = 0;
        for (const auto& f : files) {
            if (Lower(BaseName(f.rel)) != want) continue;
            named = true;
            if (n.sizes.empty() || std::find(n.sizes.begin(), n.sizes.end(), f.size) != n.sizes.end()) {
                sized = true;
                break;
            }
            other = f.size;
        }
        if (sized) continue;
        if (named)
            return {false, "its " + n.name + " is another version's (" + std::to_string(other) + " bytes): get " + FileWords(d) + " from " +
                               (d.Nexus() ? "its page" : "its maker's link")};
        return {false, n.name + " is not in it: is it " + FileWords(d) + "?"};
    }
    return {true, {}};
}

}  // namespace

Verdict CheckLook(const Download& d, const Look& look, const std::vector<FileSeen>& files) { return CheckNeeds(d, look.needs, files); }

Verdict Check(const Download& d, const std::vector<FileSeen>& files) {
    switch (d.kind) {
        case Kind::Skin:
            for (const auto& l : d.looks)
                if (Verdict v = CheckNeeds(d, l.needs, files); !v.ok) return v;
            return {true, {}};
        case Kind::Enemy:
            for (const auto& f : files)
                if (EndsWithNoCase(f.rel, ".arc")) return {true, {}};
            return {false, "it has no .arc file: is it " + FileWords(d) + "?"};
        case Kind::Bingo:
        case Kind::Movement:
            for (const auto& f : files)
                if (Lower(BaseName(f.rel)) == Lower(d.dll)) return {true, {}};
            return {false, d.dll + " is not in it: is it " + FileWords(d) + "?"};
    }
    return {false, "unknown kind"};
}

int ByArchive(const List& l, std::string_view name, std::uint64_t size) {
    if (size)
        for (std::size_t i = 0; i < l.items.size(); ++i)
            if (l.items[i].size == size) return static_cast<int>(i);
    const std::string want = Lower(name);
    if (!want.empty())
        for (std::size_t i = 0; i < l.items.size(); ++i)
            if (!l.items[i].archive.empty() && Lower(l.items[i].archive) == want) return static_cast<int>(i);
    return -1;
}

std::string NexusFileUrl(const std::string& page, int file) {
    std::string base = page;
    if (const std::size_t q = base.find_first_of("?#"); q != std::string::npos) base.resize(q);
    return base + "?tab=files&file_id=" + std::to_string(file);
}

std::string NexusQuery(const List& l) {
    std::vector<int> mods;
    for (const auto& d : l.items)
        if (d.Nexus() && std::find(mods.begin(), mods.end(), d.nexusMod) == mods.end()) mods.push_back(d.nexusMod);
    if (mods.empty()) return {};
    std::string q = "{";
    for (const int m : mods)
        q += " m" + std::to_string(m) + ": modFiles(modId: " + std::to_string(m) + ", gameId: " + std::to_string(l.nexusGameId) +
             ") { fileId category }";
    q += " }";
    return json{{"query", q}}.dump();
}

std::set<int> NexusNewer(const List& l, const std::string& reply) {
    std::set<int> out;
    const json j = Parse(reply);
    if (!j.is_object() || !j.contains("data") || !j["data"].is_object()) return out;
    const json& data = j["data"];
    for (const auto& d : l.items) {
        if (!d.Nexus()) continue;
        const std::string key = "m" + std::to_string(d.nexusMod);
        if (!data.contains(key) || !data[key].is_array()) continue;
        for (const auto& f : data[key]) {
            const std::string cat = Str(f, "category");
            if (cat != "MAIN" && cat != "UPDATE") continue;
            const int id = Int(f, "fileId");
            if (id > 0 && std::find(d.known.begin(), d.known.end(), id) == d.known.end()) out.insert(d.nexusMod);
        }
    }
    return out;
}

NexusAccount NexusUser(const std::string& reply) {
    NexusAccount a;
    const json j = Parse(reply);
    if (!j.is_object() || !j.contains("user_id")) return a;
    a.ok = true;
    a.name = Str(j, "name");
    a.premium = j.value("is_premium", false) == true;
    return a;
}

std::string NexusLinkCall(const List& l, const Download& d) {
    if (!d.Nexus()) return {};
    return "https://api.nexusmods.com/v1/games/" + l.nexusGame + "/mods/" + std::to_string(d.nexusMod) + "/files/" +
           std::to_string(d.nexusFile) + "/download_link.json";
}

std::string NexusLink(const std::string& reply) {
    const json j = Parse(reply);
    if (!j.is_array()) return {};
    for (const auto& e : j) {
        const std::string uri = Str(e, "URI");
        if (uri.rfind("https://", 0) == 0) return uri;
    }
    return {};
}

std::string LinkFileName(const std::string& link, const std::string& archive) {
    std::string name = archive;
    if (name.empty()) {
        std::string path = link.substr(0, link.find_first_of("?#"));
        const std::size_t slash = path.find_last_of('/');
        path = slash == std::string::npos ? std::string() : path.substr(slash + 1);
        for (std::size_t i = 0; i < path.size(); ++i) {
            const auto hex = [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; };
            if (path[i] == '%' && i + 2 < path.size() && hex(path[i + 1]) && hex(path[i + 2])) {
                name += static_cast<char>(std::stoi(path.substr(i + 1, 2), nullptr, 16));
                i += 2;
            } else {
                name += path[i];
            }
        }
    }
    if (name.empty() || name == "." || name == ".." || name.find_first_of("/\\:*?\"<>|") != std::string::npos) return {};
    for (const char c : name)
        if (static_cast<unsigned char>(c) < 32) return {};
    return IsArchiveName(name) ? name : std::string();
}

std::string SizeText(std::uint64_t bytes) {
    char text[32];
    const double mb = static_cast<double>(bytes) / (1024.0 * 1024.0);
    if (bytes == 0) return "?";
    if (mb < 1) std::snprintf(text, sizeof(text), "%llu KB", static_cast<unsigned long long>((bytes + 1023) / 1024));
    else if (mb < 1000) std::snprintf(text, sizeof(text), "%.0f MB", mb);
    else std::snprintf(text, sizeof(text), "%.1f GB", mb / 1024.0);
    return text;
}

}  // namespace rm::moddl
