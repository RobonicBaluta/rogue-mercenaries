// Pictures of the maps the game has none for (2026-11-29, the user on the questions page: "make pictures for the others").
// The menus' map pictures are the ones the user chose from the game's menus (stage_pictures.h, configs/map_pictures.json:
// every map runs use has one); a map left out of it (the test areas, a new one) takes its own: the first time a run's arena on such a map is
// quiet for a few seconds (no pause, menu, event camera or scene), the next frame the game draws, before the mod's overlay,
// is cut to the menus' picture shape and saved in the player's data folder (map_pictures\stage_<n>.jpg). Nothing of the
// game is shipped: each player's pictures come from their own game. Deleting a file takes a new one the next time.
#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "rm/fan_maps.h"
#include "stage_pictures.h"

namespace rmre5::map_picture {

constexpr int kWidth = 640;   // the saved picture, kStagePictureAspect wide to 1 high
constexpr int kHeight = 200;
constexpr double kQuietSeconds = 6.0;  // the arena running and nothing in front of the view this long
constexpr float kBandCentre = 0.45f;   // the band's middle, as a share of the frame's height (above the game's health and gun)

struct Band {
    int x = 0, y = 0, w = 0, h = 0;
};

// The frame's band the picture takes: the whole width at the pictures' shape (narrower when the frame is too short for it),
// its middle at kBandCentre of the height, kept inside the frame.
inline std::optional<Band> PictureBand(int width, int height) {
    if (width < kWidth / 2 || height < kHeight / 2) return std::nullopt;
    Band b;
    b.w = width;
    b.h = static_cast<int>(static_cast<float>(width) / kStagePictureAspect);
    if (b.h > height) {
        b.h = height;
        b.w = std::min(width, static_cast<int>(static_cast<float>(height) * kStagePictureAspect));
    }
    b.x = (width - b.w) / 2;
    b.y = std::clamp(static_cast<int>(static_cast<float>(height) * kBandCentre) - b.h / 2, 0, height - b.h);
    return b;
}

// A box-filter shrink of `band` of a top-down 32-bit BGRX frame (`pitch` pixels a row) to `outW` x `outH`, as 24-bit BGR
// rows top-down. Empty when the band does not fit the frame.
inline std::vector<std::uint8_t> Shrink(const std::uint32_t* frame, int frameW, int frameH, int pitch, Band band, int outW, int outH) {
    std::vector<std::uint8_t> out;
    if (!frame || outW <= 0 || outH <= 0 || band.w < outW || band.h < outH || band.x < 0 || band.y < 0 ||
        band.x + band.w > frameW || band.y + band.h > frameH || pitch < frameW) return out;
    out.resize(static_cast<std::size_t>(outW) * outH * 3);
    for (int oy = 0; oy < outH; ++oy) {
        const int y0 = band.y + oy * band.h / outH, y1 = std::max(y0 + 1, band.y + (oy + 1) * band.h / outH);
        for (int ox = 0; ox < outW; ++ox) {
            const int x0 = band.x + ox * band.w / outW, x1 = std::max(x0 + 1, band.x + (ox + 1) * band.w / outW);
            std::uint32_t sum[3] = {0, 0, 0};
            for (int y = y0; y < y1; ++y) {
                const std::uint32_t* row = frame + static_cast<std::size_t>(y) * pitch;
                for (int x = x0; x < x1; ++x) {
                    sum[0] += row[x] & 0xFF;          // blue
                    sum[1] += (row[x] >> 8) & 0xFF;   // green
                    sum[2] += (row[x] >> 16) & 0xFF;  // red
                }
            }
            const std::uint32_t n = static_cast<std::uint32_t>((y1 - y0) * (x1 - x0));
            std::uint8_t* px = out.data() + (static_cast<std::size_t>(oy) * outW + ox) * 3;
            for (int k = 0; k < 3; ++k) px[k] = static_cast<std::uint8_t>((sum[k] + n / 2) / n);
        }
    }
    return out;
}

// "_v2" (2026-11-29): taken in one view only; the first ones could hold split screen's two halves and their rings.
inline std::wstring FileName(int stage) { return L"stage_" + std::to_wstring(stage) + L"_v2.jpg"; }
// A picture of the first kind (stage_<n>.jpg), deleted when the folder is opened.
inline bool OldFileName(const std::wstring& name) {
    if (name.size() < 11 || name.rfind(L"stage_", 0) != 0 || name.substr(name.size() - 4) != L".jpg") return false;
    const std::wstring middle = name.substr(6, name.size() - 10);
    return !middle.empty() && middle.find_first_not_of(L"0123456789") == std::wstring::npos;
}

// Whether the game thread asks for this map's picture now.
struct Moment {
    int stage = -1;
    bool gamePicture = false;  // the game has one (StagePictureFor), or a fan-made map its own (portraits::HasMapPicture)
    bool saved = false;        // one is in the data folder
    bool askedThisSession = false;
    double quietFor = 0.0;     // seconds the arena has run with nothing in front of the view
    bool split = false;        // split screen: two views and their rings in the frame
    bool changed = false;      // the stage at night or in fog (rm/map_looks.h): not how its map looks
};
// A campaign area, or a fan map (fan_maps_runtime.inc) whose own picture could not be kept: its key is its own, so its picture
// is never the stage's it is made over.
inline bool MayLackOne(int stage) { return stage >= 100 || (stage >= rm::fanmaps::kFirstKey && stage <= rm::fanmaps::kLastKey); }
inline bool ShouldTake(const Moment& m) {
    return MayLackOne(m.stage) && !m.gamePicture && !m.saved && !m.askedThisSession && !m.split && !m.changed && m.quietFor >= kQuietSeconds;
}

}  // namespace rmre5::map_picture
