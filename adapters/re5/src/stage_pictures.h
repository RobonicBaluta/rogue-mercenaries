// A map's picture for the menus by its stage number (2026-11-29). The user chose each map's picture on the page "Map
// Pictures" ("map images are wrong, make one for each, and make an artifact where I can choose pictures") from every
// place picture of the game's menus: the Mercenaries stage select's panoramas and results backgrounds, its stage tiles,
// the chapter select's tiles, the chapter end scenes and the two episodes' title pictures. configs/map_pictures.json
// names each map's texture (archive and entry) and the box of it shown, in that texture's pixels at the menus' 3.2 to 1.
// Those are read from the player's archives. A place no picture of the game shows has one of the mod's own ("file", an image in
// configs\map_pictures: map pack 3, the user's picks of 2026-12-17). A map with none takes the picture the mod saves from the
// player's own game (map_picture.h).
#pragma once

#include <cmath>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace rmre5 {

constexpr float kStagePictureAspect = 3.2f;          // width to height of every map picture
constexpr float kStagePictureAspectTolerance = 0.03f;  // a box in whole pixels is a little off

struct StagePictureSource {
    std::wstring archive;  // in nativePC_MT\Image\Archive
    std::string entry;     // the texture's entry
    int textureWidth = 0, textureHeight = 0;  // the texture's size the box was chosen on
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;       // the box shown, in that texture's pixels
    std::string file;  // in their place: the mod's own image in configs\map_pictures, shown whole
};

struct StagePictureUv {
    float u0 = 0.0f, v0 = 0.0f, u1 = 1.0f, v1 = 1.0f;
};

using StagePictureTable = std::map<int, StagePictureSource>;

// configs/map_pictures.json's "pictures": {"<stage>": {"archive": "X.arc", "entry": "...", "texture": [w, h],
// "rect": [x0, y0, x1, y1]}}, or {"<stage>": {"file": "x.jpg"}}. An entry that is not right is left out, its reason added to
// `errors`.
inline StagePictureTable ParseStagePictures(const nlohmann::json& doc, std::vector<std::string>* errors = nullptr) {
    StagePictureTable out;
    const auto fail = [&](const std::string& key, const std::string& why) {
        if (errors) errors->push_back("map picture " + key + ": " + why);
    };
    if (!doc.is_object() || !doc.contains("pictures") || !doc["pictures"].is_object()) {
        if (errors) errors->push_back("map pictures: no \"pictures\" object");
        return out;
    }
    for (const auto& [key, e] : doc["pictures"].items()) {
        int stage = -1;
        try {
            std::size_t used = 0;
            stage = std::stoi(key, &used);
            if (used != key.size()) stage = -1;
        } catch (...) {
            stage = -1;
        }
        if (stage < 0) {
            fail(key, "not a stage number");
            continue;
        }
        if (e.is_object() && e.contains("file")) {
            const std::string name = e["file"].is_string() ? e["file"].get<std::string>() : std::string();
            const bool plain = name.size() > 4 && name.size() < 64 && name.compare(name.size() - 4, 4, ".jpg") == 0 &&
                               name.find_first_of("\\/:") == std::string::npos && name.find("..") == std::string::npos;
            if (!plain || e.contains("archive")) {
                fail(key, "file must be a .jpg's name in configs\\map_pictures, with no archive beside it");
                continue;
            }
            StagePictureSource own;
            own.file = name;
            out[stage] = std::move(own);
            continue;
        }
        if (!e.is_object() || !e.contains("archive") || !e["archive"].is_string() || !e.contains("entry") || !e["entry"].is_string() ||
            !e.contains("texture") || !e["texture"].is_array() || e["texture"].size() != 2 || !e.contains("rect") ||
            !e["rect"].is_array() || e["rect"].size() != 4) {
            fail(key, "needs archive, entry, texture [w, h] and rect [x0, y0, x1, y1]");
            continue;
        }
        bool numbers = true;
        for (const auto& v : e["texture"]) numbers = numbers && v.is_number_integer();
        for (const auto& v : e["rect"]) numbers = numbers && v.is_number_integer();
        if (!numbers) {
            fail(key, "texture and rect take whole pixels");
            continue;
        }
        const std::string archive = e["archive"].get<std::string>();
        // A file of the game's archive folder: a plain name ending .arc, nothing that leaves the folder.
        const bool plainName = archive.size() > 4 && archive.size() < 64 && archive.compare(archive.size() - 4, 4, ".arc") == 0 &&
                               archive.find_first_of("\\/:") == std::string::npos && archive.find("..") == std::string::npos;
        if (!plainName) {
            fail(key, "archive \"" + archive + "\" is not a file name of the archive folder");
            continue;
        }
        StagePictureSource s;
        s.archive.assign(archive.begin(), archive.end());
        s.entry = e["entry"].get<std::string>();
        if (s.entry.empty() || s.entry.size() >= 64) {
            fail(key, "entry must be 1 to 63 characters");
            continue;
        }
        s.textureWidth = e["texture"][0].get<int>();
        s.textureHeight = e["texture"][1].get<int>();
        s.x0 = e["rect"][0].get<int>();
        s.y0 = e["rect"][1].get<int>();
        s.x1 = e["rect"][2].get<int>();
        s.y1 = e["rect"][3].get<int>();
        if (s.textureWidth <= 0 || s.textureHeight <= 0 || s.textureWidth > 4096 || s.textureHeight > 4096) {
            fail(key, "texture size out of range");
            continue;
        }
        if (s.x0 < 0 || s.y0 < 0 || s.x1 <= s.x0 || s.y1 <= s.y0 || s.x1 > s.textureWidth || s.y1 > s.textureHeight) {
            fail(key, "rect is not inside the texture");
            continue;
        }
        const float aspect = static_cast<float>(s.x1 - s.x0) / static_cast<float>(s.y1 - s.y0);
        if (std::fabs(aspect - kStagePictureAspect) > kStagePictureAspect * kStagePictureAspectTolerance) {
            fail(key, "rect is " + std::to_string(aspect) + " to 1, the menus draw 3.2 to 1");
            continue;
        }
        out[stage] = std::move(s);
    }
    return out;
}

namespace detail {
inline StagePictureTable& StagePictures() {
    static StagePictureTable table;
    return table;
}
}  // namespace detail

// The table the menus read, the game's textures alone (the mod's own images: portraits::SetMapPicture): set once at start
// (ModInit), before any picture is drawn.
inline void SetStagePictures(StagePictureTable table) { detail::StagePictures() = std::move(table); }

inline std::optional<StagePictureSource> StagePictureFor(int stage) {
    const auto& table = detail::StagePictures();
    const auto it = table.find(stage);
    if (it == table.end()) return std::nullopt;
    return it->second;
}

// Where the box lies on its texture, as shares of it (a texture loaded at another size keeps the same share).
inline StagePictureUv StagePictureArea(const StagePictureSource& s) {
    if (s.textureWidth <= 0 || s.textureHeight <= 0) return {};
    const float w = static_cast<float>(s.textureWidth), h = static_cast<float>(s.textureHeight);
    return {static_cast<float>(s.x0) / w, static_cast<float>(s.y0) / h, static_cast<float>(s.x1) / w, static_cast<float>(s.y1) / h};
}

}  // namespace rmre5
