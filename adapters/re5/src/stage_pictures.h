// A map's picture for the menus by its stage number (2026-11-29, the user: "the icons for all maps I meant when selecting
// new stage"): the eight Mercenaries stages (0..7) show their panoramas from the game's stage select (MerceResource.arc's
// merce_01..08, the picture in the middle band of 1024x512), and some campaign areas their picture from the game's chapter
// select (MenuResource.arc's tm101, tm102, tm116 and tm117: tiles of 1024/3 by 192, three to a row, in story order),
// cropped to the panoramas' shape so every row and banner is drawn alike. A campaign area that is a Mercenaries stage's
// place shows that panorama. Only the areas recognised for certain on the tiles have one; the others stay text (a wrong
// place is worse than none). Nothing of the game is shipped: the pictures are read from the player's archives.
#pragma once

#include <optional>

namespace rmre5 {

constexpr float kStagePictureAspect = 3.2f;  // width to height of every map picture
constexpr float kMercePanoramaTop = 0.1875f, kMercePanoramaBottom = 0.8125f;
constexpr float kChapterTileWidth = 1024.0f / 3.0f, kChapterTileHeight = 192.0f;
constexpr float kChapterTileInset = 8.0f;  // each side: the tile's own torn frame left out

struct StagePictureSource {
    const wchar_t* archive = nullptr;  // in nativePC_MT\Image\Archive
    const char* entry = nullptr;       // the texture's entry
    int tile = -1;                     // a chapter tile (0, 1, 2 the first row ...); -1 the Mercenaries panorama
};

struct StagePictureUv {
    float u0 = 0.0f, v0 = 0.0f, u1 = 1.0f, v1 = 1.0f;
};

inline std::optional<StagePictureSource> StagePictureFor(int stage) {
    static const char* const kMerce[8] = {
        "id\\jpn\\merce\\merce_01_360_NOMIP_BM", "id\\jpn\\merce\\merce_02_360_NOMIP_BM", "id\\jpn\\merce\\merce_03_360_NOMIP_BM",
        "id\\jpn\\merce\\merce_04_360_NOMIP_BM", "id\\jpn\\merce\\merce_05_360_NOMIP_BM", "id\\jpn\\merce\\merce_06_360_NOMIP_BM",
        "id\\jpn\\merce\\merce_07_360_NOMIP_BM", "id\\jpn\\merce\\merce_08_360_NOMIP_BM"};
    const auto merce = [&](int key) { return StagePictureSource{L"MerceResource.arc", kMerce[key], -1}; };
    if (stage >= 0 && stage <= 7) return merce(stage);
    constexpr const char* tm101 = "id\\jpn\\menu\\tm101_360_NOMIP_BM";
    constexpr const char* tm102 = "id\\jpn\\menu\\tm102_360_NOMIP_BM";
    constexpr const char* tm116 = "id\\jpn\\menu\\tm116_360_NOMIP_BM";
    constexpr const char* tm117 = "id\\jpn\\menu\\tm117_360_NOMIP_BM";
    const auto tile = [](const char* entry, int index) { return StagePictureSource{L"MenuResource.arc", entry, index}; };
    switch (stage) {
        case 100: return tile(tm101, 0);   // Civilian Checkpoint: the first picture of the story, the road into Kijuju
        case 104: return tile(tm101, 8);   // The Bridge: the steel bridge over the river
        case 113: return tile(tm101, 9);   // The Port: the boats under the Kijuju sign
        case 114: return tile(tm101, 3);   // Public Assembly: the square under its flags
        case 108: return tile(tm101, 12);  // Mining Area: the rail cars by the mine
        case 204: return tile(tm102, 7);   // Drilling Facilities: the refinery and its Tricell tank
        case 202: return merce(2);         // Village
        case 304: return merce(4);         // Experimental Facility
        case 308: return tile(tm116, 6);   // Uroboros Research Facility: the tank of Uroboros
        case 314: return merce(5);         // Missile Area
        case 500: return merce(6);         // Ship Deck
        case 503: return tile(tm116, 11);  // Main Deck: the freighter at night
        case 506: return tile(tm117, 4);   // Hangar: the bomber under the searchlights
        case 508: return tile(tm117, 5);   // Volcano: the lava
        case 511: return tile(tm117, 0);   // Bridge Deck: Uroboros Aheri on the deck
        default: return std::nullopt;
    }
}

// Where the picture lies on its texture of `width` by `height`, at kStagePictureAspect.
inline StagePictureUv StagePictureArea(const StagePictureSource& source, int width, int height) {
    if (source.tile < 0 || width <= 0 || height <= 0) return {0.0f, kMercePanoramaTop, 1.0f, kMercePanoramaBottom};
    const int column = source.tile % 3, row = source.tile / 3;
    const float x0 = static_cast<float>(column) * kChapterTileWidth + kChapterTileInset;
    const float w = kChapterTileWidth - 2.0f * kChapterTileInset;
    const float h = w / kStagePictureAspect;
    const float y0 = static_cast<float>(row) * kChapterTileHeight + (kChapterTileHeight - h) * 0.5f;
    const float fw = static_cast<float>(width), fh = static_cast<float>(height);
    return {x0 / fw, y0 / fh, (x0 + w) / fw, (y0 + h) / fh};
}

}  // namespace rmre5
