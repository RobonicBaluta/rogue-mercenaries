#include "portraits.h"

#include <windows.h>

#include <d3d9.h>
#include <wincodec.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "log.h"
#include "map_capture.h"
#include "rm/inflate.h"
#include "rm/common.h"
#include "rm/dxt.h"

namespace rmre5::portraits {
namespace {

// The bust of each costume slot: 0..9 as the game's character select shows them (its strip is in
// slot order), 10..17 matched to the class and model each slot loads in a match.
struct Bust {
    const wchar_t* archive;
    const char* entry;
};
constexpr std::array<Bust, 18> kBusts = {{
    {L"MerceResource", "id\\jpn\\versus\\versus_17_360_NOMIP_BM"},    // 0 Chris BSAA
    {L"MerceResource", "id\\jpn\\versus\\versus_18_360_NOMIP_BM"},    // 1 Chris Safari
    {L"MerceResource", "id\\jpn\\versus\\versus_19_360_NOMIP_BM"},    // 2 Chris S.T.A.R.S.
    {L"MerceResource", "id\\jpn\\versus\\versus_20_360_NOMIP_BM"},    // 3 Sheva BSAA
    {L"MerceResource", "id\\jpn\\versus\\versus_24_360_NOMIP_BM"},    // 4 Sheva Clubbin'
    {L"MerceResource", "id\\jpn\\versus\\versus_23_360_NOMIP_BM"},    // 5 Sheva Tribal
    {L"MerceResource", "id\\jpn\\versus\\versus_25_360_NOMIP_BM"},    // 6 Jill BSAA
    {L"MerceResource", "id\\jpn\\versus\\versus_26_360_NOMIP_BM"},    // 7 Jill Battle Suit
    {L"MerceResource", "id\\jpn\\versus\\versus_27_360_NOMIP_BM"},    // 8 Wesker Midnight
    {L"MerceResource", "id\\jpn\\versus\\versus_28_360_NOMIP_BM"},    // 9 Wesker S.T.A.R.S.
    {L"Merce2Resource", "id\\jpn\\merce_dc\\versus_18_360_NOMIP_BM"},  // 10 Chris Heavy Metal
    {L"Merce2Resource", "id\\jpn\\merce_dc\\versus_20_360_NOMIP_BM"},  // 11 Sheva Fairy Tale (uPl01ShebaCos4)
    {L"Merce2Resource", "id\\jpn\\merce_dc\\versus_21_360_NOMIP_BM"},  // 12 Josh
    {L"Merce2Resource", "id\\jpn\\merce_dc\\versus_22_360_NOMIP_BM"},  // 13 Excella
    {L"Merce2Resource", "id\\jpn\\merce_dc\\versus_17_360_NOMIP_BM"},  // 14 Chris Warrior
    {L"Merce2Resource", "id\\jpn\\merce_dc\\versus_19_360_NOMIP_BM"},  // 15 Sheva Business (uPl01ShebaCos3)
    {L"Merce2Resource", "id\\jpn\\merce_dc\\versus_23_360_NOMIP_BM"},  // 16 Barry
    {L"Merce2Resource", "id\\jpn\\merce_dc\\versus_24_360_NOMIP_BM"},  // 17 Rebecca
}};

constexpr std::uint32_t kTextureType = 0x241F5DEB;  // rTexture
constexpr std::size_t kMaxTexture = 8u << 20;

std::filesystem::path g_archiveDir;
IDirect3DDevice9* g_device = nullptr;
std::map<int, Portrait> g_cache;  // texture 0: tried and failed
std::mutex g_modMutex;
std::map<int, ModPortrait> g_mods;  // mod skins' pictures by slot

// One resource of an MT Framework archive: "ARC\0", u16 version, u16 count, then per entry a
// 64-byte name, u32 type, u32 packed size, u32 size (low 24 bits), u32 offset; zlib data.
bool ReadEntry(const std::filesystem::path& file, const char* name, std::vector<std::uint8_t>& out) {
    std::ifstream in(file, std::ios::binary);
    char header[8] = {};
    if (!in.read(header, sizeof(header)) || std::memcmp(header, "ARC\0", 4) != 0) return false;
    std::uint16_t count = 0;
    std::memcpy(&count, header + 6, 2);
    for (std::uint16_t i = 0; i < count; ++i) {
        char record[80] = {};
        if (!in.read(record, sizeof(record))) return false;
        std::uint32_t type = 0, packed = 0, size = 0, offset = 0;
        std::memcpy(&type, record + 64, 4);
        std::memcpy(&packed, record + 68, 4);
        std::memcpy(&size, record + 72, 4);
        std::memcpy(&offset, record + 76, 4);
        if (type != kTextureType || std::strncmp(record, name, 64) != 0) continue;
        if (packed == 0 || packed > kMaxTexture) return false;
        std::vector<std::uint8_t> data(packed);
        in.seekg(offset);
        if (!in.read(reinterpret_cast<char*>(data.data()), static_cast<std::streamsize>(packed))) return false;
        return rm::ZlibInflate(data.data(), data.size(), out, kMaxTexture) && out.size() == (size & 0x00FFFFFFu);
    }
    return false;
}

// TEX version 0x70: u16 width at +0xC, height at +0xE, the format's FourCC at +0x14 (DXT1, DXT3,
// DXT5), the pixel data offset at +0x28; NOMIP textures have one level.
IDirect3DTexture9* CreateTexture(IDirect3DDevice9* device, const std::vector<std::uint8_t>& tex, int& width, int& height) {
    if (tex.size() < 0x2C || std::memcmp(tex.data(), "TEX\0", 4) != 0) return nullptr;
    std::uint16_t w = 0, h = 0;
    std::uint32_t fourcc = 0, start = 0;
    std::memcpy(&w, tex.data() + 0x0C, 2);
    std::memcpy(&h, tex.data() + 0x0E, 2);
    std::memcpy(&fourcc, tex.data() + 0x14, 4);
    std::memcpy(&start, tex.data() + 0x28, 4);
    const std::size_t blockBytes = fourcc == MAKEFOURCC('D', 'X', 'T', '1') ? 8 : 16;
    if ((fourcc != MAKEFOURCC('D', 'X', 'T', '1') && fourcc != MAKEFOURCC('D', 'X', 'T', '3') && fourcc != MAKEFOURCC('D', 'X', 'T', '5')) ||
        w == 0 || h == 0) {
        return nullptr;
    }
    const std::size_t rowBytes = (static_cast<std::size_t>(w) + 3) / 4 * blockBytes;
    const std::size_t rows = (static_cast<std::size_t>(h) + 3) / 4;
    if (start > tex.size() || tex.size() - start < rowBytes * rows) return nullptr;
    IDirect3DTexture9* texture = nullptr;
    if (FAILED(device->CreateTexture(w, h, 1, 0, static_cast<D3DFORMAT>(fourcc), D3DPOOL_MANAGED, &texture, nullptr))) return nullptr;
    D3DLOCKED_RECT locked{};
    if (FAILED(texture->LockRect(0, &locked, nullptr, 0))) {
        texture->Release();
        return nullptr;
    }
    for (std::size_t r = 0; r < rows; ++r) {
        std::memcpy(static_cast<unsigned char*>(locked.pBits) + r * static_cast<std::size_t>(locked.Pitch), tex.data() + start + r * rowBytes, rowBytes);
    }
    texture->UnlockRect(0);
    width = w;
    height = h;
    return texture;
}

// An image's region (WIC: jpg, png, ...) as an A8R8G8B8 texture, or DXT5 with `dxt5` when its sides are multiples of 4
// (else, or if the device refuses DXT5, A8R8G8B8); at most 2048 a side, shown at most 512.
IDirect3DTexture9* ImageTexture(IDirect3DDevice9* device, const ModPortrait& src, int& width, int& height, bool dxt5 = false) {
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IWICImagingFactory* factory = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* converter = nullptr;
    UINT w = 0, h = 0;
    std::vector<unsigned char> pixels;
    WICRect rect{};
    bool ok = SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
              SUCCEEDED(factory->CreateDecoderFromFilename(src.file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) &&
              SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
              SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                              WICBitmapPaletteTypeCustom)) &&
              SUCCEEDED(converter->GetSize(&w, &h)) && w > 0 && h > 0;
    if (ok) {
        rect = {0, 0, static_cast<INT>(w), static_cast<INT>(h)};
        if (src.crop[2] > 0 && src.crop[3] > 0) {
            rect.X = std::min<INT>(src.crop[0], static_cast<INT>(w) - 1);
            rect.Y = std::min<INT>(src.crop[1], static_cast<INT>(h) - 1);
            rect.Width = std::min<INT>(src.crop[2], static_cast<INT>(w) - rect.X);
            rect.Height = std::min<INT>(src.crop[3], static_cast<INT>(h) - rect.Y);
        }
        ok = rect.Width > 0 && rect.Height > 0 && rect.Width <= 2048 && rect.Height <= 2048;
    }
    if (ok) {
        pixels.resize(static_cast<std::size_t>(rect.Width) * rect.Height * 4);
        ok = SUCCEEDED(converter->CopyPixels(&rect, static_cast<UINT>(rect.Width) * 4, static_cast<UINT>(pixels.size()), pixels.data()));
    }
    if (converter) converter->Release();
    if (frame) frame->Release();
    if (decoder) decoder->Release();
    if (factory) factory->Release();
    if (SUCCEEDED(init)) CoUninitialize();
    if (!ok) return nullptr;
    // At most 512 a side (the menus show none bigger): a tester's 1920x1920 costume picture took 14.7 MB of the game's 2 GB
    // (its exe is not large-address-aware), and the game stops with "ERR08 : Memory overrun" when a Direct3D allocation
    // fails (0x0045B3F0: E_OUTOFMEMORY or D3DERR_OUTOFVIDEOMEMORY; their logs, 2026-12-02). Averaged down, colour and alpha.
    constexpr INT kMaxSide = 512;
    if (rect.Width > kMaxSide || rect.Height > kMaxSide) {
        const double k = static_cast<double>(kMaxSide) / std::max(rect.Width, rect.Height);
        const INT w2 = std::max<INT>(1, static_cast<INT>(rect.Width * k)), h2 = std::max<INT>(1, static_cast<INT>(rect.Height * k));
        std::vector<std::uint8_t> shrunk(static_cast<std::size_t>(w2) * h2 * 4);
        for (INT y = 0; y < h2; ++y) {
            const INT y0 = y * rect.Height / h2, y1 = std::max(y0 + 1, (y + 1) * rect.Height / h2);
            for (INT x = 0; x < w2; ++x) {
                const INT x0 = x * rect.Width / w2, x1 = std::max(x0 + 1, (x + 1) * rect.Width / w2);
                std::uint32_t sum[4] = {0, 0, 0, 0};
                for (INT sy = y0; sy < y1; ++sy) {
                    const std::uint8_t* row = pixels.data() + (static_cast<std::size_t>(sy) * rect.Width + x0) * 4;
                    for (INT sx = x0; sx < x1; ++sx, row += 4) {
                        for (int c = 0; c < 4; ++c) sum[c] += row[c];
                    }
                }
                const std::uint32_t n = static_cast<std::uint32_t>((y1 - y0) * (x1 - x0));
                std::uint8_t* out = shrunk.data() + (static_cast<std::size_t>(y) * w2 + x) * 4;
                for (int c = 0; c < 4; ++c) out[c] = static_cast<std::uint8_t>(sum[c] / n);
            }
        }
        pixels = std::move(shrunk);
        rect.Width = w2;
        rect.Height = h2;
    }
    IDirect3DTexture9* texture = nullptr;
    // A skin's picture as DXT5, as the game keeps its own busts (MrPatriot's portraits, 2026-12-07: 28 of them, 512 square,
    // 1 MB each at 32 bits, and every one a menu showed stays loaded): a quarter of the memory.
    if (dxt5 && rect.Width % 4 == 0 && rect.Height % 4 == 0) {
        std::vector<rm::dxt::Rgba> rgba(static_cast<std::size_t>(rect.Width) * static_cast<std::size_t>(rect.Height));
        for (std::size_t i = 0; i < rgba.size(); ++i) {
            const std::uint8_t* bgra = pixels.data() + i * 4;
            rgba[i] = {bgra[2], bgra[1], bgra[0], bgra[3]};
        }
        const std::vector<std::uint8_t> blocks = rm::dxt::CompressDxt5(rgba, rect.Width, rect.Height);
        const std::size_t rowBytes = static_cast<std::size_t>(rect.Width / 4) * 16;
        if (!blocks.empty() &&
            SUCCEEDED(device->CreateTexture(rect.Width, rect.Height, 1, 0, D3DFMT_DXT5, D3DPOOL_MANAGED, &texture, nullptr))) {
            D3DLOCKED_RECT locked{};
            if (SUCCEEDED(texture->LockRect(0, &locked, nullptr, 0))) {
                for (std::size_t r = 0; r < static_cast<std::size_t>(rect.Height / 4); ++r) {
                    std::memcpy(static_cast<unsigned char*>(locked.pBits) + r * static_cast<std::size_t>(locked.Pitch), blocks.data() + r * rowBytes,
                                rowBytes);
                }
                texture->UnlockRect(0);
                width = rect.Width;
                height = rect.Height;
                return texture;
            }
            texture->Release();
            texture = nullptr;
        }
    }
    if (FAILED(device->CreateTexture(rect.Width, rect.Height, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, nullptr))) return nullptr;
    D3DLOCKED_RECT locked{};
    if (FAILED(texture->LockRect(0, &locked, nullptr, 0))) {
        texture->Release();
        return nullptr;
    }
    for (INT y = 0; y < rect.Height; ++y) {
        std::memcpy(static_cast<unsigned char*>(locked.pBits) + static_cast<std::size_t>(y) * locked.Pitch,
                    pixels.data() + static_cast<std::size_t>(y) * rect.Width * 4, static_cast<std::size_t>(rect.Width) * 4);
    }
    texture->UnlockRect(0);
    width = rect.Width;
    height = rect.Height;
    return texture;
}

Portrait LoadMod(IDirect3DDevice9* device, int slot) {
    ModPortrait src;
    {
        std::lock_guard lock(g_modMutex);
        const auto it = g_mods.find(slot);
        if (it == g_mods.end()) return {};
        src = it->second;
    }
    Portrait p;
    IDirect3DTexture9* texture = nullptr;
    if (!src.entry.empty()) {
        std::vector<std::uint8_t> tex;
        if (ReadEntry(src.file, src.entry.c_str(), tex)) texture = CreateTexture(device, tex, p.width, p.height);
    } else {
        texture = ImageTexture(device, src, p.width, p.height, true);
    }
    if (!texture) {
        RM_LOGW("portraits: mod picture %d not read from %s%s%s", slot, rm::PathText(src.file).c_str(), src.entry.empty() ? "" : " ",
                src.entry.c_str());
        return {};
    }
    p.texture = reinterpret_cast<unsigned long long>(texture);
    D3DSURFACE_DESC desc{};
    const bool dxt = SUCCEEDED(texture->GetLevelDesc(0, &desc)) && (desc.Format == D3DFMT_DXT5 || desc.Format == D3DFMT_DXT1);
    RM_LOGI("portraits: mod picture %d loaded (%dx%d%s) from %s", slot, p.width, p.height, dxt ? ", DXT" : ", 32-bit",
            rm::PathText(src.file).c_str());
    return p;
}

Portrait Load(IDirect3DDevice9* device, int costume) {
    const Bust& bust = kBusts[static_cast<std::size_t>(costume)];
    const auto archive = g_archiveDir / (std::wstring(bust.archive) + L".arc");
    std::vector<std::uint8_t> tex;
    if (!ReadEntry(archive, bust.entry, tex)) {
        RM_LOGW("portraits: costume %d: %s not read from %s", costume, bust.entry, rm::PathText(archive).c_str());
        return {};
    }
    Portrait p;
    IDirect3DTexture9* texture = CreateTexture(device, tex, p.width, p.height);
    if (!texture) {
        RM_LOGW("portraits: costume %d: %s is not a texture this device takes", costume, bust.entry);
        return {};
    }
    p.texture = reinterpret_cast<unsigned long long>(texture);
    RM_LOGI("portraits: costume %d loaded (%dx%d)", costume, p.width, p.height);
    return p;
}

}  // namespace

unsigned long long ItemSheet(IDirect3DDevice9* device, const std::string& entry, int& width, int& height) {
    static IDirect3DTexture9* sheet = nullptr;
    static bool tried = false;
    static int w = 0, h = 0;
    if (!tried && device && !entry.empty()) {
        tried = true;
        std::vector<std::uint8_t> tex;
        const auto archive = g_archiveDir / L"ShopResource.arc";
        if (!ReadEntry(archive, entry.c_str(), tex)) {
            RM_LOGW("portraits: the item picture sheet %s not read from %s", entry.c_str(), rm::PathText(archive).c_str());
        } else if ((sheet = CreateTexture(device, tex, w, h)) != nullptr) {
            RM_LOGI("portraits: the menus' copy of the item picture sheet read (%dx%d)", w, h);
        } else {
            RM_LOGW("portraits: the item picture sheet %s is not a texture the mod reads", entry.c_str());
        }
    }
    width = w;
    height = h;
    return reinterpret_cast<unsigned long long>(sheet);
}

void SetGameDirectory(const std::filesystem::path& gameDir) { g_archiveDir = gameDir / L"nativePC_MT" / L"Image" / L"Archive"; }

bool ReadTextureRegion(const std::filesystem::path& archive, const std::string& entry, int x0, int y0, int width, int height,
                       std::vector<std::uint8_t>& rgba, int& textureWidth, int& textureHeight) {
    std::vector<std::uint8_t> tex;
    if (width <= 0 || height <= 0 || x0 < 0 || y0 < 0 || !ReadEntry(archive, entry.c_str(), tex)) return false;
    if (tex.size() < 0x2C || std::memcmp(tex.data(), "TEX", 4) != 0) return false;
    std::uint16_t w = 0, h = 0;
    std::uint32_t fourcc = 0, start = 0;
    std::memcpy(&w, tex.data() + 0x0C, 2);
    std::memcpy(&h, tex.data() + 0x0E, 2);
    std::memcpy(&fourcc, tex.data() + 0x14, 4);
    std::memcpy(&start, tex.data() + 0x28, 4);  // the first level's offset (a mod's sheet may have more levels after it)
    const bool dxt1 = fourcc == MAKEFOURCC('D', 'X', 'T', '1');
    if (!dxt1 && fourcc != MAKEFOURCC('D', 'X', 'T', '5')) return false;
    if (x0 + width > w || y0 + height > h) return false;
    const std::size_t blockBytes = dxt1 ? 8 : 16;
    const std::size_t across = (static_cast<std::size_t>(w) + 3) / 4;
    const std::size_t rows = (static_cast<std::size_t>(h) + 3) / 4;
    if (start > tex.size() || tex.size() - start < across * rows * blockBytes) return false;
    rgba.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4, 0);
    for (int by = y0 / 4; by <= (y0 + height - 1) / 4; ++by) {
        for (int bx = x0 / 4; bx <= (x0 + width - 1) / 4; ++bx) {
            const std::uint8_t* block = tex.data() + start + (static_cast<std::size_t>(by) * across + static_cast<std::size_t>(bx)) * blockBytes;
            const rm::dxt::Texels t = dxt1 ? rm::dxt::DecodeDxt1(block) : rm::dxt::DecodeDxt5(block);
            for (int i = 0; i < 16; ++i) {
                const int x = bx * 4 + i % 4 - x0, y = by * 4 + i / 4 - y0;
                if (x < 0 || y < 0 || x >= width || y >= height) continue;
                const rm::dxt::Rgba c = t[static_cast<std::size_t>(i)];
                std::uint8_t* out = rgba.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4;
                out[0] = c.r;
                out[1] = c.g;
                out[2] = c.b;
                out[3] = c.a;
            }
        }
    }
    textureWidth = w;
    textureHeight = h;
    return true;
}

void SetModPortrait(int slot, ModPortrait source) {
    std::lock_guard lock(g_modMutex);
    auto& current = g_mods[slot];
    if (current.file == source.file && current.entry == source.entry && current.crop == source.crop) return;
    current = std::move(source);
    g_cache.erase(slot);  // read again (the render thread holds no other reference to it)
}

Portrait Get(IDirect3DDevice9* device, int costume) {
    if (device && costume >= kModPortraitBase) {
        if (device != g_device) {
            g_cache.clear();
            g_device = device;
        }
        auto it = g_cache.find(costume);
        if (it == g_cache.end()) it = g_cache.emplace(costume, LoadMod(device, costume)).first;
        return it->second;
    }
    if (!device || costume < 0 || costume >= static_cast<int>(kBusts.size())) return {};
    if (device != g_device) {  // a new device: the old one's textures went with it (not released)
        g_cache.clear();
        g_device = device;
    }
    auto it = g_cache.find(costume);
    if (it == g_cache.end()) it = g_cache.emplace(costume, Load(device, costume)).first;
    return it->second;
}

// A map's picture (stage_pictures.h, 2026-11-29): the texture configs/map_pictures.json names for it, each read once a
// device (by its archive and entry; a failed read is remembered too).
std::map<std::string, Portrait> g_stageTextures;  // texture 0: tried and failed
IDirect3DDevice9* g_stageDevice = nullptr;

// A map the game has no picture for: the one the mod took from the player's own game (map_capture, map_picture.h),
// already at the pictures' shape. Its file is looked at again every 2 s, so a picture taken this session shows at once.
struct CapturedStage {
    Portrait picture;
    DWORD checkedAt = 0;
    std::filesystem::file_time_type stamp{};
};
std::map<int, CapturedStage> g_captured;

StagePicture Captured(IDirect3DDevice9* device, int stage) {
    const auto file = map_capture::File(stage);
    if (file.empty()) return {};
    CapturedStage& c = g_captured[stage];
    const DWORD now = GetTickCount();
    if (!c.checkedAt || now - c.checkedAt >= 2000) {
        c.checkedAt = now ? now : 1;
        std::error_code ec;
        const auto stamp = std::filesystem::last_write_time(file, ec);
        if (!ec && (!c.picture.texture || stamp != c.stamp)) {
            ModPortrait src;
            src.file = file;
            int w = 0, h = 0;
            if (IDirect3DTexture9* texture = ImageTexture(device, src, w, h)) {
                if (c.picture.texture) reinterpret_cast<IDirect3DTexture9*>(c.picture.texture)->Release();
                c.picture = {reinterpret_cast<unsigned long long>(texture), w, h};
                c.stamp = stamp;
                RM_LOGI("portraits: stage %d shows the picture taken from the game (%dx%d)", stage, w, h);
            }
        }
    }
    if (!c.picture.texture) return {};
    return {c.picture.texture, 0.0f, 0.0f, 1.0f, 1.0f};
}

// A fan-made map's own picture, or one of the mod's for a map the game has none of (map_pictures.json "file"): set as the
// game starts, before any is drawn, and not changed after.
struct MapPicture {
    std::filesystem::path file;
    std::string credit;
};
std::map<int, MapPicture> g_mapPictures;

void SetMapPicture(int key, const std::filesystem::path& file, const std::string& credit) { g_mapPictures[key] = {file, credit}; }
bool HasMapPicture(int key) {
    const auto it = g_mapPictures.find(key);
    return it != g_mapPictures.end() && !it->second.file.empty();
}
const std::string& MapCredit(int key) {
    static const std::string none;
    const auto it = g_mapPictures.find(key);
    return it == g_mapPictures.end() ? none : it->second.credit;
}

StagePicture Stage(IDirect3DDevice9* device, int stage) {
    if (!device || stage < 0) return {};
    if (device != g_stageDevice) {
        g_stageTextures.clear();
        g_captured.clear();
        g_stageDevice = device;
    }
    const auto source = StagePictureFor(stage);
    if (!source && HasMapPicture(stage)) {
        const std::filesystem::path& file = g_mapPictures[stage].file;
        const std::string name = "map|" + std::to_string(stage);
        auto it = g_stageTextures.find(name);
        if (it == g_stageTextures.end()) {
            Portrait p;
            ModPortrait src;
            src.file = file;
            if (IDirect3DTexture9* texture = ImageTexture(device, src, p.width, p.height)) {
                p.texture = reinterpret_cast<unsigned long long>(texture);
                RM_LOGI("portraits: map %d shows %s (%dx%d)", stage, rm::PathText(file.filename()).c_str(), p.width, p.height);
            } else {
                RM_LOGW("portraits: map %d: %s could not be read", stage, rm::PathText(file).c_str());
            }
            it = g_stageTextures.emplace(name, p).first;
        }
        if (it->second.texture) return {it->second.texture, 0.0f, 0.0f, 1.0f, 1.0f};
    }
    if (!source) return Captured(device, stage);
    const std::string key = rm::PathText(source->archive) + "|" + source->entry;
    auto it = g_stageTextures.find(key);
    if (it == g_stageTextures.end()) {
        const auto archive = g_archiveDir / source->archive;
        std::vector<std::uint8_t> tex;
        Portrait p;
        if (!ReadEntry(archive, source->entry.c_str(), tex)) {
            RM_LOGW("portraits: stage %d: %s not read from %s", stage, source->entry.c_str(), rm::PathText(archive).c_str());
        } else if (IDirect3DTexture9* texture = CreateTexture(device, tex, p.width, p.height)) {
            p.texture = reinterpret_cast<unsigned long long>(texture);
            RM_LOGI("portraits: %s loaded for stage %d (%dx%d)", source->entry.c_str(), stage, p.width, p.height);
            if (p.width != source->textureWidth || p.height != source->textureHeight) {
                RM_LOGW("portraits: stage %d: %s is %dx%d, map_pictures.json chose its box on %dx%d (the same share is shown)", stage,
                        source->entry.c_str(), p.width, p.height, source->textureWidth, source->textureHeight);
            }
        } else {
            RM_LOGW("portraits: stage %d: %s is not a texture this device takes", stage, source->entry.c_str());
        }
        it = g_stageTextures.emplace(key, p).first;
    }
    if (!it->second.texture) return Captured(device, stage);
    const StagePictureUv uv = StagePictureArea(*source);
    return {it->second.texture, uv.u0, uv.v0, uv.u1, uv.v1};
}

StagePicture ArchivePicture(IDirect3DDevice9* device, const std::string& archive, const std::string& entry, const int rect[4], int width,
                            int height) {
    if (!device || archive.empty() || entry.empty() || width <= 0 || height <= 0) return {};
    if (device != g_stageDevice) {
        g_stageTextures.clear();
        g_captured.clear();
        g_stageDevice = device;
    }
    const std::string key = archive + "|" + entry;
    auto it = g_stageTextures.find(key);
    if (it == g_stageTextures.end()) {
        const auto file = g_archiveDir / archive;  // ASCII names (configs/achievements.json)
        std::vector<std::uint8_t> tex;
        Portrait p;
        if (!ReadEntry(file, entry.c_str(), tex)) {
            RM_LOGW("portraits: a look's picture: %s not read from %s", entry.c_str(), rm::PathText(file).c_str());
        } else if (IDirect3DTexture9* texture = CreateTexture(device, tex, p.width, p.height)) {
            p.texture = reinterpret_cast<unsigned long long>(texture);
            RM_LOGI("portraits: %s loaded for a look (%dx%d)", entry.c_str(), p.width, p.height);
        } else {
            RM_LOGW("portraits: a look's picture: %s is not a texture this device takes", entry.c_str());
        }
        it = g_stageTextures.emplace(key, p).first;
    }
    if (!it->second.texture) return {};
    const float w = static_cast<float>(width), h = static_cast<float>(height);
    return {it->second.texture, rect[0] / w, rect[1] / h, rect[2] / w, rect[3] / h};
}

void LoadStagePictures(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        RM_LOGW("portraits: %s not found: maps show the pictures taken from the game", rm::PathText(file).c_str());
        return;
    }
    nlohmann::json doc;
    try {
        in >> doc;
    } catch (const std::exception& e) {
        RM_LOGW("portraits: %s: %s", rm::PathText(file).c_str(), e.what());
        return;
    }
    std::vector<std::string> errors;
    StagePictureTable table = ParseStagePictures(doc, &errors);
    for (const auto& e : errors) RM_LOGW("portraits: %s", e.c_str());
    RM_LOGI("portraits: map pictures for %zu maps (%zu left out)", table.size(), errors.size());
    for (auto it = table.begin(); it != table.end();) {
        if (it->second.file.empty()) {
            ++it;
            continue;
        }
        SetMapPicture(it->first, file.parent_path() / L"map_pictures" / it->second.file, {});
        it = table.erase(it);
    }
    SetStagePictures(std::move(table));
}

}  // namespace rmre5::portraits
