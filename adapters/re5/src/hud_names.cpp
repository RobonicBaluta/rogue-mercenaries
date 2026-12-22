// The characters' own names on the HUD. See hud_names.h.

#include "hud_names.h"

#include <windows.h>

#include <d3d9.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>
#include <vector>

#include <MinHook.h>
#include <nlohmann/json.hpp>

#include "engine.h"
#include "icons.h"
#include "late_hooks.h"
#include "log.h"
#include "memory.h"
#include "re5_layout.h"
#include "stack_guard.h"
#include "textures.h"

namespace rmre5::hudnames {
namespace {

// The picture boxes: box b (< kBases) is base b's own name, where the game's is (Chris's and Sheva's in cp03, Jill's and
// Wesker's in cp05, Barry's in cp26); box kBases + b its spare spot, the same size, in the same sheet (hud_names_plan.h).
constexpr int kBoxes = 2 * kBases;
// The textures the boxes are in: cp03 (512x512 DXT5, each language's own), cp05, the item picture sheet (1024x1760 DXT5,
// one for every language; the mod's charms draw their pictures elsewhere in it) and the Gold edition's cp26 (512x512 DXT5,
// one for every language: the Reunion four's names), each known by its fingerprint.
constexpr int kSheets = 3;
struct SheetDef {
    const char* tail;
    UINT width, height;
    const char* fingerprints;  // hud_names.json's key
};
constexpr SheetDef kSheetDefs[kSheets] = {{"\\cockpit\\cp03_360_NOMIP_BM", 512, 512, "fingerprints"},
                                          {"\\cockpit\\cp05_360_NOMIP_BM", 1024, 1760, "item_fingerprints"},
                                          {"\\cockpit\\cp26_360_NOMIP_BM", 512, 512, "reunion_fingerprints"}};
constexpr int kSheetOfBase[kBases] = {0, 0, 1, 1, 2};
constexpr int SheetOfBox(int box) { return kSheetOfBase[box % kBases]; }
// The search from the HUD objects: pointers followed this deep, objects read this far.
constexpr int kSearchDepth = 4;
constexpr std::size_t kObjectBytes = 0x300;
constexpr std::size_t kMaxVisited = 30000;

struct Box {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
};
bool operator==(const Box& a, const Box& b) { return a.x0 == b.x0 && a.y0 == b.y0 && a.x1 == b.x1 && a.y1 == b.y1; }

std::string BoxName(int box) { return std::string(kBaseNames[box % kBases]) + (box >= kBases ? " spare" : ""); }

std::mutex g_mutex;
std::filesystem::path g_dir;
bool g_loaded = false;
bool g_configOk = false;
std::array<Box, kBoxes> g_boxes;
std::array<bool, kBoxes> g_boxListed{};                    // a spare spot hud_names.json does not give stays unused
std::array<Box, kBases> g_rects;                           // the game's image rect of each base's name (its ring sprites')
std::array<Box, kBases> g_spareRects;                      // ... and where the spare spot puts it
std::array<std::string, kBases> g_spareTiles;              // the box whose tiles fill a spare spot (the same size)
std::array<SpareRule, kBases> g_spareRules;
std::array<std::map<std::uint64_t, std::string>, kSheets> g_fingerprints;  // per sheet -> "latin" / "rus"
std::map<std::string, std::map<std::string, std::map<std::string, std::string>>> g_names;  // id -> script -> box -> file
std::map<std::string, std::vector<unsigned char>> g_tiles;                 // file -> DXT5 blocks ({} failed)
std::map<std::string, std::string> g_labels;                                // id -> its name as text ("Leon")

std::array<std::string, kBoxes> g_wanted;  // the character whose tile goes in each box ("" the game's)
// Where the search starts: the two cockpits, and each live cockpit's name sprites (their texture is one pointer away; the
// cockpit's own sprite list, +0x12D0, lies past the bytes the search reads of an object, and Barry's sprites, 631.., are
// the only way to cp26).
std::vector<std::uintptr_t> g_roots;
bool g_probe = false;
DWORD g_lastSearch = 0;

// ---- the configuration ----------------------------------------------------------------------

bool ReadBoxJson(const nlohmann::json& v, Box& box) {
    if (!v.is_array() || v.size() != 4) return false;
    box = {v.at(0).get<int>(), v.at(1).get<int>(), v.at(2).get<int>(), v.at(3).get<int>()};
    return true;
}

void LoadConfig() {
    g_loaded = true;
    std::ifstream in(g_dir / L"hud_names.json");
    if (!in) {
        RM_LOGW("hud names: no %s", (g_dir / L"hud_names.json").string().c_str());
        return;
    }
    try {
        const nlohmann::json j = nlohmann::json::parse(in);
        for (int b = 0; b < kBases; ++b) {
            const auto i = static_cast<std::size_t>(b);
            if (!ReadBoxJson(j.at("boxes").at(kBaseNames[b]), g_boxes[i])) throw std::runtime_error(std::string("box ") + kBaseNames[b]);
            g_boxListed[i] = true;
            if (j.contains("rects") && j.at("rects").contains(kBaseNames[b])) ReadBoxJson(j.at("rects").at(kBaseNames[b]), g_rects[i]);
            if (!j.contains("spares") || !j.at("spares").contains(kBaseNames[b])) continue;
            const auto& spare = j.at("spares").at(kBaseNames[b]);
            const auto s = static_cast<std::size_t>(kBases + b);
            if (!ReadBoxJson(spare.at("box"), g_boxes[s]) || !ReadBoxJson(spare.at("rect"), g_spareRects[i])) continue;
            g_spareTiles[i] = spare.value("tiles", std::string(kBaseNames[b]));
            for (const auto& c : spare.value("borrows", nlohmann::json::array())) {
                const int character = GameCharacterOf(c.get<std::string>());
                if (character >= 0) g_spareRules[i].borrows.push_back(character);
            }
            g_boxListed[s] = g_rects[i].x1 > g_rects[i].x0;  // a spare needs the game's rect to move from
            g_spareRules[i].exists = g_boxListed[s];
        }
        for (int s = 0; s < kSheets; ++s) {
            if (!j.contains(kSheetDefs[s].fingerprints)) continue;
            for (const auto& [hash, script] : j.at(kSheetDefs[s].fingerprints).items()) {
                g_fingerprints[static_cast<std::size_t>(s)][std::stoull(hash, nullptr, 16)] = script.get<std::string>();
            }
        }
        for (const auto& [id, scripts] : j.at("names").items()) {
            for (const auto& [script, boxes] : scripts.items()) {
                auto& files = g_names[id][script];
                for (const auto& [box, file] : boxes.items()) files[box] = file.get<std::string>();
            }
        }
        if (j.contains("labels")) {
            for (const auto& [id, label] : j.at("labels").items()) g_labels[id] = label.get<std::string>();
        }
        for (int b = 0; b < kBoxes; ++b) {
            if (!g_boxListed[static_cast<std::size_t>(b)]) continue;
            const Box& box = g_boxes[static_cast<std::size_t>(b)];
            const SheetDef& sheet = kSheetDefs[SheetOfBox(b)];
            if (box.x0 < 0 || box.y0 < 0 || box.x1 > static_cast<int>(sheet.width) || box.y1 > static_cast<int>(sheet.height) ||
                box.x0 % 4 || box.y0 % 4 || box.x1 % 4 || box.y1 % 4 || box.x1 <= box.x0 || box.y1 <= box.y0) {
                RM_LOGW("hud names: the %s box is not whole 4x4 blocks inside its texture", BoxName(b).c_str());
                return;
            }
            if (b >= kBases) {
                // The spare takes the tiles of a base box (Sheva's Chris's, the same height, a few pixels narrower): its size.
                const std::string& tiles = g_spareTiles[static_cast<std::size_t>(b - kBases)];
                const auto from = std::find_if(std::begin(kBaseNames), std::end(kBaseNames), [&](const char* n) { return tiles == n; });
                const Box& own = g_boxes[static_cast<std::size_t>(from == std::end(kBaseNames) ? b - kBases : from - std::begin(kBaseNames))];
                if (from == std::end(kBaseNames) || box.x1 - box.x0 != own.x1 - own.x0 || box.y1 - box.y0 != own.y1 - own.y0) {
                    RM_LOGW("hud names: the %s box is not the size of its tiles' box; not used", BoxName(b).c_str());
                    g_boxListed[static_cast<std::size_t>(b)] = false;
                    g_spareRules[static_cast<std::size_t>(b - kBases)].exists = false;
                }
            }
        }
        g_configOk = true;
        RM_LOGI("hud names: %zu characters, texture fingerprints %zu / %zu / %zu, spare spots for %d of %d bases", g_names.size(),
                g_fingerprints[0].size(), g_fingerprints[1].size(), g_fingerprints[2].size(),
                static_cast<int>(std::count_if(g_spareRules.begin(), g_spareRules.end(), [](const SpareRule& r) { return r.exists; })), kBases);
    } catch (const std::exception& e) {
        RM_LOGW("hud names: hud_names.json: %s", e.what());
    }
}

// ---- DXT5 -----------------------------------------------------------------------------------

struct Rgb {
    int r, g, b;
};

std::uint16_t Pack565(const Rgb& c) {
    return static_cast<std::uint16_t>((((c.r * 31 + 127) / 255) << 11) | (((c.g * 63 + 127) / 255) << 5) | ((c.b * 31 + 127) / 255));
}

Rgb Unpack565(std::uint16_t c) { return {((c >> 11) & 31) * 255 / 31, ((c >> 5) & 63) * 255 / 63, (c & 31) * 255 / 31}; }

// BGRA pixels (w x h, both multiples of 4) as DXT5 blocks, row of blocks by row of blocks.
std::vector<unsigned char> EncodeDxt5(const std::vector<unsigned char>& bgra, unsigned w, unsigned h) {
    std::vector<unsigned char> out;
    out.reserve(static_cast<std::size_t>(w / 4) * (h / 4) * 16);
    for (unsigned by = 0; by < h / 4; ++by) {
        for (unsigned bx = 0; bx < w / 4; ++bx) {
            int a[16];
            Rgb c[16];
            for (int i = 0; i < 16; ++i) {
                const std::size_t p = (static_cast<std::size_t>(by * 4 + i / 4) * w + bx * 4 + i % 4) * 4;
                c[i] = {bgra[p + 2], bgra[p + 1], bgra[p]};
                a[i] = bgra[p + 3];
            }
            unsigned char block[16] = {};
            // Alpha: the block's highest and lowest, eight steps between.
            int a0 = *std::max_element(a, a + 16), a1 = *std::min_element(a, a + 16);
            if (a0 == a1) {
                if (a0 < 255) ++a0;
                else a1 = 254;
            }
            int ramp[8] = {a0, a1};
            for (int k = 1; k <= 6; ++k) ramp[k + 1] = ((7 - k) * a0 + k * a1) / 7;
            std::uint64_t abits = 0;
            for (int i = 0; i < 16; ++i) {
                int best = 0;
                for (int k = 1; k < 8; ++k) {
                    if (std::abs(a[i] - ramp[k]) < std::abs(a[i] - ramp[best])) best = k;
                }
                abits |= static_cast<std::uint64_t>(best) << (3 * i);
            }
            block[0] = static_cast<unsigned char>(a0);
            block[1] = static_cast<unsigned char>(a1);
            for (int k = 0; k < 6; ++k) block[2 + k] = static_cast<unsigned char>(abits >> (8 * k));
            // Colour: the brightest and darkest of the visible texels.
            int hi = -1, lo = -1;
            for (int pass = 0; pass < 2 && hi < 0; ++pass) {
                for (int i = 0; i < 16; ++i) {
                    if (pass == 0 && a[i] <= 8) continue;
                    const int l = c[i].r * 3 + c[i].g * 6 + c[i].b;
                    if (hi < 0 || l > c[hi].r * 3 + c[hi].g * 6 + c[hi].b) hi = i;
                    if (lo < 0 || l < c[lo].r * 3 + c[lo].g * 6 + c[lo].b) lo = i;
                }
            }
            std::uint16_t c0 = Pack565(c[hi]), c1 = Pack565(c[lo]);
            if (c0 < c1) std::swap(c0, c1);
            const Rgb p0 = Unpack565(c0), p1 = Unpack565(c1);
            const Rgb pal[4] = {p0, p1, {(2 * p0.r + p1.r) / 3, (2 * p0.g + p1.g) / 3, (2 * p0.b + p1.b) / 3},
                                {(p0.r + 2 * p1.r) / 3, (p0.g + 2 * p1.g) / 3, (p0.b + 2 * p1.b) / 3}};
            std::uint32_t cbits = 0;
            if (c0 != c1) {
                for (int i = 0; i < 16; ++i) {
                    int best = 0, bestDist = INT_MAX;
                    for (int k = 0; k < 4; ++k) {
                        const int dr = c[i].r - pal[k].r, dg = c[i].g - pal[k].g, db = c[i].b - pal[k].b;
                        const int dist = dr * dr + dg * dg + db * db;
                        if (dist < bestDist) {
                            bestDist = dist;
                            best = k;
                        }
                    }
                    cbits |= static_cast<std::uint32_t>(best) << (2 * i);
                }
            }
            block[8] = static_cast<unsigned char>(c0);
            block[9] = static_cast<unsigned char>(c0 >> 8);
            block[10] = static_cast<unsigned char>(c1);
            block[11] = static_cast<unsigned char>(c1 >> 8);
            for (int k = 0; k < 4; ++k) block[12 + k] = static_cast<unsigned char>(cbits >> (8 * k));
            out.insert(out.end(), block, block + 16);
        }
    }
    return out;
}

// A tile's DXT5 blocks (its PNG must be the box's size).
const std::vector<unsigned char>& Tile(const std::string& file, const Box& box) {
    auto it = g_tiles.find(file);
    if (it != g_tiles.end()) return it->second;
    std::vector<unsigned char> blocks;
    unsigned w = 0, h = 0;
    std::vector<unsigned char> pixels;
    if (!icons::DecodePng(g_dir / file, w, h, pixels)) {
        RM_LOGW("hud names: %s cannot be read", file.c_str());
    } else if (static_cast<int>(w) != box.x1 - box.x0 || static_cast<int>(h) != box.y1 - box.y0) {
        RM_LOGW("hud names: %s is %ux%u, its box %dx%d", file.c_str(), w, h, box.x1 - box.x0, box.y1 - box.y0);
    } else {
        blocks = EncodeDxt5(pixels, w, h);
    }
    return g_tiles.emplace(file, std::move(blocks)).first->second;
}

// ---- the texture ----------------------------------------------------------------------------
//
// An rTexture keeps its path at +4 ("id\eng\cockpit\cp03_360_NOMIP_BM") and its D3D texture
// (textures.h). The language archive loads its own cp03 and the Japanese one; both are written (the
// HUD's layouts use the language's).

using textures::D3DTextureOf;

bool LevelDesc(IDirect3DTexture9* t, D3DSURFACE_DESC& desc) { return textures::LevelDesc(t, 0, desc); }

bool LockBlocks(IDirect3DTexture9* t, const Box& box, DWORD flags, D3DLOCKED_RECT& locked) {
    RECT rect{box.x0, box.y0, box.x1, box.y1};
    return textures::Lock(t, 0, &rect, flags, locked);
}

void Unlock(IDirect3DTexture9* t) { textures::Unlock(t, 0); }

// A box's DXT5 blocks, block row by block row.
bool ReadBox(IDirect3DTexture9* t, const Box& box, std::vector<unsigned char>& out) {
    D3DLOCKED_RECT locked{};
    if (!LockBlocks(t, box, D3DLOCK_READONLY, locked)) return false;
    const std::size_t row = static_cast<std::size_t>(box.x1 - box.x0) / 4 * 16;
    const int rows = (box.y1 - box.y0) / 4;
    out.resize(row * rows);
    bool ok = true;
    for (int r = 0; r < rows && ok; ++r) {
        ok = SafeCopy(out.data() + r * row, reinterpret_cast<std::uintptr_t>(locked.pBits) + static_cast<std::uintptr_t>(r) * locked.Pitch, row);
    }
    Unlock(t);
    return ok;
}

bool WriteBox(IDirect3DTexture9* t, const Box& box, const std::vector<unsigned char>& blocks) {
    const std::size_t row = static_cast<std::size_t>(box.x1 - box.x0) / 4 * 16;
    const int rows = (box.y1 - box.y0) / 4;
    if (blocks.size() != row * rows) return false;
    D3DLOCKED_RECT locked{};
    if (!LockBlocks(t, box, 0, locked)) return false;
    bool ok = true;
    for (int r = 0; r < rows && ok; ++r) {
        ok = SafeWrite(reinterpret_cast<std::uintptr_t>(locked.pBits) + static_cast<std::uintptr_t>(r) * locked.Pitch, blocks.data() + r * row, row);
    }
    Unlock(t);
    return ok;
}

// The fingerprint of a sheet's own boxes' bytes, FNV-1a 64: cp03's over the block rows from the texture's top left to its
// boxes' right and bottom (scripts/hud_names.py fingerprint), cp05's and cp26's over their own boxes alone, in base order
// (item_fingerprint, reunion_fingerprint: the rest of those sheets is item pictures). The spare spots are not in it.
std::uint64_t Fingerprint(IDirect3DTexture9* t, int sheet) {
    std::uint64_t h = 0xcbf29ce484222325ull;
    std::vector<unsigned char> bytes;
    const auto add = [&] {
        for (unsigned char c : bytes) h = (h ^ c) * 0x100000001b3ull;
    };
    if (sheet == 0) {
        Box all{0, 0, 0, 0};
        for (int b = 0; b < kBases; ++b) {
            if (kSheetOfBase[b] != 0) continue;
            all.x1 = std::max(all.x1, g_boxes[static_cast<std::size_t>(b)].x1);
            all.y1 = std::max(all.y1, g_boxes[static_cast<std::size_t>(b)].y1);
        }
        if (!ReadBox(t, all, bytes)) return 0;
        add();
        return h;
    }
    for (int b = 0; b < kBases; ++b) {
        if (kSheetOfBase[b] != sheet) continue;
        if (!ReadBox(t, g_boxes[static_cast<std::size_t>(b)], bytes)) return 0;
        add();
    }
    return h;
}

// A cp03, cp05 or cp26 the names are written in.
struct Target {
    std::uintptr_t resource = 0;
    std::string path;
    int sheet = 0;                         // kSheetDefs
    IDirect3DTexture9* texture = nullptr;  // held (AddRef)
    std::string script;
    std::array<std::vector<unsigned char>, kBoxes> original;
    std::array<std::string, kBoxes> applied;
};
std::vector<Target> g_targets;
std::set<std::uintptr_t> g_rejected;  // rTextures looked at and not taken

// The sheet a texture's path is (-1: none of them).
int SheetOfPath(const std::string& path) {
    if (path.compare(0, 3, "id\\") != 0) return -1;
    for (int s = 0; s < kSheets; ++s) {
        const std::string tail = kSheetDefs[s].tail;
        if (path.size() > tail.size() && path.compare(path.size() - tail.size(), tail.size(), tail) == 0) return s;
    }
    return -1;
}

// ---- the search (a worker thread: it only reads memory) --------------------------------------

std::atomic<bool> g_searching{false};
std::vector<std::uintptr_t> g_found;  // rTextures of the names' path, from the last search (g_mutex)
bool g_foundReady = false;
std::map<std::string, std::uintptr_t> g_seen;  // every rTexture the last search met, by path (g_mutex)

// Developer (the UI lab): PNGs to write into textures, and what they covered.
struct LabRequest {
    std::string pathPart;
    int x = 0, y = 0;
    std::filesystem::path png;
};
struct LabUndo {
    IDirect3DTexture9* texture = nullptr;  // held
    Box box;
    std::vector<unsigned char> original;
    std::string path;
};
std::vector<LabRequest> g_labRequests;
std::vector<LabUndo> g_labUndo;
bool g_labRestore = false;

// engine::DtiOf for a value that may be no pointer: each step only where `readable` has memory.
std::uintptr_t DtiOfGuess(const stackguard::Readable& readable, std::uintptr_t object) {
    const auto vtable = ReadOr<std::uintptr_t>(object, 0);
    if (!readable.Has(vtable + re5::off::kVtableGetDti)) return 0;
    const auto getDti = ReadOr<std::uintptr_t>(vtable + re5::off::kVtableGetDti, 0);
    return readable.Has(getDti) ? engine::DtiOf(object) : 0;
}

// From the HUD objects, the rTextures within kSearchDepth pointers whose path is a cp03, the cp05 or the cp26. Every number
// that could be a pointer is followed, the game's code and constants among them, so it reads only where memory is, and never
// a thread's stack: its guard pages, read from here, are how the game lost a physics thread (stack_guard.h).
void Search(const std::vector<std::uintptr_t>& roots, bool log) {
    static std::uintptr_t textureDti = 0;
    std::vector<std::pair<std::uintptr_t, int>> queue;
    std::set<std::uintptr_t> visited;
    for (std::uintptr_t root : roots) {
        if (root) queue.emplace_back(root, 0);
    }
    std::vector<std::uintptr_t> found;
    std::map<std::string, std::uintptr_t> seen;
    std::vector<unsigned char> buffer(kObjectBytes);
    const DWORD started = GetTickCount();
    const stackguard::Readable readable = stackguard::Readable::Now();
    for (std::size_t i = 0; i < queue.size() && visited.size() < kMaxVisited; ++i) {
        const auto [object, depth] = queue[i];
        if (!readable.Has(object) || !visited.insert(object).second) continue;
        if (!SafeCopy(buffer.data(), object, buffer.size())) continue;
        for (std::size_t off = 0; off + 4 <= buffer.size(); off += 4) {
            std::uintptr_t p = 0;
            std::memcpy(&p, buffer.data() + off, 4);
            if (p < 0x10000 || p > HighestUserAddress() || (p & 3) || !readable.Has(p) || visited.count(p)) continue;
            const std::uintptr_t dti = DtiOfGuess(readable, p);
            if (dti && (dti == textureDti || (!textureDti && engine::DtiName(dti) == "rTexture"))) {
                textureDti = dti;
                visited.insert(p);
                const std::string path = ReadCString(p + 4, 64);
                if (log) RM_LOGW("hud names probe: rTexture %08X %s", static_cast<unsigned>(p), path.c_str());
                if (SheetOfPath(path) >= 0) found.push_back(p);
                seen.emplace(path, p);
            } else if (depth + 1 < kSearchDepth) {
                queue.emplace_back(p, depth + 1);
            }
        }
    }
    std::string sheets;  // which: "cp03 cp05 cp26"
    for (std::uintptr_t p : found) {
        const int s = SheetOfPath(ReadCString(p + 4, 64));
        if (s >= 0) sheets += std::string(" ") + std::string(kSheetDefs[s].tail).substr(9, 4);
    }
    RM_LOGI("hud names: searched %zu objects from %zu roots in %lu ms, %zu names texture(s):%s", visited.size(), roots.size(),
            GetTickCount() - started, found.size(), sheets.empty() ? " none" : sheets.c_str());
    std::lock_guard lock(g_mutex);
    g_found = std::move(found);
    g_foundReady = true;
    for (const auto& [path, p] : seen) g_seen[path] = p;
}

// Render thread: the UI lab's writes and restores.
void RunLab() {
    if (g_labRestore) {
        g_labRestore = false;
        for (auto it = g_labUndo.rbegin(); it != g_labUndo.rend(); ++it) {
            WriteBox(it->texture, it->box, it->original);
            it->texture->Release();
            RM_LOGW("ui lab: %s (%d,%d)-(%d,%d) put back", it->path.c_str(), it->box.x0, it->box.y0, it->box.x1, it->box.y1);
        }
        g_labUndo.clear();
    }
    for (auto it = g_labRequests.begin(); it != g_labRequests.end();) {
        std::uintptr_t resource = 0;
        std::string path;
        for (const auto& [p, r] : g_seen) {
            if (p.find(it->pathPart) != std::string::npos) {
                resource = r;
                path = p;
                break;
            }
        }
        if (!resource) {
            ++it;  // after the next search
            continue;
        }
        IDirect3DTexture9* t = D3DTextureOf(resource);
        D3DSURFACE_DESC desc{};
        unsigned w = 0, h = 0;
        std::vector<unsigned char> pixels;
        const bool shape = t && LevelDesc(t, desc) && desc.Format == D3DFMT_DXT5;
        const bool png = icons::DecodePng(it->png, w, h, pixels);
        Box box{it->x, it->y, it->x + static_cast<int>(w), it->y + static_cast<int>(h)};
        std::vector<unsigned char> original;
        if (!shape || !png || w % 4 || h % 4 || box.x0 % 4 || box.y0 % 4 || box.x1 > static_cast<int>(desc.Width) ||
            box.y1 > static_cast<int>(desc.Height) || !ReadBox(t, box, original)) {
            RM_LOGW("ui lab: %s not written (%s, %s %ux%u at %d,%d)", path.c_str(), shape ? "DXT5" : "not a DXT5 texture",
                    png ? "PNG" : "PNG unreadable", w, h, it->x, it->y);
        } else if (WriteBox(t, box, EncodeDxt5(pixels, w, h))) {
            t->AddRef();
            g_labUndo.push_back({t, box, std::move(original), path});
            RM_LOGW("ui lab: %s: %s written at %d,%d (%ux%u)", path.c_str(), it->png.filename().string().c_str(), it->x, it->y, w, h);
        }
        it = g_labRequests.erase(it);
    }
}

void Forget(Target& t) {
    if (t.texture) t.texture->Release();
    t.texture = nullptr;
}

// Render thread: the found rTextures that are a known cp03, cp05 or cp26 become targets.
void TakeFound() {
    for (std::uintptr_t resource : g_found) {
        if (g_rejected.count(resource) ||
            std::any_of(g_targets.begin(), g_targets.end(), [&](const Target& t) { return t.resource == resource; })) {
            continue;
        }
        Target target;
        target.resource = resource;
        target.path = ReadCString(resource + 4, 64);
        target.sheet = SheetOfPath(target.path);
        if (target.sheet < 0) {
            g_rejected.insert(resource);
            continue;
        }
        const SheetDef& def = kSheetDefs[target.sheet];
        IDirect3DTexture9* t = D3DTextureOf(resource);
        D3DSURFACE_DESC desc{};
        const bool shape = t && LevelDesc(t, desc) && desc.Width == def.width && desc.Height == def.height && desc.Format == D3DFMT_DXT5;
        const std::uint64_t print = shape ? Fingerprint(t, target.sheet) : 0;
        const auto& prints = g_fingerprints[static_cast<std::size_t>(target.sheet)];
        const auto known = prints.find(print);
        bool read = known != prints.end();
        for (int b = 0; b < kBoxes && read; ++b) {
            if (SheetOfBox(b) == target.sheet && g_boxListed[static_cast<std::size_t>(b)]) {
                read = ReadBox(t, g_boxes[static_cast<std::size_t>(b)], target.original[static_cast<std::size_t>(b)]);
            }
        }
        if (!read) {
            RM_LOGW("hud names: %s not taken (texture %s, fingerprint %016llX)", target.path.c_str(),
                    t ? (shape ? "of the expected shape" : "of another shape") : "not found", static_cast<unsigned long long>(print));
            g_rejected.insert(resource);
            continue;
        }
        t->AddRef();
        target.texture = t;
        target.script = known->second;
        RM_LOGI("hud names: %s (%s names, pool %d)", target.path.c_str(), target.script.c_str(), static_cast<int>(desc.Pool));
        g_targets.push_back(std::move(target));
    }
    g_found.clear();
}

// The tile file box `box` takes for `id` in `script` ("" none: the game's bytes stay).
std::string TileFile(const std::string& id, const std::string& script, int box) {
    const auto character = g_names.find(id);
    if (character == g_names.end()) return {};
    const auto files = character->second.find(script);
    if (files == character->second.end()) return {};
    const std::string key = box < kBases ? kBaseNames[box] : g_spareTiles[static_cast<std::size_t>(box - kBases)];
    const auto file = files->second.find(key);
    return file == files->second.end() ? std::string() : file->second;
}

// Writes each box's wanted tile or the game's bytes. The game's bytes go back first and the tiles after: a spare spot lies
// in another base's box (Chris's in Sheva's), and the two are never both wanted at once (the plan's borrow rule).
void Apply(Target& target, const std::array<std::string, kBoxes>& want) {
    for (int pass = 0; pass < 2; ++pass) {
        for (int b = 0; b < kBoxes; ++b) {
            const auto i = static_cast<std::size_t>(b);
            if (SheetOfBox(b) != target.sheet || !g_boxListed[i]) continue;  // the other textures'
            std::string desired = want[i];
            const std::vector<unsigned char>* blocks = &target.original[i];
            if (!desired.empty()) {
                const std::string file = TileFile(desired, target.script, b);
                const std::vector<unsigned char>& tile = file.empty() ? target.original[i] : Tile(file, g_boxes[i]);
                if (file.empty() || tile.empty()) desired.clear();
                else blocks = &tile;
            }
            if (desired == target.applied[i] || desired.empty() != (pass == 0)) continue;
            if (WriteBox(target.texture, g_boxes[i], *blocks)) {
                RM_LOGI("hud names: %s: the %s box shows %s", target.path.c_str(), BoxName(b).c_str(), desired.empty() ? "the game's" : desired.c_str());
                target.applied[i] = desired;
            } else {
                static int fails = 0;
                if (fails++ < 5) RM_LOGW("hud names: %s: the %s box could not be written", target.path.c_str(), BoxName(b).c_str());
            }
        }
    }
}

// Whether every loaded texture of box `box`'s sheet shows `id` there (at least one loaded).
bool Shown(int box, const std::string& id) {
    bool any = false;
    for (const Target& t : g_targets) {
        if (t.sheet != SheetOfBox(box)) continue;
        if (t.applied[static_cast<std::size_t>(box)] != id) return false;
        any = true;
    }
    return any;
}

// ---- the text names (the executable's tables) -------------------------------------------------
//
// The tables of the characters' names (entry per game character: 0 "Chris", 1 "Sheva", 2 "Jill", 3 "Wesker", 6 "Barry";
// the inventory's has all eight, the cockpit's the first four) point at these while a run plays as another character in
// those slots: each base box's name. The inventory's tabs ask the tab name hook first.

constexpr std::uintptr_t kNameTables[] = {re5::addr::kInventoryNameTable, re5::addr::kCockpitNameTable};
constexpr int kNameTableEntries[] = {8, 4};
constexpr const char* kGameNames[kBases] = {"Chris", "Sheva", "Jill", "Wesker", "Barry"};
std::array<std::array<char, 24>, kBases> g_labelText{};
std::array<std::array<std::uintptr_t, kBases>, 2> g_labelOriginal{};
std::array<std::string, kBases> g_labelShown;

void ApplyLabels(const std::array<std::string, kBases>& wanted) {
    if (!engine::Caps().hudNameTables) return;
    for (int b = 0; b < kBases; ++b) {
        const auto i = static_cast<std::size_t>(b);
        const auto label = g_labels.find(wanted[i]);
        const std::string text = wanted[i].empty() || label == g_labels.end() ? std::string() : label->second.substr(0, 23);
        if (text == g_labelShown[i]) continue;
        const auto ours = reinterpret_cast<std::uintptr_t>(g_labelText[i].data());
        for (std::size_t t = 0; t < std::size(kNameTables); ++t) {
            if (kBaseCharacter[b] >= kNameTableEntries[t]) continue;
            const std::uintptr_t entry = kNameTables[t] + static_cast<std::uintptr_t>(kBaseCharacter[b]) * 4;
            const auto current = ReadOr<std::uintptr_t>(entry, 0);
            if (text.empty()) {
                if (current == ours && g_labelOriginal[t][i]) SafeStore(entry, g_labelOriginal[t][i]);
                continue;
            }
            if (current != ours) {
                // Only over the game's own name.
                if (ReadCString(current, 16) != kGameNames[b]) {
                    RM_LOGW("hud names: the text name table %08X holds \"%s\", not %s; left alone", static_cast<unsigned>(kNameTables[t]),
                            ReadCString(current, 16).c_str(), kGameNames[b]);
                    continue;
                }
                g_labelOriginal[t][i] = current;
            }
        }
        if (!text.empty()) {
            std::array<char, 24> buffer{};
            std::memcpy(buffer.data(), text.c_str(), text.size());
            g_labelText[i] = buffer;
            for (std::size_t t = 0; t < std::size(kNameTables); ++t) {
                if (kBaseCharacter[b] < kNameTableEntries[t] && g_labelOriginal[t][i]) {
                    SafeStore(kNameTables[t] + static_cast<std::uintptr_t>(kBaseCharacter[b]) * 4, ours);
                }
            }
        }
        RM_LOGI("hud names: the text names say %s for %s", text.empty() ? "the game's" : text.c_str(), kGameNames[b]);
        g_labelShown[i] = text;
    }
}

// ---- the inventory's tabs (the tab name hook) ---------------------------------------------------
//
// Each listed player's unit and its name as text (null: the game's own for its character), read by the hook on the
// game's draw: atomics, the texts interned for the session (a handful of names).

constexpr int kTabPlayers = 4;
std::array<std::atomic<std::uintptr_t>, kTabPlayers> g_tabUnit{};
std::array<std::atomic<const char*>, kTabPlayers> g_tabText{};
std::array<std::uintptr_t, 8> g_gameNames{};  // the inventory table's own entries, read before any change
std::set<std::string> g_interned;
std::uintptr_t g_tabResume = re5::addr::kInventoryTabNameResume;
void* g_tabOriginal = nullptr;

const char* Intern(const std::string& text) {
    if (text.empty()) return nullptr;
    return g_interned.insert(text.substr(0, 23)).first->c_str();
}

// The name tab `tab` (0 the grid's player, 1 its partner) of inventory grid `grid` prints; `character` the game's index.
const char* __cdecl TabName(std::uint32_t character, std::uintptr_t grid, std::uint32_t tab) {
    const auto unit = ReadOr<std::uintptr_t>(grid + (tab ? re5::addr::kWpSlotPartner : re5::addr::kWpSlotOwner), 0);
    for (int k = 0; unit && k < kTabPlayers; ++k) {
        if (g_tabUnit[static_cast<std::size_t>(k)].load(std::memory_order_relaxed) != unit) continue;
        if (const char* text = g_tabText[static_cast<std::size_t>(k)].load(std::memory_order_relaxed)) return text;
        if (character < g_gameNames.size() && g_gameNames[character]) return reinterpret_cast<const char*>(g_gameNames[character]);
        break;
    }
    // As the game: the table's entry.
    return reinterpret_cast<const char*>(ReadOr<std::uintptr_t>(re5::addr::kInventoryNameTable + character * 4, g_gameNames[0]));
}

// At 0x00A70529, `mov ebp, [eax*4 + table]`: ebp takes TabName(eax, esi, ebx) instead; then on past the 7 bytes.
__declspec(naked) void TabNameDetour() {
    __asm {
        pushfd
        pushad
        push ebx
        push esi
        push eax
        call TabName
        add esp, 12
        mov [esp + 8], eax
        popad
        popfd
        jmp dword ptr [g_tabResume]
    }
}

// ---- the ring sprites --------------------------------------------------------------------------
//
// Each live cockpit's two rings: the ring whose player's name is in its base's spare spot shows that spot (the base's
// sprites, alive and dying, of that ring); every other name sprite the game's rect. Each sprite's own rect is kept the
// first time it is seen (the layouts' rects are the game's), and a rect already moved is known by the spare's.

std::map<std::uintptr_t, Box> g_spriteRects;  // sprite -> the game's rect
std::set<std::string> g_spriteTold;

Box Moved(const Box& r, int base, int sign) {
    const auto i = static_cast<std::size_t>(base);
    const Box& from = g_rects[i];
    const Box& to = g_spareRects[i];
    return {r.x0 + sign * (to.x0 - from.x0), r.y0 + sign * (to.y0 - from.y0), r.x1 + sign * (to.x1 - from.x1), r.y1 + sign * (to.y1 - from.y1)};
}

bool Inside(const Box& r, const Box& box) { return r.x0 >= box.x0 && r.x1 <= box.x1 && r.y0 >= box.y0 - 4 && r.y1 <= box.y1 + 4 && r.x1 > r.x0; }

// The sprite index of `ring`'s name for `character` in `state` (-1: none).
int NameSprite(int ring, int state, int character) {
    const auto rings = ReadOr<std::uintptr_t>(re5::addr::kCockpitNameSprites + static_cast<std::uintptr_t>(ring) * 4, 0);
    const auto states = rings ? ReadOr<std::uintptr_t>(rings + static_cast<std::uintptr_t>(state) * 4, 0) : 0;
    const int index = states ? ReadOr<std::int32_t>(states + static_cast<std::uintptr_t>(character) * 4, -1) : -1;
    return index >= 0 && index < re5::addr::kCockpitSpriteCount ? index : -1;
}

void UpdateRings(const std::vector<Player>& players, const Plan& plan, const std::vector<std::uintptr_t>& cockpits) {
    if (!engine::Caps().hudRingSprites) return;
    if (players.empty()) {
        g_spriteRects.clear();  // outside a match: the cockpits and their sprites may be gone
        return;
    }
    for (const std::uintptr_t cockpit : cockpits) {
        for (int ring = 0; ring < 2; ++ring) {
            const auto unit = ReadOr<std::uintptr_t>(cockpit + (ring ? re5::addr::kCockpitPartner : re5::addr::kCockpitPlayer), 0);
            int spareBase = -1;
            for (std::size_t k = 0; unit && k < players.size(); ++k) {
                if (players[k].unit != unit || !plan.useSpare[k]) continue;
                const int base = BaseOfCharacter(players[k].character);
                if (base >= 0 && Shown(kBases + base, plan.spare[static_cast<std::size_t>(base)])) spareBase = base;
            }
            for (int base = 0; base < kBases; ++base) {
                if (!g_boxListed[static_cast<std::size_t>(kBases + base)]) continue;
                for (int state = 0; state < 2; ++state) {
                    const int index = NameSprite(ring, state, kBaseCharacter[base]);
                    const auto sprite = index < 0 ? 0 : ReadOr<std::uintptr_t>(cockpit + re5::addr::kCockpitSprites + static_cast<std::uintptr_t>(index) * 4, 0);
                    Box current;
                    if (!sprite || !SafeRead(sprite + re5::addr::kSpriteImageRect, current)) continue;
                    auto known = g_spriteRects.find(sprite);
                    if (known == g_spriteRects.end()) {
                        Box game = current;
                        if (!Inside(current, g_boxes[static_cast<std::size_t>(base)])) {
                            game = Moved(current, base, -1);  // left moved by an earlier match's run
                            if (!Inside(current, g_boxes[static_cast<std::size_t>(kBases + base)]) || !Inside(game, g_boxes[static_cast<std::size_t>(base)])) {
                                const std::string what = std::string(kBaseNames[base]) + std::to_string(index);
                                if (g_spriteTold.insert(what).second) {
                                    RM_LOGW("hud names: cockpit sprite %d (%s's name) has the rect (%d,%d)-(%d,%d), not the game's; left alone", index,
                                            kBaseNames[base], current.x0, current.y0, current.x1, current.y1);
                                }
                                continue;
                            }
                        }
                        known = g_spriteRects.emplace(sprite, game).first;
                    }
                    const Box want = base == spareBase ? Moved(known->second, base, 1) : known->second;
                    if (want == current) continue;
                    if (SafeStore(sprite + re5::addr::kSpriteImageRect, want) && state == 0) {
                        RM_LOGI("hud names: cockpit %08X, %s ring: %s's name from %s", static_cast<unsigned>(cockpit), ring ? "the partner's" : "its player's",
                                kBaseNames[base], base == spareBase ? "the spare spot" : "its own box");
                    }
                }
            }
        }
    }
}

}  // namespace

void SetDirectory(const std::filesystem::path& dir) {
    std::lock_guard lock(g_mutex);
    g_dir = dir;
}

void SetPlayers(const std::vector<Player>& players, std::uintptr_t cockpit0, std::uintptr_t cockpit1,
                const std::vector<std::uintptr_t>& liveCockpits) {
    std::lock_guard lock(g_mutex);
    if (!g_loaded) LoadConfig();
    std::vector<PlanUnit> units;
    for (const Player& p : players) units.push_back({p.character, p.name});
    const Plan plan = PlanNames(units, g_spareRules);
    static std::string lastPlan;
    std::string described;
    for (int b = 0; b < kBases; ++b) {
        const auto i = static_cast<std::size_t>(b);
        g_wanted[i] = plan.main[i];
        g_wanted[static_cast<std::size_t>(kBases + b)] = plan.spare[i];
        if (!plan.main[i].empty() || !plan.spare[i].empty()) {
            described += " " + std::string(kBaseNames[b]) + "=" + (plan.main[i].empty() ? "game's" : plan.main[i]);
            if (!plan.spare[i].empty()) described += "+" + plan.spare[i];
        }
    }
    if (described != lastPlan) {
        RM_LOGI("hud names: the boxes:%s", described.empty() ? " the game's" : described.c_str());
        lastPlan = described;
    }
    g_roots.clear();
    for (const std::uintptr_t cockpit : {cockpit0, cockpit1}) {
        if (cockpit) g_roots.push_back(cockpit);
    }
    if (engine::Caps().hudRingSprites && !players.empty()) {
        for (const std::uintptr_t cockpit : liveCockpits) {
            for (int ring = 0; ring < 2; ++ring) {
                for (int b = 0; b < kBases; ++b) {
                    const int index = NameSprite(ring, 0, kBaseCharacter[b]);
                    const auto sprite = index < 0 ? 0 : ReadOr<std::uintptr_t>(cockpit + re5::addr::kCockpitSprites + static_cast<std::uintptr_t>(index) * 4, 0);
                    if (sprite && std::find(g_roots.begin(), g_roots.end(), sprite) == g_roots.end()) g_roots.push_back(sprite);
                }
            }
        }
    }
    if (!g_configOk) return;
    ApplyLabels(plan.main);
    for (int k = 0; k < kTabPlayers; ++k) {
        const auto i = static_cast<std::size_t>(k);
        const bool listed = static_cast<std::size_t>(k) < players.size();
        g_tabText[i].store(listed ? Intern(players[i].label) : nullptr, std::memory_order_relaxed);
        g_tabUnit[i].store(listed ? players[i].unit : 0, std::memory_order_relaxed);
    }
    UpdateRings(players, plan, liveCockpits);
}

bool InstallTabHook() {
    if (!engine::Caps().hudTabNames) {
        RM_LOGW("hud names: the inventory's tab code is not the one expected; its tabs keep the table's names");
        return false;
    }
    for (std::size_t c = 0; c < g_gameNames.size(); ++c) {
        g_gameNames[c] = ReadOr<std::uintptr_t>(re5::addr::kInventoryNameTable + c * 4, 0);
    }
    const MH_STATUS status = latehooks::Queue(re5::addr::kFnInventoryTabName, reinterpret_cast<void*>(&TabNameDetour), &g_tabOriginal,
                                              "inventory tab name");
    if (status != MH_OK) {
        RM_LOGE("hud names: hook inventory tab name at 0x%08X failed: %s", static_cast<unsigned>(re5::addr::kFnInventoryTabName),
                MH_StatusToString(status));
        return false;
    }
    RM_LOGI("hud names: the inventory tab name hook queued");
    return true;
}

bool HasName(const std::string& character) {
    std::lock_guard lock(g_mutex);
    if (!g_loaded) LoadConfig();
    return g_names.count(character) != 0 || g_labels.count(character) != 0;
}

std::string Label(const std::string& character) {
    std::lock_guard lock(g_mutex);
    if (!g_loaded) LoadConfig();
    const auto it = g_labels.find(character);
    return it != g_labels.end() ? it->second : std::string();
}

void Probe() {
    std::lock_guard lock(g_mutex);
    g_probe = true;
    g_lastSearch = 0;
    for (const Target& t : g_targets) {
        std::string boxes;
        for (int b = 0; b < kBoxes; ++b) {
            if (SheetOfBox(b) == t.sheet && g_boxListed[static_cast<std::size_t>(b)]) {
                boxes += " " + BoxName(b) + "=" + (t.applied[static_cast<std::size_t>(b)].empty() ? "-" : t.applied[static_cast<std::size_t>(b)]);
            }
        }
        RM_LOGW("hud names probe: target %s:%s", t.path.c_str(), boxes.c_str());
    }
}

void LabPut(const std::string& pathPart, int x, int y, const std::filesystem::path& png) {
    std::lock_guard lock(g_mutex);
    g_labRequests.push_back({pathPart, x, y, png});
    g_lastSearch = 0;  // look again now
}

void LabRestore() {
    std::lock_guard lock(g_mutex);
    g_labRestore = true;
    g_labRequests.clear();
}

void ProbeFrom(std::uintptr_t object) {
    std::thread([object] { Search({object}, true); }).detach();
}

void OnDraw(IDirect3DDevice9* device) {
    if (!device) return;
    std::lock_guard lock(g_mutex);
    if (!g_loaded) LoadConfig();
    if (!g_configOk) return;
    if (g_foundReady) {
        g_foundReady = false;
        TakeFound();
    }
    // The game's texture may have gone (its rTexture no longer holds it): forget it. Once a second.
    static DWORD lastCheck = 0;
    const DWORD tick = GetTickCount();
    const bool check = tick - lastCheck >= 1000;
    if (check) lastCheck = tick;
    for (auto it = g_targets.begin(); it != g_targets.end();) {
        if (check && D3DTextureOf(it->resource) != it->texture) {
            RM_LOGW("hud names: %s went away", it->path.c_str());
            Forget(*it);
            it = g_targets.erase(it);
        } else {
            ++it;
        }
    }
    RunLab();
    const bool any = std::any_of(g_wanted.begin(), g_wanted.end(), [](const std::string& w) { return !w.empty(); }) || !g_labRequests.empty();
    // Looked for (on a worker) while a name is wanted and a wanted name's texture is not found, at most every 10 s (cp03,
    // cp05 and cp26 are found together; a sheet nobody's name is in need not be).
    bool missing = !g_labRequests.empty();
    for (int b = 0; b < kBoxes && !missing; ++b) {
        if (g_wanted[static_cast<std::size_t>(b)].empty()) continue;
        missing = std::none_of(g_targets.begin(), g_targets.end(), [b](const Target& t) { return t.sheet == SheetOfBox(b); });
    }
    if ((any || g_probe) && (missing || g_probe) && !g_searching.load() && !g_roots.empty()) {
        const DWORD now = GetTickCount();
        if (!g_lastSearch || now - g_lastSearch >= 10000) {
            g_lastSearch = now;
            g_searching = true;
            std::vector<std::uintptr_t> roots = g_roots;
            const bool log = g_probe;
            g_probe = false;
            std::thread([roots = std::move(roots), log] {
                Search(roots, log);
                g_searching = false;
            }).detach();
        }
    }
    for (Target& t : g_targets) Apply(t, g_wanted);
}

}  // namespace rmre5::hudnames
