#include "rm/fan_maps.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <set>
#include <utility>

#include <nlohmann/json.hpp>

#include "../common/arc_entries.h"
#include "rm/rng.h"

namespace rm::fanmaps {

namespace {

using arc::Bytes;
using arc::U32;
using nlohmann::json;

constexpr std::uint32_t kTextureType = 0x241F5DEB;  // rTexture
constexpr std::uint32_t kMeshType = 0x4EF19843;     // rNavigationMesh
constexpr std::uint32_t kLayoutType = 0x15302EF4;   // rLayout
constexpr double kMb = 1048576.0;
constexpr double kUpright = 40.0;      // degrees: a ladder's walk mesh, not a slope's or a stair's (scripts/yard_maps.py)
constexpr double kLevel = 10.0;        // a chest stands on ground no steeper
constexpr double kReach = 150.0;       // a maker's place this far over or under the floor stands on it (a roof's does not)
constexpr double kPointApart = 150.0;  // two spawn points
constexpr double kFillApart = 500.0;   // ... where the maker's places do not reach
constexpr double kChestApart = 400.0;  // two chests
constexpr double kUsed = 700.0;        // floor this near something of the maker's is played on
constexpr double kEnemyRoom = 45.0;    // floor all round a point
constexpr double kChestRoom = 80.0;    // ... and round a chest
constexpr double kStep = 100.0;        // the floor is tried every so far ...
constexpr double kSamples = 3000.0;    // ... farther on a big map: about so many places
constexpr std::size_t kMostSamples = 20000;
// What no real map comes near (the biggest of the first seven: 2,280 polygons, 160 places): a broken or made-up file must not
// hold the game's start up or fill its memory.
constexpr double kFarthest = 200000.0;         // a corner from the middle of the world: 2 km
constexpr std::uint32_t kMostFaces = 20000;
constexpr double kMostTries = 1.0e6;           // places of the floor's grid tried, inside a polygon or not
constexpr std::size_t kMostWork = 60000000;    // places looked at, times the polygons each is held against
constexpr std::size_t kMostPlaced = 4096;      // records of one kind
constexpr std::size_t kMostProperties = 50000;
constexpr std::size_t kLongestName = 256;
constexpr std::size_t kFewest = 16;    // the maker's places alone, when there are this many
constexpr std::size_t kFilled = 20;    // ... else the floor's too, up to this many
constexpr std::size_t kLargestEntry = 12u << 20;
constexpr std::string_view kHourglass = "uIt0608";

void Say(std::string* why, std::string text) {
    if (why != nullptr) *why = std::move(text);
}

float F32(const std::uint8_t* p) {
    const std::uint32_t bits = U32(p);
    float out = 0.0f;
    std::memcpy(&out, &bits, sizeof(out));
    return out;
}

double Flat(const Point& a, const Point& b) { return std::hypot(a[0] - b[0], a[2] - b[2]); }
double Far(const Point& a, const Point& b) { return std::hypot(Flat(a, b), a[1] - b[1]); }

// The height of the face's plane at (x, z); nullopt outside it.
std::optional<double> HeightOn(const Face& face, double x, double z) {
    const std::vector<Point>& c = face.corners;
    bool left = false, right = false, above = false, below = false;
    for (const Point& p : c) {
        left = left || p[0] <= x;
        right = right || p[0] >= x;
        below = below || p[2] <= z;
        above = above || p[2] >= z;
    }
    if (!left || !right || !above || !below) return std::nullopt;
    for (std::size_t k = 1; k + 1 < c.size(); ++k) {
        const Point &a = c[0], &b = c[k], &d = c[k + 1];
        const double area = (b[2] - d[2]) * (a[0] - d[0]) + (d[0] - b[0]) * (a[2] - d[2]);
        if (std::fabs(area) < 1e-6) continue;
        const double u = ((b[2] - d[2]) * (x - d[0]) + (d[0] - b[0]) * (z - d[2])) / area;
        const double v = ((d[2] - a[2]) * (x - d[0]) + (a[0] - d[0]) * (z - d[2])) / area;
        if (u < -0.001 || v < -0.001 || u + v > 1.001) continue;
        return u * a[1] + v * b[1] + (1.0 - u - v) * d[1];
    }
    return std::nullopt;
}

bool ReadAt(const File& file, std::uint64_t at, Bytes& out, std::size_t bytes) {
    if (at > file.size || bytes > file.size - at) return false;
    out.resize(bytes);
    return bytes == 0 || file.read(at, out.data(), bytes);
}

// The normal's angle from straight up, over the whole polygon (Newell's).
double Steepness(const std::vector<Point>& corners) {
    double n[3] = {0.0, 0.0, 0.0};
    for (std::size_t i = 0; i < corners.size(); ++i) {
        const Point& a = corners[i];
        const Point& b = corners[(i + 1) % corners.size()];
        n[0] += (a[1] - b[1]) * (a[2] + b[2]);
        n[1] += (a[2] - b[2]) * (a[0] + b[0]);
        n[2] += (a[0] - b[0]) * (a[1] + b[1]);
    }
    const double length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    return length > 0.0 ? std::acos(std::min(1.0, std::fabs(n[1]) / length)) * 57.29577951308232 : 90.0;
}

// The pieces of the mesh over its links: of the faces `open` takes, numbered into `piece`.
template <class Open>
void Pieces(std::vector<Face>& mesh, int Face::*piece, Open open) {
    int count = 0;
    for (std::size_t i = 0; i < mesh.size(); ++i) {
        if (mesh[i].*piece >= 0 || !open(mesh[i])) continue;
        std::vector<std::size_t> stack{i};
        mesh[i].*piece = count;
        while (!stack.empty()) {
            const std::size_t at = stack.back();
            stack.pop_back();
            for (const int link : mesh[at].links) {
                Face& next = mesh[static_cast<std::size_t>(link)];
                if (next.*piece >= 0 || !open(next)) continue;
                next.*piece = count;
                stack.push_back(static_cast<std::size_t>(link));
            }
        }
        ++count;
    }
}

// An XFS object tree's set records (scripts/xfs_setinfo.py; research/re5-engine-map.md "Enemy look fields and set data").
class Layout {
public:
    explicit Layout(const Bytes& bytes) : b_(bytes) {}

    std::vector<Placed> Read() {
        if (b_.size() < 0x10 || std::memcmp(b_.data(), "XFS\0", 4) != 0) return {};
        const std::uint32_t classes = U32(b_.data() + 8), definitions = U32(b_.data() + 12);
        if (classes > 4096 || !Fits(0x10, static_cast<std::size_t>(classes) * 4) || !Fits(0x10, definitions)) return {};
        for (std::uint32_t i = 0; i < classes; ++i) {
            const std::size_t at = 0x10 + static_cast<std::size_t>(U32(b_.data() + 0x10 + 4 * static_cast<std::size_t>(i)));
            if (!Fits(at, 8)) return {};
            const std::uint32_t count = U32(b_.data() + at + 4);
            if (count > 4096 || !Fits(at + 8, static_cast<std::size_t>(count) * 0x18)) return {};
            if ((properties_ += count) > kMostProperties) return {};  // tables laid over one another
            std::vector<Property> properties;
            for (std::uint32_t k = 0; k < count; ++k) {
                const std::uint8_t* p = b_.data() + at + 8 + 0x18 * static_cast<std::size_t>(k);
                std::size_t name = 0x10 + static_cast<std::size_t>(U32(p));
                std::string text;
                if (!Text(name, text)) return {};
                properties.push_back({std::move(text), p[4]});
            }
            classes_.push_back(std::move(properties));
        }
        std::size_t at = 0x10 + static_cast<std::size_t>(definitions);
        (void)Object(at, nullptr, 0);  // the records before a place it cannot read are kept
        return std::move(out_);
    }

private:
    struct Property {
        std::string name;
        std::uint8_t type = 0;
    };

    [[nodiscard]] bool Fits(std::size_t at, std::size_t bytes) const { return at <= b_.size() && bytes <= b_.size() - at; }

    bool Text(std::size_t& at, std::string& out) const {
        if (at >= b_.size()) return false;
        const void* end = std::memchr(b_.data() + at, 0, b_.size() - at);
        if (end == nullptr) return false;
        const auto length = static_cast<std::size_t>(static_cast<const std::uint8_t*>(end) - (b_.data() + at));
        if (length > kLongestName) return false;
        out.assign(reinterpret_cast<const char*>(b_.data() + at), length);
        at += length + 1;
        return true;
    }

    static std::size_t Size(std::uint8_t type) {
        switch (type) {
            case 0x3: case 0x4: case 0x8: return 1;
            case 0x5: case 0x9: return 2;
            case 0x6: case 0xA: case 0xC: case 0xF: return 4;
            case 0x7: case 0xB: case 0xD: case 0x10: return 8;
            case 0x14: case 0x15: return 16;
            case 0x13: return 64;
            default: return 0;
        }
    }

    // One object at `at`; `record`: the set record it is the info of. False: not as known, nothing after it can be read.
    bool Object(std::size_t& at, Placed* record, int depth) {
        if (depth > 24 || !Fits(at, 4)) return false;
        const std::uint32_t tag = arc::U16(b_.data() + at);
        if (tag == 0xFFFE) {  // an empty pointer: the tag and 2 bytes, no size
            at += 4;
            return true;
        }
        if (!Fits(at, 8) || (tag >> 1) >= classes_.size()) return false;
        at += 8;
        Placed own;
        bool placed = false;
        for (const Property& p : classes_[tag >> 1]) {
            if (!Fits(at, 4)) return false;
            const std::uint32_t count = U32(b_.data() + at);
            at += 4;
            if (count > b_.size()) return false;
            for (std::uint32_t i = 0; i < count; ++i) {
                if (p.type == 1 || p.type == 2) {
                    if (!Object(at, p.name == "mpInfo" ? &own : nullptr, depth + 1)) return false;
                    placed = placed || p.name == "mpInfo";
                } else if (p.type == 0xE) {
                    std::string text;
                    if (!Text(at, text)) return false;
                    if (p.name == "mUnitClass") own.unit_class = std::move(text);
                } else {
                    const std::size_t bytes = Size(p.type);
                    if (bytes == 0 || !Fits(at, bytes)) return false;
                    if (record != nullptr && p.name == "mPosition" && bytes == 16)
                        record->at = {F32(b_.data() + at), F32(b_.data() + at + 4), F32(b_.data() + at + 8)};
                    at += bytes;
                }
            }
        }
        if (placed && !own.unit_class.empty()) out_.push_back(std::move(own));
        return out_.size() < kMostPlaced;
    }

    const Bytes& b_;
    std::vector<std::vector<Property>> classes_;
    std::size_t properties_ = 0;
    std::vector<Placed> out_;
};

// A face's area seen from above.
double Area(const Face& face) {
    double twice = 0.0;
    for (std::size_t i = 0; i < face.corners.size(); ++i) {
        const Point& a = face.corners[i];
        const Point& b = face.corners[(i + 1) % face.corners.size()];
        twice += a[0] * b[2] - b[0] * a[2];
    }
    return std::fabs(twice) / 2.0;
}

// Places all over a face, `step` apart on the map's own grid; its middle when it is too small for any.
void Cover(const Face& face, double step, std::vector<Point>& out) {
    const std::vector<Point>& c = face.corners;
    const std::size_t before = out.size();
    double low[2] = {c[0][0], c[0][2]}, high[2] = {c[0][0], c[0][2]};
    for (const Point& p : c) {
        low[0] = std::min(low[0], p[0]), high[0] = std::max(high[0], p[0]);
        low[1] = std::min(low[1], p[2]), high[1] = std::max(high[1], p[2]);
    }
    for (double x = std::ceil(low[0] / step) * step; x <= high[0] && out.size() < kMostSamples; x += step)
        for (double z = std::ceil(low[1] / step) * step; z <= high[1] && out.size() < kMostSamples; z += step)
            if (const auto y = HeightOn(face, x, z)) out.push_back({x, *y, z});
    if (out.size() == before) out.push_back(face.middle);
}

// Whether the floor goes on `room` away all round, at about the same height.
bool Roomy(const std::vector<Face>& mesh, const Point& at, double room, int piece) {
    for (int k = 0; k < 8; ++k) {
        const double turn = k * 0.7853981633974483;
        const auto ground = GroundAt(mesh, {at[0] + room * std::cos(turn), at[1], at[2] + room * std::sin(turn)}, 60.0);
        if (!ground || mesh[static_cast<std::size_t>(ground->face)].piece != piece) return false;
    }
    return true;
}

// Takes from `pool` the place farthest from all taken so far, again and again, while it is `apart` from them. With none taken
// yet, the first is the one nearest the pool's middle.
void Spread(std::vector<Point>& taken, const std::vector<Point>& pool, std::size_t count, double apart) {
    if (pool.empty() || taken.size() >= count) return;
    if (taken.empty()) {
        Point middle{};
        for (const Point& p : pool)
            for (std::size_t k = 0; k < 3; ++k) middle[k] += p[k] / static_cast<double>(pool.size());
        taken.push_back(*std::min_element(pool.begin(), pool.end(), [&](const Point& a, const Point& b) { return Far(a, middle) < Far(b, middle); }));
    }
    std::vector<double> nearest(pool.size(), std::numeric_limits<double>::max());
    const auto note = [&](const Point& p) {
        for (std::size_t i = 0; i < pool.size(); ++i) nearest[i] = std::min(nearest[i], Far(pool[i], p));
    };
    for (const Point& p : taken) note(p);
    while (taken.size() < count) {
        const auto best = static_cast<std::size_t>(std::max_element(nearest.begin(), nearest.end()) - nearest.begin());
        if (nearest[best] < apart) break;
        taken.push_back(pool[best]);
        note(pool[best]);
    }
}

// The Majini an enemy class stands for in a roster's choice: the women and the big ones come with the men they came with.
std::string_view Kind(std::string_view unit_class) {
    if (unit_class == "uEm10" || unit_class == "uEm11" || unit_class == "uEm13") return "uEm10";
    if (unit_class == "uEm12" || unit_class == "uEm14") return unit_class;
    return {};
}

// The regular enemy a maps.json entry fields most.
std::string Heaviest(const json& map) {
    std::string out;
    double most = 0.0;
    const auto roster = map.find("roster");
    if (roster == map.end() || !roster->is_array()) return out;
    for (const json& r : *roster) {
        if (!r.is_object() || r.value("special", false)) continue;
        const std::string unit_class = r.value("class", std::string());
        const double weight = r.value("weight", 1.0);
        if (Kind(unit_class).empty() || weight <= most) continue;
        most = weight;
        out = std::string(Kind(unit_class));
    }
    return out;
}

json Points(const std::vector<Point>& list) {
    const auto tenth = [](double v) { return std::round(v * 10.0) / 10.0; };
    json out = json::array();
    for (const Point& p : list) out.push_back({tenth(p[0]), tenth(p[1]), tenth(p[2])});
    return out;
}

}  // namespace

int StageOfFile(std::string_view file_name) {
    const std::string name = arc::Lower(arc::Leaf(file_name));
    if (name.size() != 8 || name.compare(0, 3, "s40") != 0 || name.compare(4, 4, ".arc") != 0) return -1;
    const int stage = name[3] - '0';
    return stage >= 0 && stage < kStages ? stage : -1;
}

std::optional<Ground> GroundAt(const std::vector<Face>& mesh, const Point& at, double reach) {
    std::optional<Ground> best;
    double off = reach;
    for (std::size_t f = 0; f < mesh.size(); ++f) {
        if (mesh[f].piece < 0) continue;  // nobody stands on a ladder
        const auto y = HeightOn(mesh[f], at[0], at[2]);
        if (!y || std::fabs(*y - at[1]) > off) continue;
        off = std::fabs(*y - at[1]);
        best = Ground{static_cast<int>(f), *y};
    }
    return best;
}

std::vector<Face> ReadMesh(const std::vector<std::uint8_t>& b) {
    if (b.size() < 24) return {};
    const std::uint32_t corners = U32(b.data() + 12), faces = U32(b.data() + 16);
    if (corners > 200000 || faces > kMostFaces || 24 + static_cast<std::size_t>(corners) * 12 > b.size()) return {};
    std::size_t at = 24 + static_cast<std::size_t>(corners) * 12;
    const auto fits = [&](std::size_t bytes) { return at <= b.size() && bytes <= b.size() - at; };
    std::vector<Face> out;
    for (std::uint32_t i = 0; i < faces; ++i) {
        Face face;
        if (!fits(16)) return {};
        const std::uint32_t count = U32(b.data() + at + 12);
        if (count < 3 || count > 64 || !fits(16 + static_cast<std::size_t>(count) * 4 + 4)) return {};
        for (std::uint32_t k = 0; k < count; ++k) {
            const std::uint32_t corner = U32(b.data() + at + 16 + 4 * static_cast<std::size_t>(k));
            if (corner >= corners) return {};
            const std::uint8_t* p = b.data() + 24 + 12 * static_cast<std::size_t>(corner);
            face.corners.push_back({F32(p), F32(p + 4), F32(p + 8)});
            for (const double v : face.corners.back())
                if (!std::isfinite(v) || std::fabs(v) > kFarthest) return {};
        }
        at += 16 + static_cast<std::size_t>(count) * 4;
        const std::uint32_t links = U32(b.data() + at);
        if (links > 4096 || !fits(4 + static_cast<std::size_t>(links) * 16)) return {};
        for (std::uint32_t k = 0; k < links; ++k) {
            const std::uint32_t to = U32(b.data() + at + 4 + 16 * static_cast<std::size_t>(k));
            if (to < faces) face.links.push_back(static_cast<int>(to));
        }
        at += 4 + static_cast<std::size_t>(links) * 16;
        for (const Point& p : face.corners)
            for (std::size_t k = 0; k < 3; ++k) face.middle[k] += p[k] / static_cast<double>(face.corners.size());
        face.steep = Steepness(face.corners);
        out.push_back(std::move(face));
    }
    Pieces(out, &Face::piece, [](const Face& f) { return f.steep <= kUpright; });
    Pieces(out, &Face::joined, [](const Face&) { return true; });
    return out;
}

std::vector<Placed> ReadLayout(const std::vector<std::uint8_t>& bytes) { return Layout(bytes).Read(); }

std::optional<Found> Read(const File& file, int stage, std::string* why) {
    Bytes head;
    if (stage < 0 || stage >= kStages || !file.read || !ReadAt(file, 0, head, 8) || arc::TableBytes(head.data()) == 0) {
        Say(why, "it is no game archive");
        return std::nullopt;
    }
    const std::size_t table = arc::TableBytes(head.data());
    if (!ReadAt(file, 0, head, table)) {
        Say(why, "its table is cut off");
        return std::nullopt;
    }
    Found out;
    out.stage = stage;
    out.weight.file_mb = static_cast<double>(file.size) / kMb;
    const auto data = [&](const arc::Entry& e) -> Bytes {
        Bytes packed, unpacked;
        if (e.size > kLargestEntry || e.packed > kLargestEntry || !ReadAt(file, e.at, packed, e.packed)) return {};
        if (!ZlibInflate(packed.data(), packed.size(), unpacked, e.size + 1) || unpacked.size() != e.size) return {};
        return unpacked;
    };
    const std::string soft = "stage\\s40" + std::to_string(stage) + "\\soft\\", merce = soft + "merce\\";
    std::set<Point> seen;
    for (const arc::Entry& e : arc::Table(head)) {
        const std::string path = arc::Lower(e.path);
        if (e.type == kMeshType && out.mesh.empty() && path.compare(0, soft.size(), soft) == 0) {
            out.mesh = ReadMesh(data(e));
        } else if (e.type == kLayoutType && path.compare(0, merce.size(), merce) == 0) {
            const bool enemies = arc::Leaf(path).find("_em") != std::string_view::npos;
            for (Placed& p : ReadLayout(data(e))) {
                if ((enemies ? out.enemies.size() : out.objects.size()) >= kMostPlaced) break;
                if (!enemies) {
                    out.hourglasses += p.unit_class == kHourglass ? 1 : 0;
                    out.objects.push_back(p.at);
                } else if (p.unit_class.compare(0, 3, "uEm") == 0 && seen.insert(p.at).second) {
                    out.enemies.push_back(std::move(p));
                }
            }
        }
    }
    for (std::size_t at = 8; at + arc::kEntrySize <= head.size(); at += arc::kEntrySize) {
        // Its size's top three bits are flags; a big texture's passes the 24 bits arc::Entry keeps.
        const double mb = (U32(head.data() + at + arc::kPathSize + 8) & 0x1FFFFFFFu) / kMb;
        (U32(head.data() + at + arc::kPathSize) == kTextureType ? out.weight.textures_mb : out.weight.heap_mb) += mb;
    }
    if (out.mesh.empty()) {
        Say(why, "it has no walk mesh of its own");
        return std::nullopt;
    }
    return out;
}

std::optional<Arena> Lay(const Found& map, std::string* why) {
    Arena out;
    // The maker's places, on the floor under them.
    struct Own {
        Point at;
        int piece, joined;
    };
    std::vector<Own> own;
    std::map<std::string, int> kinds;
    for (const Placed& e : map.enemies) {
        if (const std::string_view kind = Kind(e.unit_class); !kind.empty()) ++kinds[std::string(kind)];
        const auto ground = GroundAt(map.mesh, e.at, kReach);
        if (!ground) continue;
        const Face& f = map.mesh[static_cast<std::size_t>(ground->face)];
        own.push_back({{e.at[0], ground->y, e.at[2]}, f.piece, f.joined});
    }
    int most = 0;
    for (const auto& [kind, count] : kinds) {
        if (count <= most) continue;
        most = count;
        out.main_class = kind;
    }
    // The arena's floor: a big piece with many of them (a maker's sixty enemies out of one door are one place); without any, the
    // biggest.
    struct Piece {
        double area = 0.0;
        std::vector<Point> places;
    };
    std::map<int, Piece> pieces;
    for (const Face& f : map.mesh)
        if (f.piece >= 0) pieces[f.piece].area += Area(f);
    bool any = false;
    for (const Own& o : own) {
        std::vector<Point>& there = pieces[o.piece].places;
        if (std::none_of(there.begin(), there.end(), [&](const Point& p) { return Far(p, o.at) < kPointApart; })) there.push_back(o.at);
        any = true;
    }
    if (pieces.empty()) {
        Say(why, "its walk mesh has no floor");
        return std::nullopt;
    }
    const auto worth = [&](const Piece& p) { return p.area * (any ? static_cast<double>(p.places.size()) : 1.0); };
    const auto best = std::max_element(pieces.begin(), pieces.end(), [&](const auto& a, const auto& b) { return worth(a.second) < worth(b.second); });
    const int home = best->first;
    int joined = -1;
    const double step = std::max(kStep, std::sqrt(best->second.area / kSamples));
    double tries = 0.0;
    std::size_t faces = 0;
    for (const Face& f : map.mesh) {
        if (f.piece != home) continue;
        const auto [west, east] = std::minmax_element(f.corners.begin(), f.corners.end(), [](const Point& a, const Point& b) { return a[0] < b[0]; });
        const auto [north, south] = std::minmax_element(f.corners.begin(), f.corners.end(), [](const Point& a, const Point& b) { return a[2] < b[2]; });
        tries += (((*east)[0] - (*west)[0]) / step + 1.0) * (((*south)[2] - (*north)[2]) / step + 1.0);
        ++faces;
    }
    if (tries > kMostTries || faces * map.mesh.size() > kMostWork) {
        Say(why, "its walk mesh is too big to be one of the game's");
        return std::nullopt;
    }
    // What the maker put on the map: where a player gets to.
    std::vector<Point> used = map.objects;
    for (const Own& o : own) used.push_back(o.at);
    std::vector<Point> floor, level;  // places all over the home floor, with room round them
    const auto cover = [&](bool all) {
        floor.clear(), level.clear();
        std::size_t left = kMostWork / map.mesh.size();
        for (const Face& f : map.mesh) {
            if (f.piece != home) continue;
            joined = f.joined;
            std::vector<Point> here;
            Cover(f, step, here);
            for (const Point& p : here) {
                if (left == 0) return;
                --left;
                if (!all && std::none_of(used.begin(), used.end(), [&](const Point& q) { return Far(p, q) <= kUsed; })) continue;
                if (!Roomy(map.mesh, p, kEnemyRoom, home)) continue;
                floor.push_back(p);
                if (f.steep <= kLevel && Roomy(map.mesh, p, kChestRoom, home)) level.push_back(p);
            }
        }
    };
    cover(false);
    // Their places an enemy gets to that floor from, by foot or by a climb of the mesh's own.
    std::vector<Point> places;
    for (const Own& o : own)
        if (o.joined == joined) places.push_back(o.at);
    Spread(out.points, places, static_cast<std::size_t>(kPoints), kPointApart);
    out.own = static_cast<int>(out.points.size());
    const auto fill = [&] {
        for (const double apart : {kFillApart, kFillApart / 2.0})  // closer together on a small map
            if (out.points.size() < kFewest) Spread(out.points, floor, kFilled, apart);
    };
    fill();
    if (out.points.size() < kFewest / 2) {  // they placed next to nothing: no telling, the whole floor
        cover(true);
        fill();
    }
    if (out.points.size() < 4) {
        Say(why, "it has room for only " + std::to_string(out.points.size()) + " spawn points");
        return std::nullopt;
    }
    for (const Point& p : out.points) {
        const auto ground = GroundAt(map.mesh, p, kReach);
        if (ground && map.mesh[static_cast<std::size_t>(ground->face)].piece == home) out.special_points.push_back(p);
    }
    // The chests on level floor, away from one another and off the spawn points; nearer together on a small map.
    std::vector<Point> open;
    for (const Point& p : level)
        if (std::none_of(out.points.begin(), out.points.end(), [&](const Point& q) { return Far(p, q) < kChestRoom; })) open.push_back(p);
    for (const double apart : {kChestApart, kPointApart}) {
        if (out.chests.size() >= 4) break;
        out.chests.clear();
        Spread(out.chests, open, static_cast<std::size_t>(kChests), apart);
    }
    return out;
}

std::string AddMaps(const std::string& maps_json, const std::vector<Entry>& entries) {
    json doc = json::parse(maps_json, nullptr, false);
    if (doc.is_discarded() || !doc.is_object() || !doc.contains("maps") || !doc["maps"].is_array()) return maps_json;
    std::map<int, json> stages;  // the Mercenaries stages as maps.json has them
    for (const json& m : doc["maps"]) {
        const int stage = m.is_object() && m.contains("stage") && m["stage"].is_number_integer() ? m["stage"].get<int>() : -1;
        if (stage >= 0 && stage < kStages) stages[stage] = m;
    }
    for (const Entry& e : entries) {
        const auto own = stages.find(e.stage);
        if (own == stages.end()) continue;
        const json* like = &own->second;
        if (!e.arena.main_class.empty() && Heaviest(*like) != e.arena.main_class) {
            for (const auto& [stage, m] : stages) {
                if (Heaviest(m) != e.arena.main_class) continue;
                like = &m;
                break;
            }
        }
        json map = {{"id", e.id}, {"name", e.name}, {"stage", e.key}, {"loads", e.stage}};
        map["fan"] = {{"maker", e.maker}, {"hourglasses", e.hourglasses}, {"cult", e.cult}};
        for (const char* key : {"max_alive", "min_player_distance", "special_after", "max_specials", "preload", "roster"})
            if (like->contains(key)) map[key] = (*like)[key];
        map["points"] = Points(e.arena.points);
        if (!e.arena.special_points.empty()) map["special_points"] = Points(e.arena.special_points);
        if (!e.arena.chests.empty()) map["chests"] = Points(e.arena.chests);
        doc["maps"].push_back(std::move(map));
    }
    return doc.dump();
}

Info ReadInfo(std::string_view text) {
    if (text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.remove_prefix(3);  // a byte order mark
    const auto trim = [](std::string_view s) {
        while (!s.empty() && static_cast<unsigned char>(s.front()) <= ' ') s.remove_prefix(1);
        while (!s.empty() && static_cast<unsigned char>(s.back()) <= ' ') s.remove_suffix(1);
        return s;
    };
    Info out;
    while (!text.empty()) {
        const std::size_t end = text.find_first_of("\r\n");
        const std::string_view line = text.substr(0, end);
        text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
        const std::size_t eq = line.find('=');
        if (eq == std::string_view::npos) continue;
        const std::string key = arc::Lower(trim(line.substr(0, eq)));
        if (key == "name" && out.name.empty()) out.name = std::string(trim(line.substr(eq + 1)));
        if (key == "author" && out.maker.empty()) out.maker = std::string(trim(line.substr(eq + 1)));
    }
    return out;
}

std::string ShownName(std::string_view name) {
    // "STAGE | The Alleyway": what follows the last bar.
    if (const std::size_t bar = name.rfind('|'); bar != std::string_view::npos) name.remove_prefix(bar + 1);
    std::vector<std::string> words;
    for (std::size_t at = 0; at < name.size(); ++at) {
        std::string word;
        for (; at < name.size() && name[at] != ' ' && name[at] != '_'; ++at) {
            const auto c = static_cast<unsigned char>(name[at]);
            if (c > ' ' && c < 0x7F) word += static_cast<char>(c);
        }
        if (!word.empty()) words.push_back(std::move(word));
    }
    // A download's own name ends with its page's number, its version and when it was made ("Alleyway 1072 2 2026-09-01T14-44Z
    // x"): from the first word after the first that is only a number of three digits or more.
    for (std::size_t i = 1; i < words.size(); ++i) {
        if (words[i].size() < 3 || !std::all_of(words[i].begin(), words[i].end(), [](char c) { return c >= '0' && c <= '9'; })) continue;
        words.resize(i);
        break;
    }
    std::string out;
    for (const std::string& w : words) {
        if (out.size() + w.size() + 1 > 30) break;
        out += (out.empty() ? "" : " ") + w;
    }
    while (!out.empty() && (out.back() == '-' || out.back() == ',' || out.back() == ' ')) out.pop_back();
    return out;
}

Named NameOf(const EconomyConfig::FanMaps& maps, int stage, std::string_view below, const Info& info) {
    Named out;
    if (const auto* known = Recognise(maps, below, info.name)) {
        out.id = known->id;
        out.name = known->name;
        out.maker = known->author;
        out.cult = known->cult;
        return out;
    }
    const std::string number = std::to_string(400 + stage);
    const std::size_t slash = below.find_first_of("\\/");
    const std::string_view folder = slash == std::string_view::npos ? std::string_view{} : below.substr(0, slash);
    out.maker = ShownName(info.maker);
    out.name = ShownName(info.name);
    if (out.name.empty()) out.name = ShownName(folder);
    if (!out.name.empty()) {
        out.id = IdOf(out.name);
    } else {
        // No letter the menus can show: told from another such by its own text.
        const std::uint64_t text = Fnv1a64(std::string(info.name) + "|" + arc::Lower(folder));
        char hash[12] = {};
        std::snprintf(hash, sizeof(hash), "%08x", static_cast<unsigned>(text ^ (text >> 32)));
        out.id = std::string("fan_") + hash;
        out.name = "Fan Map " + number;
    }
    // Its stage in it from the start: a download with a map for each of several stages, and one of them taken out later.
    out.id += "_s" + number;
    return out;
}

std::string ToldApart(const std::string& name, int stage, const std::set<std::string>& taken) {
    const auto there = [&](const std::string& n) {
        return std::any_of(taken.begin(), taken.end(), [&](const std::string& t) { return arc::Lower(t) == arc::Lower(n); });
    };
    if (!there(name)) return name;
    const std::string first = name.substr(0, 24);
    std::string out = first + " " + std::to_string(400 + stage);
    for (char letter = 'B'; there(out) && letter <= 'Z'; ++letter) out = first + " " + std::to_string(400 + stage) + letter;
    return out;
}

const EconomyConfig::FanMaps::Known* Recognise(const EconomyConfig::FanMaps& maps, std::string_view below, std::string_view own_name) {
    const std::string path = arc::Lower(below), whole = arc::Lower(own_name), name = arc::Lower(ShownName(own_name));
    const std::string top = path.substr(0, path.find_first_of("\\/"));
    // A number of its own in the path: "... 765 1.1.0 ...", not "1765" or "s765".
    const auto numbered = [&](const std::string& number) {
        for (std::size_t at = path.find(number); at != std::string::npos; at = path.find(number, at + 1)) {
            const auto word = [&](std::size_t i) { return i < path.size() && std::isalnum(static_cast<unsigned char>(path[i])) != 0; };
            if ((at == 0 || !word(at - 1)) && !word(at + number.size())) return true;
        }
        return false;
    };
    for (const auto& k : maps.known) {
        if (name == arc::Lower(k.name)) return &k;
        if (top != arc::Lower(k.drop_folder) && !numbered(k.Number())) continue;
        const std::string match = arc::Lower(k.match);
        if (path.find(match) != std::string::npos || whole.find(match) != std::string::npos) return &k;
    }
    return nullptr;
}

bool FitsPlainGame(const EconomyConfig::FanMaps& maps, const Weight& weight) {
    return weight.file_mb <= maps.plain_file_mb && weight.textures_mb <= maps.plain_textures_mb && weight.heap_mb <= maps.plain_heap_mb;
}

std::string IdOf(std::string_view text) {
    std::string out = "fan_";
    for (const char ch : text) {
        const auto c = static_cast<unsigned char>(ch);
        if (c < 0x80 && std::isalnum(c) != 0) out += static_cast<char>(std::tolower(c));
        else if (out.back() != '_') out += '_';
    }
    out = out.substr(0, 60);
    while (out.size() > 4 && out.back() == '_') out.pop_back();
    return out;
}

int KeyOf(std::map<std::string, int>& keys, const std::string& id) {
    if (const auto it = keys.find(id); it != keys.end() && it->second >= kFirstKey && it->second <= kLastKey) return it->second;
    std::set<int> taken;
    for (const auto& [other, key] : keys)
        if (other != id) taken.insert(key);
    for (int key = kFirstKey; key <= kLastKey; ++key) {
        if (taken.count(key) != 0) continue;
        keys[id] = key;
        return key;
    }
    return -1;
}

}  // namespace rm::fanmaps
