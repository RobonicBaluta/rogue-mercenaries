// An element gun's picture and model in its element's colours. See gun_looks.h.

#include "gun_looks.h"

#include <windows.h>

#include <d3d9.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <map>
#include <mutex>
#include <set>

#include <nlohmann/json.hpp>

#include "icons.h"
#include "log.h"
#include "memory.h"
#include "rm/dxt.h"
#include "portraits.h"
#include "launcher_pictures.h"
#include "made_pictures.h"
#include "textures.h"

namespace rmre5::gunlooks {
namespace {

namespace dxt = rm::dxt;

struct Rect {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    [[nodiscard]] int Width() const { return x1 - x0; }
    [[nodiscard]] int Height() const { return y1 - y0; }
};

struct Look {
    std::string element;
    bool evolved = false;
    std::filesystem::path picture;  // a picture of its own in place of the item's (a charm's), not an element's colour
    const made::Made* made = nullptr;  // `picture` is made when the game runs (made_pictures.h), not a file
    bool shell = false;  // a launcher round's cut: the game's round shell drawn back over `picture` (launcher_pictures.h)
    bool operator==(const Look& o) const {
        return element == o.element && evolved == o.evolved && picture == o.picture && shell == o.shell;
    }
    bool operator!=(const Look& o) const { return !(*this == o); }
    [[nodiscard]] std::string Text() const {
        if (picture.empty()) return element + (evolved ? " (evolved)" : "");
        return picture.filename().string() + (made ? " (made from the player's pictures)" : "") + (shell ? " with its round's shell" : "") +
               (element.empty() ? "" : " in " + element + (evolved ? " (evolved)" : "") + " colours");
    }
};

// The elements' colours: those of the mod's element text (mod.cpp ElementColour).
bool ElementRgb(const std::string& element, float rgb[3]) {
    static const std::map<std::string, std::array<float, 3>> kColours = {
        {"incendiary", {255, 140, 60}}, {"shock", {255, 230, 90}}, {"cryo", {140, 215, 255}},
        {"explosive", {255, 90, 80}},   {"toxic", {140, 240, 100}},
    };
    const auto it = kColours.find(element);
    if (it == kColours.end()) return false;
    std::copy(it->second.begin(), it->second.end(), rgb);
    return true;
}

std::mutex g_mutex;
std::filesystem::path g_dir;
bool g_loaded = false;
bool g_ok = false;
std::string g_sheetPath;  // lower case
std::string g_sheetEntry;  // as the archives name it (the menus' copy, portraits::ItemSheet)
int g_sheetWidth = 0, g_sheetHeight = 0;
std::map<std::uint32_t, Rect> g_pictures;
std::map<std::uint32_t, std::string> g_folders;  // item -> "wp02"
Options g_options;
std::vector<Gun> g_wanted;
std::vector<Picture> g_wantedPictures;
std::vector<SparePicture> g_wantedSpares;  // the spare spots' pictures (SetSparePictures)
bool g_changed = false;
DWORD g_lastLook = 0;

void LoadConfig() {
    g_loaded = true;
    const auto file = g_dir / L"item_pictures.json";
    std::ifstream in(file);
    if (!in) {
        RM_LOGW("gun looks: no %s", file.string().c_str());
        return;
    }
    try {
        const nlohmann::json j = nlohmann::json::parse(in);
        g_sheetPath = j.at("texture").get<std::string>();
        g_sheetEntry = g_sheetPath;
        std::transform(g_sheetPath.begin(), g_sheetPath.end(), g_sheetPath.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        g_sheetWidth = j.at("width").get<int>();
        g_sheetHeight = j.at("height").get<int>();
        for (const auto& [item, r] : j.at("pictures").items()) {
            const Rect rect{r.at(0).get<int>(), r.at(1).get<int>(), r.at(2).get<int>(), r.at(3).get<int>()};
            if (rect.x0 < 0 || rect.y0 < 0 || rect.x1 > g_sheetWidth || rect.y1 > g_sheetHeight || rect.Width() < 48 || rect.Height() < 48) {
                RM_LOGW("gun looks: picture %s is not inside the sheet", item.c_str());
                continue;
            }
            g_pictures[static_cast<std::uint32_t>(std::stoul(item, nullptr, 16))] = rect;
        }
        if (j.contains("models")) {
            for (const auto& [item, folder] : j.at("models").items()) {
                std::string f = folder.get<std::string>();
                std::transform(f.begin(), f.end(), f.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                g_folders[static_cast<std::uint32_t>(std::stoul(item, nullptr, 16))] = f;
            }
        }
        g_ok = !g_pictures.empty();
        RM_LOGI("gun looks: %zu item pictures in %s, %zu model folders", g_pictures.size(), g_sheetPath.c_str(), g_folders.size());
    } catch (const std::exception& e) {
        RM_LOGW("gun looks: item_pictures.json: %s", e.what());
    }
}

// ---- blocks ---------------------------------------------------------------------------------

// A level's blocks inside `rect` (multiples of 4), row of blocks by row of blocks.
bool ReadBlocks(IDirect3DTexture9* t, UINT level, const Rect& rect, std::size_t blockBytes, std::vector<std::uint8_t>& out) {
    RECT r{rect.x0, rect.y0, rect.x1, rect.y1};
    D3DLOCKED_RECT locked{};
    if (!textures::Lock(t, level, &r, D3DLOCK_READONLY, locked)) return false;
    const std::size_t row = static_cast<std::size_t>(std::max(1, rect.Width() / 4)) * blockBytes;
    const int rows = std::max(1, rect.Height() / 4);
    out.resize(row * static_cast<std::size_t>(rows));
    bool ok = true;
    for (int i = 0; i < rows && ok; ++i) {
        ok = SafeCopy(out.data() + static_cast<std::size_t>(i) * row, reinterpret_cast<std::uintptr_t>(locked.pBits) + static_cast<std::uintptr_t>(i) * locked.Pitch, row);
    }
    textures::Unlock(t, level);
    return ok;
}

bool WriteBlocks(IDirect3DTexture9* t, UINT level, const Rect& rect, std::size_t blockBytes, const std::vector<std::uint8_t>& blocks) {
    const std::size_t row = static_cast<std::size_t>(std::max(1, rect.Width() / 4)) * blockBytes;
    const int rows = std::max(1, rect.Height() / 4);
    if (blocks.size() != row * static_cast<std::size_t>(rows)) return false;
    RECT r{rect.x0, rect.y0, rect.x1, rect.y1};
    D3DLOCKED_RECT locked{};
    if (!textures::Lock(t, level, &r, 0, locked)) return false;
    bool ok = true;
    for (int i = 0; i < rows && ok; ++i) {
        ok = SafeWrite(reinterpret_cast<std::uintptr_t>(locked.pBits) + static_cast<std::uintptr_t>(i) * locked.Pitch, blocks.data() + static_cast<std::size_t>(i) * row, row);
    }
    textures::Unlock(t, level);
    return ok;
}

dxt::Tint TintFor(const Look& look, float strength) {
    dxt::Tint t;
    float rgb[3] = {255, 255, 255};
    if (!ElementRgb(look.element, rgb)) return t;  // strength 0: unchanged
    t.strength = std::clamp(strength + (look.evolved ? g_options.evolvedExtra : 0.0f), 0.0f, 1.0f);
    t.r = rgb[0];
    t.g = rgb[1];
    t.b = rgb[2];
    return t;
}

// ---- the badges -----------------------------------------------------------------------------

struct Badge {
    unsigned width = 0, height = 0;
    std::vector<dxt::Rgba> pixels;  // empty: none
};
std::map<std::string, Badge> g_badges;

const Badge& BadgeFor(const Look& look) {
    const std::string file = look.element + (look.evolved ? "_evolved" : "") + ".png";
    auto it = g_badges.find(file);
    if (it != g_badges.end()) return it->second;
    Badge b;
    std::vector<unsigned char> bgra;
    unsigned w = 0, h = 0;
    if (!icons::DecodePng(g_dir / L"element_badges" / file, w, h, bgra)) {
        RM_LOGW("gun looks: element_badges\\%s cannot be read; the picture gets the colour only", file.c_str());
    } else if (w % 4 || h % 4 || w > 64 || h > 64) {
        RM_LOGW("gun looks: element_badges\\%s is %ux%u, not whole blocks up to 64x64", file.c_str(), w, h);
    } else {
        b.width = w;
        b.height = h;
        b.pixels.resize(static_cast<std::size_t>(w) * h);
        for (std::size_t i = 0; i < b.pixels.size(); ++i) b.pixels[i] = {bgra[i * 4 + 2], bgra[i * 4 + 1], bgra[i * 4], bgra[i * 4 + 3]};
    }
    return g_badges.emplace(file, std::move(b)).first->second;
}

// ---- the picture sheet ----------------------------------------------------------------------

// The blocks wholly inside a picture (its cuts are 102 pixels, not always on a block's edge).
Rect Inner(const Rect& r) { return {(r.x0 + 3) / 4 * 4, (r.y0 + 3) / 4 * 4, r.x1 / 4 * 4, r.y1 / 4 * 4}; }

// A picture of its own (a charm's, 102x102 as the item's cut): decoded once a file ({}: unreadable, logged once).
std::map<std::filesystem::path, std::vector<dxt::Rgba>> g_ownPictures;
const std::vector<dxt::Rgba>& OwnPicture(const std::filesystem::path& file, int width, int height) {
    auto it = g_ownPictures.find(file);
    if (it != g_ownPictures.end()) return it->second;
    std::vector<dxt::Rgba> pixels;
    std::vector<unsigned char> bgra;
    unsigned w = 0, h = 0;
    if (!icons::DecodePng(file, w, h, bgra)) {
        RM_LOGW("gun looks: %s cannot be read", file.string().c_str());
    } else if (static_cast<int>(w) != width || static_cast<int>(h) != height) {
        RM_LOGW("gun looks: %s is %ux%u, the item's picture %dx%d", file.string().c_str(), w, h, width, height);
    } else {
        pixels.resize(static_cast<std::size_t>(w) * h);
        for (std::size_t i = 0; i < pixels.size(); ++i) pixels[i] = {bgra[i * 4 + 2], bgra[i * 4 + 1], bgra[i * 4], bgra[i * 4 + 3]};
    }
    return g_ownPictures.emplace(file, std::move(pixels)).first->second;
}

// The blocks inside `rect` with `own`'s pixels in place of the game's (texel (x, y) of the sheet is the picture's
// (x - rect.x0, y - rect.y0)); the original's blocks when there are none.
std::vector<std::uint8_t> RgbaBlocks(const std::vector<std::uint8_t>& original, const Rect& inner, const Rect& rect,
                                     const std::vector<dxt::Rgba>& own) {
    if (own.size() != static_cast<std::size_t>(rect.Width()) * static_cast<std::size_t>(rect.Height())) return original;
    std::vector<std::uint8_t> out;
    out.reserve(original.size());
    for (int by = 0; by < inner.Height() / 4; ++by) {
        for (int bx = 0; bx < inner.Width() / 4; ++bx) {
            dxt::Texels texels{};
            for (int i = 0; i < 16; ++i) {
                const int x = inner.x0 + bx * 4 + i % 4 - rect.x0, y = inner.y0 + by * 4 + i / 4 - rect.y0;
                if (x >= 0 && y >= 0 && x < rect.Width() && y < rect.Height()) {
                    texels[static_cast<std::size_t>(i)] = own[static_cast<std::size_t>(y) * static_cast<std::size_t>(rect.Width()) + static_cast<std::size_t>(x)];
                }
            }
            const auto block = dxt::EncodeDxt5(texels);
            out.insert(out.end(), block.begin(), block.end());
        }
    }
    return out;
}

std::vector<std::uint8_t> OwnPictureBlocks(const std::vector<std::uint8_t>& original, const Rect& inner, const Rect& rect,
                                           const std::filesystem::path& file) {
    return RgbaBlocks(original, inner, rect, OwnPicture(file, rect.Width(), rect.Height()));
}

// A cut's pixels (its size, row by row) from its whole blocks (`inner`, inside `rect`); the few pixels outside them stay
// transparent (the pictures' edges are).
std::vector<dxt::Rgba> CutPixels(const std::vector<std::uint8_t>& blocks, const Rect& inner, const Rect& rect) {
    std::vector<dxt::Rgba> px(static_cast<std::size_t>(rect.Width()) * static_cast<std::size_t>(rect.Height()));
    const int across = inner.Width() / 4, down = inner.Height() / 4;
    for (int by = 0; by < down; ++by) {
        for (int bx = 0; bx < across; ++bx) {
            const std::size_t at = (static_cast<std::size_t>(by) * static_cast<std::size_t>(across) + static_cast<std::size_t>(bx)) * 16;
            if (at + 16 > blocks.size()) return px;
            const dxt::Texels t = dxt::DecodeDxt5(blocks.data() + at);
            for (int i = 0; i < 16; ++i) {
                const int x = inner.x0 + bx * 4 + i % 4 - rect.x0, y = inner.y0 + by * 4 + i / 4 - rect.y0;
                if (x >= 0 && y >= 0 && x < rect.Width() && y < rect.Height()) {
                    px[static_cast<std::size_t>(y) * static_cast<std::size_t>(rect.Width()) + static_cast<std::size_t>(x)] = t[static_cast<std::size_t>(i)];
                }
            }
        }
    }
    return px;
}

// The picture's blocks with the look: every colour moved, the badge drawn over its top right corner
// (2 pixels in).
std::vector<std::uint8_t> PictureBlocks(const std::vector<std::uint8_t>& original, const Rect& inner, const Look& look) {
    const Badge& badge = BadgeFor(look);
    dxt::Overlay overlay;
    if (!badge.pixels.empty()) {
        overlay.pixels = badge.pixels;
        overlay.width = static_cast<int>(badge.width);
        overlay.height = static_cast<int>(badge.height);
        overlay.x = (inner.Width() - 2) / 4 * 4 - overlay.width;
        overlay.y = 4;
    }
    return dxt::RecolourDxt5(original, inner.Width() / 4, TintFor(look, g_options.pictureTint), badge.pixels.empty() ? nullptr : &overlay);
}

struct Sheet {
    std::uintptr_t resource = 0;
    IDirect3DTexture9* texture = nullptr;  // held (AddRef)
    struct Written {
        Rect rect;
        Rect inner;
        std::vector<std::uint8_t> original;
        Look look;
    };
    std::map<std::pair<int, int>, Written> written;  // by the picture's top left
    IDirect3DTexture9* unusable = nullptr;           // a texture that was not the sheet expected (told once)
};
// Every loaded copy of the sheet, by resource: the menus' and the match's can be different resources (a tester saw
// the charm's picture in ORGANIZE and the treasure's in the match, 2026-11-24), and each is painted.
std::map<std::uintptr_t, Sheet> g_sheets;

// `item`'s own picture in `texture` (a copy of the sheet), as the game drew it: the game's blocks kept in `written` when a
// look paints that cut now. Empty when it cannot be read.
std::vector<dxt::Rgba> GamePicture(IDirect3DTexture9* texture, const std::map<std::pair<int, int>, Sheet::Written>* written,
                                   std::uint32_t item) {
    const auto p = g_pictures.find(item);
    if (p == g_pictures.end() || p->second.Width() != made::kSize || p->second.Height() != made::kSize) return {};
    const Rect inner = Inner(p->second);
    std::vector<std::uint8_t> blocks;
    if (written) {
        if (const auto w = written->find(std::make_pair(p->second.x0, p->second.y0)); w != written->end()) blocks = w->second.original;
    }
    if (blocks.empty() && !ReadBlocks(texture, 0, inner, 16, blocks)) return {};
    return CutPixels(blocks, inner, p->second);
}

// A picture made_pictures.h makes, from `texture`'s own pictures of its bases and the mod's parts. Empty when it cannot be.
std::vector<dxt::Rgba> MadePicture(IDirect3DTexture9* texture, const std::map<std::pair<int, int>, Sheet::Written>* written,
                                   const made::Made& m) {
    std::vector<made::Pixels> bases;
    for (std::size_t i = 0; i < made::BaseCount(m); ++i) {
        std::vector<dxt::Rgba> px = GamePicture(texture, written, m.bases[i]);
        if (px.empty()) return {};
        bases.push_back(std::move(px));
    }
    return made::Make(m, bases, OwnPicture(g_dir / L"charms" / std::filesystem::path(std::string(m.parts)), made::kSize, made::kSize));
}

void DropSheet(Sheet& s) {
    if (s.texture) s.texture->Release();
    s.texture = nullptr;
    s.written.clear();
}

// The sheet as `resource` holds it now; a sheet loaded again is the game's own again. False when it cannot be painted.
bool TakeSheet(Sheet& s, std::uintptr_t resource) {
    IDirect3DTexture9* t = textures::D3DTextureOf(resource);
    if (s.texture && t == s.texture) return true;
    if (!s.texture && t && t == s.unusable) return false;
    if (s.texture) RM_LOGI("gun looks: the picture sheet %08X was loaded again", static_cast<unsigned>(resource));
    DropSheet(s);
    if (!t) return false;
    for (const auto& [other, sheet] : g_sheets) {
        if (other != resource && sheet.texture == t) return false;  // one texture under two resources: painted once
    }
    D3DSURFACE_DESC desc{};
    if (!textures::LevelDesc(t, 0, desc) || desc.Format != D3DFMT_DXT5 || static_cast<int>(desc.Width) != g_sheetWidth ||
        static_cast<int>(desc.Height) != g_sheetHeight) {
        s.unusable = t;
        RM_LOGW("gun looks: the picture sheet %08X is %ux%u format %08X, not the %dx%d DXT5 expected (another mod's?); left alone",
                static_cast<unsigned>(resource), desc.Width, desc.Height, static_cast<unsigned>(desc.Format), g_sheetWidth, g_sheetHeight);
        return false;
    }
    t->AddRef();
    s.texture = t;
    s.resource = resource;
    RM_LOGI("gun looks: the picture sheet %08X found (pool %d, %zu loaded)", static_cast<unsigned>(resource), static_cast<int>(desc.Pool),
            g_sheets.size());
    return true;
}

void ApplySheet(Sheet& sheet, const std::map<std::pair<int, int>, std::pair<Rect, Look>>& want) {
    if (!sheet.texture) return;
    for (auto it = sheet.written.begin(); it != sheet.written.end();) {
        const auto w = want.find(it->first);
        if (w != want.end() && w->second.second == it->second.look) {
            ++it;
            continue;
        }
        if (WriteBlocks(sheet.texture, 0, it->second.inner, 16, it->second.original)) {
            RM_LOGI("gun looks: the picture at %d,%d is the game's again", it->first.first, it->first.second);
        }
        it = sheet.written.erase(it);
    }
    for (const auto& [key, wanted] : want) {
        if (sheet.written.count(key)) continue;
        Sheet::Written w;
        w.rect = wanted.first;
        w.inner = Inner(wanted.first);
        w.look = wanted.second;
        if (!ReadBlocks(sheet.texture, 0, w.inner, 16, w.original)) {
            static int fails = 0;
            if (fails++ < 5) RM_LOGW("gun looks: the picture at %d,%d could not be read", key.first, key.second);
            continue;
        }
        std::vector<std::uint8_t> blocks;
        if (w.look.picture.empty()) {
            blocks = PictureBlocks(w.original, w.inner, w.look);
        } else if (w.look.made) {
            // Made from this sheet's own pictures of its bases (the game's, even where a look paints them now).
            const auto px = w.rect.Width() == made::kSize && w.rect.Height() == made::kSize ? MadePicture(sheet.texture, &sheet.written, *w.look.made)
                                                                                         : std::vector<dxt::Rgba>{};
            if (!px.empty()) {
                blocks = RgbaBlocks(w.original, w.inner, w.rect, px);
            } else {
                static int fails = 0;
                if (fails++ < 5) RM_LOGW("gun looks: %s could not be made from the player's pictures", w.look.Text().c_str());
                std::error_code ec;
                blocks = std::filesystem::exists(w.look.picture, ec) ? OwnPictureBlocks(w.original, w.inner, w.rect, w.look.picture) : w.original;
            }
        } else if (w.look.shell) {
            // A named launcher in a round's cut: the round's shell from this sheet's own picture of it, over the gun's.
            const std::vector<dxt::Rgba> game = CutPixels(w.original, w.inner, w.rect);
            blocks = RgbaBlocks(w.original, w.inner, w.rect,
                                launcherpics::WithShell(OwnPicture(w.look.picture, w.rect.Width(), w.rect.Height()), game, w.rect.Width()));
        } else {
            blocks = OwnPictureBlocks(w.original, w.inner, w.rect, w.look.picture);
        }
        // A named gun's own picture in its element's colours and badge, as its base gun's would be.
        if (!w.look.picture.empty() && !w.look.element.empty()) blocks = PictureBlocks(blocks, w.inner, w.look);
        if (!WriteBlocks(sheet.texture, 0, w.inner, 16, blocks)) {
            static int fails = 0;
            if (fails++ < 5) RM_LOGW("gun looks: the picture at %d,%d could not be written", key.first, key.second);
            continue;
        }
        RM_LOGI("gun looks: the picture at %d,%d of %08X shows %s", key.first, key.second, static_cast<unsigned>(sheet.resource), w.look.Text().c_str());
        sheet.written.emplace(key, std::move(w));
    }
}

// Each loaded sheet painted as wanted; the ones gone are forgotten (their texture went with them).
void ApplySheets(const std::vector<std::uintptr_t>& loaded, const std::map<std::pair<int, int>, std::pair<Rect, Look>>& want) {
    for (auto it = g_sheets.begin(); it != g_sheets.end();) {
        if (std::find(loaded.begin(), loaded.end(), it->first) != loaded.end()) {
            ++it;
            continue;
        }
        if (it->second.texture) RM_LOGI("gun looks: the picture sheet %08X was released", static_cast<unsigned>(it->first));
        DropSheet(it->second);
        it = g_sheets.erase(it);
    }
    for (const std::uintptr_t resource : loaded) {
        Sheet& s = g_sheets[resource];
        if (TakeSheet(s, resource)) ApplySheet(s, want);
    }
}

bool AnySheetWritten() {
    return std::any_of(g_sheets.begin(), g_sheets.end(), [](const auto& s) { return !s.second.written.empty(); });
}

// ---- the models -----------------------------------------------------------------------------

struct Model {
    std::uintptr_t resource = 0;
    std::string path;
    IDirect3DTexture9* texture = nullptr;  // held
    std::size_t blockBytes = 0;            // 8 DXT1, 16 DXT3/DXT5
    std::vector<std::vector<std::uint8_t>> original;  // each level's blocks
    Look look;
};
std::vector<Model> g_models;

// A whole level's blocks (every level, the smallest too: a block covers what is under 4 pixels).
bool LevelBlocks(IDirect3DTexture9* t, UINT level, std::size_t blockBytes, std::vector<std::uint8_t>* read,
                 const std::vector<std::uint8_t>* write) {
    D3DSURFACE_DESC d{};
    if (!textures::LevelDesc(t, level, d)) return false;
    const std::size_t row = std::max<std::size_t>(1, (d.Width + 3) / 4) * blockBytes;
    const std::size_t rows = std::max<std::size_t>(1, (d.Height + 3) / 4);
    if (write && write->size() != row * rows) return false;
    D3DLOCKED_RECT locked{};
    if (!textures::Lock(t, level, nullptr, write ? 0 : D3DLOCK_READONLY, locked)) return false;
    if (read) read->resize(row * rows);
    bool ok = true;
    for (std::size_t i = 0; i < rows && ok; ++i) {
        const std::uintptr_t at = reinterpret_cast<std::uintptr_t>(locked.pBits) + i * static_cast<std::size_t>(locked.Pitch);
        ok = write ? SafeWrite(at, write->data() + i * row, row) : SafeCopy(read->data() + i * row, at, row);
    }
    textures::Unlock(t, level);
    return ok;
}

// "pawn\wp\wp02\model\wp0200_bm" -> "wp02"; "" when not a gun's colour map.
std::string ModelMapFolder(const std::string& lower) {
    static const std::string kHead = "pawn\\wp\\";
    if (lower.rfind(kHead, 0) != 0 || lower.size() < kHead.size() + 4 + 7) return {};
    if (lower.compare(kHead.size() + 4, 7, "\\model\\") != 0) return {};
    if (lower.size() < 3 || lower.compare(lower.size() - 3, 3, "_bm") != 0) return {};
    return lower.substr(kHead.size(), 4);
}

void Release(Model& m) {
    if (m.texture) m.texture->Release();
    m.texture = nullptr;
}

// Reads a colour map's levels; false (logged once a path) when it is not one the tint knows.
bool TakeModel(Model& m) {
    IDirect3DTexture9* t = textures::D3DTextureOf(m.resource);
    D3DSURFACE_DESC desc{};
    static std::set<std::string> told;
    if (!t || !textures::LevelDesc(t, 0, desc)) return false;
    if (desc.Format == D3DFMT_DXT1) m.blockBytes = 8;
    else if (desc.Format == D3DFMT_DXT3 || desc.Format == D3DFMT_DXT5) m.blockBytes = 16;
    if (!m.blockBytes || desc.Pool == D3DPOOL_DEFAULT) {
        if (told.insert(m.path).second) RM_LOGW("gun looks: %s is format %08X pool %d; left alone", m.path.c_str(), static_cast<unsigned>(desc.Format), static_cast<int>(desc.Pool));
        return false;
    }
    const DWORD count = textures::LevelCount(t);
    for (DWORD level = 0; level < count; ++level) {
        std::vector<std::uint8_t> blocks;
        if (!LevelBlocks(t, level, m.blockBytes, &blocks, nullptr)) {
            if (told.insert(m.path).second) RM_LOGW("gun looks: %s level %lu could not be read; left alone", m.path.c_str(), level);
            return false;
        }
        m.original.push_back(std::move(blocks));
    }
    if (m.original.empty()) return false;
    t->AddRef();
    m.texture = t;
    return true;
}

bool WriteLevel(Model& m, std::size_t level, const std::vector<std::uint8_t>& blocks) {
    return LevelBlocks(m.texture, static_cast<UINT>(level), m.blockBytes, nullptr, &blocks);
}

bool PutBack(Model& m) {
    bool ok = true;
    for (std::size_t level = 0; level < m.original.size(); ++level) ok = WriteLevel(m, level, m.original[level]) && ok;
    return ok;
}

bool Recolour(Model& m, const Look& look) {
    const dxt::Tint tint = TintFor(look, g_options.modelTint);
    bool ok = true;
    for (std::size_t level = 0; level < m.original.size(); ++level) {
        std::vector<std::uint8_t> blocks = m.original[level];
        for (std::size_t at = 0; at + m.blockBytes <= blocks.size(); at += m.blockBytes) {
            dxt::TintColourBlock(blocks.data() + at + (m.blockBytes == 16 ? 8 : 0), m.blockBytes == 8, tint);
        }
        ok = WriteLevel(m, level, blocks) && ok;
    }
    return ok;
}

void ApplyModels(const std::vector<textures::Loaded>& maps, const std::map<std::string, Look>& want) {
    // What went (released, or loaded again: the game's own again).
    for (auto it = g_models.begin(); it != g_models.end();) {
        const bool here = std::any_of(maps.begin(), maps.end(), [&](const textures::Loaded& l) { return l.resource == it->resource; });
        if (!here || textures::D3DTextureOf(it->resource) != it->texture) {
            Release(*it);
            it = g_models.erase(it);
        } else {
            ++it;
        }
    }
    for (const textures::Loaded& map : maps) {
        std::string lower = map.path;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        const auto w = want.find(ModelMapFolder(lower));
        const Look look = w == want.end() ? Look{} : w->second;
        auto m = std::find_if(g_models.begin(), g_models.end(), [&](const Model& x) { return x.resource == map.resource; });
        if (m != g_models.end() && m->look == look) continue;
        if (m != g_models.end()) {
            PutBack(*m);
            if (look.element.empty()) {
                RM_LOGI("gun looks: %s is the game's again", m->path.c_str());
                Release(*m);
                g_models.erase(m);
                continue;
            }
        } else {
            if (look.element.empty()) continue;
            Model fresh;
            fresh.resource = map.resource;
            fresh.path = map.path;
            if (!TakeModel(fresh)) continue;
            g_models.push_back(std::move(fresh));
            m = g_models.end() - 1;
        }
        const bool ok = Recolour(*m, look);
        m->look = look;
        RM_LOGI("gun looks: %s (%zu levels) %s %s", m->path.c_str(), m->original.size(), ok ? "shows" : "could not be fully written for",
                look.Text().c_str());
    }
}

}  // namespace

void SetDirectory(const std::filesystem::path& configDir) {
    std::lock_guard lock(g_mutex);
    g_dir = configDir;
}

void SetOptions(const Options& options) {
    std::lock_guard lock(g_mutex);
    g_options = options;
    g_changed = true;
}

void SetPictures(std::vector<Picture> pictures) {
    std::lock_guard lock(g_mutex);
    const auto same = [](const Picture& a, const Picture& b) { return a.item == b.item && a.png == b.png; };
    if (pictures.size() == g_wantedPictures.size() && std::equal(pictures.begin(), pictures.end(), g_wantedPictures.begin(), same)) return;
    g_wantedPictures = std::move(pictures);
    g_changed = true;
}

void SetSparePictures(std::vector<SparePicture> pictures) {
    std::lock_guard lock(g_mutex);
    const auto same = [](const SparePicture& a, const SparePicture& b) {
        return a.spot == b.spot && a.png == b.png && a.element == b.element && a.evolved == b.evolved;
    };
    if (pictures.size() == g_wantedSpares.size() && std::equal(pictures.begin(), pictures.end(), g_wantedSpares.begin(), same)) return;
    g_wantedSpares = std::move(pictures);
    g_changed = true;
}

bool SpareShown(int spot) {
    if (spot < 0 || spot >= kSpareSpots) return false;
    std::lock_guard lock(g_mutex);
    const auto wanted = std::find_if(g_wantedSpares.begin(), g_wantedSpares.end(), [spot](const SparePicture& p) { return p.spot == spot; });
    if (wanted == g_wantedSpares.end()) return false;
    const auto key = std::make_pair(kSpareSpotXY[spot][0], kSpareSpotXY[spot][1]);
    return std::any_of(g_sheets.begin(), g_sheets.end(), [&](const auto& s) {
        const auto w = s.second.written.find(key);
        return w != s.second.written.end() && w->second.look.picture == wanted->png;
    });
}

void SetWanted(std::vector<Gun> guns) {
    std::lock_guard lock(g_mutex);
    const auto same = [](const Gun& a, const Gun& b) { return a.item == b.item && a.element == b.element && a.evolved == b.evolved; };
    if (guns.size() == g_wanted.size() && std::equal(guns.begin(), guns.end(), g_wanted.begin(), same)) return;
    g_wanted = std::move(guns);
    g_changed = true;
}

// ---- the menus' item pictures (2026-11-29) ------------------------------------------------------
// The game's own loaded sheet, held (AddRef) while it stays loaded: a match's carries the run's looks and pictures. Looked
// for once a second while the menus draw items.
IDirect3DTexture9* g_menuSheet = nullptr;
DWORD g_menuLook = 0;

IDirect3DTexture9* LiveSheet() {
    const DWORD now = GetTickCount();
    if (g_menuLook != 0 && now - g_menuLook < 1000) return g_menuSheet;
    g_menuLook = now != 0 ? now : 1;
    IDirect3DTexture9* found = nullptr;
    for (const textures::Loaded& t : textures::Find([](const std::string& lower) { return lower == g_sheetPath; })) {
        IDirect3DTexture9* texture = textures::D3DTextureOf(t.resource);
        D3DSURFACE_DESC desc{};
        if (texture && textures::LevelDesc(texture, 0, desc) && desc.Format == D3DFMT_DXT5 && static_cast<int>(desc.Width) == g_sheetWidth &&
            static_cast<int>(desc.Height) == g_sheetHeight) {
            found = texture;
            break;
        }
    }
    if (found != g_menuSheet) {
        if (found) found->AddRef();
        if (g_menuSheet) g_menuSheet->Release();
        g_menuSheet = found;
        RM_LOGI("menus: item pictures from %s", found ? "the game's loaded sheet" : "the mod's copy of the sheet");
    }
    return g_menuSheet;
}

// The menus' textures of the pictures the mod brings or makes, by name (nullptr: it could not be made or read; told
// once). A new device's are made again (the old one's went with it).
std::map<std::filesystem::path, IDirect3DTexture9*> g_ownTextures;
IDirect3DDevice9* g_ownDevice = nullptr;

IDirect3DTexture9* PixelsTexture(IDirect3DDevice9* device, const std::vector<dxt::Rgba>& px, int size) {
    IDirect3DTexture9* t = nullptr;
    if (FAILED(device->CreateTexture(size, size, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t, nullptr))) return nullptr;
    D3DLOCKED_RECT locked{};
    if (FAILED(t->LockRect(0, &locked, nullptr, 0))) {
        t->Release();
        return nullptr;
    }
    for (int y = 0; y < size; ++y) {
        auto* row = static_cast<std::uint8_t*>(locked.pBits) + static_cast<std::size_t>(y) * static_cast<std::size_t>(locked.Pitch);
        for (int x = 0; x < size; ++x) {
            const dxt::Rgba c = px[static_cast<std::size_t>(y) * static_cast<std::size_t>(size) + static_cast<std::size_t>(x)];
            row[x * 4 + 0] = c.b;
            row[x * 4 + 1] = c.g;
            row[x * 4 + 2] = c.r;
            row[x * 4 + 3] = c.a;
        }
    }
    t->UnlockRect(0);
    return t;
}

// A picture of the mod's as a texture of its own: a made one from the mod's copy of the sheet (the player's own pictures),
// else its file. 0 when it cannot be.
unsigned long long OwnTexture(IDirect3DDevice9* device, const std::filesystem::path& name) {
    if (device != g_ownDevice) {
        g_ownTextures.clear();
        g_ownDevice = device;
    }
    if (const auto it = g_ownTextures.find(name); it != g_ownTextures.end()) return reinterpret_cast<unsigned long long>(it->second);
    std::vector<dxt::Rgba> px;
    if (const made::Made* m = made::Find(name.filename().string())) {
        int w = 0, h = 0;
        auto* copy = reinterpret_cast<IDirect3DTexture9*>(portraits::ItemSheet(device, g_sheetEntry, w, h));
        if (copy && w == g_sheetWidth && h == g_sheetHeight) px = MadePicture(copy, nullptr, *m);
        if (px.empty()) RM_LOGW("menus: %s could not be made (no picture of the player's to make it from)", name.filename().string().c_str());
        else RM_LOGI("menus: %s made from the player's own item pictures", name.filename().string().c_str());
    } else {
        px = OwnPicture(name, made::kSize, made::kSize);  // told when unreadable
    }
    IDirect3DTexture9* t = px.empty() ? nullptr : PixelsTexture(device, px, made::kSize);
    g_ownTextures[name] = t;
    return reinterpret_cast<unsigned long long>(t);
}

// The picture of its own `item` shows now: the run's (SetPictures), else a special gun's. Empty: the game's.
std::filesystem::path OwnPictureName(std::uint32_t item) {
    for (const Picture& p : g_wantedPictures) {
        if (p.item == item) return p.png;
    }
    for (const SpecialPicture& p : kSpecialPictures) {
        if (p.item == item) return g_dir / L"charms" / p.name;
    }
    return {};
}

// Whether the loaded sheet `texture` shows `name` in the cut at `rect` now.
bool SheetShows(IDirect3DTexture9* texture, const Rect& rect, const std::filesystem::path& name) {
    for (const auto& [resource, sheet] : g_sheets) {
        if (sheet.texture != texture) continue;
        const auto w = sheet.written.find(std::make_pair(rect.x0, rect.y0));
        return w != sheet.written.end() && w->second.look.picture == name;
    }
    return false;
}

bool MenuPictureOf(IDirect3DDevice9* device, std::uint32_t item, MenuPicture& out) {
    if (!device || item == 0) return false;
    std::lock_guard lock(g_mutex);
    if (!g_loaded) LoadConfig();
    if (!g_ok) return false;
    // Records with no picture of their own: the grenade launcher's (its rounds are its items: the explosive one's), the
    // world's herbs (the herbs').
    if (item == 0x010C) item = 0x0125;
    if (item == 0x0301) item = 0x0305;
    if (item == 0x0302) item = 0x0306;
    const auto p = g_pictures.find(item);
    if (p == g_pictures.end()) return false;
    unsigned long long texture = 0;
    IDirect3DTexture9* live = LiveSheet();
    if (const auto own = OwnPictureName(item); !own.empty() && !(live && SheetShows(live, p->second, own))) {
        // The special guns and the run's charms sit in treasures' cuts: a sheet that does not show their own picture there
        // (the mod's copy, the game's plain sheet; a loaded one not painted yet) shows the treasure. Their own instead.
        const auto file = OwnTexture(device, own);
        if (!file) return false;
        out.texture = file;
        out.u0 = out.v0 = 0.0f;
        out.u1 = out.v1 = 1.0f;
        return true;
    }
    if (live) {
        texture = reinterpret_cast<unsigned long long>(live);
    } else {
        int w = 0, h = 0;
        texture = portraits::ItemSheet(device, g_sheetEntry, w, h);
        if (!texture || w != g_sheetWidth || h != g_sheetHeight) return false;
    }
    const float w = static_cast<float>(g_sheetWidth), h = static_cast<float>(g_sheetHeight);
    out.texture = texture;
    out.u0 = static_cast<float>(p->second.x0) / w;
    out.v0 = static_cast<float>(p->second.y0) / h;
    out.u1 = static_cast<float>(p->second.x1) / w;
    out.v1 = static_cast<float>(p->second.y1) / h;
    return true;
}

// ---- the named guns' own pictures (2026-12-01) ----------------------------------------------------
std::map<std::string, std::filesystem::path> g_namedPictures;

void SetNamedPictures(std::map<std::string, std::filesystem::path> pictures) {
    std::lock_guard lock(g_mutex);
    if (pictures == g_namedPictures) return;
    g_namedPictures = std::move(pictures);
    std::string line;
    for (const auto& [named, file] : g_namedPictures) line += " " + named + " (" + file.filename().string() + ")";
    RM_LOGI("gun looks: the named guns' own pictures:%s", line.empty() ? " none" : line.c_str());
}

std::filesystem::path NamedPicture(const std::string& named) {
    std::lock_guard lock(g_mutex);
    const auto it = g_namedPictures.find(named);
    return it == g_namedPictures.end() ? std::filesystem::path{} : it->second;
}

void ProvidePicture(const std::filesystem::path& name, const std::vector<std::uint8_t>& rgba) {
    std::lock_guard lock(g_mutex);
    std::vector<dxt::Rgba> px(rgba.size() / 4);
    for (std::size_t i = 0; i < px.size(); ++i) px[i] = {rgba[i * 4], rgba[i * 4 + 1], rgba[i * 4 + 2], rgba[i * 4 + 3]};
    g_ownPictures[name] = std::move(px);
    // A menu texture made of the old pixels is left to its device (a frame may still draw it); the next is made anew.
    g_ownTextures.erase(name);
    g_changed = true;
}

bool PictureCut(std::uint32_t item, Cut& out) {
    std::lock_guard lock(g_mutex);
    if (!g_loaded) LoadConfig();
    const auto p = g_pictures.find(item);
    if (!g_ok || p == g_pictures.end()) return false;
    out.x0 = p->second.x0;
    out.y0 = p->second.y0;
    out.x1 = p->second.x1;
    out.y1 = p->second.y1;
    out.sheetEntry = g_sheetEntry;
    out.sheetWidth = g_sheetWidth;
    out.sheetHeight = g_sheetHeight;
    return true;
}

// ---- the season's gun finishes' pictures (the Season Shop Rework, 2026-12-11) ----------------------------------------
std::map<std::string, FinishPicture> g_finishPictures;

void SetFinishPictures(std::map<std::string, FinishPicture> pictures) {
    std::lock_guard lock(g_mutex);
    for (const auto& [key, picture] : g_finishPictures) g_ownTextures.erase(std::filesystem::path(key));  // made again
    g_finishPictures = std::move(pictures);
    RM_LOGI("gun looks: %zu gun finish picture(s) for the SHOP", g_finishPictures.size());
}

std::map<std::string, FinishPicture> g_cratePictures;

void AddFinishPictures(const std::map<std::string, FinishPicture>& pictures) {
    std::lock_guard lock(g_mutex);
    std::size_t added = 0;
    for (const auto& [key, picture] : pictures) added += g_cratePictures.emplace(key, picture).second ? 1 : 0;
    if (added > 0) RM_LOGI("gun looks: %zu crate finish picture(s) added (%zu in all)", added, g_cratePictures.size());
}

// A finish's picture as a texture of its own: the gun's cut of the mod's copy of the sheet, painted. 0 when it cannot be
// (told once).
unsigned long long FinishTexture(IDirect3DDevice9* device, const std::string& key, const FinishPicture& f) {
    if (device != g_ownDevice) {
        g_ownTextures.clear();
        g_ownDevice = device;
    }
    const std::filesystem::path name(key);
    if (const auto it = g_ownTextures.find(name); it != g_ownTextures.end()) return reinterpret_cast<unsigned long long>(it->second);
    std::vector<dxt::Rgba> px;
    int w = 0, h = 0;
    auto* copy = reinterpret_cast<IDirect3DTexture9*>(portraits::ItemSheet(device, g_sheetEntry, w, h));
    if (copy && w == g_sheetWidth && h == g_sheetHeight) px = GamePicture(copy, nullptr, f.item);
    if (!px.empty()) rm::gunfinish::PaintPicture(px, made::kSize, made::kSize, f.paint);
    IDirect3DTexture9* t = px.empty() ? nullptr : PixelsTexture(device, px, made::kSize);
    if (t == nullptr) RM_LOGW("menus: %s's picture could not be made (no picture of the player's gun 0x%04X)", key.c_str(), f.item);
    else RM_LOGI("menus: %s's picture painted from the player's own picture of 0x%04X", key.c_str(), f.item);
    g_ownTextures[name] = t;
    return reinterpret_cast<unsigned long long>(t);
}

bool MenuPictureOfNamed(IDirect3DDevice9* device, const std::string& named, MenuPicture& out) {
    if (!device || named.empty()) return false;
    std::lock_guard lock(g_mutex);
    const FinishPicture* finish = nullptr;
    if (const auto f = g_finishPictures.find(named); f != g_finishPictures.end()) finish = &f->second;
    else if (const auto k = g_cratePictures.find(named); k != g_cratePictures.end()) finish = &k->second;
    if (finish != nullptr) {
        if (!g_loaded) LoadConfig();
        if (!g_ok) return false;
        const auto texture = FinishTexture(device, named, *finish);
        if (!texture) return false;
        out.texture = texture;
        out.u0 = out.v0 = 0.0f;
        out.u1 = out.v1 = 1.0f;
        return true;
    }
    const auto it = g_namedPictures.find(named);
    if (it == g_namedPictures.end()) return false;
    const auto texture = OwnTexture(device, it->second);
    if (!texture) return false;
    out.texture = texture;
    out.u0 = out.v0 = 0.0f;
    out.u1 = out.v1 = 1.0f;
    return true;
}

void OnDraw(IDirect3DDevice9* device) {
    if (!device) return;
    std::lock_guard lock(g_mutex);
    if (!g_loaded) LoadConfig();
    if (!g_ok) return;
    if (g_wanted.empty() && g_wantedPictures.empty() && g_wantedSpares.empty() && !AnySheetWritten() && g_models.empty()) return;
    // Looked at once a second (a texture loaded again since, or released), at once when the guns changed.
    const DWORD now = GetTickCount();
    if (!g_changed && now - g_lastLook < 1000) return;
    g_lastLook = now;
    g_changed = false;

    std::map<std::pair<int, int>, std::pair<Rect, Look>> pictures;
    std::map<std::string, Look> models;
    for (const Gun& gun : g_wanted) {
        const Look look{gun.element, gun.evolved};
        if (g_options.pictures) {
            if (const auto p = g_pictures.find(gun.item); p != g_pictures.end()) pictures.emplace(std::make_pair(p->second.x0, p->second.y0), std::make_pair(p->second, look));
        }
        if (g_options.models) {
            if (const auto f = g_folders.find(gun.item); f != g_folders.end()) models.emplace(f->second, look);
        }
    }
    for (const Picture& own : g_wantedPictures) {  // the charms' and the named guns' pictures
        if (const auto p = g_pictures.find(own.item); p != g_pictures.end()) {
            const auto key = std::make_pair(p->second.x0, p->second.y0);
            Look look;
            if (const auto gun = pictures.find(key); gun != pictures.end()) look = gun->second.second;  // a named gun's element
            look.picture = own.png;
            look.made = made::Find(own.png.filename().string());
            look.shell = look.made == nullptr && launcherpics::IsRoundPicture(own.item);
            pictures[key] = std::make_pair(p->second, look);
        }
    }
    for (const SparePicture& spare : g_wantedSpares) {  // the uniques beside their base guns: a spot of their own
        if (spare.spot < 0 || spare.spot >= kSpareSpots || spare.png.empty()) continue;
        const int x = kSpareSpotXY[spare.spot][0], y = kSpareSpotXY[spare.spot][1];
        Look look{spare.element, spare.evolved, spare.png};
        look.made = made::Find(spare.png.filename().string());
        pictures[std::make_pair(x, y)] = std::make_pair(Rect{x, y, x + kSpareSpotSize, y + kSpareSpotSize}, look);
    }
    std::vector<std::uintptr_t> sheets;
    std::vector<textures::Loaded> maps;
    for (textures::Loaded& t : textures::Find([](const std::string& lower) { return lower == g_sheetPath || !ModelMapFolder(lower).empty(); })) {
        std::string lower = t.path;
        std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (lower == g_sheetPath) {
            sheets.push_back(t.resource);
        } else {
            maps.push_back(std::move(t));
        }
    }
    static std::size_t toldSheets = 0;
    if (sheets.size() != toldSheets) {
        toldSheets = sheets.size();
        RM_LOGI("gun looks: %zu copies of the picture sheet loaded", sheets.size());
    }
    ApplySheets(sheets, pictures);
    ApplyModels(maps, models);
}

}  // namespace rmre5::gunlooks
