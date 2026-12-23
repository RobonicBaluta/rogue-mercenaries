// Drone view (desk drone-view; the user's answers on the workshop "Drone view when you're down", 2026-12-23: both cameras with
// Y, the chase camera behind the partner, the drone anywhere over the arena up to 20 m, pings, the spectator strip). The
// rules are in drone_view.h; here the game's side.
//
// DriveDroneView runs each game tick with the run mutex (TickLocked, after DriveOnlineStage). While this PC's player is down
// for good in an online arena (the host's fallen seats, the clear's recovery too: until the next arena) it takes the camera
// over through the scene camera (areacams::SetSceneCamera, the view hook Uroboros's scene uses): behind the partner's player
// on this PC, or the drone, Y (F) switching. The drone asks the level with the game's own segment query (engine::CastSegment,
// both of the level's meshes for walls and roofs, the walked one for the floor): it stops at walls, flies only over a floor, half a metre to 20 m above it, inside the map's bounds. A ping
// (A, E, the left button; once every 2 s) marks the enemy in the middle of the screen, else the surface there, on both
// screens; it goes to the partner's PC as "RMD1" (net_probe), where the mark follows the enemy within 2 m of it, with a cue
// and the notice "<NAME> PINGED". DrawDroneView draws the strip (WATCHING <NAME>, the enemies left and their health at the
// bottom left, the buttons at the bottom right, the drone's frame) and the marks (drone_view_draw.inc). Every step logs a line
// beginning "drone view:". Included inside the file's unnamed namespace, after OnlinePartnerUnit.
namespace dv = rmre5::droneview;

struct DroneViewState {
    dv::View view;
    dv::Chase chase;
    dv::Drone drone;
    dv::Box box;
    std::string boxFrom;          // what the box came from (the log)
    std::uint64_t epoch = 0;      // the arena it is on for
    std::uintptr_t camera = 0;    // the uCamera its views are built for
    double cameraCheckedAt = -100.0;  // asked again once a second (the game can change its camera)
    bool scene = false;           // the scene camera is set
    double since = -1.0, lastTick = -1.0;
    bool toldViews = false;       // the view hook's first second logged
    dv::Vec3 eye{}, target{};     // the camera this tick
    bool floorSeen = false;
    float floorY = 0.0f;          // the floor under the drone
    std::uintptr_t partner = 0;
    double partnerSeenAt = -100.0;  // the partner's player gone from this PC for a second: the drone (not for one tick)
    std::string partnerName;      // "ROBO" (the lobby's name)
    // What the strip's corner shows: the pad's buttons when the pad was used last.
    double padAt = -100.0, keysAt = -100.0;
    std::array<int, 4> moveKeys{0x11, 0x1F, 0x1E, 0x20};  // RE5's MOVE FORWARD, MOVE BACK, TURN LEFT, TURN RIGHT (W S A D)
    double moveKeysAt = -100.0;
    int wallsTold = 0, edgesTold = 0, missesTold = 0;
    // This PC's ping (the downed player's).
    double lastPing = -100.0;
    std::uint32_t sequence = 0;
    dv::Ping sent;
    double sentAt = -100.0, resendAt = 0.0;
    std::uintptr_t sentUnit = 0;
    dv::Vec3 sentMark{};
    // The partner's ping (this PC's player standing).
    std::uint64_t heardEpoch = 0;
    std::uint32_t heardSequence = 0;
    double heardAt = -100.0;
    std::uintptr_t heardUnit = 0;
    dv::Vec3 heardMark{};
};
DroneViewState g_drone;

bool DroneViewOn() { return g_drone.view.mode() != dv::Mode::Off; }

namespace {

constexpr ImU32 kDronePingRed = IM_COL32(226, 65, 44, 255);

// The level as the drone asks it: anything the segment meets (a floor, a wall, a roof) on `mesh`.
bool DroneSegmentBlocked(const dv::Vec3& from, const dv::Vec3& to, dv::Vec3& hit, engine::StageMesh mesh) {
    const auto r = engine::CastSegment(from.data(), to.data(), mesh);
    if (!r || r->flags == 0) return false;
    hit = {r->hit[0], r->hit[1], r->hit[2]};
    return true;
}

dv::Collide DroneCollide() {
    dv::Collide c;
    // Walls and roofs on either mesh (an arch, an awning or an upper floor nobody walks under may be on the seen one only);
    // the nearer hit counts.
    c.blocked = [](const dv::Vec3& a, const dv::Vec3& b, dv::Vec3& hit) {
        dv::Vec3 walked{}, seen{};
        const bool w = DroneSegmentBlocked(a, b, walked, engine::StageMesh::Walked);
        const bool s = DroneSegmentBlocked(a, b, seen, engine::StageMesh::Seen);
        if (!w && !s) return false;
        hit = !s || (w && dv::Length(dv::Sub(walked, a)) <= dv::Length(dv::Sub(seen, a))) ? walked : seen;
        return true;
    };
    c.floor = [](float x, float y, float z, float& floorY) {
        const dv::Vec3 from{x, y + 20.0f, z}, to{x, y - dv::kDroneFloorSearch, z};
        dv::Vec3 hit{};
        if (!DroneSegmentBlocked(from, to, hit, engine::StageMesh::Walked)) return false;
        floorY = hit[1];
        return true;
    };
    return c;
}

dv::Vec3 DroneUnitAt(std::uintptr_t unit) {
    float at[3] = {};
    UnitPosition(unit, at);
    return {at[0], at[1], at[2]};
}

// The living enemies on this PC, with their chests (a ping's aim) and the point over their heads (its mark).
struct DroneEnemy {
    std::uintptr_t unit = 0;
    dv::Vec3 chest{};
};
std::vector<DroneEnemy> DroneEnemies() {
    std::vector<DroneEnemy> out;
    for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
        if (e.hp <= 0 || !e.object) continue;
        const dv::Vec3 at = DroneUnitAt(e.object);
        if (!dv::Finite(at)) continue;
        out.push_back({e.object, {at[0], at[1] + 120.0f, at[2]}});
    }
    return out;
}

// Where the drone may fly: the map's bounds, else its spawns, chests and starts.
void DroneBoxFor(const dv::Vec3& around) {
    const rm::MapDef* map = CurrentMap();
    if (map != nullptr && map->area) {
        g_drone.box = dv::BoxOfArea(map->area->min, map->area->max);
        g_drone.boxFrom = "the map's bounds";
        if (!g_drone.box.Holds(around[0], around[2])) {  // a camera outside them: the box takes it in
            g_drone.box.minX = std::min(g_drone.box.minX, around[0]);
            g_drone.box.maxX = std::max(g_drone.box.maxX, around[0]);
            g_drone.box.minZ = std::min(g_drone.box.minZ, around[2]);
            g_drone.box.maxZ = std::max(g_drone.box.maxZ, around[2]);
        }
        return;
    }
    std::vector<std::array<double, 3>> points;
    if (map != nullptr) {
        points = map->points;
        points.insert(points.end(), map->chests.begin(), map->chests.end());
        if (map->start) points.push_back(*map->start);
        if (map->start2) points.push_back(*map->start2);
    }
    g_drone.box = dv::BoxOfPoints(points, around);
    g_drone.boxFrom = points.empty() ? "40 m around the camera (no map points)" : "the map's " + std::to_string(points.size()) + " points";
}

// This tick's input: the pad's (this PC's pad) and the keyboard's and mouse's together; nothing while a screen, a card asking
// for A or the pause has them (the mouse's movement is taken all the same, so none is kept for later), and a button still held
// as it closes is no press (Input::blocked).
dv::Input DroneInput(double now) {
    dv::Input in;
    long mx = 0, my = 0;
    TakeMouseMotion(&mx, &my);
    if (GamePaused() || matchui::IsOpen() || overlay::IsFocused() || mapeditor::Open() || g_orc.cardShowing || g_orc.stuckShowing ||
        ItemScreenOpen()) {
        in.blocked = true;
        return in;
    }
    using rm::keybinds::Bind;
    const rm::keybinds::Keys keys = KeysOf(g->settings);
    const auto key = [&](Bind b) { return RawKeyDown(keys.key[static_cast<std::size_t>(b)]); };
    if (now - g_drone.moveKeysAt > 2.0) {  // RE5's own movement keys, as its OPTIONS have them (W A S D by default)
        g_drone.moveKeysAt = now;
        std::array<std::vector<int>, 40> slots;
        if (engine::ReadGameKeys(slots)) {
            for (std::size_t i = 0; i < 4; ++i) {
                if (!slots[i].empty()) g_drone.moveKeys[i] = slots[i].front();
            }
        }
    }
    const auto& mk = g_drone.moveKeys;
    const float kx = (RawKeyDown(mk[2]) ? -1.0f : 0.0f) + (RawKeyDown(mk[3]) ? 1.0f : 0.0f);  // A left, D right
    const float ky = (RawKeyDown(mk[0]) ? 1.0f : 0.0f) + (RawKeyDown(mk[1]) ? -1.0f : 0.0f);  // W ahead, S back
    const float kc = (key(Bind::DroneUp) ? 1.0f : 0.0f) - (key(Bind::DroneDown) ? 1.0f : 0.0f);
    const bool kFast = key(Bind::DroneFast), kSwitch = key(Bind::DroneSwitch), kPing = key(Bind::DronePing) || RawKeyDown(0x100);
    if (kx != 0.0f || ky != 0.0f || kc != 0.0f || kFast || kSwitch || kPing || mx != 0 || my != 0) g_drone.keysAt = now;
    float px = 0.0f, py = 0.0f, rx = 0.0f, ry = 0.0f, pc = 0.0f;
    bool pFast = false, pSwitch = false, pPing = false;
    const int user = PrimaryPadUser();
    if (user >= 0 && XInputConnected(user)) {
        short lx = 0, ly = 0, sx = 0, sy = 0;
        if (RawXInputLeftStickOf(user, &lx, &ly)) {
            px = dv::StickAxis(lx);
            py = dv::StickAxis(ly);
        }
        if (RawXInputRightStickOf(user, &sx, &sy)) {
            rx = dv::StickAxis(sx, dv::kRightStickDead);
            ry = dv::StickAxis(sy, dv::kRightStickDead);
        }
        pc = dv::TriggerAxis(RawXInputRightTriggerOf(user)) - dv::TriggerAxis(RawXInputLeftTriggerOf(user));
        const unsigned short b = RawXInputButtonsOf(user);
        pFast = (b & 0x0100) != 0;    // LB
        pSwitch = (b & 0x8000) != 0;  // Y
        pPing = (b & 0x1000) != 0;    // A
        if (px != 0.0f || py != 0.0f || rx != 0.0f || ry != 0.0f || pc != 0.0f || (b & 0xF3FF) != 0) g_drone.padAt = now;
    }
    in.moveX = std::clamp(kx + px, -1.0f, 1.0f);
    in.moveY = std::clamp(ky + py, -1.0f, 1.0f);
    in.turnX = rx;
    in.turnY = ry;
    in.mouseX = static_cast<float>(mx);
    in.mouseY = static_cast<float>(my);
    in.climb = std::clamp(kc + pc, -1.0f, 1.0f);
    in.fast = kFast || pFast;
    in.switchDown = kSwitch || pSwitch;
    in.pingDown = kPing || pPing;
    return in;
}

// Off: the game's camera back, the state of the arena kept only for the pings heard.
void EndDroneView(const char* why, double now) {
    if (g_drone.scene) areacams::ClearSceneCamera();
    if (g_drone.since >= 0.0) RM_LOGI("drone view: off after %.1f s (%s)", now - g_drone.since, why);
    const auto heardEpoch = g_drone.heardEpoch;
    const auto heardSequence = g_drone.heardSequence;
    const auto heardAt = g_drone.heardAt;
    const auto heardUnit = g_drone.heardUnit;
    const auto heardMark = g_drone.heardMark;
    const auto padAt = g_drone.padAt, keysAt = g_drone.keysAt;
    const auto sequence = g_drone.sequence;  // the pings' count goes on (the partner keeps only newer ones in an arena)
    g_drone = {};
    g_drone.sequence = sequence;
    g_drone.heardEpoch = heardEpoch;
    g_drone.heardSequence = heardSequence;
    g_drone.heardAt = heardAt;
    g_drone.heardUnit = heardUnit;
    g_drone.heardMark = heardMark;
    g_drone.padAt = padAt;
    g_drone.keysAt = keysAt;
}

// A's ping: the enemy in the middle of the screen the camera sees, else the surface there; sent, and marked here too.
void DronePing(std::uint64_t epoch, bool host, double now) {
    if (!dv::PingReady(g_drone.lastPing, now)) return;
    const dv::Vec3 eye = g_drone.eye;
    dv::Vec3 dir = dv::Sub(g_drone.target, eye);
    const float length = dv::Length(dir);
    if (length < 1.0f) return;
    for (float& v : dir) v /= length;
    const std::vector<DroneEnemy> enemies = DroneEnemies();
    std::vector<dv::Vec3> chests;
    chests.reserve(enemies.size());
    for (const DroneEnemy& e : enemies) chests.push_back(e.chest);
    const int pick = dv::PickEnemy(eye, dir, chests, [&](int i) {
        dv::Vec3 hit{};
        return !DroneSegmentBlocked(eye, chests[static_cast<std::size_t>(i)], hit, engine::StageMesh::Seen);
    });
    dv::Ping ping;
    ping.epoch = epoch;
    ping.fromHost = host;
    std::string what;
    if (pick >= 0) {
        ping.kind = dv::PingKind::Enemy;
        ping.at = chests[static_cast<std::size_t>(pick)];
        g_drone.sentUnit = enemies[static_cast<std::size_t>(pick)].unit;
        what = "an enemy (" + engine::ClassName(g_drone.sentUnit) + ")";
    } else {
        dv::Vec3 hit{};
        if (!DroneSegmentBlocked(eye, dv::AddScaled(eye, dir, dv::kPingReach), hit, engine::StageMesh::Seen)) {
            if (g_drone.missesTold++ < 3) RM_LOGI("drone view: ping: nothing in the middle within %.0f m", dv::kPingReach / 100.0f);
            return;
        }
        ping.kind = dv::PingKind::Spot;
        ping.at = hit;
        g_drone.sentUnit = 0;
        what = "a spot";
    }
    ping.sequence = ++g_drone.sequence;
    g_drone.lastPing = now;
    g_drone.sent = ping;
    g_drone.sentAt = now;
    g_drone.resendAt = now + dv::kPingResendEvery;
    g_drone.sentMark = ping.at;
    const bool sent = netprobe::SendDronePing(ping);
    RM_LOGI("drone view: ping %u: %s at (%.0f %.0f %.0f), %.0f m from the camera (%s)%s", ping.sequence, what.c_str(), ping.at[0],
            ping.at[1], ping.at[2], dv::Length(dv::Sub(ping.at, eye)) / 100.0f, dv::ModeName(g_drone.view.mode()),
            sent ? "" : "; not sent (no session)");
}

// The partner's ping, as it comes: the enemy within 2 m of it followed, the cue and the notice.
void HearDronePing(std::uint64_t epoch, double now) {
    if (g_drone.heardEpoch != epoch) {
        g_drone.heardEpoch = epoch;
        g_drone.heardSequence = 0;
        g_drone.heardAt = -100.0;
        g_drone.heardUnit = 0;
    }
    const auto ping = netprobe::LatestDronePing(epoch);
    if (ping && ping->sequence != g_drone.heardSequence) {
        g_drone.heardSequence = ping->sequence;
        g_drone.heardAt = now;
        g_drone.heardMark = ping->at;
        g_drone.heardUnit = 0;
        std::string what = ping->kind == dv::PingKind::Enemy ? "an enemy" : "a spot";
        if (ping->kind == dv::PingKind::Enemy) {
            const std::vector<DroneEnemy> enemies = DroneEnemies();
            std::vector<dv::Vec3> chests;
            for (const DroneEnemy& e : enemies) chests.push_back(e.chest);
            const int closest = dv::Snap(ping->at, chests);
            if (closest >= 0) {
                g_drone.heardUnit = enemies[static_cast<std::size_t>(closest)].unit;
                g_drone.heardMark = chests[static_cast<std::size_t>(closest)];
                what += " (" + engine::ClassName(g_drone.heardUnit) + Fmt(", %.1f m from the ping)", dv::Length(dv::Sub(chests[static_cast<std::size_t>(closest)], ping->at)) / 100.0f);
            } else {
                what += " (none here within 2 m: the spot)";
            }
        }
        const std::string name = Upper(online_lobby::ShowableName(sendlogs::DecodeName(online_sessions::PartnerName()), "PARTNER"));
        PlayCueOnce(rm::soundmix::Cue::LastEnemy, now);
        OnlinePickupNotice(name + " PINGED", now);
        float here[3] = {};
        if (const auto local = engine::LocalPlayer()) UnitPosition(local, here);
        RM_LOGI("drone view: the partner's ping %u heard: %s, %.0f m from this player", ping->sequence, what.c_str(),
                std::hypot(g_drone.heardMark[0] - here[0], g_drone.heardMark[2] - here[2]) / 100.0f);
    }
}

// A followed enemy's mark: over it while it lives here, else where it was last.
void FollowDroneMark(std::uintptr_t& unit, dv::Vec3& mark) {
    if (!unit) return;
    for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
        if (e.object != unit) continue;
        if (e.hp > 0) {
            const dv::Vec3 at = DroneUnitAt(unit);
            if (dv::Finite(at)) mark = {at[0], at[1] + 120.0f, at[2]};
            return;
        }
        break;
    }
    unit = 0;  // dead or gone: the mark stays where it was
}

}  // namespace

void DriveDroneView(double now) {
    // The mouse's movement counts only while the view is on: none made in the menus or on foot swings it as it starts.
    if (!DroneViewOn()) TakeMouseMotion(nullptr, nullptr);
    const auto& wave = g->onlineWave;
    const bool arena = OnlineArenaOwnsMatch() && g->match.inMatch && g_onlineStageStartup && g_onlineStageStartup->epoch &&
                       (wave.displayPhase == 1 || wave.displayPhase == 2);
    if (!arena) {
        if (DroneViewOn()) EndDroneView(g->match.inMatch ? "the online arena ended" : "the match ended", now);
        return;
    }
    const std::uint64_t epoch = g_onlineStageStartup->epoch;
    HearDronePing(epoch, now);
    if (g_drone.heardUnit && dv::PingShown(g_drone.heardAt, now)) FollowDroneMark(g_drone.heardUnit, g_drone.heardMark);

    bool down = (wave.downSeats & (wave.isHost ? 1u : 2u)) != 0;
    if (down && wave.displayPhase == 2) {
        // The clear counts a player dying as it came (at zero health) down till the next arena; one the partner got up in
        // time stands, and has their own camera back.
        const auto local = engine::LocalPlayer();
        const auto hp = local ? engine::ReadHp(local) : std::nullopt;
        if (hp && hp->max > 0 && hp->hp > re5::off::kPlayerDownAtHp) down = false;
    }
    if (DroneViewOn() && g_drone.epoch != epoch) EndDroneView("the next arena", now);
    if (!down && !DroneViewOn()) return;
    const std::uintptr_t partner = OnlinePartnerUnit();
    if (partner) g_drone.partnerSeenAt = now;
    const bool partnerHere = partner != 0 || (DroneViewOn() && now - g_drone.partnerSeenAt < 1.0);
    const dv::Input in = DroneInput(now);
    const dv::Mode before = g_drone.view.mode();
    const bool changed = g_drone.view.Tick(down, partnerHere, in);
    if (!down) {
        EndDroneView("back on their feet", now);
        return;
    }
    const double dt = g_drone.lastTick >= 0.0 ? std::clamp(now - g_drone.lastTick, 0.0, 0.1) : 1.0 / 60.0;
    g_drone.lastTick = now;
    g_drone.partner = partner;
    if (before == dv::Mode::Off) {
        g_drone.epoch = epoch;
        g_drone.since = now;
        g_drone.partnerName = Upper(online_lobby::ShowableName(sendlogs::DecodeName(online_sessions::PartnerName()), "PARTNER"));
        if (g_drone.padAt < 0.0 && g_drone.keysAt < 0.0) g_drone.padAt = XInputConnected(PrimaryPadUser()) ? now : -50.0;
        engine::CameraView view;
        if (engine::ReadCameraView(view)) {
            g_drone.camera = view.camera;
            g_drone.eye = {view.eye[0], view.eye[1], view.eye[2]};
            g_drone.target = {view.target[0], view.target[1], view.target[2]};
        } else if (const auto local = engine::LocalPlayer()) {
            const dv::Vec3 at = DroneUnitAt(local);
            g_drone.eye = {at[0], at[1] + 400.0f, at[2]};
            g_drone.target = {at[0], at[1], at[2] + 300.0f};
        }
        DroneBoxFor(g_drone.eye);
        if (g_drone.view.mode() == dv::Mode::Drone) g_drone.drone.Start(g_drone.eye, g_drone.target);
        RM_LOGI("drone view: on (%s; the partner's player %08X), the drone's box x %.0f..%.0f z %.0f..%.0f from %s; %s",
                dv::ModeName(g_drone.view.mode()), static_cast<unsigned>(partner), g_drone.box.minX, g_drone.box.maxX, g_drone.box.minZ,
                g_drone.box.maxZ, g_drone.boxFrom.c_str(),
                !engine::Caps().sceneCamera ? "no view hook: the game's own camera stays" : g_drone.camera ? "the camera found" : "no camera yet");
    } else if (changed) {
        if (g_drone.view.mode() == dv::Mode::Drone) g_drone.drone.Start(g_drone.eye, g_drone.target);
        else g_drone.chase = {};  // behind them again, as they face now
        RM_LOGI("drone view: %s%s", dv::ModeName(g_drone.view.mode()), partner ? "" : " (the partner's player is not on this PC)");
    }

    // The camera this tick.
    if (g_drone.view.mode() == dv::Mode::Chase && partner) {
        const dv::Vec3 feet = DroneUnitAt(partner);
        float fx = 0.0f, fz = 1.0f;
        const float yaw = PlayerFacing(partner, fx, fz) ? std::atan2(fx, fz) : g_drone.chase.yaw;
        g_drone.chase.Step(yaw, in, dt, now);
        dv::Vec3 eye{}, target{};
        g_drone.chase.Place(feet, eye, target);
        const dv::Vec3 pivot = dv::Chase::Pivot(feet);
        dv::Vec3 hit{};
        if (DroneSegmentBlocked(pivot, eye, hit, engine::StageMesh::Seen)) eye = dv::PullIn(pivot, eye, hit);
        if (dv::Finite(eye) && dv::Finite(target)) {
            g_drone.eye = eye;
            g_drone.target = target;
        }
    } else if (g_drone.view.mode() == dv::Mode::Drone) {
        g_drone.drone.Turn(in, dt);
        const dv::Vec3 want = g_drone.drone.Wanted(in, dt);
        const dv::FlyResult r = dv::Fly(g_drone.drone.at, want, g_drone.box, DroneCollide());
        if (r.wall && dv::Across(g_drone.drone.at, want) > 1.0f && g_drone.wallsTold < 3) {
            ++g_drone.wallsTold;
            RM_LOGI("drone view: a wall stopped the drone at (%.0f %.0f %.0f)", r.at[0], r.at[1], r.at[2]);
        }
        if (r.edge && g_drone.edgesTold < 3) {
            ++g_drone.edgesTold;
            RM_LOGI("drone view: the arena's edge held the drone at (%.0f %.0f %.0f)", r.at[0], r.at[1], r.at[2]);
        }
        if (dv::Finite(r.at)) g_drone.drone.at = r.at;
        g_drone.floorSeen = r.floorSeen;
        g_drone.floorY = r.floorY;
        g_drone.eye = g_drone.drone.at;
        g_drone.target = g_drone.drone.Target();
    }
    if (engine::Caps().sceneCamera) {
        if (!g_drone.camera || now - g_drone.cameraCheckedAt >= 1.0) {
            // Asked again each second: the game can build its view from another camera later (a death camera's), and the scene
            // camera must follow it or the view goes back to the game's while the strip and the pings stay on the drone's.
            g_drone.cameraCheckedAt = now;
            engine::CameraView view;
            if (engine::ReadCameraView(view) && view.camera != g_drone.camera) {
                if (g_drone.camera) RM_LOGI("drone view: the game's camera changed (%08X to %08X): the view follows it",
                                            static_cast<unsigned>(g_drone.camera), static_cast<unsigned>(view.camera));
                g_drone.camera = view.camera;
            }
        }
        if (g_drone.camera) {
            areacams::SetSceneCamera(g_drone.camera, g_drone.eye.data(), g_drone.target.data());
            g_drone.scene = true;
            if (!g_drone.toldViews && now - g_drone.since >= 1.0) {
                g_drone.toldViews = true;
                RM_LOGI("drone view: the camera's view built %d times in its first second", areacams::SceneCameraViews());
            }
        }
    }

    // Pings: A, E or the left button.
    if (g_drone.view.PingPressed(in)) DronePing(epoch, wave.isHost, now);
    if (g_drone.sent.sequence && now - g_drone.sentAt < dv::kPingResendFor && now >= g_drone.resendAt) {
        g_drone.resendAt = now + dv::kPingResendEvery;
        (void)netprobe::SendDronePing(g_drone.sent);  // again, for a second (the partner keeps the newest once)
    }
    if (g_drone.sentUnit && dv::PingShown(g_drone.sentAt, now)) FollowDroneMark(g_drone.sentUnit, g_drone.sentMark);
}
