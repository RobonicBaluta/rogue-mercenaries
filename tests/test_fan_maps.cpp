// Fan-made maps as arenas of their own (the New Maps and Arenas workshop, 2026-12-15): what is read from a maker's archive, the
// arena laid out from it, its place in the content, and which runs have it.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <string>

#include <catch_amalgamated.hpp>

#include "rm/effects.h"
#include "rm/fan_maps.h"
#include "rm/map_looks.h"
#include "rm/project_bingo.h"
#include "rm/routes.h"
#include "test_support.h"

#include "../adapters/re5/src/floor_plan.h"
#include "../adapters/re5/src/stage_files.h"

using namespace rm;
using nlohmann::json;
namespace fan = rm::fanmaps;

namespace {

using Bytes = std::vector<std::uint8_t>;

void Put(Bytes& b, std::uint32_t v) {
    for (int k = 0; k < 4; ++k) b.push_back(static_cast<std::uint8_t>(v >> (8 * k)));
}
void Put(Bytes& b, float v) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    Put(b, bits);
}

struct Quad {
    std::array<fan::Point, 4> corners;
    std::vector<int> links;
};

/// rNavigationMesh's bytes of these polygons.
Bytes Mesh(const std::vector<Quad>& quads) {
    Bytes b(12, 0);
    Put(b, static_cast<std::uint32_t>(quads.size() * 4));
    Put(b, static_cast<std::uint32_t>(quads.size()));
    Put(b, 0u);
    for (const Quad& q : quads)
        for (const fan::Point& p : q.corners)
            for (const double v : p) Put(b, static_cast<float>(v));
    std::uint32_t corner = 0;
    for (const Quad& q : quads) {
        Put(b, 0u), Put(b, 0u), Put(b, 0u), Put(b, 4u);
        for (int k = 0; k < 4; ++k) Put(b, corner++);
        Put(b, static_cast<std::uint32_t>(q.links.size()));
        for (const int to : q.links) Put(b, static_cast<std::uint32_t>(to)), Put(b, 0u), Put(b, 0u), Put(b, 0u);
    }
    return b;
}

/// A level floor of `across` x `across` squares of `size`, its low corner at (x, z), each joined to its neighbours.
std::vector<Quad> Floor(int across, double size, double x, double y, double z, int first = 0) {
    std::vector<Quad> out;
    for (int r = 0; r < across; ++r) {
        for (int c = 0; c < across; ++c) {
            const double x0 = x + c * size, z0 = z + r * size;
            Quad q{{{{x0, y, z0}, {x0 + size, y, z0}, {x0 + size, y, z0 + size}, {x0, y, z0 + size}}}, {}};
            const int at = first + r * across + c;
            if (c > 0) q.links.push_back(at - 1);
            if (c + 1 < across) q.links.push_back(at + 1);
            if (r > 0) q.links.push_back(at - across);
            if (r + 1 < across) q.links.push_back(at + across);
            out.push_back(q);
        }
    }
    return out;
}

/// An rLayout's bytes: the root's array of set records, each a class and its info's position. A null info (the 4-byte empty
/// pointer) stands between them, as in the game's.
Bytes Layout(const std::vector<fan::Placed>& placed) {
    struct Prop {
        const char* name;
        std::uint8_t type;
    };
    const std::vector<std::vector<Prop>> classes = {
        {{"mArray", 1}}, {{"mEnable", 3}, {"mUnitClass", 0xE}, {"mpNext", 1}, {"mpInfo", 1}}, {{"mAngle", 0xC}, {"mPosition", 0x15}}};
    Bytes defs(classes.size() * 4, 0);
    std::vector<std::pair<std::size_t, const char*>> names;  // where a name's offset goes
    for (std::size_t i = 0; i < classes.size(); ++i) {
        const auto at = static_cast<std::uint32_t>(defs.size());
        std::memcpy(defs.data() + 4 * i, &at, 4);
        Put(defs, 0x1234u), Put(defs, static_cast<std::uint32_t>(classes[i].size()));
        for (const Prop& p : classes[i]) {
            names.emplace_back(defs.size(), p.name);
            Put(defs, 0u);
            defs.push_back(p.type);
            defs.insert(defs.end(), 0x18 - 5, 0);
        }
    }
    for (const auto& [at, name] : names) {
        const auto to = static_cast<std::uint32_t>(defs.size());
        std::memcpy(defs.data() + at, &to, 4);
        defs.insert(defs.end(), name, name + std::strlen(name) + 1);
    }
    Bytes b{'X', 'F', 'S', 0, 0, 0, 0, 0};
    Put(b, static_cast<std::uint32_t>(classes.size())), Put(b, static_cast<std::uint32_t>(defs.size()));
    b.insert(b.end(), defs.begin(), defs.end());
    const auto object = [&](std::uint32_t cls) { Put(b, (cls << 1) | 1u), Put(b, 0u); };
    object(0);
    Put(b, static_cast<std::uint32_t>(placed.size()));
    for (const fan::Placed& p : placed) {
        object(1);
        Put(b, 1u), b.push_back(1);
        Put(b, 1u), b.insert(b.end(), p.unit_class.begin(), p.unit_class.end()), b.push_back(0);
        Put(b, 1u), Put(b, 0xFFFEu);
        Put(b, 1u), object(2);
        Put(b, 1u), Put(b, 1.5f);
        Put(b, 1u);
        for (const double v : p.at) Put(b, static_cast<float>(v));
        Put(b, 0.0f);
    }
    return b;
}

constexpr std::uint32_t kTexture = 0x241F5DEB, kMesh = 0x4EF19843, kLayout = 0x15302EF4;

struct Part {
    std::string path;
    std::uint32_t type = 0;
    Bytes data;
    std::uint32_t size = 0;  // told in its table instead of the data's own, when not 0
};

Bytes Archive(const std::vector<Part>& parts) {
    Bytes b{'A', 'R', 'C', 0, 7, 0, static_cast<std::uint8_t>(parts.size()), 0};
    std::vector<Bytes> packed;
    auto at = static_cast<std::uint32_t>(8 + parts.size() * 80);
    for (const Part& p : parts) {
        packed.push_back(fx::ZlibStored(p.data));
        std::string path = p.path;
        path.resize(64, '\0');
        b.insert(b.end(), path.begin(), path.end());
        Put(b, p.type), Put(b, static_cast<std::uint32_t>(packed.back().size()));
        Put(b, (p.size != 0 ? p.size : static_cast<std::uint32_t>(p.data.size())) | 0x40000000u), Put(b, at);
        at += static_cast<std::uint32_t>(packed.back().size());
    }
    for (const Bytes& p : packed) b.insert(b.end(), p.begin(), p.end());
    return b;
}

fan::File InMemory(Bytes bytes) {
    const auto held = std::make_shared<Bytes>(std::move(bytes));
    return {held->size(), [held](std::uint64_t at, std::uint8_t* out, std::size_t n) {
                if (at > held->size() || n > held->size() - at) return false;
                std::memcpy(out, held->data() + at, n);
                return true;
            }};
}

double Apart(const std::vector<fan::Point>& points) {
    double least = 1e9;
    for (std::size_t i = 0; i < points.size(); ++i)
        for (std::size_t k = i + 1; k < points.size(); ++k)
            least = std::min(least, std::hypot(points[i][0] - points[k][0], points[i][1] - points[k][1], points[i][2] - points[k][2]));
    return least;
}

/// A yard 3000 across at height 0 (100 squares), a roof at 400 nobody climbs to (9 squares) and a loft at 200 (9) a ladder joins.
std::vector<Quad> Yard() {
    std::vector<Quad> quads = Floor(10, 300.0, 0.0, 0.0, 0.0);
    const auto roof = Floor(3, 300.0, 0.0, 400.0, 0.0, 100);
    quads.insert(quads.end(), roof.begin(), roof.end());
    const auto loft = Floor(3, 300.0, 3000.0, 200.0, 0.0, 109);
    quads.insert(quads.end(), loft.begin(), loft.end());
    quads.push_back({{{{3000, 0, 100}, {3000, 0, 160}, {3000, 200, 160}, {3000, 200, 100}}}, {9, 109}});  // 118: the ladder
    quads[9].links.push_back(118);
    quads[109].links.push_back(118);
    return quads;
}

std::vector<fan::Placed> Places() {
    std::vector<fan::Placed> out;
    for (int i = 0; i < 12; ++i) out.push_back({i % 3 == 0 ? "uEm13" : "uEm10", {150.0 + 600.0 * (i % 4), 20.0, 600.0 + 750.0 * (i / 4)}});
    out.push_back({"uEm14", {3450.0, 210.0, 450.0}});  // the loft: joined by the ladder
    out.push_back({"uEm10", {450.0, 400.0, 450.0}});   // the roof
    out.push_back({"uEm10", {9000.0, 0.0, 9000.0}});   // off the map
    return out;
}

fan::Found Read(const Bytes& archive, int stage = 1) {
    std::string why;
    const auto found = fan::Read(InMemory(archive), stage, &why);
    INFO(why);
    REQUIRE(found);
    return *found;
}

Bytes YardArchive(const std::string& stage = "s401", std::vector<fan::Placed> places = Places()) {
    return Archive({{"stage\\" + stage + "\\soft\\nav\\" + stage, kMesh, Mesh(Yard())},
                    {"stage\\" + stage + "\\soft\\merce\\" + stage + "_em00", kLayout, Layout(places)},
                    {"stage\\" + stage + "\\soft\\merce\\" + stage + "_em01", kLayout, Layout({places.front()})},
                    {"stage\\" + stage + "\\soft\\merce\\" + stage + "_Item", kLayout, Layout({{"uIt0608", {1, 2, 3}}, {"", {7, 8, 9}}})},
                    {"stage\\" + stage + "\\soft\\merce\\" + stage + "_IDf01_Ins", kLayout, Layout({{"uOm0100", {4, 5, 6}}})},
                    {"stage\\" + stage + "\\wall", kTexture, Bytes(100, 1), 0x03000000u}});
}

/// Three fan maps as the adapter makes them: one beside the Mines, two RE4 ones beside stages 4 and 6.
std::vector<fan::Entry> Three() {
    std::vector<fan::Entry> out;
    const auto add = [&](const char* id, const char* name, int stage, bool cult, const char* main_class, int hourglasses) {
        fan::Entry e;
        e.id = id, e.name = name, e.maker = "Someone", e.key = fan::kFirstKey + static_cast<int>(out.size()), e.stage = stage, e.cult = cult;
        e.arena = *fan::Lay(Read(YardArchive()));
        e.arena.main_class = main_class;
        e.hourglasses = hourglasses;
        out.push_back(std::move(e));
    };
    add("fan_the_alleyway", "The Alleyway", 1, false, "uEm10", 0);
    add("fan_re4_castle", "RE4 Castle", 4, true, "uEm10", 4);
    add("fan_village_by_day", "RE4 Village by Day", 6, true, "uEm10", 0);
    return out;
}

ContentSources ShippedSources(const std::vector<fan::Entry>& entries) {
    ContentSources src = ReadContentSources(test::ConfigDir());
    src.maps = fan::AddMaps(src.maps, entries);
    return src;
}

std::shared_ptr<const Content> WithFans() {
    static const std::shared_ptr<const Content> content = test::Load(ShippedSources(Three()));
    return content;
}
std::shared_ptr<const Content> Shipped() {
    static const std::shared_ptr<const Content> content = test::Load(ShippedSources({}));
    return content;
}

std::vector<int> Pool(const Content& c) {
    std::vector<int> out;
    for (const MapDef& m : c.maps())
        if (m.rotation || m.boss) out.push_back(m.stage);
    return out;
}

bool IsFan(int key) { return key >= fan::kFirstKey && key <= fan::kLastKey; }

int FansOn(const RunMap& map) {
    int n = 0;
    for (const auto& layer : map.layers)
        for (const RunMapNode& node : layer) n += IsFan(node.map_key) ? 1 : 0;
    return n;
}

/// A profile that has fought everywhere but on the fan maps, every length open.
Profile Seasoned(const Content& c, bool fans_too = false) {
    Profile p;
    for (const MapDef& m : c.maps())
        if (!m.fan || fans_too) p.stats.maps_fought.insert(m.id);
    for (const auto& l : c.economy().ladder.lengths) {
        p.stats.bosses_beaten.insert(l.id + ":easy");
        p.stats.bosses_beaten.insert(l.id + ":hard");
    }
    return p;
}

std::string Longest(const Content& c) {
    const auto& lengths = c.economy().ladder.lengths;
    return std::max_element(lengths.begin(), lengths.end(), [](const auto& a, const auto& b) { return a.arenas < b.arenas; })->id;
}

std::vector<std::string> ErrorsWith(const std::function<void(json& map)>& edit) {
    ContentSources src = ShippedSources(Three());
    json maps = json::parse(src.maps);
    for (json& m : maps["maps"])
        if (m["id"] == "fan_the_alleyway") edit(m);
    src.maps = maps.dump();
    return Content::LoadFromStrings(src).errors;
}

}  // namespace

TEST_CASE("fan maps: a Mercenaries stage's file is known by its name", "[fan_maps]") {
    CHECK(fan::StageOfFile("s401.arc") == 1);
    CHECK(fan::StageOfFile("G:\\x\\nativePC_MT\\Image\\Archive\\S407.ARC") == 7);
    CHECK(fan::StageOfFile("s408.arc") == -1);
    CHECK(fan::StageOfFile("s401Sub.arc") == -1);
    CHECK(fan::StageOfFile("s100.arc") == -1);
    CHECK(fan::StageOfFile("s401.arc.bak") == -1);
    CHECK(fan::StageOfFile("") == -1);
}

TEST_CASE("fan maps: the walk mesh, the maker's enemies and the weight come out of the archive", "[fan_maps]") {
    const fan::Found map = Read(YardArchive());
    CHECK(map.stage == 1);
    REQUIRE(map.mesh.size() == 119);
    CHECK(map.mesh[0].steep < 0.01);
    CHECK(map.mesh[118].steep > 89.0);
    CHECK(map.mesh[118].piece == -1);
    CHECK(map.mesh[0].piece == map.mesh[99].piece);
    CHECK(map.mesh[0].piece != map.mesh[109].piece);    // the loft is a piece of its own ...
    CHECK(map.mesh[0].joined == map.mesh[109].joined);  // ... a climb away
    CHECK(map.mesh[0].joined != map.mesh[100].joined);  // the roof is not
    REQUIRE(map.enemies.size() == 15);                  // em01's one stands where em00's first does
    CHECK(map.enemies[0].unit_class == "uEm13");
    CHECK(map.enemies[1].at == fan::Point{750.0, 20.0, 600.0});
    CHECK(map.hourglasses == 1);
    CHECK(map.objects == std::vector<fan::Point>{{1, 2, 3}, {4, 5, 6}});  // a set without a class is none
    // A big texture's size passes the 24 bits the game's small entries keep to.
    CHECK(map.weight.textures_mb == Catch::Approx(48.0));
    CHECK(map.weight.heap_mb < 0.1);

    const auto under = fan::GroundAt(map.mesh, {450.0, 380.0, 450.0}, 150.0);
    REQUIRE(under);
    CHECK(under->y == Catch::Approx(400.0));  // the roof, not the yard under it
    CHECK_FALSE(fan::GroundAt(map.mesh, {450.0, 200.0, 450.0}, 150.0));
}

TEST_CASE("fan maps: what is no map says why and breaks nothing", "[fan_maps]") {
    std::string why;
    CHECK_FALSE(fan::Read(InMemory({}), 1, &why));
    CHECK_FALSE(why.empty());
    CHECK_FALSE(fan::Read(InMemory(Bytes(200, 7)), 1, &why));
    CHECK_FALSE(fan::Read(InMemory(YardArchive()), 8, &why));
    // Made over another stage than its file's name says: no walk mesh of this one.
    CHECK_FALSE(fan::Read(InMemory(YardArchive("s402")), 1, &why));
    CHECK(why == "it has no walk mesh of its own");
    // Cut off anywhere: refused or read in part, never past its end.
    const Bytes whole = YardArchive();
    for (std::size_t size = 0; size < whole.size(); size += 97) (void)fan::Read(InMemory(Bytes(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(size))), 1);
    const Bytes mesh = Mesh(Yard()), layout = Layout(Places());
    for (std::size_t size = 0; size < mesh.size(); size += 31) CHECK(fan::ReadMesh(Bytes(mesh.begin(), mesh.begin() + static_cast<std::ptrdiff_t>(size))).empty());
    for (std::size_t size = 0; size < layout.size(); ++size) CHECK(fan::ReadLayout(Bytes(layout.begin(), layout.begin() + static_cast<std::ptrdiff_t>(size))).size() < 15);
    // Any byte wrong: the same.
    for (std::size_t at = 0; at < layout.size(); ++at) {
        Bytes wrong = layout;
        wrong[at] ^= 0xFF;
        CHECK(fan::ReadLayout(wrong).size() <= 4096);
    }
    for (std::size_t at = 0; at < mesh.size(); at += 3) {
        Bytes wrong = mesh;
        wrong[at] ^= 0xFF;
        fan::Found map;
        map.stage = 1, map.mesh = fan::ReadMesh(wrong), map.enemies = Places();
        if (!map.mesh.empty()) (void)fan::Lay(map);
    }
    for (std::size_t at = 8; at < 8 + 6 * 80; ++at) {  // the archive's own table
        Bytes wrong = whole;
        wrong[at] ^= 0xFF;
        (void)fan::Read(InMemory(wrong), 1);
    }
}

TEST_CASE("fan maps: a broken file costs the game's start neither its memory nor its time", "[fan_maps]") {
    // A mesh entry that says it is 600 MB packed, in a file that big: not read.
    Bytes archive = YardArchive();
    const std::uint32_t huge = 600u << 20;
    std::memcpy(archive.data() + 8 + 64 + 4, &huge, 4);
    std::size_t most = 0;
    fan::File file = InMemory(archive);
    const auto read = file.read;
    file.size = 900u << 20;
    file.read = [&](std::uint64_t at, std::uint8_t* out, std::size_t n) {
        most = std::max(most, n);
        return n < (64u << 20) && read(at, out, n);
    };
    std::string why;
    CHECK_FALSE(fan::Read(file, 1, &why));
    CHECK(most < (16u << 20));
    // Corners out of any world, and a floor a grid over never ends.
    std::vector<Quad> quads = Yard();
    quads[0].corners[2] = {1.0e30, 0.0, 1.0e30};
    CHECK(fan::ReadMesh(Mesh(quads)).empty());
    quads = {{{{{-150000, 0, -150000}, {-149999, 0, -150000}, {150000, 0, 150000}, {149999, 0, 150000}}}, {}}};
    for (int i = 0; i < 3; ++i) quads.push_back(quads[0]);
    fan::Found map;
    map.stage = 1, map.mesh = fan::ReadMesh(Mesh(quads));
    REQUIRE(map.mesh.size() == 4);
    CHECK_FALSE(fan::Lay(map, &why));
    CHECK(why == "its walk mesh is too big to be one of the game's");
    // Thousands of polygons more than any map's, all one floor.
    map.mesh = fan::ReadMesh(Mesh(Floor(100, 120.0, -6000.0, 0.0, -6000.0)));
    REQUIRE(map.mesh.size() == 10000);
    CHECK_FALSE(fan::Lay(map, &why));
    CHECK(fan::ReadMesh(Mesh(Floor(150, 50.0, 0.0, 0.0, 0.0))).empty());
    // As many as the biggest real one: laid out.
    map.mesh = fan::ReadMesh(Mesh(Floor(48, 200.0, -4800.0, 0.0, -4800.0)));
    REQUIRE(map.mesh.size() == 2304);
    CHECK(fan::Lay(map, &why));
}

TEST_CASE("fan maps: the arena stands on the maker's own places, the floor fills the rest", "[fan_maps]") {
    const fan::Found map = Read(YardArchive());
    const auto arena = fan::Lay(map);
    REQUIRE(arena);
    CHECK(arena->main_class == "uEm10");
    CHECK(arena->own == 13);  // the twelve in the yard and the loft's; not the roof's nor the one off the map
    CHECK(arena->points.size() == 20);
    CHECK(Apart(arena->points) >= 150.0);
    CHECK(arena->special_points.size() == arena->points.size() - 1);  // a big one does not climb down from the loft
    for (const fan::Point& p : arena->points) CHECK((p[1] == 0.0 || p == fan::Point{3450.0, 200.0, 450.0}));
    CHECK(arena->chests.size() == 8);
    CHECK(Apart(arena->chests) >= 400.0);
    for (const fan::Point& chest : arena->chests) {
        CHECK(chest[1] == 0.0);
        for (const fan::Point& p : arena->points) CHECK(std::hypot(chest[0] - p[0], chest[2] - p[2]) >= 80.0);
    }

    // Many places: theirs alone, no more than an arena has.
    std::vector<fan::Placed> many;
    for (int i = 0; i < 64; ++i) many.push_back({"uEm12", {200.0 + 350.0 * (i % 8), 0.0, 200.0 + 350.0 * (i / 8)}});
    const auto full = fan::Lay(Read(YardArchive("s401", many)));
    REQUIRE(full);
    CHECK(full->own == fan::kPoints);
    CHECK(full->points.size() == static_cast<std::size_t>(fan::kPoints));
    CHECK(full->main_class == "uEm12");

    // None: the floor's.
    const auto bare = fan::Lay(Read(YardArchive("s401", {{"uEm10", {9000, 0, 9000}}})));
    REQUIRE(bare);
    CHECK(bare->own == 0);
    CHECK(bare->points.size() >= 16);

    // Floor far from anything of the maker's is a road behind a wall, perhaps: nothing goes there.
    fan::Found half = map;
    half.objects = {{300.0, 0.0, 300.0}};
    half.enemies = {{"uEm10", {600.0, 0.0, 600.0}}};
    const auto near_them = fan::Lay(half);
    REQUIRE(near_them);
    for (const auto& list : {near_them->points, near_them->chests})
        for (const fan::Point& p : list) CHECK(std::min(std::hypot(p[0] - 600.0, p[2] - 600.0), std::hypot(p[0] - 300.0, p[2] - 300.0)) <= 700.1);

    // No room: said.
    fan::Found tight;
    tight.mesh = fan::ReadMesh(Mesh(Floor(1, 50.0, 0, 0, 0)));
    std::string why;
    CHECK_FALSE(fan::Lay(tight, &why));
    CHECK_FALSE(why.empty());
}

// The Things I've Noticed workshop, 2026-12-16 (i-pics "ours"): a map the mod knows ships a picture of ours, any other has its
// floor plan, with the maker's name beside each.
TEST_CASE("fan maps: every known map seen has a picture of ours, any other its floor plan", "[fan_maps]") {
    namespace plan = rmre5::floorplan;
    for (const EconomyConfig::FanMaps::Known& k : Shipped()->economy().fan_maps.known) {
        INFO(k.id);
        std::ifstream in(test::ConfigDir() / "fan_maps" / (k.id + ".jpg"), std::ios::binary);
        char head[3] = {};
        in.read(head, 3);
        // RE4 Cabin's download was never had here: it gets its plan.
        CHECK((in.gcount() == 3 && head[0] == '\xFF' && head[1] == '\xD8') == (k.id != "fan_re4_cabin"));
    }
    CHECK(plan::Credit("Cixon64") == "by Cixon64");
    CHECK(plan::Credit("Izacky, Kreed, Cixon64, Leolima, Kamia") == "by Izacky +4");
    CHECK(plan::Credit("").empty());

    // A yard of 20 x 5 m standing on end (its long side along z), a loft 3 m over one end of it, and a road far off that no
    // point of the arena stands on.
    std::vector<Quad> quads;
    const auto add = [&](double x, double y, double z, double w, double d, std::vector<int> links) {
        quads.push_back({{{{x, y, z}, {x + w, y, z}, {x + w, y, z + d}, {x, y, z + d}}}, std::move(links)});
    };
    add(0, 0, 0, 500, 1000, {1});
    add(0, 0, 1000, 500, 1000, {0, 2});
    add(0, 300, 1700, 500, 300, {1});
    add(90000, 0, 90000, 500, 500, {});
    const std::vector<fan::Face> mesh = fan::ReadMesh(Mesh(quads));
    REQUIRE(mesh.size() == 4);
    const std::vector<fan::Point> points = {{250, 0, 100}, {250, 0, 900}, {250, 0, 1500}};
    const plan::Picture p = plan::Draw(mesh, points);
    REQUIRE(p.width == plan::kWidth);
    REQUIRE(p.bgr.size() == static_cast<std::size_t>(p.width) * p.height * 3);
    const auto red = [&](int x, int y) { return static_cast<int>(p.bgr[(static_cast<std::size_t>(y) * p.width + static_cast<std::size_t>(x)) * 3 + 2]); };
    int left = p.width, right = -1, top = p.height, bottom = -1;
    for (int y = 0; y < p.height; ++y) {
        for (int x = 0; x < p.width; ++x) {
            if (red(x, y) < 60) continue;
            left = std::min(left, x), right = std::max(right, x), top = std::min(top, y), bottom = std::max(bottom, y);
        }
    }
    // Turned to lie along the picture, and as big as it can be: the road far away takes no room.
    CHECK(right - left > p.width * 7 / 10);
    CHECK(right - left == Catch::Approx(4.0 * (bottom - top)).epsilon(0.05));
    CHECK(std::abs(left - (p.width - 1 - right)) <= 2);
    // The loft's end is the lighter one.
    const int mid = p.height / 2, a = red(left + 20, mid), b = red(right - 20, mid);
    CHECK(std::abs(a - b) > 60);
    // A road of 200 m that goes on from the yard is drawn as far as 15 m from where the arena is played, or the yard would be
    // a speck beside it (Spencer's Garden, The Alleyway).
    quads[1].links = {0, 2, 4};
    add(0, 0, 2000, 500, 20000, {1});
    const plan::Picture road = plan::Draw(fan::ReadMesh(Mesh(quads)), points);
    REQUIRE(road.bgr.size() == p.bgr.size());
    left = road.width, right = -1, top = road.height, bottom = -1;
    for (int y = 0; y < road.height; ++y) {
        for (int x = 0; x < road.width; ++x) {
            if (road.bgr[(static_cast<std::size_t>(y) * road.width + static_cast<std::size_t>(x)) * 3 + 2] < 60) continue;
            left = std::min(left, x), right = std::max(right, x), top = std::min(top, y), bottom = std::max(bottom, y);
        }
    }
    CHECK(right - left > road.width * 7 / 10);
    CHECK(right - left == Catch::Approx(6.0 * (bottom - top)).epsilon(0.08));
    // No floor, no picture.
    CHECK(plan::Draw({}, points).bgr.empty());
    CHECK(plan::Bitmap({}).empty());

    const std::vector<std::uint8_t> file = plan::Bitmap(p);
    REQUIRE(file.size() == 54u + 512u * 3u * 160u);
    CHECK(file[0] == 'B');
    CHECK(file[1] == 'M');
    CHECK(file[18] + 256 * file[19] == plan::kWidth);
    // The last row of the file is the picture's first.
    CHECK(std::equal(p.bgr.begin(), p.bgr.begin() + p.width * 3, file.end() - p.width * 3));
}

TEST_CASE("fan maps: names, makers and ids as the downloads give them", "[fan_maps]") {
    const fan::Info info = fan::ReadInfo("\xEF\xBB\xBFname=STAGE | The Alleyway\r\nversion=2\r\nAuthor = cixon, thehauntedsparten\r\ndescription=x=y");
    CHECK(info.name == "STAGE | The Alleyway");
    CHECK(info.maker == "cixon, thehauntedsparten");
    CHECK(fan::ReadInfo("").name.empty());
    CHECK(fan::ReadInfo("no pairs\nhere").maker.empty());
    CHECK(fan::ShownName("STAGE | The Alleyway") == "The Alleyway");
    CHECK(fan::ShownName("RE4 Village map - Daytime \xE2\x98\x80\xEF\xB8\x8F") == "RE4 Village map - Daytime");
    CHECK(fan::ShownName("Racoon City Cemetery The Village 1063 0.3 2026-08-30T21-13Z x") == "Racoon City Cemetery The");
    CHECK(fan::ShownName("My_Own_Map") == "My Own Map");
    CHECK(fan::ShownName("\xE5\xA4\xA9").empty());
    CHECK(fan::ShownName("").empty());
    CHECK(fan::IdOf("STAGE | The Alleyway!") == "fan_stage_the_alleyway");
    CHECK(fan::IdOf("\xE2\x98\x80") == "fan_");
}

TEST_CASE("fan maps: a map the mod does not know is the same one whatever else is there", "[fan_maps]") {
    const EconomyConfig::FanMaps& maps = Shipped()->economy().fan_maps;
    // How many of its maker's own pickups one keeps (the Things I've Noticed workshop, 2026-12-16; floor_pickups.h).
    CHECK(maps.floor_grenades == 12);
    CHECK(maps.floor_herbs == 14);
    const fan::Named known = fan::NameOf(maps, 1, "The Alleyway\\x\\s401.arc", {});
    CHECK(known.id == "fan_the_alleyway");
    CHECK(known.maker == "Cixon64, thehauntedsparten");
    CHECK(fan::NameOf(maps, 4, "RE4 Castle\\s404.arc", {}).cult);
    // A download with a map for each of two stages: two ids, neither of them hanging on the other being there.
    const fan::Info pack{"My Two Maps", "Somebody"};
    const fan::Named one = fan::NameOf(maps, 1, "two\\a\\s401.arc", pack), two = fan::NameOf(maps, 2, "two\\b\\s402.arc", pack);
    CHECK(one.id == "fan_my_two_maps_s401");
    CHECK(two.id == "fan_my_two_maps_s402");
    CHECK(one.maker == "Somebody");
    CHECK(fan::ToldApart(one.name, 1, {}) == "My Two Maps");
    CHECK(fan::ToldApart(two.name, 2, {"my two maps"}) == "My Two Maps 402");
    CHECK(fan::ToldApart("The Mines", 1, {"The Mines", "The Mines 401"}) == "The Mines 401B");  // nor like a map of the game's
    CHECK(fan::ToldApart(std::string(30, 'x'), 3, {std::string(30, 'x')}).size() <= 30);
    // Its folder's name when it says none; no maker when it says none.
    CHECK(fan::NameOf(maps, 3, "Harbour 999 1.0\\s403.arc", {}).name == "Harbour");
    CHECK(fan::NameOf(maps, 3, "Harbour 999 1.0\\s403.arc", {}).maker.empty());
    // Nothing the menus can show, or a file by itself: a name all the same, and two such are two maps.
    const fan::Named sky = fan::NameOf(maps, 1, "\xE5\xA4\xA9\\s401.arc", {}), sea = fan::NameOf(maps, 1, "\xE6\xB5\xB7\\s401.arc", {}),
                     loose = fan::NameOf(maps, 1, "s401.arc", {});
    CHECK(sky.name == "Fan Map 401");
    CHECK(loose.name == "Fan Map 401");
    CHECK(sky.id != sea.id);
    CHECK(sky.id != loose.id);
    CHECK(sky.id == fan::NameOf(maps, 1, "\xE5\xA4\xA9\\deeper\\s401.arc", {}).id);
}

TEST_CASE("fan maps: a map keeps its key, also after others went", "[fan_maps]") {
    std::map<std::string, int> keys;
    CHECK(fan::KeyOf(keys, "fan_a") == fan::kFirstKey);
    CHECK(fan::KeyOf(keys, "fan_b") == fan::kFirstKey + 1);
    CHECK(fan::KeyOf(keys, "fan_a") == fan::kFirstKey);
    keys.erase("fan_a");
    CHECK(fan::KeyOf(keys, "fan_b") == fan::kFirstKey + 1);
    keys["fan_bad"] = 7;  // a file edited by hand: never a Mercenaries stage's own key
    CHECK(fan::KeyOf(keys, "fan_bad") == fan::kFirstKey);
    for (int i = 0; i < 100; ++i) (void)fan::KeyOf(keys, "fan_" + std::to_string(i));
    CHECK(fan::KeyOf(keys, "fan_one_too_many") == -1);
    std::set<int> seen;
    for (const auto& [id, key] : keys) {
        CHECK((key >= fan::kFirstKey && key <= fan::kLastKey));
        CHECK(seen.insert(key).second);
    }
}

TEST_CASE("fan maps: the downloads the mod knows are named by their folder, page or own name", "[fan_maps]") {
    const EconomyConfig::FanMaps& maps = Shipped()->economy().fan_maps;
    REQUIRE(maps.enabled);
    CHECK(maps.known.size() == 8);  // seven downloads, one of them two maps
    const auto id = [&](std::string_view below, std::string_view name = {}) {
        const auto* k = fan::Recognise(maps, below, name);
        return k != nullptr ? k->id : std::string();
    };
    CHECK(id("The Alleyway\\nativePC_MT\\Image\\Archive\\s401.arc") == "fan_the_alleyway");
    CHECK(id("the alleyway\\s401.arc") == "fan_the_alleyway");
    CHECK(id("Alleyway 1072 2 2026-09-01T14-44Z RV9b1og6Q\\nativePC_MT\\Image\\Archive\\s401.arc") == "fan_the_alleyway");
    CHECK(id("some folder\\s401.arc", "STAGE | The Alleyway") == "fan_the_alleyway");
    CHECK(id("RE4 Castle By WonderBoyCreations 1105 1 2026\\s404.arc") == "fan_re4_castle");
    CHECK(id("Allyson Encounter Night Terror Town 765 1.1.0 x\\s403.arc") == "fan_night_terror_town");
    CHECK(id("Allyson Encounter Night Terror Wetland 765 1.1.0 x\\s403.arc") == "fan_night_terror_wetland");
    CHECK(id("Night Terror\\a\\s403.arc", "Allyson Encounter Night Terror Wetland") == "fan_night_terror_wetland");
    CHECK(id("Night Terror\\a\\s403.arc").empty());  // which of the two, nobody knows: its own name then
    CHECK(id("My Mines\\s401.arc").empty());
    CHECK(id("mines 11072\\s401.arc").empty());
    CHECK(id("mines1072\\s401.arc").empty());
    for (const auto& k : maps.known) {
        INFO(k.id);
        CHECK(fan::ShownName(k.name) == k.name);  // as the menus can show it
        CHECK_FALSE(k.author.empty());
    }
    // Without the 4GB Patch: The Alleyway's weight fits, the Cemetery's and Village by Day's do not.
    CHECK(fan::FitsPlainGame(maps, {82.1, 98.7, 21.2}));
    CHECK(fan::FitsPlainGame(maps, {71.9, 112.3, 10.6}));
    CHECK_FALSE(fan::FitsPlainGame(maps, {168.9, 193.4, 119.9}));
    CHECK_FALSE(fan::FitsPlainGame(maps, {578.4, 718.4, 86.7}));
    CHECK_FALSE(fan::FitsPlainGame(maps, {80.0, 464.5, 42.9}));
}

TEST_CASE("fan maps: each is an arena of its own beside the stage it is made over", "[fan_maps]") {
    const auto content = WithFans();
    CHECK(content->maps().size() == Shipped()->maps().size() + 3);
    const MapDef* m = content->FindMapByStage(fan::kFirstKey);
    REQUIRE(m != nullptr);
    CHECK(m->id == "fan_the_alleyway");
    CHECK(m->name == "The Alleyway");
    REQUIRE(m->fan);
    CHECK(m->fan->maker == "Someone");
    CHECK(m->LoadedStage() == 1);
    CHECK(m->rotation);
    CHECK(m->NeedsHourglasses());
    CHECK(m->points.size() == 20);
    CHECK(m->chests.size() == 8);
    const MapDef* mines = content->FindMapByStage(1);
    REQUIRE(mines != nullptr);
    CHECK_FALSE(mines->fan);
    CHECK_FALSE(mines->NeedsHourglasses());
    CHECK(m->roster.size() == mines->roster.size());  // both are of town Majini
    CHECK(m->max_alive == mines->max_alive);
    CHECK(m->SharesStage(*mines));
    CHECK(mines->SharesStage(*m));
    CHECK_FALSE(m->SharesStage(*m));
    CHECK_FALSE(mines->SharesStage(*mines));
    CHECK_FALSE(m->SharesStage(*content->FindMapByStage(2)));
    // Its maker filled the castle with town Majini, though stage 4 has the bases': those of a stage that has them too.
    const MapDef* castle = content->FindMapByStage(fan::kFirstKey + 1);
    REQUIRE(castle != nullptr);
    CHECK(castle->LoadedStage() == 4);
    CHECK(castle->fan->cult);
    CHECK_FALSE(castle->NeedsHourglasses());  // four of its own
    CHECK(std::any_of(castle->roster.begin(), castle->roster.end(), [](const MapEnemy& e) { return e.unit_class == "uEm10"; }));
    CHECK(std::none_of(castle->roster.begin(), castle->roster.end(), [](const MapEnemy& e) { return e.unit_class == "uEm14"; }));
    // Two yards of one stage are the game's own file: no clash.
    CHECK_FALSE(content->FindMapByStage(712)->SharesStage(*content->FindMapByStage(713)));
    CHECK(content->FindMapByStage(712)->NeedsHourglasses());
    // Not a maps.json: as it was.
    CHECK(fan::AddMaps("nonsense", Three()) == "nonsense");

    const auto refuses = [](const std::function<void(json&)>& edit) { return !ErrorsWith(edit).empty(); };
    CHECK_FALSE(refuses([](json&) {}));
    CHECK(refuses([](json& m) { m["stage"] = 8; }));
    CHECK(refuses([](json& m) { m["stage"] = 92; }));
    CHECK(refuses([](json& m) { m["loads"] = 8; }));
    CHECK(refuses([](json& m) { m.erase("loads"); }));
    CHECK(refuses([](json& m) { m.erase("fan"); }));  // a Mercenaries stage under another key is a fan map's only
    CHECK(refuses([](json& m) { m["fan"]["by"] = 1; }));
}

TEST_CASE("fan maps: a normal run meets them first, never next to the stage they are made over", "[fan_maps]") {
    const auto content = WithFans();
    const std::vector<int> pool = Pool(*content);
    int with = 0, runs = 0, again = 0;
    for (std::uint64_t seed = 1; seed <= 200; ++seed) {
        INFO("seed " << seed);
        for (const bool fought : {false, true}) {
            test::Harness h(content, Seasoned(*content, fought));
            h.rc.SetArenaPool(pool, seed % 3 == 0 ? 1 : -1);
            REQUIRE(h.rc.StartRun("chris", seed, "", Longest(*content)).ok());
            const RunMap& map = h.rc.state().run_map;
            if (!fought) ++runs, with += FansOn(map) > 0 ? 1 : 0;
            else again += FansOn(map) > 0 ? 1 : 0;
            for (std::size_t d = 0; d < map.layers.size(); ++d)
                for (const RunMapNode& n : map.layers[d])
                    for (std::size_t l = d > 2 ? d - 2 : 0; l < d; ++l)
                        for (const RunMapNode& o : map.layers[l]) CHECK_FALSE(SharesStage(*content, n.map_key, o.map_key));
        }
    }
    CHECK(with == runs);  // first in line until fought on
    CHECK(again > runs / 2);
    CHECK(again < runs);
    // The menu's NEW tag, until a win there.
    test::Harness h(content, Seasoned(*content, true));
    CHECK(h.rc.MapIsNew(fan::kFirstKey));
    h.rc.NoteMapWon(fan::kFirstKey);
    CHECK_FALSE(h.rc.MapIsNew(fan::kFirstKey));
    // A run's first arena: the new ones, then any.
    test::Harness first(content, Seasoned(*content));
    CHECK(first.rc.FirstInLine({0, 1, fan::kFirstKey, 100}) == std::vector<int>{fan::kFirstKey});
    CHECK(h.rc.FirstInLine({0, 1, fan::kFirstKey, 100}).size() == 4);
}

// Online only those the host's session gives (the ones both PCs have, test_online_fan_maps.cpp): none there, its map is the same.
TEST_CASE("fan maps: online only the ones both PCs have, never in a daily run or on the Style boards, whose maps stay what they were", "[fan_maps]") {
    const auto content = WithFans();
    const std::vector<int> pool = Pool(*content);
    const auto keys = [](const RunMap& map) {
        std::vector<int> out;
        for (const auto& layer : map.layers)
            for (const RunMapNode& n : layer) out.push_back(n.map_key);
        return out;
    };
    for (std::uint64_t seed = 1; seed <= 40; ++seed) {
        INFO("seed " << seed);
        RunControllerOptions online;
        online.capabilities = Capabilities::All();
        online.online = true;
        std::vector<std::vector<int>> host, style;
        for (const auto& c : {content, Shipped()}) {
            RunController rc(c, Seasoned(*c), online);
            rc.SetArenaPool(Pool(*Shipped()), 0);
            REQUIRE(rc.StartRun("chris", seed, "", "short").ok());
            host.push_back(keys(rc.state().run_map));
            test::Harness h(c, Seasoned(*c));
            h.rc.SetArenaPool(c == content ? pool : Pool(*c), 0);
            REQUIRE(h.rc.StartStyleRun("chris", seed).ok());
            style.push_back(keys(h.rc.state().run_map));
        }
        CHECK(host[0] == host[1]);
        CHECK(style[0] == style[1]);
        CHECK(std::none_of(host[0].begin(), host[0].end(), IsFan));
        CHECK(std::none_of(style[0].begin(), style[0].end(), IsFan));
    }
    for (const char* date : {"2026-12-15", "2026-12-16", "2026-12-17"}) {
        std::vector<std::vector<int>> daily;
        for (const auto& c : {content, Shipped()}) {
            test::Harness h(c, Seasoned(*c));
            h.rc.SetArenaPool(c == content ? pool : Pool(*c), 0);
            REQUIRE(h.rc.StartDailyRun(date).ok());
            daily.push_back(keys(h.rc.state().run_map));
        }
        CHECK(daily[0] == daily[1]);
        CHECK(std::none_of(daily[0].begin(), daily[0].end(), IsFan));
    }
}

TEST_CASE("fan maps: without any, every run is what it was", "[fan_maps]") {
    // The same seed with the fan maps in the content and out of the pool: the same map.
    const auto content = WithFans();
    for (std::uint64_t seed = 1; seed <= 60; ++seed) {
        std::vector<std::string> shape;
        for (const auto& c : {content, Shipped()}) {
            test::Harness h(c, Seasoned(*c, true));
            h.rc.SetArenaPool(Pool(*Shipped()), -1);
            REQUIRE(h.rc.StartRun("chris", seed, "", Longest(*c)).ok());
            std::string text;
            for (const auto& layer : h.rc.state().run_map.layers)
                for (const RunMapNode& n : layer) text += std::to_string(n.map_key) + n.route_id + n.break_in + (n.stop ? "?" : "") + ";";
            shape.push_back(std::move(text));
        }
        CHECK(shape[0] == shape[1]);
    }
}

TEST_CASE("fan maps: the online boards have the names the mod gives, never a player's own folder's", "[fan_maps]") {
    auto entries = Three();
    entries[2].id = "fan_our_house_s406", entries[2].name = "Our House";
    const auto content = test::Load(ShippedSources(entries));
    for (const auto& [key, shown] : std::map<int, std::string>{{entries[0].key, "The Alleyway"}, {entries[2].key, "Fan map"}, {1, Shipped()->FindMapByStage(1)->name}}) {
        Capabilities caps = Capabilities::All();
        caps.Remove(cap::kDirector);
        test::Harness h(content, Seasoned(*content), caps);
        h.rc.SetArenaPool(Pool(*content), key);
        REQUIRE(h.rc.StartRun("chris", 5, "", Longest(*content)).ok());
        h.rc.SetMapStage(key);
        (void)test::ClearArena(h.rc, 0.0);
        REQUIRE(h.rc.ContinueToRewards().ok());
        REQUIRE(h.rc.ChooseReward(0).ok());
        REQUIRE(h.rc.LeaveShop().ok());
        REQUIRE(h.rc.ChooseRoute(0).ok());
        REQUIRE(h.rc.BeginArena(100.0).ok());  // on the same map: the one it ends on
        REQUIRE(h.rc.OnPlayerDied(110.0).ok());
        const auto s = h.rc.EndRun();
        REQUIRE(s.ok());
        REQUIRE(s.value().receipt.arenas.size() == 2);
        for (const ReceiptArena& a : s.value().receipt.arenas) CHECK(a.map == shown);
        CHECK(s.value().arenas[0].arena_name == content->FindMapByStage(key)->name);  // the player's own results keep it
        CHECK(s.value().final_arena == content->FindMapByStage(key)->name);
    }
}

TEST_CASE("fan maps: a run gone on with after one was taken out has another map there", "[fan_maps]") {
    const auto content = WithFans();
    int replaced = 0;
    for (std::uint64_t seed = 1; seed <= 30; ++seed) {
        INFO("seed " << seed);
        test::Harness h(content, Seasoned(*content));
        h.rc.SetArenaPool(Pool(*content), fan::kFirstKey);
        REQUIRE(h.rc.StartRun("chris", seed, "", Longest(*content)).ok());
        REQUIRE(h.rc.state().run_map.layers[0][0].map_key == fan::kFirstKey);
        REQUIRE(h.rc.SaveResumePoint("").ok());
        const RunMap planned = h.rc.state().run_map;
        for (const auto& c : {content, Shipped()}) {
            test::Harness on(c, h.rc.profile());
            on.rc.SetArenaPool(Pool(*c), 0);
            REQUIRE(on.rc.ResumeRun().ok());
            const RunMap& map = on.rc.state().run_map;
            REQUIRE(map.layers.size() == planned.layers.size());
            for (std::size_t d = 0; d < map.layers.size(); ++d) {
                for (std::size_t n = 0; n < map.layers[d].size(); ++n) {
                    const int was = planned.layers[d][n].map_key, now = map.layers[d][n].map_key;
                    if (c == content || !IsFan(was)) {
                        CHECK(now == was);
                        continue;
                    }
                    ++replaced;
                    const MapDef* m = c->FindMapByStage(now);
                    REQUIRE(m != nullptr);
                    CHECK_FALSE(m->boss);
                    for (std::size_t o = 0; o < map.layers[d].size(); ++o) CHECK((o == n || map.layers[d][o].map_key != now));
                }
            }
            CHECK(IsFan(on.rc.PlannedMapKey()) == (c == content));
        }
    }
    CHECK(replaced > 30);
}

TEST_CASE("fan maps: Los Iluminados are at home on the RE4 ones", "[fan_maps]") {
    const auto content = WithFans();
    int cults = 0, home = 0;
    for (std::uint64_t seed = 1; seed <= 200; ++seed) {
        INFO("seed " << seed);
        test::Harness h(content, Seasoned(*content, true));
        h.rc.SetArenaPool(Pool(*content), 0);
        h.rc.SetProjectBingo({std::string(bingo::kCult)});
        REQUIRE(h.rc.StartRun("chris", seed, "", Longest(*content)).ok());
        const RunMap& map = h.rc.state().run_map;
        std::string shown;
        for (const auto& layer : map.layers) {
            for (const RunMapNode& n : layer) shown += std::to_string(n.map_key) + (n.bingo.empty() ? " " : "! ");
            shown += "| ";
        }
        INFO(shown);
        for (std::size_t d = 0; d < map.layers.size(); ++d) {
            for (const RunMapNode& n : map.layers[d]) {
                if (n.bingo != bingo::kCult) continue;
                ++cults;
                const MapDef* m = content->FindMapByStage(n.map_key);
                REQUIRE(m != nullptr);
                home += m->fan && m->fan->cult ? 1 : 0;
                for (const RunMapNode& o : map.layers[d]) CHECK((&o == &n || o.map_key != n.map_key));
                if (!m->fan) continue;
                for (std::size_t l = d >= 2 ? d - 2 : 0; l < std::min(d + 3, map.layers.size()); ++l)
                    for (const RunMapNode& o : map.layers[l]) CHECK((l == d || !SharesStage(*content, o.map_key, n.map_key)));
            }
        }
    }
    CHECK(cults > 50);
    // A coin toss (the "Los Iluminados on every map" workshop, 2026-12-25, maps "coin"): about half at home, but where both
    // are near already; the others on the map their fork had.
    INFO(home << " of " << cults << " at home");
    CHECK(home * 10 > cults * 3);
    CHECK(home * 10 < cults * 7);
    // Their arena's line says which (rm::CultLine).
    const auto& cult = content->economy().project_bingo.cult;
    for (const MapDef& m : content->maps()) {
        if (m.fan && m.fan->cult) CHECK(CultLine(*content, m.stage) == cult.line);
    }
    CHECK(CultLine(*content, 0) == cult.line_away);
}

// The seven downloads the workshop's answers name, where they are unpacked on the PC they were studied on: RM_FAN_MAPS_DIR.
TEST_CASE("fan maps: a stage is read again when the next arena's file of its name is another one", "[fan_maps]") {
    namespace sf = rmre5::stagefiles;
    CHECK(sf::IsStageArchive("Image\\Archive\\s401"));
    CHECK(sf::IsStageArchive("Image\\Archive\\S401Sub"));
    CHECK(sf::IsStageArchive("image/archive/s100"));
    CHECK_FALSE(sf::IsStageArchive("Image\\Archive\\s40"));
    CHECK_FALSE(sf::IsStageArchive("Image\\Archive\\s4011"));
    CHECK_FALSE(sf::IsStageArchive("Image\\Archive\\uEm11"));
    CHECK_FALSE(sf::IsStageArchive("Image\\Archive\\ShopResource"));
    CHECK_FALSE(sf::IsStageArchive(""));

    const std::string mines = "Image\\Archive\\s401", deck = "Image\\Archive\\s406", other = "Image\\Archive\\sound";
    std::wstring now;  // the file s401 is read from now
    const auto wanted = [&](const std::string& path) { return path == mines ? now : std::wstring(); };
    sf::Files held;
    // The Mines, new: the game reads its own.
    CHECK(sf::ToReadAgain({{mines, 1}}, wanted, held).empty());
    // The Mines again: kept, as the game does.
    CHECK(sf::ToReadAgain({{mines, 3}}, wanted, held).empty());
    // The Alleyway, made over the Mines: the same name, another file. Only it, and only once.
    now = L"C:\\mods\\Maps\\The Alleyway\\s401.arc";
    CHECK(sf::ToReadAgain({{other, 3}, {mines, 3}}, wanted, held) == std::vector<std::size_t>{1});
    CHECK(sf::ToReadAgain({{mines, 3}}, wanted, held).empty());
    // Another maker's map over the same stage.
    now = L"C:\\mods\\Maps\\Other\\s401.arc";
    CHECK(sf::ToReadAgain({{mines, 3}}, wanted, held) == std::vector<std::size_t>{0});
    // Back to the Mines.
    now.clear();
    CHECK(sf::ToReadAgain({{"IMAGE\\ARCHIVE\\S401", 3}}, [](const std::string&) { return std::wstring(); }, held) == std::vector<std::size_t>{0});
    // Through another stage: let go of (0) and new again (1), the game reads it itself.
    now = L"C:\\mods\\Maps\\Other\\s401.arc";
    CHECK(sf::ToReadAgain({{mines, 0}, {deck, 1}}, wanted, held).empty());
    CHECK(held.count("image\\archive\\s401") == 0);
    CHECK(sf::ToReadAgain({{deck, 0}, {mines, 1}}, wanted, held).empty());
    CHECK(sf::ToReadAgain({{mines, 3}}, wanted, held).empty());
}

TEST_CASE("fan maps: the real downloads", "[.][fan_maps_real]") {
#pragma warning(suppress : 4996)
    const char* dir = std::getenv("RM_FAN_MAPS_DIR");
    if (dir == nullptr) SKIP("RM_FAN_MAPS_DIR is not set");
    for (const auto& file : std::filesystem::recursive_directory_iterator(dir)) {
        const int stage = fan::StageOfFile(file.path().filename().string());
        if (stage < 0) continue;
        std::FILE* in = nullptr;
        REQUIRE(fopen_s(&in, file.path().string().c_str(), "rb") == 0);
        const fan::File reader{std::filesystem::file_size(file.path()), [in](std::uint64_t at, std::uint8_t* out, std::size_t n) {
                                   return _fseeki64(in, static_cast<long long>(at), SEEK_SET) == 0 && std::fread(out, 1, n, in) == n;
                               }};
        std::string why;
        const auto map = fan::Read(reader, stage, &why);
        std::fclose(in);
        std::printf("%s\n", file.path().string().c_str());
        if (!map) {
            std::printf("  refused: %s\n", why.c_str());
            continue;
        }
        const auto arena = fan::Lay(*map, &why);
        std::printf("  file %.1f textures %.1f heap %.1f MB; %zu polygons, %zu places, %d hourglasses\n", map->weight.file_mb, map->weight.textures_mb,
                    map->weight.heap_mb, map->mesh.size(), map->enemies.size(), map->hourglasses);
        CHECK(arena);
        if (!arena) {
            std::printf("  no arena: %s\n", why.c_str());
            continue;
        }
        std::printf("  %zu points (%d the maker's), %zu for big ones, %zu chests, %s\n", arena->points.size(), arena->own, arena->special_points.size(),
                    arena->chests.size(), arena->main_class.c_str());
        for (const fan::Point& p : arena->points) std::printf("    [%.0f, %.0f, %.0f]", p[0], p[1], p[2]);
        if (const std::string out = file.path().string() + ".arena.json"; std::filesystem::exists(std::filesystem::path(dir) / "draw.txt"))
            test::WriteText(out, json{{"points", arena->points}, {"special", arena->special_points}, {"chests", arena->chests}}.dump());
        std::printf("\n  chests");
        for (const fan::Point& p : arena->chests) std::printf(" [%.0f, %.0f, %.0f]", p[0], p[1], p[2]);
        std::printf("\n");
    }
}

TEST_CASE("Village uses its day archive with the native night look offline only", "[map_looks][gift]") {
    const auto content = WithFans();
    RunMap map;
    map.layers.resize(1);
    auto& node = map.layers[0].emplace_back();
    node.map_key = fan::kFirstKey + 2;
    Rng rng = Rng::Derive(42, streams::kLook);
    PlanLooks(*content, rng, map);
    REQUIRE(LookOf(*content, node));
    CHECK(LookOf(*content, node)->id == "night");
    PlanLooks(*content, rng, map, 0, true);
    CHECK_FALSE(LookOf(*content, node));
}
