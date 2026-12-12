#include "look_pictures.h"

#include <algorithm>
#include <cstdlib>
#include <mutex>

#include "gun_looks.h"
#include "portraits.h"

namespace rmre5::lookpictures {
namespace {

std::mutex g_mutex;
rm::StringMap<rm::achievements::Picture> g_table;
std::map<std::string, int> g_busts;

bool Slot(IDirect3DDevice9* device, int slot, Picture& out) {
    const portraits::Portrait p = portraits::Get(device, slot);
    if (!p.texture || p.width <= 0 || p.height <= 0) return false;
    out = {};
    out.texture = p.texture;
    out.aspect = static_cast<float>(p.width) / static_cast<float>(p.height);
    out.focus = 0.25f;  // a bust: its face, up top
    return true;
}

}  // namespace

void SetTable(const rm::StringMap<rm::achievements::Picture>& table) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_table = table;
}

void SetBusts(std::map<std::string, int> slots) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_busts = std::move(slots);
}

bool Get(IDirect3DDevice9* device, const std::string& spec, Picture& out) {
    if (device == nullptr || spec.empty()) return false;
    if (spec.rfind("slot:", 0) == 0) return Slot(device, std::atoi(spec.c_str() + 5), out);
    if (spec.rfind("bust:", 0) == 0) {
        int slot = -1;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            const auto it = g_busts.find(spec.substr(5));
            if (it != g_busts.end()) slot = it->second;
        }
        return slot >= 0 && Slot(device, slot, out);
    }
    if (spec.rfind("item:", 0) == 0) {
        gunlooks::MenuPicture m;
        const auto item = static_cast<std::uint32_t>(std::strtoul(spec.c_str() + 5, nullptr, 16));
        if (!gunlooks::MenuPictureOf(device, item, m) || !m.texture) return false;
        out = {};
        out.texture = m.texture;
        out.u0 = m.u0;
        out.v0 = m.v0;
        out.u1 = m.u1;
        out.v1 = m.v1;
        out.aspect = 1.0f;  // the item pictures' cells are about square
        return true;
    }
    rm::achievements::Picture pic;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        const auto it = g_table.find(spec);
        if (it == g_table.end()) return false;
        pic = it->second;
    }
    const portraits::StagePicture p = portraits::ArchivePicture(device, pic.archive, pic.entry, pic.rect, pic.width, pic.height);
    if (!p.texture) return false;
    out = {};
    out.texture = p.texture;
    out.u0 = p.u0;
    out.v0 = p.v0;
    out.u1 = p.u1;
    out.v1 = p.v1;
    out.aspect = static_cast<float>(pic.rect[2] - pic.rect[0]) / static_cast<float>(std::max(1, pic.rect[3] - pic.rect[1]));
    out.focus = pic.focus;
    return true;
}

Picture Cover(const Picture& p, float aspect) {
    Picture out = p;
    if (aspect <= 0.0f || p.aspect <= 0.0f) return out;
    if (p.aspect > aspect) {
        // Wider than the box: its middle, the full height.
        const float share = aspect / p.aspect, w = p.u1 - p.u0;
        out.u0 = p.u0 + w * (1.0f - share) * 0.5f;
        out.u1 = out.u0 + w * share;
    } else {
        // Taller: a strip at its focus, the full width.
        const float share = p.aspect / aspect, h = p.v1 - p.v0;
        out.v0 = p.v0 + h * (1.0f - share) * std::clamp(p.focus, 0.0f, 1.0f);
        out.v1 = out.v0 + h * share;
    }
    out.aspect = aspect;
    return out;
}

}  // namespace rmre5::lookpictures
