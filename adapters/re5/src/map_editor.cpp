#include "map_editor.h"

#include <windows.h>

#include "taunt_set.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <map>
#include <numeric>
#include <optional>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <imgui.h>
#include <imgui_internal.h>

#include "director.h"
#include "engine.h"
#include "hooks.h"
#include "log.h"
#include "majini_look.h"
#include "memory.h"
#include "overlay.h"
#include "re5_layout.h"
#include "resources.h"
#include "world.h"
#include "rm/common.h"
#include "rm/content.h"
#include "rm/map_edits.h"
#include "rm/run_controller.h"
#include "rm/screen_fx.h"

namespace rmre5::mapeditor {
namespace {

using Point = std::array<double, 3>;

constexpr double kNearReach = 1500.0;     // engine units (15 m): "the nearest point" to the player
constexpr double kLaserPick = 500.0;      // a point or a taken-out point within 5 m of the laser
constexpr float kLaserReach = 6000.0f;    // the laser's ray: 60 m from the camera
constexpr float kGroundProbe = 1200.0f;   // the ground under the laser: up to 12 m below its hit
constexpr double kMarkerReach = 8000.0;   // points farther than 80 m are not drawn
constexpr float kMarkerLift = 60.0f;      // drawn a little above the ground they stand on
constexpr int kListRows = 12;
constexpr float kObjectReach = 1000.0f;       // objects listed within 10 m of the player
constexpr float kLaserObjectReach = 600.0f;   // and within 6 m of the laser (a door's record is at its hinge)
constexpr std::size_t kObjectRows = 10;
constexpr unsigned short kPadCombo = 0x0040 | 0x0080;  // XInput left and right stick clicks (L3 + R3)
// Held this long they open the editor in a match: a quick click of both is the game's taunt and reaches the game (the
// user, 2026-12-13: "can't taunt with certain characters like piers or wesker"; on 2026-12-09 Midnight Wesker's taunts
// opened the editor seven times). Open, a press closes it.
constexpr ULONGLONG kPadHoldMs = 600;
constexpr double kReached = 300.0;        // a test enemy within 3 m of the player has reached him
constexpr double kTooClose = 400.0;       // a point within 4 m of the player is not worth a test
constexpr double kTestBase = 20.0;        // seconds a test enemy gets, plus one per 1.5 m away, up to 90
constexpr double kTestPerMetre = 1.0 / 1.5;
constexpr double kTestMax = 90.0;
constexpr double kKeepGoingPause = 1.0;   // seconds between one result and the next tests
constexpr int kMaxTestsAtOnce = 8;        // test enemies out at the same time (the user, 2026-12-06: "test more spawners at a time")
constexpr std::size_t kUndoSteps = 40;

// The map view (the user, 2026-12-06: "see the map layout right now, place from there spawners"): the floor around the
// arena drawn from above with the game's own collision query (engine::CastSegment), a few cells each game tick.
constexpr double kScanMargin = 1500.0;    // 15 m past the farthest point
constexpr double kScanMinHalf = 3000.0;   // at least 30 m each way from the player
constexpr double kScanMaxHalf = 12000.0;  // at most 120 m each way
constexpr double kScanMaxCells = 40000.0; // cells grow past this many
constexpr float kScanTop = 2500.0f;       // the top ray starts 25 m above the floor the scan started on
constexpr float kScanDepth = 3000.0f;     // and every downward ray ends 30 m below it
constexpr double kScanBudgetMs = 1.5;     // ray time per game tick
constexpr int kScanRaysPerTick = 3000;
constexpr float kWallProbe = 90.0f;       // a wall: something across the cell 0.9 m over its floor
constexpr double kPickReach = 150.0;      // a point within 1.5 m (on the ground plane) of the map's spot is "there"
constexpr double kOtherFloor = 250.0;     // a point 2.5 m above or below the drawn floor is on another one
constexpr std::array<double, 3> kCellSizes{50.0, 100.0, 200.0};
constexpr const char* kCellNames[] = {"0.5 m", "1 m", "2 m"};

std::atomic<bool> g_enabled{false};
std::atomic<int> g_serial{0};
std::atomic<bool> g_invulnerable{false};
std::atomic<bool> g_holdWaves{false};
bool g_editorRunPending = false;  // MAP EDITOR started a run: invulnerable once it is on
bool g_keepGoing = false;
bool g_open = false;
bool g_justOpened = false;
bool g_used = false;  // opened once this session: the points show in the world from then on
bool g_showMarkers = true;
std::filesystem::path g_file;
std::string g_status;
int g_stepIndex = -1;  // "next point": the point the player was sent to last
int g_testClass = 0;
int g_testClassBig = -1;  // the class tested on big-enemy points (-1: the same as the others)
int g_testsAtOnce = 3;
int g_travelPick = -1;     // the map list's choice (a map key)
int g_travelRequest = -1;  // asked for, for the game tick (TakeTravelRequest)
unsigned short g_prevPad = 0;
ULONGLONG g_padHeldSince = 0;  // both stick clicks down since (0: not both)
bool g_padFired = false;       // this hold opened or closed the editor already

// The window's tabs; LB and RB on the pad step through them.
enum Tab { kTabPoints, kTabMap, kTabTests, kTabObjects, kTabMaps, kTabCount };
constexpr const char* kTabNames[kTabCount] = {"Points", "Map view", "Tests", "Objects", "Other maps"};
int g_tab = kTabPoints;
int g_tabRequest = -1;

// Where the middle of the screen (the laser while aiming) meets the world: the ray's hit and the
// ground under it (a hit on a wall is no place to stand). Worked out on the game tick.
struct Laser {
    Point hit{};
    Point ground{};
    double distance = 0.0;  // from the player
};
std::optional<Laser> g_laser;
std::optional<Laser> g_laserAtOpen;  // held while the window is up

struct Pending {
    enum class Kind { None, Warp, Spawn } kind = Kind::None;
    float pos[3]{};
    std::string unitClass;
};
std::vector<Pending> g_pending;

double DistanceSq(const Point& a, const Point& b);

// Testing points: a test enemy at each; did it reach the player, how fast? Several at once.
struct TestResult {
    Point pos{};
    int index = 0;
    enum class Kind { Reached, NotReached, Lost, NoSpawn } kind = Kind::NotReached;
    double seconds = 0.0;
    double closest = 0.0;  // how near it came (engine units)
};
struct PointTest {
    int mapKey = -1;
    Point pos{};
    int index = 0;
    std::string unitClass;
    std::uintptr_t unit = 0;
    double started = 0.0, limit = 0.0, closest = 0.0, distance = 0.0, now = 0.0;
};
std::vector<PointTest> g_tests;
struct TestRequest {
    int mapKey = -1;
    Point pos{};
    int index = 0;
    std::string unitClass;
};
std::vector<TestRequest> g_testRequests;  // waiting for a free test slot (g_testsAtOnce)
bool g_stopTests = false;
double g_nextAutoTest = 0.0;  // keep going: no new tests before this
std::map<int, std::vector<TestResult>> g_results;  // by map key, this game session
std::string g_testLine;  // the HUD line while tests run
std::string g_doneLine;  // the last result, a moment after it
double g_doneLineUntil = 0.0;

// Undo: the whole edits as they were before each change the window made.
struct UndoStep {
    rm::MapEdits before;
    int mapKey = -1;
    std::string what;
};
std::vector<UndoStep> g_undo;

// --- the map view's state -------------------------------------------------------------------
enum class Cell : std::uint8_t { Unscanned, Empty, Floor, Covered, Wall };
struct MapScan {
    int mapKey = -1;
    double originX = 0.0, originZ = 0.0;  // the corner of cell (0, 0)
    double cell = 100.0;                  // engine units a side
    int w = 0, h = 0;
    double refY = 0.0;                    // the floor the player stood on when it started
    float cutoff = 220.0f;                // a hit higher than this over refY is a roof or a wall's top
    std::vector<float> height;            // the floor's (Floor, Covered), the top's (Wall)
    std::vector<Cell> kind;
    std::vector<int> order;               // cells by distance from where it started
    std::size_t next = 0;
    int rays = 0;
    double started = 0.0, seconds = 0.0;
    bool active = false;
    bool failed = false;                  // the game's query did not answer
    int serial = 0;                       // grows with every change (the colours' cache)
};
MapScan g_scan;
std::vector<ImU32> g_cellColours;
int g_cellColoursSerial = -1;
int g_scanCellChoice = 1;
float g_scanCutoff = 220.0f;

struct Spot {
    double x = 0.0, z = 0.0;
};
std::optional<Spot> g_pick;   // the map's chosen spot (a click, or the pad's crosshair)
bool g_mapFollow = true;      // the map's middle is the player
bool g_mapTurn = false;       // the camera's way is up
bool g_miniMap = false;       // a small map on screen while the window is closed
double g_mapZoom = 0.0;       // pixels a metre (0: fit at the next draw)
Point g_mapCenter{};
int g_clickMode = 1;          // a left click: 0 picks the spot, 1 adds a point, 2 a big-enemy point, 3 sends you there
bool g_rightDragged = false;

// A spot asked for on the map, its ground found on the game tick, then the action.
struct Probe {
    enum class Action { AddPoint, AddSpecial, Warp, Spawn } action = Action::AddPoint;
    int mapKey = -1;
    double x = 0.0, z = 0.0;
    float fromY = 0.0f, toY = 0.0f;
    std::string unitClass;
};
std::vector<Probe> g_probes;

double Seconds() { return static_cast<double>(GetTickCount64()) / 1000.0; }

const TestResult* ResultAt(int mapKey, const Point& p) {
    const auto it = g_results.find(mapKey);
    if (it == g_results.end()) return nullptr;
    for (const TestResult& r : it->second) {
        if (DistanceSq(r.pos, p) <= rm::kMapEditMatchRadius * rm::kMapEditMatchRadius) return &r;
    }
    return nullptr;
}

void Record(int mapKey, TestResult result) {
    auto& list = g_results[mapKey];
    std::erase_if(list, [&](const TestResult& r) { return DistanceSq(r.pos, result.pos) <= rm::kMapEditMatchRadius * rm::kMapEditMatchRadius; });
    list.push_back(result);
}

// A test running or waiting for that point.
bool Testing(int mapKey, const Point& p) {
    const auto same = [&](const Point& q) { return DistanceSq(q, p) < 1.0; };  // ("near" is a Windows macro)
    return std::any_of(g_tests.begin(), g_tests.end(), [&](const PointTest& t) { return t.mapKey == mapKey && same(t.pos); }) ||
           std::any_of(g_testRequests.begin(), g_testRequests.end(), [&](const TestRequest& t) { return t.mapKey == mapKey && same(t.pos); });
}

double DistanceSq(const Point& a, const Point& b) {
    const double dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
    return dx * dx + dy * dy + dz * dz;
}

double GroundDistance(const Point& a, double x, double z) { return std::hypot(a[0] - x, a[2] - z); }

std::optional<Point> PlayerPosition() {
    const auto local = engine::LocalPlayer();
    if (!local) return std::nullopt;
    return Point{ReadOr<float>(local + re5::off::kUnitPosition, 0.0f), ReadOr<float>(local + re5::off::kUnitPosition + 4, 0.0f),
                 ReadOr<float>(local + re5::off::kUnitPosition + 8, 0.0f)};
}

Point UnitPoint(std::uintptr_t unit) {
    return Point{ReadOr<float>(unit + re5::off::kUnitPosition, 0.0f), ReadOr<float>(unit + re5::off::kUnitPosition + 4, 0.0f),
                 ReadOr<float>(unit + re5::off::kUnitPosition + 8, 0.0f)};
}

// The player's facing on the ground plane (uCoord quaternion, +Z forward; as mod.cpp's PlayerFacing).
bool Facing(std::uintptr_t unit, double& fx, double& fz) {
    const float qx = ReadOr<float>(unit + re5::off::kUnitRotation, 0.0f), qy = ReadOr<float>(unit + re5::off::kUnitRotation + 4, 0.0f);
    const float qz = ReadOr<float>(unit + re5::off::kUnitRotation + 8, 0.0f), qw = ReadOr<float>(unit + re5::off::kUnitRotation + 12, 0.0f);
    const float norm = qx * qx + qy * qy + qz * qz + qw * qw;
    if (norm < 0.9f || norm > 1.1f) return false;
    fx = 2.0 * (qx * qz + qw * qy);
    fz = 1.0 - 2.0 * (qx * qx + qy * qy);
    const double len = std::hypot(fx, fz);
    if (len < 0.01) return false;
    fx /= len;
    fz /= len;
    return true;
}

std::string Lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool Save(const rm::MapEdits& edits) {
    if (g_file.empty()) return false;
    std::error_code ec;
    const auto temp = std::filesystem::path(g_file).replace_extension(L".json.tmp");
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << rm::SerializeMapEdits(edits);
        if (!out) return false;
    }
    std::filesystem::rename(temp, g_file, ec);
    return !ec;
}

// The edit applied: to the run (the arena on that map takes it at once) and to the file. What it
// replaced goes on the undo list unless `remember` is false (an undo itself).
void Commit(rm::RunController& run, rm::MapEdits edits, int mapKey, const std::string& what, bool loads = false, bool remember = true) {
    if (remember) {
        g_undo.push_back(UndoStep{run.map_edits(), mapKey, what});
        if (g_undo.size() > kUndoSteps) g_undo.erase(g_undo.begin());
    }
    run.SetMapEdits(edits);
    if (loads) g_serial.fetch_add(1);  // objects: the next load's settings are worked out again
    const bool saved = Save(edits);
    const auto it = edits.find(mapKey);
    const std::size_t added = it != edits.end() ? it->second.added.size() : 0;
    const std::size_t removed = it != edits.end() ? it->second.removed.size() : 0;
    const std::size_t special = it != edits.end() ? it->second.special.size() : 0;
    RM_LOGI("map editor: %s on map %d (%zu added, %zu taken out, %zu marked for big enemies%s%s)%s", what.c_str(), mapKey, added, removed,
            special, it != edits.end() && it->second.start ? ", own start" : "", it != edits.end() && it->second.start2 ? ", player 2's start" : "",
            saved ? "" : "; map_edits.json NOT written");
    g_status = what + (saved ? "." : ". Could not write map_edits.json!");
}

void Undo(rm::RunController& run) {
    if (g_undo.empty()) return;
    UndoStep step = std::move(g_undo.back());
    g_undo.pop_back();
    Commit(run, std::move(step.before), step.mapKey, "undone: " + step.what, true, false);
}

struct Marked {
    Point pos;
    bool added = false;  // the editor's own (else the map's)
    double distance = 0.0;
    int index = 0;       // in the arena's points
};

// The arena's points (the map with the edits and the run's guests), each marked and measured from `from`.
std::vector<Marked> Points(rm::RunController& run, int mapKey, const std::optional<Point>& from) {
    std::vector<Marked> out;
    const std::optional<rm::MapDef> map = run.ArenaMap(mapKey);
    if (!map) return out;
    const auto edit = run.map_edits().find(mapKey);
    for (std::size_t i = 0; i < map->points.size(); ++i) {
        Marked m;
        m.pos = map->points[i];
        m.index = static_cast<int>(i);
        m.added = edit != run.map_edits().end() &&
                  std::find(edit->second.added.begin(), edit->second.added.end(), m.pos) != edit->second.added.end();
        m.distance = from ? std::sqrt(DistanceSq(m.pos, *from)) : 0.0;
        out.push_back(m);
    }
    return out;
}

const Marked* Nearest(const std::vector<Marked>& points, double reach) {
    const Marked* best = nullptr;
    for (const Marked& m : points) {
        if (m.distance <= reach && (best == nullptr || m.distance < best->distance)) best = &m;
    }
    return best;
}

const Point* NearestRemoved(const rm::MapEdit& edit, const Point& from, double reach) {
    const Point* best = nullptr;
    double bestDistance = reach;
    for (const Point& p : edit.removed) {
        const double d = std::sqrt(DistanceSq(p, from));
        if (d <= bestDistance) {
            bestDistance = d;
            best = &p;
        }
    }
    return best;
}

// The classes a test enemy can be: the arena's roster whose archives this stage loaded.
std::vector<std::string> TestClasses(rm::RunController& run, int mapKey) {
    std::vector<std::string> out;
    const std::optional<rm::MapDef> map = run.ArenaMap(mapKey);
    auto add = [&](const std::string& cls) {
        if (cls.empty() || std::find(out.begin(), out.end(), cls) != out.end()) return;
        if (resources::Available() && !resources::ArchiveLoaded(cls)) return;
        out.push_back(cls);
    };
    if (map) {
        for (const rm::MapEnemy& e : map->roster) {
            if (!e.special) add(e.unit_class);
        }
        for (const rm::MapEnemy& e : map->roster) add(e.unit_class);
    }
    add("uEm10");
    return out;
}

// A test enemy's look: a class with no random one takes the game's own (maps.json "montages": the Kijuju Town Majini stood
// in a T-pose with no lower body without it, 2026-12-14), or its profiles' (the megaphone Majini's 0: headless without).
// Others keep the descriptor's random look.
std::vector<std::pair<std::string, double>> TestLook(const rm::RunController* run, const std::string& cls) {
    if (run == nullptr) return {};
    for (const rm::MapDef& m : run->content().maps()) {
        for (const rm::MapEnemy& e : m.roster) {
            if (e.unit_class != cls) continue;
            if (!e.montages.empty()) return {{"montage", static_cast<double>(e.montages.front())}};
            for (const rm::EnemyProfile& p : e.profiles) {
                for (const auto& [name, value] : p.fields) {
                    if (name == "montage" && value >= 0.0) return {{"montage", value}};
                }
            }
        }
    }
    return {};
}

// A point marked for the big enemies in the arena's map (read once a frame, not per point).
bool IsSpecial(const std::optional<rm::MapDef>& arena, const Point& p) {
    return arena && std::any_of(arena->special_points.begin(), arena->special_points.end(), [&](const Point& q) {
               return DistanceSq(q, p) <= rm::kMapEditMatchRadius * rm::kMapEditMatchRadius;
           });
}

// The test enemy for a point: the big-enemy class on a big-enemy point when one is chosen.
std::string ClassFor(const std::optional<rm::MapDef>& arena, const std::vector<std::string>& classes, const Point& p) {
    if (classes.empty()) return "uEm10";
    if (g_testClassBig >= 0 && g_testClassBig < static_cast<int>(classes.size()) && IsSpecial(arena, p)) {
        return classes[static_cast<std::size_t>(g_testClassBig)];
    }
    return classes[static_cast<std::size_t>(std::clamp(g_testClass, 0, static_cast<int>(classes.size()) - 1))];
}

void RequestTest(int mapKey, const Point& pos, int index, const std::string& cls) {
    if (Testing(mapKey, pos)) return;
    g_testRequests.push_back(TestRequest{mapKey, pos, index, cls});
}

// Up to `count` of the nearest points with no result yet (none being tested), queued. How many.
int RequestNearest(rm::RunController& run, int mapKey, const Point& player, int count) {
    if (count <= 0) return 0;
    const std::vector<Marked> points = Points(run, mapKey, player);
    const std::vector<std::string> classes = TestClasses(run, mapKey);
    const std::optional<rm::MapDef> arena = run.ArenaMap(mapKey);
    std::vector<const Marked*> untested;
    for (const Marked& m : points) {
        if (m.distance > kTooClose && ResultAt(mapKey, m.pos) == nullptr && !Testing(mapKey, m.pos)) untested.push_back(&m);
    }
    std::sort(untested.begin(), untested.end(), [](const Marked* a, const Marked* b) { return a->distance < b->distance; });
    int queued = 0;
    for (const Marked* m : untested) {
        if (queued >= count) break;
        g_testRequests.push_back(TestRequest{mapKey, m->pos, m->index, ClassFor(arena, classes, m->pos)});
        ++queued;
    }
    return queued;
}

int UntestedCount(int mapKey, const std::vector<Marked>& points) {
    return static_cast<int>(std::count_if(points.begin(), points.end(), [&](const Marked& m) {
        return m.distance > kTooClose && ResultAt(mapKey, m.pos) == nullptr && !Testing(mapKey, m.pos);
    }));
}

void Queue(Pending::Kind kind, const Point& at, std::string cls = {}) {
    Pending p;
    p.kind = kind;
    for (int i = 0; i < 3; ++i) p.pos[i] = static_cast<float>(at[static_cast<std::size_t>(i)]);
    p.unitClass = std::move(cls);
    g_pending.push_back(std::move(p));
}

// The camera's middle ray against the world (engine::CastSegment, the game's own query).
void UpdateLaser() {
    g_laser.reset();
    const auto views = engine::ReadCameraViews();
    if (views.empty()) return;
    const engine::CameraView& cam = views.front();
    float dir[3] = {cam.target[0] - cam.eye[0], cam.target[1] - cam.eye[1], cam.target[2] - cam.eye[2]};
    const float length = std::sqrt(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
    if (length < 1.0f) return;
    for (float& d : dir) d /= length;
    const float to[3] = {cam.eye[0] + dir[0] * kLaserReach, cam.eye[1] + dir[1] * kLaserReach, cam.eye[2] + dir[2] * kLaserReach};
    const auto hit = engine::CastSegment(cam.eye, to);
    if (!hit || hit->flags == 0) return;
    Laser laser;
    laser.hit = {hit->hit[0], hit->hit[1], hit->hit[2]};
    laser.ground = laser.hit;
    // The ground under the hit, from a little before it (toward the camera) and above.
    const float above[3] = {hit->hit[0] - dir[0] * 30.0f, hit->hit[1] + 120.0f, hit->hit[2] - dir[2] * 30.0f};
    const float below[3] = {above[0], above[1] - kGroundProbe, above[2]};
    if (const auto ground = engine::CastSegment(above, below); ground && ground->flags != 0) {
        laser.ground = {ground->hit[0], ground->hit[1], ground->hit[2]};
    }
    const std::optional<Point> player = PlayerPosition();
    laser.distance = player ? std::sqrt(DistanceSq(laser.hit, *player)) : 0.0;
    g_laser = laser;
}

struct Projector {
    rm::screenfx::Mat4 viewProj{};
    float x0 = 0, y0 = 0, w = 0, h = 0;
    std::optional<Point> player;
    std::optional<rm::screenfx::ScreenPoint> operator()(const Point& p, float lift = kMarkerLift) const {
        if (player && DistanceSq(p, *player) > kMarkerReach * kMarkerReach) return std::nullopt;
        const float at[3] = {static_cast<float>(p[0]), static_cast<float>(p[1]) + lift, static_cast<float>(p[2])};
        auto s = rm::screenfx::Project(viewProj, at, w, h);
        if (s) {
            s->x += x0;
            s->y += y0;
        }
        return s;
    }
};

float MarkerSize(const rm::screenfx::ScreenPoint& s) { return std::clamp(2500.0f / std::max(s.depth, 1.0f), 4.0f, 16.0f); }

void DrawMarkers(rm::RunController& run, int mapKey, const std::optional<Point>& player) {
    const auto views = engine::ReadCameraViews();
    if (views.empty()) return;
    const std::vector<Marked> points = Points(run, mapKey, player);
    const auto edit = run.map_edits().find(mapKey);
    const std::optional<rm::MapDef> map = run.ArenaMap(mapKey);
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImDrawList* list = ImGui::GetBackgroundDrawList();
    for (const engine::CameraView& cam : views) {
        const bool region = cam.region[2] > cam.region[0] && cam.region[3] > cam.region[1];
        if (views.size() > 1 && !region) continue;
        Projector project;
        project.x0 = region ? static_cast<float>(cam.region[0]) : 0.0f;
        project.y0 = region ? static_cast<float>(cam.region[1]) : 0.0f;
        project.w = region ? static_cast<float>(cam.region[2] - cam.region[0]) : display.x;
        project.h = region ? static_cast<float>(cam.region[3] - cam.region[1]) : display.y;
        project.player = player;
        project.viewProj = rm::screenfx::Multiply(rm::screenfx::LookAtRH(cam.eye, cam.target, cam.up),
                                                  rm::screenfx::PerspectiveFovRH(cam.fov, cam.aspect, cam.nearPlane, cam.farPlane));
        list->PushClipRect(ImVec2(project.x0, project.y0), ImVec2(project.x0 + project.w, project.y0 + project.h), true);
        for (const Marked& m : points) {
            const auto s = project(m.pos);
            if (!s) continue;
            const float r = MarkerSize(*s);
            const ImU32 colour = m.added ? IM_COL32(90, 235, 120, 230) : IM_COL32(80, 200, 255, 230);
            list->AddCircleFilled(ImVec2(s->x, s->y), r, colour);
            list->AddCircle(ImVec2(s->x, s->y), r, IM_COL32(0, 0, 0, 200), 0, 1.5f);
            if (IsSpecial(map, m.pos)) {  // the big ones' points, framed in orange
                list->AddRect(ImVec2(s->x - r - 3.0f, s->y - r - 3.0f), ImVec2(s->x + r + 3.0f, s->y + r + 3.0f), IM_COL32(255, 150, 40, 255), 0.0f,
                              0, 2.5f);
            }
            if (const TestResult* t = ResultAt(mapKey, m.pos)) {
                const ImU32 ring = t->kind == TestResult::Kind::Reached ? IM_COL32(60, 255, 90, 255)
                                   : t->kind == TestResult::Kind::NotReached ? IM_COL32(255, 50, 40, 255)
                                                                             : IM_COL32(200, 200, 200, 200);
                list->AddCircle(ImVec2(s->x, s->y), r + 4.0f, ring, 0, 3.0f);
            }
            if (Testing(mapKey, m.pos)) list->AddCircle(ImVec2(s->x, s->y), r + 8.0f, IM_COL32(255, 230, 60, 255), 0, 2.0f);
            char label[8];
            std::snprintf(label, sizeof(label), "%d", m.index + 1);
            list->AddText(ImVec2(s->x + r + 2.0f, s->y - 7.0f), IM_COL32(255, 255, 255, 230), label);
        }
        if (edit != run.map_edits().end()) {
            for (const Point& p : edit->second.removed) {
                const auto s = project(p);
                if (!s) continue;
                const float r = MarkerSize(*s);
                list->AddLine(ImVec2(s->x - r, s->y - r), ImVec2(s->x + r, s->y + r), IM_COL32(240, 70, 60, 230), 3.0f);
                list->AddLine(ImVec2(s->x - r, s->y + r), ImVec2(s->x + r, s->y - r), IM_COL32(240, 70, 60, 230), 3.0f);
            }
        }
        // The starts: player 1's yellow, player 2's orange.
        const auto startMarker = [&](const std::optional<Point>& at, ImU32 fill, ImU32 text, const char* label) {
            if (!at) return;
            if (const auto s = project(*at)) {
                const float r = MarkerSize(*s) + 3.0f;
                const ImVec2 c(s->x, s->y);
                list->AddQuadFilled(ImVec2(c.x, c.y - r), ImVec2(c.x + r, c.y), ImVec2(c.x, c.y + r), ImVec2(c.x - r, c.y), fill);
                list->AddText(ImVec2(c.x + r + 2.0f, c.y - 7.0f), text, label);
            }
        };
        if (map) {
            startMarker(map->start, IM_COL32(255, 210, 60, 230), IM_COL32(255, 230, 120, 230), "start 1");
            startMarker(map->start2, IM_COL32(255, 140, 40, 230), IM_COL32(255, 180, 110, 230), "start 2");
        }
        // The laser: a magenta ring where it meets the world, a line down to the ground under it.
        if (const std::optional<Laser>& laser = g_open && g_laserAtOpen ? g_laserAtOpen : g_laser) {
            const auto hit = project(laser->hit, 0.0f);
            const auto ground = project(laser->ground, 0.0f);
            const ImU32 magenta = IM_COL32(255, 80, 230, 240);
            if (hit && ground && std::fabs(laser->hit[1] - laser->ground[1]) > 30.0) {
                list->AddLine(ImVec2(hit->x, hit->y), ImVec2(ground->x, ground->y), magenta, 2.0f);
            }
            if (ground) {
                const float r = MarkerSize(*ground) + 4.0f;
                list->AddCircle(ImVec2(ground->x, ground->y), r, magenta, 0, 3.0f);
                list->AddLine(ImVec2(ground->x - r * 0.5f, ground->y), ImVec2(ground->x + r * 0.5f, ground->y), magenta, 2.0f);
                list->AddLine(ImVec2(ground->x, ground->y - r * 0.5f), ImVec2(ground->x, ground->y + r * 0.5f), magenta, 2.0f);
                char text[24];
                std::snprintf(text, sizeof(text), "laser %.1f m", laser->distance / 100.0);
                list->AddText(ImVec2(ground->x + r + 3.0f, ground->y + 2.0f), magenta, text);
            }
        }
        list->PopClipRect();
    }
}

// The big ones' points (the user, 2026-12-02: "since I place manually spawns, I can make it so I can have spawns for specially
// enemies, so I know for a fact that they can't get stuck"): while a map has any, its specials, a boss's own adds and the dogs
// come only from those (rm::MapDef::special_points). Marked or unmarked in `edit`, then committed.
bool SpecialAt(rm::RunController& run, int mapKey, const Point& p) { return IsSpecial(run.ArenaMap(mapKey), p); }
void ToggleSpecial(rm::RunController& run, rm::MapEdits& edits, rm::MapEdit& edit, int mapKey, const Marked& m) {
    const auto matches = [&](const Point& q) {
        const double dx = q[0] - m.pos[0], dy = q[1] - m.pos[1], dz = q[2] - m.pos[2];
        return dx * dx + dy * dy + dz * dz <= rm::kMapEditMatchRadius * rm::kMapEditMatchRadius;
    };
    const bool special = SpecialAt(run, mapKey, m.pos);
    if (special) {
        const std::size_t before = edit.special.size();
        std::erase_if(edit.special, matches);
        if (edit.special.size() == before) edit.unspecial.push_back(m.pos);  // the map's own mark
    } else {
        const std::size_t before = edit.unspecial.size();
        std::erase_if(edit.unspecial, matches);
        if (edit.unspecial.size() == before || !SpecialAt(run, mapKey, m.pos)) edit.special.push_back(m.pos);
    }
    Commit(run, edits, mapKey, "point " + std::to_string(m.index + 1) + (special ? " no longer for big enemies" : " for big enemies"));
}

// A new point of the editor's own, for big enemies too when `special` (the user, 2026-12-06: "place special spawners").
void AddPoint(rm::RunController& run, rm::MapEdits& edits, rm::MapEdit& edit, int mapKey, const Point& at, bool special, const char* where) {
    edit.added.push_back(at);
    if (special) edit.special.push_back(at);
    Commit(run, edits, mapKey, std::string(special ? "big-enemy point added " : "spawn point added ") + where);
}

// Takes out a point, in `edit` (a copy of the run's), then commits. An added one's big-enemy mark goes with it.
void TakeOut(rm::RunController& run, rm::MapEdits& edits, rm::MapEdit& edit, int mapKey, const Marked& m) {
    if (m.added) {
        std::erase(edit.added, m.pos);
        std::erase_if(edit.special, [&](const Point& q) { return DistanceSq(q, m.pos) <= rm::kMapEditMatchRadius * rm::kMapEditMatchRadius; });
    } else {
        edit.removed.push_back(m.pos);
    }
    Commit(run, edits, mapKey, "point " + std::to_string(m.index + 1) + " taken out");
}

// The area's objects around `center`: each with its name, how far, and a button to take it out
// (or put it back) from the next load. True when something changed (the window ends its frame).
bool DrawObjects(rm::RunController& run, rm::MapEdits& edits, rm::MapEdit& edit, int mapKey, const rm::MapDef* base,
                 const Point& center, float reach, const char* id) {
    const float at[3] = {static_cast<float>(center[0]), static_cast<float>(center[1]), static_cast<float>(center[2])};
    const std::vector<world::NearObject> objects = world::ObjectsNear(at, reach, kObjectRows);
    const std::optional<rm::MapDef> arena = run.ArenaMap(mapKey);
    auto covers = [](const std::string& entry, const std::string& name) { return Lower(name).rfind(Lower(entry), 0) == 0; };
    if (objects.empty()) ImGui::TextDisabled("No object of the area within %.0f m.", reach / 100.0f);
    for (const world::NearObject& o : objects) {
        const bool hidden = arena && std::any_of(arena->hide_models.begin(), arena->hide_models.end(),
                                                 [&](const std::string& h) { return covers(h, o.name); });
        ImGui::PushID(id);
        ImGui::PushID(o.name.c_str());
        const bool pressed = ImGui::SmallButton(hidden ? "Put back" : "Take out");
        ImGui::SameLine();
        ImGui::Text("%-24s %5.1f m%s", o.name.c_str(), o.distance / 100.0f, hidden ? "  TAKEN OUT" : "");
        ImGui::PopID();
        ImGui::PopID();
        if (!pressed) continue;
        if (hidden) {
            std::erase_if(edit.hidden, [&](const std::string& h) { return covers(h, o.name); });
            if (base != nullptr) {
                for (const std::string& h : base->hide_models) {
                    if (covers(h, o.name)) edit.shown.push_back(h);
                }
            }
        } else {
            std::erase_if(edit.shown, [&](const std::string& s) { return covers(s, o.name); });
            edit.hidden.push_back(o.name);
        }
        Commit(run, edits, mapKey, std::string(hidden ? "object " + o.name + " put back" : "object " + o.name + " taken out") +
                                       " (from the next time this map loads)",
               true);
        return true;
    }
    return false;
}

// --- the map view: the scan ----------------------------------------------------------------------

// A scan of the floor around the player: the area of the map's points (and the starts and the taken-out points)
// with a margin, at least 30 m each way, at most 120 m; cells grow so there are no more than 40,000.
void StartScan(rm::RunController& run, int mapKey, const Point& player) {
    double minX = player[0], maxX = player[0], minZ = player[2], maxZ = player[2];
    const auto grow = [&](const Point& p) {
        minX = std::min(minX, p[0]);
        maxX = std::max(maxX, p[0]);
        minZ = std::min(minZ, p[2]);
        maxZ = std::max(maxZ, p[2]);
    };
    if (const std::optional<rm::MapDef> map = run.ArenaMap(mapKey)) {
        for (const Point& p : map->points) grow(p);
        if (map->start) grow(*map->start);
        if (map->start2) grow(*map->start2);
    }
    if (const auto e = run.map_edits().find(mapKey); e != run.map_edits().end()) {
        for (const Point& p : e->second.removed) grow(p);
    }
    minX = std::max(std::min(minX - kScanMargin, player[0] - kScanMinHalf), player[0] - kScanMaxHalf);
    maxX = std::min(std::max(maxX + kScanMargin, player[0] + kScanMinHalf), player[0] + kScanMaxHalf);
    minZ = std::max(std::min(minZ - kScanMargin, player[2] - kScanMinHalf), player[2] - kScanMaxHalf);
    maxZ = std::min(std::max(maxZ + kScanMargin, player[2] + kScanMinHalf), player[2] + kScanMaxHalf);
    double cell = kCellSizes[static_cast<std::size_t>(std::clamp(g_scanCellChoice, 0, 2))];
    const double area = (maxX - minX) * (maxZ - minZ);
    if (area / (cell * cell) > kScanMaxCells) cell = std::ceil(std::sqrt(area / kScanMaxCells) / 10.0) * 10.0;
    MapScan s;
    s.mapKey = mapKey;
    s.cell = cell;
    s.originX = minX;
    s.originZ = minZ;
    s.w = std::max(1, static_cast<int>(std::ceil((maxX - minX) / cell)));
    s.h = std::max(1, static_cast<int>(std::ceil((maxZ - minZ) / cell)));
    s.refY = player[1];
    s.cutoff = g_scanCutoff;
    const std::size_t n = static_cast<std::size_t>(s.w) * static_cast<std::size_t>(s.h);
    s.height.assign(n, 0.0f);
    s.kind.assign(n, Cell::Unscanned);
    // Nearest the player first: the floor around him shows at once.
    const double pcx = (player[0] - minX) / cell - 0.5, pcz = (player[2] - minZ) / cell - 0.5;
    std::vector<float> d2(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double dx = static_cast<double>(i % static_cast<std::size_t>(s.w)) - pcx;
        const double dz = static_cast<double>(i / static_cast<std::size_t>(s.w)) - pcz;
        d2[i] = static_cast<float>(dx * dx + dz * dz);
    }
    s.order.resize(n);
    std::iota(s.order.begin(), s.order.end(), 0);
    std::sort(s.order.begin(), s.order.end(), [&](int a, int b) { return d2[static_cast<std::size_t>(a)] < d2[static_cast<std::size_t>(b)]; });
    s.active = true;
    s.started = Seconds();
    s.serial = g_scan.serial + 1;
    g_scan = std::move(s);
    g_mapZoom = 0.0;  // fit the new one
    RM_LOGI("map editor: drawing map %d from above: %d x %d cells of %.1f m around %.0f %.0f %.0f (roof over %.1f m)", mapKey, g_scan.w,
            g_scan.h, cell / 100.0, player[0], player[1], player[2], g_scan.cutoff / 100.0f);
}

// One cell: a ray from 25 m up finds the top; a top over the cut-off (a roof, a wall, a tree) gets a second ray from the
// cut-off down to the floor under it, then two rays across the cell at knee height tell a wall from a roof over open floor.
// False when the game's query did not answer.
bool ScanCell(std::size_t i, int& rays) {
    const double x = g_scan.originX + (static_cast<double>(i % static_cast<std::size_t>(g_scan.w)) + 0.5) * g_scan.cell;
    const double z = g_scan.originZ + (static_cast<double>(i / static_cast<std::size_t>(g_scan.w)) + 0.5) * g_scan.cell;
    const float fx = static_cast<float>(x), fz = static_cast<float>(z), ref = static_cast<float>(g_scan.refY);
    const float top[3] = {fx, ref + kScanTop, fz}, bottom[3] = {fx, ref - kScanDepth, fz};
    const auto a = engine::CastSegment(top, bottom);
    ++rays;
    if (!a) return false;
    if (a->flags == 0) {
        g_scan.kind[i] = Cell::Empty;
        return true;
    }
    const float topY = a->hit[1];
    if (topY <= ref + g_scan.cutoff) {
        g_scan.kind[i] = Cell::Floor;
        g_scan.height[i] = topY;
        return true;
    }
    const float from[3] = {fx, ref + g_scan.cutoff, fz};
    const auto b = engine::CastSegment(from, bottom);
    ++rays;
    if (!b) return false;
    if (b->flags == 0 || b->hit[1] >= ref + g_scan.cutoff - 5.0f) {
        g_scan.kind[i] = Cell::Wall;
        g_scan.height[i] = topY;
        return true;
    }
    const float floorY = b->hit[1];
    const float y = floorY + kWallProbe, half = static_cast<float>(g_scan.cell * 0.75);
    const float w0[3] = {fx - half, y, fz}, w1[3] = {fx + half, y, fz};
    const float n0[3] = {fx, y, fz - half}, n1[3] = {fx, y, fz + half};
    const auto across = engine::CastSegment(w0, w1);
    const auto down = engine::CastSegment(n0, n1);
    rays += 2;
    if ((across && across->flags != 0) || (down && down->flags != 0)) {
        g_scan.kind[i] = Cell::Wall;
        g_scan.height[i] = topY;
    } else {
        g_scan.kind[i] = Cell::Covered;
        g_scan.height[i] = floorY;
    }
    return true;
}

void TickScan(const Frame& frame) {
    if (!g_scan.active) return;
    if (!frame.inMatch) return;  // between arenas: it goes on in the next one
    if (frame.mapKey != g_scan.mapKey) {
        g_scan.active = false;
        RM_LOGI("map editor: drawing map %d stopped (%zu of %zu cells): another map is played", g_scan.mapKey, g_scan.next, g_scan.order.size());
        return;
    }
    LARGE_INTEGER frequency{}, start{}, now{};
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&start);
    const double budget = kScanBudgetMs * static_cast<double>(frequency.QuadPart) / 1000.0;
    int rays = 0;
    while (g_scan.next < g_scan.order.size() && rays < kScanRaysPerTick) {
        const std::size_t cell = static_cast<std::size_t>(g_scan.order[g_scan.next]);
        if (!ScanCell(cell, rays)) {
            g_scan.active = false;
            g_scan.failed = true;
            g_status = "The game's collision query did not answer: the map view cannot be drawn.";
            RM_LOGW("map editor: drawing map %d failed: the collision query did not answer (%zu cells done)", g_scan.mapKey, g_scan.next);
            break;
        }
        ++g_scan.next;
        QueryPerformanceCounter(&now);
        if (static_cast<double>(now.QuadPart - start.QuadPart) >= budget) break;
    }
    g_scan.rays += rays;
    ++g_scan.serial;
    if (g_scan.active && g_scan.next >= g_scan.order.size()) {
        g_scan.active = false;
        g_scan.seconds = Seconds() - g_scan.started;
        int counts[5] = {};
        for (const Cell c : g_scan.kind) ++counts[static_cast<int>(c)];
        RM_LOGI("map editor: map %d drawn: %d floor, %d under a roof, %d wall, %d empty cells, %d rays in %.1f s", g_scan.mapKey,
                counts[static_cast<int>(Cell::Floor)], counts[static_cast<int>(Cell::Covered)], counts[static_cast<int>(Cell::Wall)],
                counts[static_cast<int>(Cell::Empty)], g_scan.rays, g_scan.seconds);
    }
}

bool ScanHere(int mapKey) { return g_scan.mapKey == mapKey && g_scan.w > 0 && !g_scan.kind.empty(); }

Cell CellAt(int mapKey, double x, double z, float* height = nullptr) {
    if (!ScanHere(mapKey)) return Cell::Unscanned;
    const int cx = static_cast<int>(std::floor((x - g_scan.originX) / g_scan.cell));
    const int cz = static_cast<int>(std::floor((z - g_scan.originZ) / g_scan.cell));
    if (cx < 0 || cz < 0 || cx >= g_scan.w || cz >= g_scan.h) return Cell::Unscanned;
    const std::size_t i = static_cast<std::size_t>(cz) * static_cast<std::size_t>(g_scan.w) + static_cast<std::size_t>(cx);
    if (height != nullptr) *height = g_scan.height[i];
    return g_scan.kind[i];
}

ImU32 Shade(float r, float g, float b, float f) {
    const auto c = [f](float v) { return static_cast<int>(std::clamp(v * f, 0.0f, 255.0f)); };
    return IM_COL32(c(r), c(g), c(b), 255);
}

// Each cell's colour: blue below the floor the scan started on, green-grey on it, sand above it, near white for walls;
// lit from the top left, steps outlined, the floor under a roof darker and striped.
void RefreshCellColours() {
    if (g_cellColoursSerial == g_scan.serial && g_cellColours.size() == g_scan.kind.size()) return;
    g_cellColoursSerial = g_scan.serial;
    const int w = g_scan.w, h = g_scan.h;
    g_cellColours.assign(g_scan.kind.size(), 0);
    const float ref = static_cast<float>(g_scan.refY);
    const auto mix = [](float a, float b, float t) { return a + (b - a) * std::clamp(t, 0.0f, 1.0f); };
    const auto floorAt = [&](int x, int z, float& out) {
        if (x < 0 || z < 0 || x >= w || z >= h) return false;
        const std::size_t j = static_cast<std::size_t>(z) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x);
        if (g_scan.kind[j] != Cell::Floor && g_scan.kind[j] != Cell::Covered) return false;
        out = g_scan.height[j];
        return true;
    };
    for (int cz = 0; cz < h; ++cz) {
        for (int cx = 0; cx < w; ++cx) {
            const std::size_t i = static_cast<std::size_t>(cz) * static_cast<std::size_t>(w) + static_cast<std::size_t>(cx);
            const Cell k = g_scan.kind[i];
            if (k == Cell::Unscanned || k == Cell::Empty) continue;
            if (k == Cell::Wall) {
                g_cellColours[i] = IM_COL32(226, 224, 212, 255);
                continue;
            }
            const float y = g_scan.height[i];
            const float dh = std::round((y - ref) / 25.0f) * 25.0f;  // 25 cm steps: longer runs of one colour
            float r = 100.0f, g = 128.0f, b = 108.0f;
            if (dh < -60.0f) {
                const float t = (dh + 400.0f) / 340.0f;
                r = mix(34.0f, 74.0f, t);
                g = mix(56.0f, 104.0f, t);
                b = mix(92.0f, 122.0f, t);
            } else if (dh > 60.0f) {
                const float t = (dh - 60.0f) / std::max(1.0f, g_scan.cutoff - 60.0f);
                r = mix(150.0f, 200.0f, t);
                g = mix(138.0f, 178.0f, t);
                b = mix(98.0f, 124.0f, t);
            }
            float west = 0.0f, north = 0.0f;
            const bool hasWest = floorAt(cx - 1, cz, west), hasNorth = floorAt(cx, cz - 1, north);
            float slope = 0.0f;
            if (hasWest) slope += y - west;
            if (hasNorth) slope += y - north;
            float f = 1.0f + std::clamp(slope / static_cast<float>(g_scan.cell) * 0.5f, -0.3f, 0.3f);
            if ((hasWest && std::fabs(y - west) > 50.0f) || (hasNorth && std::fabs(y - north) > 50.0f)) f *= 0.72f;  // a step
            if (k == Cell::Covered) f *= (cx + cz) % 4 == 0 ? 0.45f : 0.62f;
            f = std::round(f * 20.0f) / 20.0f;  // fewer colours: longer runs to draw
            g_cellColours[i] = Shade(r, g, b, f);
        }
    }
}

// --- the map view: drawing ---------------------------------------------------------------------

struct MapView {
    ImVec2 min, max, mid;
    double cx = 0.0, cz = 0.0;  // the world at the middle
    double scale = 0.04;        // pixels an engine unit
    double cs = 1.0, sn = 0.0;  // the turn
    [[nodiscard]] ImVec2 To(double x, double z) const {
        const double dx = (x - cx) * scale, dz = (z - cz) * scale;
        return ImVec2(mid.x + static_cast<float>(dx * cs - dz * sn), mid.y + static_cast<float>(dx * sn + dz * cs));
    }
    [[nodiscard]] Spot From(ImVec2 p) const {
        const double sx = p.x - mid.x, sy = p.y - mid.y;
        return Spot{cx + (sx * cs + sy * sn) / scale, cz + (-sx * sn + sy * cs) / scale};
    }
    [[nodiscard]] ImVec2 Turn(double x, double z) const {
        return ImVec2(static_cast<float>(x * cs - z * sn), static_cast<float>(x * sn + z * cs));
    }
    [[nodiscard]] bool Inside(ImVec2 p, float margin = 12.0f) const {
        return p.x >= min.x - margin && p.x <= max.x + margin && p.y >= min.y - margin && p.y <= max.y + margin;
    }
};

// The view: X to the right and Z down is the world seen from above (right-handed, Y up); turning with the camera puts
// the camera's way up.
MapView MakeView(ImVec2 min, ImVec2 max, const Point& player, bool follow, bool turn) {
    MapView v;
    v.min = min;
    v.max = max;
    v.mid = ImVec2((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
    v.cx = follow ? player[0] : g_mapCenter[0];
    v.cz = follow ? player[2] : g_mapCenter[2];
    v.scale = std::max(g_mapZoom, 0.5) / 100.0;
    if (turn) {
        const auto views = engine::ReadCameraViews();
        if (!views.empty()) {
            const double fx = views.front().target[0] - views.front().eye[0], fz = views.front().target[2] - views.front().eye[2];
            if (std::hypot(fx, fz) > 1.0) {
                const double angle = -1.5707963267948966 - std::atan2(fz, fx);
                v.cs = std::cos(angle);
                v.sn = std::sin(angle);
            }
        }
    }
    return v;
}

double FitZoom(float side) {
    if (g_scan.w <= 0) return 4.0;
    const double metres = std::max(g_scan.w, g_scan.h) * g_scan.cell / 100.0;
    return std::clamp(static_cast<double>(side) / std::max(metres, 1.0), 1.0, 40.0);
}

void DrawCells(ImDrawList* list, const MapView& v) {
    RefreshCellColours();
    // The cells the canvas can show: its corners on the ground, boxed.
    double minX = 1e30, maxX = -1e30, minZ = 1e30, maxZ = -1e30;
    for (const ImVec2 corner : {v.min, v.max, ImVec2(v.min.x, v.max.y), ImVec2(v.max.x, v.min.y)}) {
        const Spot s = v.From(corner);
        minX = std::min(minX, s.x);
        maxX = std::max(maxX, s.x);
        minZ = std::min(minZ, s.z);
        maxZ = std::max(maxZ, s.z);
    }
    const int c0 = std::max(0, static_cast<int>(std::floor((minX - g_scan.originX) / g_scan.cell)));
    const int c1 = std::min(g_scan.w - 1, static_cast<int>(std::floor((maxX - g_scan.originX) / g_scan.cell)));
    const int r0 = std::max(0, static_cast<int>(std::floor((minZ - g_scan.originZ) / g_scan.cell)));
    const int r1 = std::min(g_scan.h - 1, static_cast<int>(std::floor((maxZ - g_scan.originZ) / g_scan.cell)));
    const ImDrawListFlags flags = list->Flags;
    list->Flags &= ~ImDrawListFlags_AntiAliasedFill;  // cells side by side: no feathered seams
    for (int r = r0; r <= r1; ++r) {
        const std::size_t row = static_cast<std::size_t>(r) * static_cast<std::size_t>(g_scan.w);
        int c = c0;
        while (c <= c1) {
            const ImU32 colour = g_cellColours[row + static_cast<std::size_t>(c)];
            if (colour == 0) {
                ++c;
                continue;
            }
            int e = c;
            while (e + 1 <= c1 && g_cellColours[row + static_cast<std::size_t>(e) + 1] == colour) ++e;
            const double xa = g_scan.originX + c * g_scan.cell, xb = g_scan.originX + (e + 1) * g_scan.cell;
            const double za = g_scan.originZ + r * g_scan.cell, zb = za + g_scan.cell;
            list->AddQuadFilled(v.To(xa, za), v.To(xb, za), v.To(xb, zb), v.To(xa, zb), colour);
            c = e + 1;
        }
    }
    list->Flags = flags;
}

// Everything on the map: the floor, the taken-out points, the points (yours green, the map's blue, big-enemy ones framed
// orange, tested ones ringed, another floor's hollow), the starts, the enemies (test enemies ringed yellow), the laser, the
// player's arrow, the chosen spot and a scale.
void DrawMapContents(ImDrawList* list, const MapView& v, rm::RunController& run, int mapKey, const std::vector<Marked>& points,
                     const Point& player, bool detailed) {
    list->PushClipRect(v.min, v.max, true);
    list->AddRectFilled(v.min, v.max, IM_COL32(14, 16, 20, 235));
    if (ScanHere(mapKey)) DrawCells(list, v);
    const std::optional<rm::MapDef> arena = run.ArenaMap(mapKey);
    const double ref = ScanHere(mapKey) ? g_scan.refY : player[1];
    const float pr = std::clamp(static_cast<float>(v.scale * 35.0), 3.5f, 8.0f);
    const ImU32 black = IM_COL32(0, 0, 0, 220);
    if (const auto e = run.map_edits().find(mapKey); e != run.map_edits().end()) {
        for (const Point& p : e->second.removed) {
            const ImVec2 s = v.To(p[0], p[2]);
            if (!v.Inside(s)) continue;
            list->AddLine(ImVec2(s.x - pr, s.y - pr), ImVec2(s.x + pr, s.y + pr), IM_COL32(240, 70, 60, 240), 2.5f);
            list->AddLine(ImVec2(s.x - pr, s.y + pr), ImVec2(s.x + pr, s.y - pr), IM_COL32(240, 70, 60, 240), 2.5f);
        }
    }
    for (const Marked& m : points) {
        const ImVec2 s = v.To(m.pos[0], m.pos[2]);
        if (!v.Inside(s)) continue;
        const ImU32 fill = m.added ? IM_COL32(90, 235, 120, 255) : IM_COL32(80, 200, 255, 255);
        if (std::fabs(m.pos[1] - ref) > kOtherFloor) {
            list->AddCircle(s, pr, fill, 0, 2.0f);
        } else {
            list->AddCircleFilled(s, pr, fill);
            list->AddCircle(s, pr, black, 0, 1.2f);
        }
        if (IsSpecial(arena, m.pos)) list->AddRect(ImVec2(s.x - pr - 2.5f, s.y - pr - 2.5f), ImVec2(s.x + pr + 2.5f, s.y + pr + 2.5f), IM_COL32(255, 150, 40, 255), 0.0f, 0, 2.0f);
        if (const TestResult* t = ResultAt(mapKey, m.pos)) {
            const ImU32 ring = t->kind == TestResult::Kind::Reached ? IM_COL32(60, 255, 90, 255)
                               : t->kind == TestResult::Kind::NotReached ? IM_COL32(255, 50, 40, 255)
                                                                         : IM_COL32(200, 200, 200, 220);
            list->AddCircle(s, pr + 4.5f, ring, 0, 2.5f);
        }
        if (Testing(mapKey, m.pos)) list->AddCircle(s, pr + 8.0f, IM_COL32(255, 230, 60, 255), 0, 2.0f);
        if (detailed && v.scale >= 0.05) {
            char label[8];
            std::snprintf(label, sizeof(label), "%d", m.index + 1);
            list->AddText(ImVec2(s.x + pr + 2.0f, s.y - 7.0f), IM_COL32(255, 255, 255, 235), label);
        }
    }
    const auto start = [&](const std::optional<Point>& at, ImU32 fill) {
        if (!at) return;
        const ImVec2 c = v.To((*at)[0], (*at)[2]);
        const float r = pr + 2.5f;
        list->AddQuadFilled(ImVec2(c.x, c.y - r), ImVec2(c.x + r, c.y), ImVec2(c.x, c.y + r), ImVec2(c.x - r, c.y), fill);
        list->AddQuad(ImVec2(c.x, c.y - r), ImVec2(c.x + r, c.y), ImVec2(c.x, c.y + r), ImVec2(c.x - r, c.y), black, 1.2f);
    };
    if (arena) {
        start(arena->start, IM_COL32(255, 210, 60, 255));
        start(arena->start2, IM_COL32(255, 140, 40, 255));
    }
    for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
        if (e.hp <= 0) continue;
        const Point at = UnitPoint(e.object);
        const ImVec2 s = v.To(at[0], at[2]);
        if (!v.Inside(s)) continue;
        list->AddCircleFilled(s, 3.5f, IM_COL32(235, 45, 45, 255));
        if (std::any_of(g_tests.begin(), g_tests.end(), [&](const PointTest& t) { return t.unit == e.object; })) {
            list->AddCircle(s, 6.5f, IM_COL32(255, 230, 60, 255), 0, 2.0f);
        }
    }
    if (g_laserAtOpen && g_open) {
        const ImVec2 s = v.To(g_laserAtOpen->ground[0], g_laserAtOpen->ground[2]);
        list->AddCircle(s, pr + 3.0f, IM_COL32(255, 80, 230, 255), 0, 2.0f);
    }
    // The player: a white arrow his way.
    {
        const ImVec2 s = v.To(player[0], player[2]);
        double fx = 0.0, fz = 1.0;
        const auto local = engine::LocalPlayer();
        if (local) Facing(local, fx, fz);
        const ImVec2 d = v.Turn(fx, fz);
        const ImVec2 side(-d.y, d.x);
        const ImVec2 tip(s.x + d.x * 11.0f, s.y + d.y * 11.0f);
        const ImVec2 left(s.x - d.x * 6.0f + side.x * 7.0f, s.y - d.y * 6.0f + side.y * 7.0f);
        const ImVec2 right(s.x - d.x * 6.0f - side.x * 7.0f, s.y - d.y * 6.0f - side.y * 7.0f);
        list->AddTriangleFilled(tip, left, right, IM_COL32(255, 255, 255, 255));
        list->AddTriangle(tip, left, right, black, 1.5f);
    }
    if (detailed && g_pick) {
        const ImVec2 s = v.To(g_pick->x, g_pick->z);
        const ImU32 cyan = IM_COL32(80, 240, 255, 255);
        list->AddCircle(s, 9.0f, cyan, 0, 2.0f);
        list->AddLine(ImVec2(s.x - 14.0f, s.y), ImVec2(s.x - 5.0f, s.y), cyan, 2.0f);
        list->AddLine(ImVec2(s.x + 5.0f, s.y), ImVec2(s.x + 14.0f, s.y), cyan, 2.0f);
        list->AddLine(ImVec2(s.x, s.y - 14.0f), ImVec2(s.x, s.y - 5.0f), cyan, 2.0f);
        list->AddLine(ImVec2(s.x, s.y + 5.0f), ImVec2(s.x, s.y + 14.0f), cyan, 2.0f);
    }
    // The scale: 5, 10, 20 or 50 m, whichever is 40 to 120 pixels.
    {
        double metres = 5.0;
        for (const double m : {5.0, 10.0, 20.0, 50.0, 100.0}) {
            metres = m;
            if (m * 100.0 * v.scale >= 40.0) break;
        }
        const float length = static_cast<float>(metres * 100.0 * v.scale);
        const ImVec2 at(v.min.x + 10.0f, v.max.y - 12.0f);
        list->AddLine(at, ImVec2(at.x + length, at.y), IM_COL32(255, 255, 255, 220), 2.0f);
        list->AddLine(ImVec2(at.x, at.y - 4.0f), ImVec2(at.x, at.y + 1.0f), IM_COL32(255, 255, 255, 220), 2.0f);
        list->AddLine(ImVec2(at.x + length, at.y - 4.0f), ImVec2(at.x + length, at.y + 1.0f), IM_COL32(255, 255, 255, 220), 2.0f);
        char text[16];
        std::snprintf(text, sizeof(text), "%.0f m", metres);
        list->AddText(ImVec2(at.x + length + 6.0f, at.y - 8.0f), IM_COL32(255, 255, 255, 220), text);
    }
    list->AddRect(v.min, v.max, IM_COL32(255, 255, 255, 60));
    list->PopClipRect();
}

// The ground at a spot of the map, found on the game tick, then the action. A wall or an empty cell is refused here.
bool QueueProbe(Probe::Action action, int mapKey, const Spot& spot, double playerY, std::string cls = {}) {
    float height = 0.0f;
    const Cell cell = CellAt(mapKey, spot.x, spot.z, &height);
    if (cell == Cell::Wall) {
        g_status = "That spot is a wall on the map: choose the floor beside it.";
        return false;
    }
    if (cell == Cell::Empty) {
        g_status = "Nothing to stand on there (the map found no floor).";
        return false;
    }
    Probe p;
    p.action = action;
    p.mapKey = mapKey;
    p.x = spot.x;
    p.z = spot.z;
    if (cell == Cell::Floor || cell == Cell::Covered) {
        p.fromY = height + 150.0f;
        p.toY = height - 300.0f;
    } else {
        const double ref = ScanHere(mapKey) ? g_scan.refY : playerY;
        p.fromY = static_cast<float>(ref) + g_scanCutoff;
        p.toY = static_cast<float>(ref) - kScanDepth;
    }
    p.unitClass = std::move(cls);
    g_probes.push_back(std::move(p));
    return true;
}

void TickProbes(const Frame& frame) {
    if (g_probes.empty()) return;
    std::vector<Probe> work;
    work.swap(g_probes);
    if (!frame.inMatch || frame.run == nullptr) return;
    for (const Probe& p : work) {
        if (p.mapKey != frame.mapKey) continue;
        const float from[3] = {static_cast<float>(p.x), p.fromY, static_cast<float>(p.z)};
        const float to[3] = {static_cast<float>(p.x), p.toY, static_cast<float>(p.z)};
        const auto hit = engine::CastSegment(from, to);
        if (!hit || hit->flags == 0) {
            g_status = "No floor found at that spot.";
            RM_LOGI("map editor: no floor at %.0f %.0f (from %.0f to %.0f)", p.x, p.z, p.fromY, p.toY);
            continue;
        }
        const Point ground{hit->hit[0], hit->hit[1], hit->hit[2]};
        switch (p.action) {
        case Probe::Action::AddPoint:
        case Probe::Action::AddSpecial: {
            rm::MapEdits edits = frame.run->map_edits();
            AddPoint(*frame.run, edits, edits[p.mapKey], p.mapKey, ground, p.action == Probe::Action::AddSpecial, "from the map view");
            g_pick = Spot{ground[0], ground[2]};
            break;
        }
        case Probe::Action::Warp: {
            const float at[3] = {hit->hit[0], hit->hit[1], hit->hit[2]};
            const int copies = engine::WarpUnit(engine::LocalPlayer(), at);
            RM_LOGI("map editor: player sent to %.0f %.0f %.0f from the map view (%d copies)", ground[0], ground[1], ground[2], copies);
            g_status = copies > 0 ? "Sent there." : "Could not move the player.";
            break;
        }
        case Probe::Action::Spawn: {
            director::SpawnSpec spec;
            spec.unitClass = p.unitClass;
            spec.fields = TestLook(frame.run, p.unitClass);
            for (int k = 0; k < 3; ++k) spec.pos[k] = hit->hit[k];
            const std::uintptr_t unit = director::Spawn(spec);
            RM_LOGI("map editor: test %s at %.0f %.0f %.0f from the map view -> %08X", p.unitClass.c_str(), ground[0], ground[1], ground[2],
                    static_cast<unsigned>(unit));
            g_status = unit ? "Test " + p.unitClass + " spawned: does it reach you?" : "The test enemy could not be spawned.";
            break;
        }
        }
    }
}

// --- the window ----------------------------------------------------------------------------------

// The actions at the map's chosen spot: as buttons under the map, or as a right click's menu. True after a commit.
bool SpotActions(rm::RunController& run, rm::MapEdits& edits, rm::MapEdit& edit, int mapKey, const std::vector<Marked>& points,
                 const Point& player, const std::vector<std::string>& classes, bool menu) {
    if (!g_pick) return false;
    const Spot pick = *g_pick;
    float height = 0.0f;
    const Cell cell = CellAt(mapKey, pick.x, pick.z, &height);
    const double ref = ScanHere(mapKey) ? g_scan.refY : player[1];
    const Marked* at = nullptr;
    double best = kPickReach;
    for (const Marked& m : points) {
        const double d = GroundDistance(m.pos, pick.x, pick.z);
        if (d <= best) {
            best = d;
            at = &m;
        }
    }
    const Point* removed = nullptr;
    best = kPickReach;
    for (const Point& p : edit.removed) {
        const double d = GroundDistance(p, pick.x, pick.z);
        if (d <= best) {
            best = d;
            removed = &p;
        }
    }
    const auto button = [&](const char* label, bool enabled, bool sameLine) {
        if (menu) return ImGui::MenuItem(label, nullptr, false, enabled);
        if (sameLine) ImGui::SameLine();
        ImGui::BeginDisabled(!enabled);
        const bool pressed = ImGui::Button(label);
        ImGui::EndDisabled();
        return pressed && enabled;
    };
    char line[200];
    const double away = std::hypot(pick.x - player[0], pick.z - player[2]) / 100.0;
    switch (cell) {
    case Cell::Floor:
    case Cell::Covered:
        std::snprintf(line, sizeof(line), "The spot: %s %.1f m %s the drawn floor, %.1f m from you.", cell == Cell::Covered ? "floor under a roof," : "floor",
                      std::fabs(height - ref) / 100.0, height >= ref ? "above" : "below", away);
        break;
    case Cell::Wall: std::snprintf(line, sizeof(line), "The spot: a wall, %.1f m from you.", away); break;
    case Cell::Empty: std::snprintf(line, sizeof(line), "The spot: no floor, %.1f m from you.", away); break;
    default: std::snprintf(line, sizeof(line), "The spot: not drawn yet, %.1f m from you.", away); break;
    }
    if (menu) ImGui::TextDisabled("%s", line);
    else ImGui::TextUnformatted(line);
    const bool standable = cell != Cell::Wall && cell != Cell::Empty;
    const std::string cls = classes.empty() ? std::string("uEm10") : classes[static_cast<std::size_t>(std::clamp(g_testClass, 0, static_cast<int>(classes.size()) - 1))];
    if (button("Add a spawn point here", standable, false)) QueueProbe(Probe::Action::AddPoint, mapKey, pick, player[1]);
    if (button("Add a big-enemy point here", standable, true)) QueueProbe(Probe::Action::AddSpecial, mapKey, pick, player[1]);
    if (button("Send me here", standable, true)) QueueProbe(Probe::Action::Warp, mapKey, pick, player[1]);
    const std::string testHere = "Test " + cls + " here";
    if (button(testHere.c_str(), standable, true)) QueueProbe(Probe::Action::Spawn, mapKey, pick, player[1], cls);
    if (at != nullptr) {
        const std::optional<rm::MapDef> arena = run.ArenaMap(mapKey);
        const bool special = IsSpecial(arena, at->pos);
        const TestResult* result = ResultAt(mapKey, at->pos);
        char about[160];
        std::snprintf(about, sizeof(about), "Point %d: %s%s, %.1f m %s the drawn floor%s", at->index + 1, at->added ? "yours" : "the map's",
                      special ? ", for big enemies" : "", std::fabs(at->pos[1] - ref) / 100.0, at->pos[1] >= ref ? "above" : "below",
                      result == nullptr                                 ? ""
                      : result->kind == TestResult::Kind::Reached       ? ", reaches you"
                      : result->kind == TestResult::Kind::NotReached    ? ", DOES NOT REACH you"
                                                                        : ", tested without a result");
        if (menu) {
            ImGui::Separator();
            ImGui::TextDisabled("%s", about);
        } else {
            ImGui::TextColored(ImVec4(0.55f, 0.9f, 1.0f, 1.0f), "%s", about);
        }
        const std::string takeOut = "Take out point " + std::to_string(at->index + 1);
        if (button(takeOut.c_str(), points.size() > 1, false)) {
            TakeOut(run, edits, edit, mapKey, *at);
            return true;
        }
        if (button(special ? "Not only for big enemies" : "For big enemies", true, true)) {
            ToggleSpecial(run, edits, edit, mapKey, *at);
            return true;
        }
        const std::string test = "Test point " + std::to_string(at->index + 1);
        if (button(test.c_str(), !Testing(mapKey, at->pos), true)) {
            const std::vector<std::string> list = TestClasses(run, mapKey);
            RequestTest(mapKey, at->pos, at->index, ClassFor(arena, list, at->pos));
        }
        const std::string go = "Go to point " + std::to_string(at->index + 1);
        if (button(go.c_str(), true, true)) {
            g_stepIndex = at->index;
            Queue(Pending::Kind::Warp, at->pos);
        }
    }
    if (removed != nullptr) {
        if (menu) ImGui::Separator();
        if (button("Put back the taken-out point", true, false)) {
            const Point p = *removed;
            std::erase(edit.removed, p);
            Commit(run, edits, mapKey, "point put back");
            return true;
        }
    }
    return false;
}

float Analog(ImGuiKey key) { return ImGui::GetKeyData(ImGui::GetCurrentContext(), key)->AnalogValue; }

bool DrawMapTab(rm::RunController& run, rm::MapEdits& edits, rm::MapEdit& edit, int mapKey, const std::vector<Marked>& points,
                const Point& player, const std::vector<std::string>& classes) {
    ImGuiIO& io = ImGui::GetIO();
    if (!ScanHere(mapKey) && !g_scan.active) StartScan(run, mapKey, player);  // the first look at this map draws it
    if (g_scan.active) {
        const float done = g_scan.order.empty() ? 1.0f : static_cast<float>(g_scan.next) / static_cast<float>(g_scan.order.size());
        char overlay[48];
        std::snprintf(overlay, sizeof(overlay), "drawing the map: %.0f%%", done * 100.0f);
        ImGui::ProgressBar(done, ImVec2(260.0f, 0.0f), overlay);
    } else if (g_scan.failed && g_scan.mapKey == mapKey) {
        ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.4f, 1.0f), "The game's collision query did not answer: no floor drawn.");
    } else {
        ImGui::TextDisabled("Drawn around the floor at %.0f (you: %+.1f m), %d x %d cells of %.1f m, %d rays, %.0f s.", g_scan.refY,
                            (player[1] - g_scan.refY) / 100.0, g_scan.w, g_scan.h, g_scan.cell / 100.0, g_scan.rays, g_scan.seconds);
    }
    if (ImGui::Button("Draw it again from your floor")) StartScan(run, mapKey, player);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(70.0f);
    ImGui::Combo("cells", &g_scanCellChoice, kCellNames, IM_ARRAYSIZE(kCellNames));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(110.0f);
    float roof = g_scanCutoff / 100.0f;
    if (ImGui::SliderFloat("roof over", &roof, 1.5f, 6.0f, "%.1f m")) g_scanCutoff = roof * 100.0f;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Anything higher than this over your floor is a roof or a wall. Draw it again to use it.");
    if (ImGui::Checkbox("Follow you", &g_mapFollow) && !g_mapFollow) g_mapCenter = player;
    ImGui::SameLine();
    ImGui::Checkbox("Turn with the camera", &g_mapTurn);
    ImGui::SameLine();
    if (ImGui::Button("Fit")) g_mapZoom = 0.0;
    ImGui::SameLine();
    ImGui::Checkbox("Small map when closed", &g_miniMap);
    static const char* kClickModes[] = {"chooses the spot", "adds a spawn point", "adds a big-enemy point", "sends you there"};
    ImGui::SetNextItemWidth(190.0f);
    ImGui::Combo("a left click on the map", &g_clickMode, kClickModes, IM_ARRAYSIZE(kClickModes));

    // The canvas.
    const float side = std::clamp(std::min(io.DisplaySize.y * 0.5f, io.DisplaySize.x * 0.42f), 260.0f, 640.0f);
    const ImVec2 c0 = ImGui::GetCursorScreenPos();
    const ImVec2 c1(c0.x + side, c0.y + side);
    ImGui::InvisibleButton("##map", ImVec2(side, side),
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
    ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
    if (g_mapZoom <= 0.0) g_mapZoom = FitZoom(side);
    const bool focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
    MapView v = MakeView(c0, c1, player, g_mapFollow, g_mapTurn);
    // The pad: the right stick moves the map under the crosshair (the chosen spot), LT and RT zoom.
    const float rx = Analog(ImGuiKey_GamepadRStickRight) - Analog(ImGuiKey_GamepadRStickLeft);
    const float ry = Analog(ImGuiKey_GamepadRStickDown) - Analog(ImGuiKey_GamepadRStickUp);
    if (focused && (std::fabs(rx) > 0.05f || std::fabs(ry) > 0.05f)) {
        if (g_mapFollow) {
            g_mapFollow = false;
            g_mapCenter = player;
        }
        const double sx = rx * 420.0 * io.DeltaTime, sy = ry * 420.0 * io.DeltaTime;
        g_mapCenter[0] += (sx * v.cs + sy * v.sn) / v.scale;
        g_mapCenter[2] += (-sx * v.sn + sy * v.cs) / v.scale;
        g_pick = Spot{g_mapCenter[0], g_mapCenter[2]};
    }
    const float zoom = Analog(ImGuiKey_GamepadR2) - Analog(ImGuiKey_GamepadL2);
    if (focused && std::fabs(zoom) > 0.05f) g_mapZoom = std::clamp(g_mapZoom * std::pow(2.0, zoom * io.DeltaTime * 1.5), 1.0, 40.0);
    // The mouse: the wheel zooms round the pointer, a right or middle drag moves the map.
    if (hovered && io.MouseWheel != 0.0f) {
        const Spot before = v.From(io.MousePos);
        g_mapZoom = std::clamp(g_mapZoom * std::pow(1.25, static_cast<double>(io.MouseWheel)), 1.0, 40.0);
        if (!g_mapFollow) {
            const MapView after = MakeView(c0, c1, player, false, g_mapTurn);
            const Spot moved = after.From(io.MousePos);
            g_mapCenter[0] += before.x - moved.x;
            g_mapCenter[2] += before.z - moved.z;
        }
    }
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) g_rightDragged = false;
    if (active && (ImGui::IsMouseDragging(ImGuiMouseButton_Right) || ImGui::IsMouseDragging(ImGuiMouseButton_Middle))) {
        if (g_mapFollow) {
            g_mapFollow = false;
            g_mapCenter = player;
        }
        g_rightDragged = g_rightDragged || ImGui::IsMouseDragging(ImGuiMouseButton_Right);
        const double sx = io.MouseDelta.x, sy = io.MouseDelta.y;
        g_mapCenter[0] -= (sx * v.cs + sy * v.sn) / v.scale;
        g_mapCenter[2] -= (-sx * v.sn + sy * v.cs) / v.scale;
    }
    v = MakeView(c0, c1, player, g_mapFollow, g_mapTurn);
    ImDrawList* list = ImGui::GetWindowDrawList();
    DrawMapContents(list, v, run, mapKey, points, player, true);
    if (!g_mapFollow) {  // the crosshair the pad moves the map under
        const ImU32 white = IM_COL32(255, 255, 255, 120);
        list->AddLine(ImVec2(v.mid.x - 6.0f, v.mid.y), ImVec2(v.mid.x + 6.0f, v.mid.y), white, 1.0f);
        list->AddLine(ImVec2(v.mid.x, v.mid.y - 6.0f), ImVec2(v.mid.x, v.mid.y + 6.0f), white, 1.0f);
    }
    // What the pointer is on.
    const Marked* hoverPoint = nullptr;
    const Point* hoverRemoved = nullptr;
    if (hovered) {
        float best = 9.0f;
        for (const Marked& m : points) {
            const ImVec2 s = v.To(m.pos[0], m.pos[2]);
            const float d = std::hypot(s.x - io.MousePos.x, s.y - io.MousePos.y);
            if (d <= best) {
                best = d;
                hoverPoint = &m;
            }
        }
        if (hoverPoint == nullptr) {
            for (const Point& p : edit.removed) {
                const ImVec2 s = v.To(p[0], p[2]);
                const float d = std::hypot(s.x - io.MousePos.x, s.y - io.MousePos.y);
                if (d <= best) {
                    best = d;
                    hoverRemoved = &p;
                }
            }
        }
        const Spot under = v.From(io.MousePos);
        float height = 0.0f;
        const Cell cell = CellAt(mapKey, under.x, under.z, &height);
        if (hoverPoint != nullptr) {
            const TestResult* t = ResultAt(mapKey, hoverPoint->pos);
            ImGui::SetTooltip("Point %d (%s)%s\n%.1f m from you, %+.1f m from the drawn floor%s", hoverPoint->index + 1,
                              hoverPoint->added ? "yours" : "the map's", SpecialAt(run, mapKey, hoverPoint->pos) ? ", for big enemies" : "",
                              hoverPoint->distance / 100.0, (hoverPoint->pos[1] - g_scan.refY) / 100.0,
                              t == nullptr                                   ? ""
                              : t->kind == TestResult::Kind::Reached         ? "\nreaches you"
                              : t->kind == TestResult::Kind::NotReached      ? "\nDOES NOT REACH you"
                                                                             : "\ntested, no result");
        } else if (hoverRemoved != nullptr) {
            ImGui::SetTooltip("A taken-out point (right click: put it back)");
        } else if (cell == Cell::Floor || cell == Cell::Covered) {
            ImGui::SetTooltip("%s, %+.1f m from the drawn floor", cell == Cell::Covered ? "Floor under a roof" : "Floor", (height - g_scan.refY) / 100.0);
        } else if (cell == Cell::Wall) {
            ImGui::SetTooltip("Wall");
        }
    }
    bool changed = false;
    if (clicked) {
        const Spot spot = hoverPoint != nullptr     ? Spot{hoverPoint->pos[0], hoverPoint->pos[2]}
                          : hoverRemoved != nullptr ? Spot{(*hoverRemoved)[0], (*hoverRemoved)[2]}
                                                    : v.From(io.MousePos);
        g_pick = spot;
        const int mode = io.KeyShift ? 2 : g_clickMode;
        if (hoverPoint == nullptr && hoverRemoved == nullptr && mode != 0) {
            const Probe::Action action = mode == 1 ? Probe::Action::AddPoint : mode == 2 ? Probe::Action::AddSpecial : Probe::Action::Warp;
            QueueProbe(action, mapKey, spot, player[1]);
        }
    }
    if (hovered && ImGui::IsMouseReleased(ImGuiMouseButton_Right) && !g_rightDragged) {
        g_pick = hoverPoint != nullptr     ? Spot{hoverPoint->pos[0], hoverPoint->pos[2]}
                 : hoverRemoved != nullptr ? Spot{(*hoverRemoved)[0], (*hoverRemoved)[2]}
                                           : v.From(io.MousePos);
        ImGui::OpenPopup("##mapspot");
    }
    if (ImGui::BeginPopup("##mapspot")) {
        changed = SpotActions(run, edits, edit, mapKey, points, player, classes, true);
        ImGui::EndPopup();
    }
    if (changed) return true;
    // The legend.
    const auto swatch = [](ImU32 colour, const char* text) {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(at.x, at.y + 3.0f), ImVec2(at.x + 10.0f, at.y + 13.0f), colour);
        ImGui::Dummy(ImVec2(12.0f, 14.0f));
        ImGui::SameLine();
        ImGui::TextDisabled("%s", text);
        ImGui::SameLine();
    };
    swatch(IM_COL32(100, 128, 108, 255), "your floor");
    swatch(IM_COL32(54, 80, 107, 255), "lower");
    swatch(IM_COL32(175, 158, 111, 255), "higher");
    swatch(IM_COL32(226, 224, 212, 255), "wall");
    swatch(IM_COL32(62, 79, 67, 255), "under a roof");
    ImGui::NewLine();
    swatch(IM_COL32(80, 200, 255, 255), "map's point");
    swatch(IM_COL32(90, 235, 120, 255), "yours");
    swatch(IM_COL32(255, 150, 40, 255), "big enemies (frame)");
    swatch(IM_COL32(240, 70, 60, 255), "taken out (X)");
    swatch(IM_COL32(235, 45, 45, 255), "enemy");
    ImGui::NewLine();
    ImGui::TextDisabled("Hollow: another floor. Rings: green reaches you, red does not, yellow testing. Shift + click: a big-enemy point;\n"
                        "right click: everything at that spot; the wheel zooms, a right drag moves. Pad: the right stick, LT / RT.");
    ImGui::Separator();
    if (g_pick) return SpotActions(run, edits, edit, mapKey, points, player, classes, false);
    ImGui::TextDisabled("Click the map (or move it under the crosshair with the right stick) to choose a spot.");
    return false;
}

bool DrawTestsTab(rm::RunController& run, rm::MapEdits& edits, rm::MapEdit& edit, int mapKey, const std::vector<Marked>& points,
                  const std::vector<std::string>& classes, const Marked* nearLaser) {
    const std::optional<rm::MapDef> arena = run.ArenaMap(mapKey);
    if (!classes.empty()) {
        g_testClass = std::clamp(g_testClass, 0, static_cast<int>(classes.size()) - 1);
        ImGui::SetNextItemWidth(110.0f);
        if (ImGui::BeginCombo("test enemy", classes[static_cast<std::size_t>(g_testClass)].c_str())) {
            for (int i = 0; i < static_cast<int>(classes.size()); ++i) {
                if (ImGui::Selectable(classes[static_cast<std::size_t>(i)].c_str(), i == g_testClass)) g_testClass = i;
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (g_testClassBig >= static_cast<int>(classes.size())) g_testClassBig = -1;
        ImGui::SetNextItemWidth(110.0f);
        if (ImGui::BeginCombo("on big-enemy points", g_testClassBig < 0 ? "the same" : classes[static_cast<std::size_t>(g_testClassBig)].c_str())) {
            if (ImGui::Selectable("the same", g_testClassBig < 0)) g_testClassBig = -1;
            for (int i = 0; i < static_cast<int>(classes.size()); ++i) {
                if (ImGui::Selectable(classes[static_cast<std::size_t>(i)].c_str(), i == g_testClassBig)) g_testClassBig = i;
            }
            ImGui::EndCombo();
        }
    }
    ImGui::SetNextItemWidth(160.0f);
    ImGui::SliderInt("at once", &g_testsAtOnce, 1, kMaxTestsAtOnce);
    const int untested = UntestedCount(mapKey, points);
    const std::optional<Point> player = PlayerPosition();
    ImGui::BeginDisabled(untested == 0 || !player);
    const std::string nearest = "Test the " + std::to_string(std::min(untested, g_testsAtOnce)) + " nearest untested";
    if (ImGui::Button(nearest.c_str()) && player) RequestNearest(run, mapKey, *player, g_testsAtOnce);
    ImGui::SameLine();
    const std::string every = "Test every point (" + std::to_string(untested) + " left, " + std::to_string(g_testsAtOnce) + " at a time)";
    if (ImGui::Button(every.c_str())) {
        g_keepGoing = true;
        g_nextAutoTest = 0.0;
    }
    ImGui::EndDisabled();
    ImGui::BeginDisabled(nearLaser == nullptr);
    if (ImGui::Button("Test the point at the laser") && nearLaser != nullptr) {
        RequestTest(mapKey, nearLaser->pos, nearLaser->index, ClassFor(arena, classes, nearLaser->pos));
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(g_tests.empty() && g_testRequests.empty() && !g_keepGoing);
    if (ImGui::Button("Stop every test")) g_stopTests = true;
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::Checkbox("Keep testing", &g_keepGoing);
    ImGui::TextDisabled("Each test enemy has to come within 3 m of you. Stand still: Invulnerable helps, and holding the arena's\n"
                        "waves keeps its own enemies out. A point within 4 m of you is not tested.");
    if (!g_tests.empty() || !g_testRequests.empty()) {
        ImGui::SeparatorText("Running");
        const double now = Seconds();
        for (const PointTest& t : g_tests) {
            ImGui::Text("Point %-3d %-7s %5.1f m from you   %3.0f of %2.0f s", t.index + 1, t.unitClass.c_str(), t.now / 100.0, now - t.started,
                        t.limit);
        }
        if (!g_testRequests.empty()) ImGui::TextDisabled("%zu more waiting for a free slot.", g_testRequests.size());
    }
    if (!g_doneLine.empty() && Seconds() < g_doneLineUntil) ImGui::TextWrapped("%s", g_doneLine.c_str());
    ImGui::SeparatorText("Results");
    const auto results = g_results.find(mapKey);
    int reached = 0, failed = 0;
    if (results != g_results.end()) {
        for (const TestResult& r : results->second) {
            reached += r.kind == TestResult::Kind::Reached ? 1 : 0;
            failed += r.kind == TestResult::Kind::NotReached ? 1 : 0;
        }
    }
    ImGui::Text("On this map: %d reach you (green ring), %d do not (red ring), %d untested.", reached, failed, untested);
    ImGui::BeginDisabled(failed == 0);
    const std::string takeAll = "Take out the " + std::to_string(failed) + " that do not";
    if (ImGui::Button(takeAll.c_str()) && failed > 0) {
        int taken = 0;
        for (const TestResult& r : results->second) {
            if (r.kind != TestResult::Kind::NotReached) continue;
            const auto mine = std::find_if(edit.added.begin(), edit.added.end(), [&](const Point& p) { return DistanceSq(p, r.pos) < 1.0; });
            if (mine != edit.added.end()) {
                const Point p = *mine;
                edit.added.erase(mine);
                std::erase_if(edit.special, [&](const Point& q) { return DistanceSq(q, p) <= rm::kMapEditMatchRadius * rm::kMapEditMatchRadius; });
            } else {
                edit.removed.push_back(r.pos);
            }
            ++taken;
        }
        std::erase_if(results->second, [](const TestResult& r) { return r.kind == TestResult::Kind::NotReached; });
        if (static_cast<std::size_t>(taken) < points.size()) {
            Commit(run, edits, mapKey, std::to_string(taken) + " points that did not reach you taken out");
        }
        ImGui::EndDisabled();
        return true;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(reached + failed == 0 && (results == g_results.end() || results->second.empty()));
    if (ImGui::Button("Forget the results") && results != g_results.end()) results->second.clear();
    ImGui::EndDisabled();
    if (results != g_results.end() && !results->second.empty() && ImGui::CollapsingHeader("Each result")) {
        int row = 0;
        for (const TestResult& r : results->second) {
            ImGui::PushID(row++);
            if (ImGui::SmallButton("Go")) Queue(Pending::Kind::Warp, r.pos);
            ImGui::SameLine();
            ImGui::Text("Point %-3d %-14s %4.0f s, came within %.1f m", r.index + 1,
                        r.kind == TestResult::Kind::Reached      ? "reaches you"
                        : r.kind == TestResult::Kind::NotReached ? "DOES NOT REACH"
                        : r.kind == TestResult::Kind::NoSpawn    ? "no spawn"
                                                                 : "lost",
                        r.seconds, r.closest / 100.0);
            ImGui::PopID();
        }
    }
    return false;
}

bool DrawPointsTab(rm::RunController& run, rm::MapEdits& edits, rm::MapEdit& edit, int mapKey, const std::vector<Marked>& points,
                   const Point& player, const std::vector<std::string>& classes, const Marked* nearLaser, bool focusFirst) {
    const std::optional<rm::MapDef> arena = run.ArenaMap(mapKey);
    // --- at the laser (where the middle of the screen pointed when the window opened) ---
    ImGui::SeparatorText("At the laser (aim, then open the editor)");
    const std::optional<Laser>& laser = g_laserAtOpen;
    if (laser) {
        ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.9f, 1.0f), "Laser: %.1f m from you, ground at %.0f %.0f %.0f", laser->distance / 100.0,
                           laser->ground[0], laser->ground[1], laser->ground[2]);
    } else {
        ImGui::TextDisabled("Laser: it met nothing within %.0f m (aim at the ground, then open the editor).", kLaserReach / 100.0f);
    }
    ImGui::BeginDisabled(!laser);
    if (ImGui::Button("Add a spawn point there") && laser) {
        AddPoint(run, edits, edit, mapKey, laser->ground, false, "at the laser");
        ImGui::EndDisabled();
        return true;
    }
    if (focusFirst) ImGui::SetItemDefaultFocus();
    ImGui::SameLine();
    if (ImGui::Button("Add a big-enemy point there") && laser) {
        AddPoint(run, edits, edit, mapKey, laser->ground, true, "at the laser");
        ImGui::EndDisabled();
        return true;
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(nearLaser == nullptr || points.size() <= 1);
    if (ImGui::Button("Take out the point there") && nearLaser != nullptr) {
        TakeOut(run, edits, edit, mapKey, *nearLaser);
        ImGui::EndDisabled();
        ImGui::EndDisabled();
        return true;
    }
    ImGui::EndDisabled();
    const Point* removedAtLaser = laser ? NearestRemoved(edit, laser->ground, kLaserPick) : nullptr;
    ImGui::BeginDisabled(removedAtLaser == nullptr);
    if (ImGui::Button("Put back the point there") && removedAtLaser != nullptr) {
        const Point p = *removedAtLaser;
        std::erase(edit.removed, p);
        Commit(run, edits, mapKey, "point put back");
        ImGui::EndDisabled();
        ImGui::EndDisabled();
        return true;
    }
    ImGui::EndDisabled();
    if (!classes.empty()) {
        g_testClass = std::clamp(g_testClass, 0, static_cast<int>(classes.size()) - 1);
        ImGui::SameLine();
        if (ImGui::Button("Test enemy there") && laser) Queue(Pending::Kind::Spawn, laser->ground, classes[static_cast<std::size_t>(g_testClass)]);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(100.0f);
        if (ImGui::BeginCombo("##testclass", classes[static_cast<std::size_t>(g_testClass)].c_str())) {
            for (int i = 0; i < static_cast<int>(classes.size()); ++i) {
                if (ImGui::Selectable(classes[static_cast<std::size_t>(i)].c_str(), i == g_testClass)) g_testClass = i;
            }
            ImGui::EndCombo();
        }
    }
    ImGui::EndDisabled();
    if (nearLaser != nullptr) {
        ImGui::TextDisabled("At the laser: point %d (%s%s), %.1f m from it", nearLaser->index + 1, nearLaser->added ? "yours" : "the map's",
                            IsSpecial(arena, nearLaser->pos) ? ", for big enemies" : "", nearLaser->distance / 100.0);
    }

    // --- where the player stands ---
    ImGui::SeparatorText("Where you stand");
    ImGui::TextDisabled("You stand at %.0f %.0f %.0f", player[0], player[1], player[2]);
    const Marked* nearest = Nearest(points, kNearReach);
    if (ImGui::Button("Add a spawn point here")) {
        AddPoint(run, edits, edit, mapKey, player, false, "where you stand");
        return true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Add a big-enemy point here")) {
        AddPoint(run, edits, edit, mapKey, player, true, "where you stand");
        return true;
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(nearest == nullptr || points.size() <= 1);
    if (ImGui::Button("Take out the nearest point") && nearest != nullptr) {
        TakeOut(run, edits, edit, mapKey, *nearest);
        ImGui::EndDisabled();
        return true;
    }
    ImGui::EndDisabled();
    // The big ones' points: marked, they come only from them (the dogs too).
    {
        const std::size_t marked = static_cast<std::size_t>(std::count_if(points.begin(), points.end(), [&](const Marked& m) { return IsSpecial(arena, m.pos); }));
        const bool nearSpecial = nearest != nullptr && IsSpecial(arena, nearest->pos);
        ImGui::BeginDisabled(nearest == nullptr);
        if (ImGui::Button(nearSpecial ? "Nearest point: not only for big enemies" : "Nearest point: for big enemies") && nearest != nullptr) {
            ToggleSpecial(run, edits, edit, mapKey, *nearest);
            ImGui::EndDisabled();
            return true;
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (marked == 0) ImGui::TextDisabled("No points for big enemies: they use any.");
        else ImGui::TextDisabled("%zu point(s) for big enemies and dogs: they come only from those.", marked);
    }
    // The players' starts (player 2's for a co-op run; the user, 2026-11-21: "set the player spawn
    // point for both players"), where player 1 stands.
    if (ImGui::Button("Set player 1's start here")) {
        edit.start = player;
        Commit(run, edits, mapKey, "player 1's start set where you stand");
        return true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Set player 2's start here")) {
        edit.start2 = player;
        Commit(run, edits, mapKey, "player 2's start set where you stand");
        return true;
    }
    if (edit.start) {
        ImGui::SameLine();
        if (ImGui::Button("Map's own start")) {
            edit.start.reset();
            Commit(run, edits, mapKey, "the map's own start again");
            return true;
        }
    }
    if (edit.start2) {
        ImGui::SameLine();
        if (ImGui::Button("Player 2 with player 1")) {
            edit.start2.reset();
            Commit(run, edits, mapKey, "player 2 starts at player 1's start again");
            return true;
        }
    }

    // --- stepping through the points ---
    ImGui::SeparatorText("Go through the points");
    if (!points.empty()) {
        if (ImGui::Button("Go to the previous point")) {
            g_stepIndex = (g_stepIndex <= 0 ? static_cast<int>(points.size()) : g_stepIndex) - 1;
            Queue(Pending::Kind::Warp, points[static_cast<std::size_t>(g_stepIndex)].pos);
        }
        ImGui::SameLine();
        if (ImGui::Button("Go to the next point")) {
            g_stepIndex = (g_stepIndex + 1) % static_cast<int>(points.size());
            Queue(Pending::Kind::Warp, points[static_cast<std::size_t>(g_stepIndex)].pos);
        }
        ImGui::SameLine();
        ImGui::BeginDisabled(!laser);
        if (ImGui::Button("Go to the laser") && laser) Queue(Pending::Kind::Warp, laser->ground);
        ImGui::EndDisabled();
        if (g_stepIndex >= 0 && g_stepIndex < static_cast<int>(points.size())) {
            ImGui::SameLine();
            ImGui::TextDisabled("point %d of %zu", g_stepIndex + 1, points.size());
        }
    }
    if (ImGui::CollapsingHeader("Points near you")) {
        std::vector<const Marked*> byDistance;
        for (const Marked& m : points) byDistance.push_back(&m);
        std::sort(byDistance.begin(), byDistance.end(), [](const Marked* a, const Marked* b) { return a->distance < b->distance; });
        ImGui::TextDisabled("blue: the map's, green: yours, orange frame: big enemies, red X: taken out, yellow: player 1's start,\n"
                            "orange: player 2's, magenta: the laser");
        const std::vector<std::string> testClasses = TestClasses(run, mapKey);
        for (int i = 0; i < static_cast<int>(byDistance.size()) && i < kListRows; ++i) {
            const Marked& m = *byDistance[static_cast<std::size_t>(i)];
            ImGui::PushID(m.index);
            if (ImGui::SmallButton("Go")) {
                g_stepIndex = m.index;
                Queue(Pending::Kind::Warp, m.pos);
            }
            ImGui::SameLine();
            ImGui::BeginDisabled(points.size() <= 1);
            if (ImGui::SmallButton("Take out")) {
                TakeOut(run, edits, edit, mapKey, m);
                ImGui::EndDisabled();
                ImGui::PopID();
                return true;
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            const bool special = IsSpecial(arena, m.pos);
            if (ImGui::SmallButton(special ? "Big: on " : "Big: off")) {
                ToggleSpecial(run, edits, edit, mapKey, m);
                ImGui::PopID();
                return true;
            }
            ImGui::SameLine();
            ImGui::BeginDisabled(Testing(mapKey, m.pos));
            if (ImGui::SmallButton("Test")) RequestTest(mapKey, m.pos, m.index, ClassFor(arena, testClasses, m.pos));
            ImGui::EndDisabled();
            ImGui::SameLine();
            const TestResult* t = ResultAt(mapKey, m.pos);
            ImGui::Text("%3d  %6.1f m  %-5s %s", m.index + 1, m.distance / 100.0, m.added ? "yours" : "map",
                        Testing(mapKey, m.pos) ? "testing" : t == nullptr ? "" : t->kind == TestResult::Kind::Reached ? "reaches you" : t->kind == TestResult::Kind::NotReached ? "DOES NOT REACH" : "no result");
            ImGui::PopID();
        }
    }

    // --- the whole map ---
    ImGui::SeparatorText("This whole map");
    const std::size_t yours = static_cast<std::size_t>(std::count_if(points.begin(), points.end(), [](const Marked& m) { return m.added; }));
    // Every one of the map's points out at once (yours stay), or back.
    if (ImGui::Button(edit.clear ? "Bring back the map's points" : "Take out all the map's points")) {
        const bool clearing = !edit.clear;
        edit.clear = clearing;
        if (!clearing) edit.removed.clear();
        Commit(run, edits, mapKey, clearing ? "every one of the map's points taken out (yours stay)" : "the map's points back");
        return true;
    }
    ImGui::SameLine();
    // The whole map back as it ships: two presses within 3 s.
    static double resetArmed = 0.0;
    const bool armed = resetArmed > 0.0 && Seconds() - resetArmed < 3.0;
    if (ImGui::Button(armed ? "Press again to reset this map" : "Reset this map's edits")) {
        if (armed) {
            resetArmed = 0.0;
            edits.erase(mapKey);
            g_results.erase(mapKey);
            Commit(run, edits, mapKey, "this map's edits reset (as the mod ships it)", true);
            return true;
        }
        resetArmed = Seconds();
    }
    if (edit.clear && yours == 0) {
        ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "Add a point of yours: until then the map uses its own.");
    }
    return false;
}

bool DrawMapsTab(rm::RunController& run, int mapKey) {
    std::vector<const rm::MapDef*> maps;
    for (const rm::MapDef& m : run.content().maps()) maps.push_back(&m);
    std::stable_sort(maps.begin(), maps.end(), [](const rm::MapDef* a, const rm::MapDef* b) { return (a->stage >= 100) < (b->stage >= 100); });
    const rm::MapDef* pick = run.content().FindMapByStage(g_travelPick);
    const bool arena = run.phase() == rm::Phase::ArenaActive;
    ImGui::BeginDisabled(pick == nullptr || !arena);
    const std::string go = pick != nullptr ? "Go to " + pick->name + " now" : std::string("Go there now (choose a map below)");
    if (ImGui::Button(go.c_str()) && pick != nullptr) {
        g_travelRequest = pick->stage;
        g_open = false;
        overlay::SetFocused(false);
        RM_LOGI("map editor: to map %d (%s) asked for", pick->stage, pick->name.c_str());
        ImGui::EndDisabled();
        return true;
    }
    ImGui::EndDisabled();
    ImGui::TextDisabled(arena ? "The arena starts again on that map (this one's kills do not count)."
                              : "Only while an arena is being played (not on a reward, shop or route screen).");
    for (const rm::MapDef* m : maps) {
        const auto e = run.map_edits().find(m->stage);
        const bool edited = e != run.map_edits().end() && !e->second.empty();
        const std::string label = m->name + (m->boss ? "  (boss)" : "") + (edited ? "  (edited)" : "") + (m->stage == mapKey ? "  (here)" : "") +
                                  "##" + std::to_string(m->stage);
        if (ImGui::Selectable(label.c_str(), g_travelPick == m->stage)) g_travelPick = m->stage;
    }
    return false;
}

// The window's frame: the map's line and switches, then the tabs.
void DrawWindow(rm::RunController& run, int mapKey, const std::optional<Point>& player) {
    const rm::MapDef* base = run.content().FindMapByStage(mapKey);
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(24.0f, 24.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSizeConstraints(ImVec2(560.0f, 0.0f), ImVec2(std::max(560.0f, std::min(820.0f, display.x - 48.0f)), display.y * 0.94f));
    if (g_justOpened) ImGui::SetNextWindowFocus();
    ImGui::Begin("MAP EDITOR", nullptr, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_AlwaysAutoResize);
    const bool focusFirst = g_justOpened;
    g_justOpened = false;
    // B on the pad (or Esc) closes it, unless a list is open.
    if ((ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) &&
        !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
        g_open = false;
        overlay::SetFocused(false);
        ImGui::End();
        return;
    }
    if (base == nullptr || !player) {
        ImGui::TextWrapped(base == nullptr ? "No map of the mod is being played. Start an arena (MAP EDITOR in the mod menu starts one "
                                             "on the map you choose)."
                                           : "Waiting for the player.");
        ImGui::TextDisabled("B, F8 or L3 + R3 close this window.");
        ImGui::End();
        return;
    }
    rm::MapEdits edits = run.map_edits();
    rm::MapEdit& edit = edits[mapKey];
    const std::vector<Marked> points = Points(run, mapKey, player);
    const std::optional<rm::MapDef> arena = run.ArenaMap(mapKey);
    const std::size_t yours = static_cast<std::size_t>(std::count_if(points.begin(), points.end(), [](const Marked& m) { return m.added; }));
    const std::size_t big = static_cast<std::size_t>(std::count_if(points.begin(), points.end(), [&](const Marked& m) { return IsSpecial(arena, m.pos); }));
    ImGui::Text("%s (stage %d)", base->name.c_str(), mapKey);
    ImGui::SameLine();
    ImGui::TextDisabled("  points %zu: the map's %zu, yours %zu; for big enemies %zu; taken out %s", points.size(), points.size() - yours, yours,
                        big, edit.clear ? "all of the map's" : std::to_string(edit.removed.size()).c_str());
    {
        bool invulnerable = g_invulnerable.load();
        if (ImGui::Checkbox("Invulnerable", &invulnerable)) {
            g_invulnerable = invulnerable;
            RM_LOGI("map editor: invulnerable %s", invulnerable ? "on" : "off");
        }
        ImGui::SameLine();
        bool hold = g_holdWaves.load();
        if (ImGui::Checkbox("Hold the arena's waves", &hold)) {
            g_holdWaves = hold;
            RM_LOGI("map editor: the arena's waves %s", hold ? "held" : "go on");
        }
        ImGui::SameLine();
        ImGui::Checkbox("Points in the world", &g_showMarkers);
        ImGui::SameLine();
        ImGui::BeginDisabled(g_undo.empty());
        const std::string undo = g_undo.empty() ? std::string("Undo") : "Undo: " + g_undo.back().what;
        if (ImGui::Button(undo.c_str())) {
            Undo(run);
            ImGui::EndDisabled();
            ImGui::End();
            return;
        }
        ImGui::EndDisabled();
    }
    // LB and RB step through the tabs.
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && !ImGui::IsAnyItemActive() &&
        !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) {
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false)) g_tabRequest = (g_tab + kTabCount - 1) % kTabCount;
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false)) g_tabRequest = (g_tab + 1) % kTabCount;
    }
    const std::vector<std::string> classes = TestClasses(run, mapKey);
    const std::optional<Laser>& laser = g_laserAtOpen;
    const std::vector<Marked> byLaser = laser ? Points(run, mapKey, laser->ground) : std::vector<Marked>{};
    const Marked* nearLaser = Nearest(byLaser, kLaserPick);
    bool changed = false;
    if (ImGui::BeginTabBar("##editortabs")) {
        for (int tab = 0; tab < kTabCount; ++tab) {
            const ImGuiTabItemFlags flags = g_tabRequest == tab ? ImGuiTabItemFlags_SetSelected : 0;
            if (!ImGui::BeginTabItem(kTabNames[tab], nullptr, flags)) continue;
            g_tab = tab;
            if (!changed) {
                switch (tab) {
                case kTabPoints: changed = DrawPointsTab(run, edits, edit, mapKey, points, *player, classes, nearLaser, focusFirst); break;
                case kTabMap: changed = DrawMapTab(run, edits, edit, mapKey, points, *player, classes); break;
                case kTabTests: changed = DrawTestsTab(run, edits, edit, mapKey, points, classes, nearLaser); break;
                case kTabObjects:
                    if (laser) {
                        ImGui::SeparatorText("At the laser (doors, levers...)");
                        changed = DrawObjects(run, edits, edit, mapKey, base, laser->hit, kLaserObjectReach, "laser");
                    }
                    if (!changed) {
                        ImGui::SeparatorText("Near you");
                        changed = DrawObjects(run, edits, edit, mapKey, base, *player, kObjectReach, "near");
                    }
                    ImGui::TextDisabled("Taken out from the next time the map loads.");
                    break;
                case kTabMaps: changed = DrawMapsTab(run, mapKey); break;
                default: break;
                }
            }
            ImGui::EndTabItem();
        }
        g_tabRequest = -1;
        ImGui::EndTabBar();
    }
    ImGui::Separator();
    if (!g_status.empty()) ImGui::TextWrapped("%s", g_status.c_str());
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::TextWrapped("LB / RB: the tabs. Pad: L3 + R3 held open it, pressed close it, the D-pad moves, A presses, B closes. Keyboard: F8, the mouse. "
                       "The laser is the middle of the screen when the editor opened: aim, then open it. Changes are saved to "
                       "map_edits.json at once and the arena's waves use them at once.");
    ImGui::PopStyleColor();
    ImGui::End();
}

// The small map, top right, while the window is closed.
void DrawMiniMap(rm::RunController& run, int mapKey, const Point& player) {
    if (!ScanHere(mapKey) && !g_scan.active) StartScan(run, mapKey, player);
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float side = std::clamp(display.y * 0.28f, 180.0f, 340.0f);
    const ImVec2 min(display.x - side - 24.0f, display.y * 0.22f);
    const ImVec2 max(min.x + side, min.y + side);
    const double zoom = g_mapZoom;
    g_mapZoom = std::max(g_mapZoom, 3.0);
    const MapView v = MakeView(min, max, player, true, g_mapTurn);
    g_mapZoom = zoom;
    DrawMapContents(ImGui::GetBackgroundDrawList(), v, run, mapKey, Points(run, mapKey, player), player, false);
}

// The tests: start the waiting ones as slots free up, follow each, and keep going through the untested points.
void KillTestUnit(const PointTest& t) {
    if (t.unit && engine::ReadHp(t.unit) && engine::ClassName(t.unit) == FieldedClass(t.unitClass)) director::Kill(t.unit);
}

void EndTest(std::size_t which, TestResult::Kind kind, const char* why) {
    const PointTest t = g_tests[which];
    g_tests.erase(g_tests.begin() + static_cast<std::ptrdiff_t>(which));
    const double seconds = Seconds() - t.started;
    TestResult r;
    r.pos = t.pos;
    r.index = t.index;
    r.kind = kind;
    r.seconds = seconds;
    r.closest = t.closest;
    Record(t.mapKey, r);
    KillTestUnit(t);
    char line[160];
    std::snprintf(line, sizeof(line), "Point %d: %s (%.0f s; it came within %.1f m).", t.index + 1, why, seconds, t.closest / 100.0);
    g_doneLine = line;
    g_doneLineUntil = Seconds() + 6.0;
    RM_LOGI("map editor: test of point %d (%.0f %.0f %.0f) on map %d with %s: %s after %.1f s, closest %.1f m (%zu still out)", t.index + 1,
            t.pos[0], t.pos[1], t.pos[2], t.mapKey, t.unitClass.c_str(), why, seconds, t.closest / 100.0, g_tests.size());
    if (g_keepGoing) g_nextAutoTest = Seconds() + kKeepGoingPause;
}

void StartTest(const TestRequest& request, const Point& player, const rm::RunController* run) {
    director::SpawnSpec spec;
    spec.unitClass = request.unitClass;
    spec.fields = TestLook(run, request.unitClass);
    for (int k = 0; k < 3; ++k) spec.pos[k] = static_cast<float>(request.pos[static_cast<std::size_t>(k)]);
    PointTest t;
    t.mapKey = request.mapKey;
    t.pos = request.pos;
    t.index = request.index;
    t.unitClass = request.unitClass;
    t.started = Seconds();
    t.distance = std::sqrt(DistanceSq(request.pos, player));
    t.closest = t.distance;
    t.now = t.distance;
    t.limit = std::min(kTestMax, kTestBase + t.distance / 100.0 * kTestPerMetre);
    t.unit = director::Spawn(spec);
    g_tests.push_back(t);
    if (!t.unit) {
        EndTest(g_tests.size() - 1, TestResult::Kind::NoSpawn, "the test enemy could not be spawned");
        return;
    }
    RM_LOGI("map editor: testing point %d on map %d with %s, %.1f m away, %.0f s (%zu out)", request.index + 1, request.mapKey,
            request.unitClass.c_str(), t.distance / 100.0, t.limit, g_tests.size());
}

void TickTests(const Frame& frame) {
    const std::optional<Point> player = PlayerPosition();
    if (!frame.inMatch || !player) {
        if (!g_tests.empty() || !g_testRequests.empty()) {
            RM_LOGI("map editor: %zu tests and %zu waiting dropped: the match went away", g_tests.size(), g_testRequests.size());
            g_tests.clear();  // the match went away: no result
            g_testRequests.clear();
            g_testLine.clear();
        }
        g_stopTests = false;
        return;
    }
    std::erase_if(g_tests, [&](const PointTest& t) { return t.mapKey != frame.mapKey; });
    std::erase_if(g_testRequests, [&](const TestRequest& t) { return t.mapKey != frame.mapKey; });
    if (std::exchange(g_stopTests, false)) {
        for (const PointTest& t : g_tests) KillTestUnit(t);
        RM_LOGI("map editor: %zu tests stopped, %zu waiting dropped", g_tests.size(), g_testRequests.size());
        g_tests.clear();
        g_testRequests.clear();
        g_keepGoing = false;
        g_nextAutoTest = 0.0;
        g_testLine.clear();
        g_doneLine = "Tests stopped.";
        g_doneLineUntil = Seconds() + 3.0;
        return;
    }
    const int atOnce = std::clamp(g_testsAtOnce, 1, kMaxTestsAtOnce);
    // Keep going: the nearest untested points into every free slot, once the last result has shown a moment.
    if (g_keepGoing && frame.run != nullptr && Seconds() >= g_nextAutoTest) {
        const int free = atOnce - static_cast<int>(g_tests.size()) - static_cast<int>(g_testRequests.size());
        const int queued = free > 0 ? RequestNearest(*frame.run, frame.mapKey, *player, free) : 0;
        if (queued == 0 && g_tests.empty() && g_testRequests.empty()) {
            g_keepGoing = false;
            g_doneLine = "Every point of this map has a result.";
            g_doneLineUntil = Seconds() + 6.0;
            RM_LOGI("map editor: every point of map %d has a result", frame.mapKey);
        }
    }
    // One waiting test a tick starts while there is a free slot (the spawns spread out).
    if (!g_testRequests.empty() && static_cast<int>(g_tests.size()) < atOnce) {
        const TestRequest request = g_testRequests.front();
        g_testRequests.erase(g_testRequests.begin());
        StartTest(request, *player, frame.run);
    }
    for (std::size_t i = 0; i < g_tests.size();) {
        PointTest& t = g_tests[i];
        const auto hp = engine::ReadHp(t.unit);
        if (!hp || hp->hp <= 0 || engine::ClassName(t.unit) != FieldedClass(t.unitClass)) {
            EndTest(i, TestResult::Kind::Lost, "the test enemy died or went away first");
            continue;
        }
        const double distance = std::sqrt(DistanceSq(UnitPoint(t.unit), *player));
        t.now = distance;
        t.closest = std::min(t.closest, distance);
        if (distance <= kReached) {
            EndTest(i, TestResult::Kind::Reached, "it REACHES you");
            continue;
        }
        if (Seconds() - t.started >= t.limit) {
            EndTest(i, TestResult::Kind::NotReached, "it does NOT reach you");
            continue;
        }
        ++i;
    }
    if (g_tests.empty() && g_testRequests.empty()) {
        g_testLine.clear();
        return;
    }
    std::string line = g_tests.size() == 1 ? "Testing point " : "Testing " + std::to_string(g_tests.size()) + " points: ";
    for (std::size_t i = 0; i < g_tests.size(); ++i) {
        char part[64];
        std::snprintf(part, sizeof(part), "%s%d at %.1f m (%.0f of %.0f s)", i == 0 ? "" : ", ", g_tests[i].index + 1, g_tests[i].now / 100.0,
                      Seconds() - g_tests[i].started, g_tests[i].limit);
        line += part;
    }
    if (!g_testRequests.empty()) line += "; " + std::to_string(g_testRequests.size()) + " waiting";
    g_testLine = line;
}

}  // namespace

void Load(const std::filesystem::path& dataDir, rm::RunController& run) {
    g_file = dataDir / L"map_edits.json";
    std::error_code ec;
    if (!std::filesystem::exists(g_file, ec)) return;
    std::ifstream in(g_file, std::ios::binary);
    std::stringstream text;
    text << in.rdbuf();
    std::string error;
    const auto edits = rm::ParseMapEdits(text.str(), &error);
    if (!edits) {
        RM_LOGW("map editor: map_edits.json not used: %s", error.c_str());
        return;
    }
    run.SetMapEdits(*edits);
    for (const auto& [key, edit] : *edits) {
        RM_LOGI("map editor: map %d: %zu points added, %zu taken out, %zu objects hidden%s (map_edits.json)", key, edit.added.size(),
                edit.removed.size(), edit.hidden.size(), edit.start ? ", its own start" : "");
    }
}

void SetEnabled(bool on) {
    g_enabled = on;
    overlay::SetEditorKey(on ? VK_F8 : 0);
    if (on) RM_LOGI("map editor: on (F8, or L3 + R3 held for %.1f s in an arena)", kPadHoldMs / 1000.0);
}

bool Enabled() { return g_enabled.load(); }
int Serial() { return g_serial.load(); }
bool Open() { return g_open && overlay::IsFocused(); }

int TakeTravelRequest() { return std::exchange(g_travelRequest, -1); }

void EditorRunStarting() { g_editorRunPending = true; }
bool Invulnerable() { return g_enabled.load() && g_invulnerable.load(); }
bool HoldWaves() { return g_enabled.load() && g_holdWaves.load(); }

void Draw(const Frame& frame) {
    if (!g_enabled.load() || frame.run == nullptr) return;
    if (overlay::TakeEditorPresses() > 0) {
        g_open = !(g_open && overlay::IsFocused());
        overlay::SetFocused(g_open);
        if (g_open) {
            g_used = true;
            g_justOpened = true;
            g_laserAtOpen = g_laser;
            RM_LOGI("map editor: opened on map %d (laser %s)", frame.mapKey, g_laser ? "on the world" : "on nothing");
        }
    }
    if (g_open && !overlay::IsFocused()) g_open = false;  // F7 took the focus away
    if (!frame.inMatch) return;
    const std::optional<Point> player = PlayerPosition();
    if (g_used && g_showMarkers) DrawMarkers(*frame.run, frame.mapKey, player);
    if (g_open) DrawWindow(*frame.run, frame.mapKey, player);
    if (!g_open && g_used && g_miniMap && player && frame.run->content().FindMapByStage(frame.mapKey) != nullptr) {
        DrawMiniMap(*frame.run, frame.mapKey, *player);
    }
    // The tests' line at the top of the screen while they run, and the last result a moment after.
    if (!g_open) {
        const ImVec2 display = ImGui::GetIO().DisplaySize;
        ImDrawList* list = ImGui::GetForegroundDrawList();
        float y = display.y * 0.12f;
        for (const std::string* text : {&g_testLine, Seconds() < g_doneLineUntil ? &g_doneLine : nullptr}) {
            if (text == nullptr || text->empty()) continue;
            const ImVec2 size = ImGui::CalcTextSize(text->c_str());
            const ImVec2 at((display.x - size.x) * 0.5f, y);
            list->AddRectFilled(ImVec2(at.x - 10.0f, at.y - 6.0f), ImVec2(at.x + size.x + 10.0f, at.y + size.y + 6.0f), IM_COL32(0, 0, 0, 170), 6.0f);
            list->AddText(at, IM_COL32(255, 235, 140, 255), text->c_str());
            y += size.y + 16.0f;
        }
    }
}

void Tick(const Frame& frame) {
    if (!g_enabled.load()) return;
    // L3 + R3 on player 1's pad in a match: held kPadHoldMs they open the editor, open a press closes it. The game sees
    // them as well (its taunt).
    // Not while the taunts' set has the combo (a run's arena: held, it is the taunts' wheel; taunt_set.h).
    const unsigned short pad = RawXInputButtons();
    if ((pad & kPadCombo) != kPadCombo || !frame.inMatch || (!Open() && tauntset::g_padTaken.load())) {
        g_padHeldSince = 0;
        g_padFired = false;
    } else if (!g_padFired && Open()) {
        if ((g_prevPad & kPadCombo) != kPadCombo) {
            overlay::PressEditorKey();
            g_padFired = true;
        }
    } else if (!g_padFired) {
        const ULONGLONG now = GetTickCount64();
        if (g_padHeldSince == 0) g_padHeldSince = now;
        if (now - g_padHeldSince >= kPadHoldMs) {
            overlay::PressEditorKey();
            g_padFired = true;
        }
    }
    g_prevPad = pad;
    if (frame.inMatch && !g_open) UpdateLaser();
    // The switches belong to a run: on in one MAP EDITOR started, off once it is over.
    const bool running = frame.run != nullptr && frame.run->HasActiveRun();
    if (running && g_editorRunPending) {
        g_editorRunPending = false;
        g_invulnerable = true;
        RM_LOGI("map editor: a MAP EDITOR run: invulnerable");
    } else if (!running && !g_editorRunPending && (g_invulnerable.load() || g_holdWaves.load())) {
        g_invulnerable = false;
        g_holdWaves = false;
        g_keepGoing = false;
        RM_LOGI("map editor: the run is over: invulnerable and held waves off");
    }
    TickScan(frame);
    TickProbes(frame);
    TickTests(frame);
    if (g_pending.empty()) return;
    std::vector<Pending> work;
    work.swap(g_pending);
    if (!frame.inMatch) return;
    for (const Pending& p : work) {
        if (p.kind == Pending::Kind::Warp) {
            const int copies = engine::WarpUnit(engine::LocalPlayer(), p.pos);
            RM_LOGI("map editor: player sent to %.0f %.0f %.0f (%d copies)", p.pos[0], p.pos[1], p.pos[2], copies);
            g_status = copies > 0 ? "Sent there." : "Could not move the player.";
        } else if (p.kind == Pending::Kind::Spawn) {
            director::SpawnSpec spec;
            spec.unitClass = p.unitClass;
            spec.fields = TestLook(frame.run, p.unitClass);
            std::copy(std::begin(p.pos), std::end(p.pos), spec.pos);
            const std::uintptr_t unit = director::Spawn(spec);
            RM_LOGI("map editor: test %s at %.0f %.0f %.0f -> %08X", p.unitClass.c_str(), p.pos[0], p.pos[1], p.pos[2],
                    static_cast<unsigned>(unit));
            g_status = unit ? "Test " + p.unitClass + " spawned: does it reach you?" : "The test enemy could not be spawned.";
        }
    }
}

}  // namespace rmre5::mapeditor
