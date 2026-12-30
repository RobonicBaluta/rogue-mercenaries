#include "rm/chris_hook.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace rm::chris_hook {

float SourceFrame(int bone, int frame) {
    // Let the pelvis lead, keep the shoulder back through the coil, then catch up at full extension (34).
    // Stay within a frame of extension through 40. Give the six frames back gradually before guard.
    const float t = static_cast<float>(frame);
    if (frame <= 10 || frame >= 70) return t;
    const auto ease = [](float x) {
        x = std::clamp(x, 0.0f, 1.0f);
        return x * x * (3.0f - 2.0f * x);
    };
    if (frame < 34) {
        const float lead = bone == 15 ? 1.6f : bone == 1 ? 0.9f : bone == 2 ? -0.5f : -2.0f;
        return t + lead * ease((t - 10) / 13) * ease((34 - t) / 9);
    }
    if (bone == 15) return t;  // weight continues onto the planted foot
    if (frame <= 40) return 34 + (t - 34) * 0.13f;
    return t - 5.22f * (1 - ease((t - 40) / 30));
}

namespace {
using motionedit::Bytes;

// LMT v51 (scripts/workshop_pictures/lmt_read.py). Only called on the four exact known inputs below.
// A codec 6 key is four signed 14-bit components and one duration byte. Preserve that byte, including
// the last key's zero. Interpolate between original keys in the same hemisphere, then normalise.
using Turn = std::array<float, 4>;
struct Key {
    int frame;
    Turn turn;
};
void Retime(Bytes& list, int bone, std::size_t at, std::size_t size) {
    std::vector<Key> keys;
    int frame = 0;
    for (std::size_t i = 0; i < size; i += 8) {
        std::uint64_t word;
        std::memcpy(&word, &list[at + i], 8);
        Turn q{};
        for (std::size_t j = 0; j < q.size(); ++j) {
            const int v = static_cast<int>((word >> (14 * j)) & 0x3FFF);
            q[j] = static_cast<float>(v < 8192 ? v : v - 16384);
        }
        keys.push_back({frame, q});
        if (!list[at + i + 7]) break;
        frame += list[at + i + 7];
    }
    std::size_t left = 0;
    for (std::size_t i = 0; i < keys.size(); ++i) {
        const float source = SourceFrame(bone, keys[i].frame);
        if (source == static_cast<float>(keys[i].frame)) continue;
        while (left + 1 < keys.size() && static_cast<float>(keys[left + 1].frame) <= source) ++left;
        if (left + 1 == keys.size()) continue;
        const Key& a = keys[left];
        const Key& b = keys[left + 1];
        const float u = (source - static_cast<float>(a.frame)) / static_cast<float>(b.frame - a.frame);
        Turn q{};
        float dot = 0, length = 0;
        for (std::size_t j = 0; j < q.size(); ++j) dot += a.turn[j] * b.turn[j];
        for (std::size_t j = 0; j < q.size(); ++j) {
            q[j] = (1 - u) * a.turn[j] + (dot < 0 ? -u : u) * b.turn[j];
            length += q[j] * q[j];
        }
        const float scale = 4096.0f / std::sqrt(length);
        std::uint64_t word = 0;
        for (std::size_t j = 0; j < q.size(); ++j) {
            word |= static_cast<std::uint64_t>(std::lround(q[j] * scale) & 0x3FFF) << (14 * j);
        }
        std::memcpy(&list[at + 8 * i], &word, 7);
    }
}

std::uint32_t U32(const Bytes& data, std::size_t at) {
    std::uint32_t v;
    std::memcpy(&v, &data[at], 4);
    return v;
}

// Front toe, bone 23. The game keys its target relative to the moving root. Bring its final pivot forward
// so the boot is down before the shoulder comes round. Keep the vertical roll and the release as authored.
void Plant(Bytes& data, std::size_t toe, std::size_t root) {
    // Both codec 9 streams have one key per frame from 24 through 34.
    const auto key = [&](std::size_t at, unsigned frame) {
        for (unsigned f = 0; f < frame; at += 16) f += U32(data, at + 12);
        return at;
    };
    const auto value = [&](std::size_t at) {
        float v;
        std::memcpy(&v, &data[at], 4);
        return v;
    };
    for (unsigned axis : {0u, 8u}) {
        const float plant = value(key(toe, 34) + axis) + value(key(root, 34) + axis);
        for (unsigned frame = 25; frame < 34; ++frame) {
            const std::size_t at = key(toe, frame) + axis;
            const float u = std::min(1.0f, static_cast<float>(frame - 24) / 5.0f);
            const float v = value(at) + (plant - value(key(root, frame) + axis) - value(at)) * u * u * (3 - 2 * u);
            std::memcpy(&data[at], &v, 4);
        }
    }
}
}  // namespace

int Polish(Bytes& list) {
    if (list.size() != 1698524 && list.size() != 1765760) return -1;
    const std::string hash = motionedit::Hex(motionedit::Sha256(list));
    int index;
    if (hash == "b75f777d8c2bd5c777725314d6bc8fca45a192c491cb6187774b382453353eca" ||
        hash == "da6feb33279e0793c4f7e1006518c5cd43a958992957e87e38d72e0699e2092e") index = kHook;
    else if (hash == "d7b550da5940531aa0f752a38d02a06acc3db01efb57b3d369229f7813ba1fb5" ||
             hash == "d9e775243f9b48a66e925022362cfff1fa897e7f688d27d591ae75d4e78eda02") index = kSwapped;
    else return -1;
    const auto header = U32(list, 8 + 4 * index);
    const auto table = U32(list, header);
    std::size_t toe = 0, root = 0;
    for (unsigned j = 0; j < U32(list, header + 4); ++j) {
        const auto track = table + j * 32;
        const int codec = list[track], usage = list[track + 1], bone = list[track + 3];
        const auto at = U32(list, track + 12);
        if (codec == 6 && usage == 0 && bone >= 1 && bone <= 15) Retime(list, bone, at, U32(list, track + 8));
        if (codec == 9 && usage == 1 && bone == 23) toe = at;
        if (codec == 9 && usage == 4 && bone == 255) root = at;
    }
    Plant(list, toe, root);
    return index;
}

}  // namespace rm::chris_hook
