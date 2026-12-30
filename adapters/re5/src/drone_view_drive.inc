// Drone view (desk drone-view; the user's answers on the workshop "Drone view when you're down", 2026-12-23: both cameras with
// Y, the chase camera behind the partner, the drone anywhere over the arena up to 20 m, pings, the spectator strip). The
// rules are in drone_view.h; here the game's side.
//
// DriveDroneView runs each game tick with the run mutex (TickLocked, after DriveOnlineStage). While this PC's player is down
// for good in an online arena (the host's fallen seats, the clear's recovery too: until the next arena) it takes the camera
// over through the scene camera (areacams::SetSceneCamera, the view hook Uroboros's scene uses): behind the partner's player
// on this PC, or the drone, Y (F) switching. The drone asks the level with the game's own segment query (engine::CastSegment:
// the seen mesh for walls and roofs, either mesh for the floor): it stops at walls, flies only over a floor, half a metre to
// 20 m above it, inside the online arena's map's bounds and where the players are. A ping
// (A, E, the left button; once every 2 s) marks the enemy in the middle of the screen, else the surface there, on both
// screens; it goes to the partner's PC as "RMD1" (net_probe), where the mark follows the enemy within 2 m of it, with a cue
// and the notice "<NAME> PINGED". DrawDroneView draws the strip (WATCHING <NAME>, the enemies left and their health at the
// bottom left, the buttons at the bottom right, the drone's frame) and the marks (drone_view_draw.inc). Every step logs a line
// beginning "drone view:". Included inside the file's unnamed namespace, after OnlinePartnerUnit.
// Its flight modes (LEVEL, ANGLE, ACRO), the drone's body on the partner's PC, its sounds and stats: drone_flight_drive.inc
// (desk drone-flight-modes-and-a-drone-you-can-s, 2026-12-25).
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
    float gameRoll = 0.0f;        // the most the game's camera's own up would have turned the picture, in degrees (the log's)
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
    bool walled = false, held = false;  // a wall or the edge stopped it last tick (a stop is told once as it begins)
    int walkedTold = 0;                 // through a wall only the walked mesh has (the log's)
    double mouseSince = -1.0;           // the mouse's first second of turning: its counts, told (the log's)
    long mouseX = 0, mouseY = 0;
    int mouseTold = 0;
    // This PC's ping (the downed player's).
    double lastPing = -100.0;
    std::uint32_t sequence = 0;
    dv::Ping sent;
    double sentAt = -100.0, resendAt = 0.0;
    std::uintptr_t sentUnit = 0;
    dv::Vec3 sentMark{};
    dv::TeamMarks heard;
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
    // Walls and roofs as they are seen: the seen mesh (what shots hit). Until 2026-12-24 the walked one's too, and it has walls
    // only characters meet (unseen ones round stalls, ledges and the arena's ways out): the drone stopped in what looked like
    // open air (Discord "Spectator Mode is on Drugs", 1585704936266661909).
    c.blocked = [](const dv::Vec3& a, const dv::Vec3& b, dv::Vec3& hit) {
        return DroneSegmentBlocked(a, b, hit, engine::StageMesh::Seen);
    };
    // The floor: the higher of the two meshes' under it (the walked one may have no top on what nobody stands on, a car or a
    // stall, and the seen one's is what the drone looks at). The seen one is looked for from the drone's own height: an
    // awning just over it is no floor (droneview::FloorOf).
    c.floor = [](float x, float y, float z, float& floorY) {
        const dv::Vec3 to{x, y - dv::kDroneFloorSearch, z};
        dv::Vec3 walked{}, seen{};
        const bool w = DroneSegmentBlocked({x, y + 20.0f, z}, to, walked, engine::StageMesh::Walked);
        const bool s = DroneSegmentBlocked({x, y, z}, to, seen, engine::StageMesh::Seen);
        const auto floor = dv::FloorOf(w ? std::optional<float>(walked[1]) : std::nullopt, s ? std::optional<float>(seen[1]) : std::nullopt, y);
        if (!floor) return false;
        floorY = *floor;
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

// Where the drone may fly: the online arena's map's bounds, else its spawns, chests and starts; and where both players stand.
// The arena's map is the one its startup bound (its online key): CurrentMap() online is the last solo run's override, and on
// 2026-12-24 it gave Public Assembly's arena the Civilian Checkpoint's points, which held the drone in the middle of the
// square (Discord "Spectator Mode is on Drugs", 1585704936266661909).
void DroneBoxFor(const dv::Vec3& around, std::uintptr_t partner) {
    const int key = g_onlineStageStartup ? g_onlineStageStartup->stage : -1;
    const rm::MapDef* map = key >= 0 ? g->content->FindMapByStage(key) : nullptr;
    std::vector<dv::Vec3> players;
    for (const std::uintptr_t unit : {engine::LocalPlayer(), partner}) {
        if (!unit) continue;
        const dv::Vec3 at = DroneUnitAt(unit);
        if (at[0] != 0.0f || at[1] != 0.0f || at[2] != 0.0f) players.push_back(at);  // all zero: not read
    }
    const std::string name = map != nullptr ? map->id : "map " + std::to_string(key) + " (not in maps.json)";
    if (map != nullptr && map->area) {
        g_drone.box = dv::TakingIn(dv::TakingIn(dv::BoxOfArea(map->area->min, map->area->max), {around}, 0.0f), players, dv::kAreaMargin);
        g_drone.boxFrom = name + "'s bounds";
    } else {
        std::vector<std::array<double, 3>> points;
        if (map != nullptr) {
            points = map->points;
            points.insert(points.end(), map->chests.begin(), map->chests.end());
            if (map->start) points.push_back(*map->start);
            if (map->start2) points.push_back(*map->start2);
        }
        g_drone.box = dv::TakingIn(dv::BoxOfPoints(points, around), players, dv::kPointsMargin);
        g_drone.boxFrom = points.empty() ? "40 m around the camera (" + name + " has no points)"
                                         : name + "'s " + std::to_string(points.size()) + " points";
    }
    g_drone.boxFrom += " and " + std::to_string(players.size()) + " player" + (players.size() == 1 ? "" : "s");
}

#include "drone_flight_drive.inc"  // the flight modes, the drone's body and sounds (desk drone-flight-modes-and-a-drone-you-can-s)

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
        g_drone.mouseSince = -1.0;  // the mouse's second (the log's) begins again after
        g_drone.mouseX = g_drone.mouseY = 0;
        g_fly.in = {};
        g_fly.in.blocked = true;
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
    const bool kMode = key(Bind::DroneMode), kFlip = key(Bind::DroneFlip), kHorn = key(Bind::DroneHorn);
    if (kx != 0.0f || ky != 0.0f || kc != 0.0f || kFast || kSwitch || kPing || kMode || kFlip || kHorn || mx != 0 || my != 0) g_drone.keysAt = now;
    float px = 0.0f, py = 0.0f, rx = 0.0f, ry = 0.0f, pc = 0.0f, rt = 0.0f, lt = 0.0f;
    bool pFast = false, pSwitch = false, pPing = false, pFlip = false, pHorn = false, pNext = false, pPrev = false;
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
        rt = dv::TriggerAxis(RawXInputRightTriggerOf(user));
        lt = dv::TriggerAxis(RawXInputLeftTriggerOf(user));
        pc = rt - lt;
        const unsigned short b = RawXInputButtonsOf(user);
        pFast = (b & 0x0100) != 0;    // LB
        pSwitch = (b & 0x8000) != 0;  // Y
        pPing = (b & 0x1000) != 0;    // A
        pFlip = (b & 0x2000) != 0;    // B: ACRO's flip
        pHorn = (b & 0x4000) != 0;    // X: the horn
        pNext = (b & 0x0001) != 0;    // the D-pad up: the next flight mode
        pPrev = (b & 0x0002) != 0;    // ... down: the one before
        if (px != 0.0f || py != 0.0f || rx != 0.0f || ry != 0.0f || pc != 0.0f || (b & 0xF3FF) != 0) g_drone.padAt = now;
    }
    if (mx != 0 || my != 0) {
        // The mouse's counts in its first second of turning (twice a view): what a second of it turns the camera.
        if (g_drone.mouseSince < 0.0 && g_drone.mouseTold < 2) g_drone.mouseSince = now;
        if (g_drone.mouseSince >= 0.0) {
            g_drone.mouseX += mx;
            g_drone.mouseY += my;
        }
    }
    if (g_drone.mouseSince >= 0.0 && now - g_drone.mouseSince >= 1.0) {
        ++g_drone.mouseTold;
        RM_LOGI("drone view: the mouse moved %ld across and %ld down in a second: the view turned %.0f and %.0f degrees", g_drone.mouseX,
                g_drone.mouseY, static_cast<double>(g_drone.mouseX) * dv::kMouseTurn * 180.0 / dv::kPi,
                static_cast<double>(g_drone.mouseY) * dv::kMouseTurn * 180.0 / dv::kPi);
        g_drone.mouseSince = -1.0;
        g_drone.mouseX = g_drone.mouseY = 0;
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
    // The flight modes' (drone_flight_drive.inc): the pad's axes apart, the keys as they are.
    df::FlyInput& fly = g_fly.in;
    fly = {};
    fly.pad = {px, py, rx, ry, rt, lt};
    fly.throttleKey = key(Bind::DroneUp);
    fly.downKey = key(Bind::DroneDown);
    fly.tipKeys = ky;
    fly.turnKeys = kx;
    fly.mouseRight = static_cast<float>(mx);
    fly.mouseDown = static_cast<float>(my);
    fly.flipDown = kFlip || pFlip;
    fly.hornDown = kHorn || pHorn;
    fly.nextDown = kMode || pNext;
    fly.prevDown = pPrev;
    return in;
}

// Off: the game's camera back, the state of the arena kept only for the pings heard.
void EndDroneView(const char* why, double now) {
    // The picture is built level (areacams::SetSceneCamera's up); the up the game's camera kept would have turned it this far
    // (Discord "Spectator Camera Has Withdrawals now", 2026-12-25).
    const float roll = g_drone.scene ? std::max(g_drone.gameRoll, areacams::SceneCameraGameRoll()) : 0.0f;
    if (g_drone.scene) areacams::ClearSceneCamera();  // the game's own lens back too
    DroneFlightOff(true);
    if (g_drone.since >= 0.0) {
        RM_LOGI("drone view: off after %.1f s (%s)%s", now - g_drone.since, why,
                g_drone.scene ? Fmt("; the picture kept level (the game's camera's up would have tilted it up to %.0f degrees)", roll).c_str() : "");
    }
    const auto heard = g_drone.heard;
    const auto padAt = g_drone.padAt, keysAt = g_drone.keysAt;
    const auto sequence = g_drone.sequence;  // the pings' count goes on (the partner keeps only newer ones in an arena)
    g_drone = {};
    g_drone.sequence = sequence;
    g_drone.heard = heard;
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
    g_drone.heard.Begin(epoch);
    const auto group = netprobe::CurrentGroup();
    const bool host = g->onlineWave.isHost;
    const int own = group.Pair() ? (host ? 0 : 1) : group.localRunSeat;
    for (int seat = 0; seat < group.players; ++seat) {
        if (seat == own) continue;
        auto ping = netprobe::LatestDronePing(epoch, seat);
        if (!ping || !g_drone.heard.Hear(seat, *ping, now)) continue;
        auto& mark = g_drone.heard.marks[seat];
        if (host && !group.Pair()) {
            ping->fromHost = true;
            ping->relayedSeat = static_cast<std::uint8_t>(seat);
            netprobe::SendDronePing(*ping);
        }
        std::string what = ping->kind == dv::PingKind::Enemy ? "an enemy" : "a spot";
        if (ping->kind == dv::PingKind::Enemy) {
            const std::vector<DroneEnemy> enemies = DroneEnemies();
            std::vector<dv::Vec3> chests;
            for (const DroneEnemy& e : enemies) chests.push_back(e.chest);
            const int closest = dv::Snap(ping->at, chests);
            if (closest >= 0) {
                mark.unit = enemies[static_cast<std::size_t>(closest)].unit;
                mark.at = chests[static_cast<std::size_t>(closest)];
                what += " (" + engine::ClassName(mark.unit) + Fmt(", %.1f m from the ping)", dv::Length(dv::Sub(chests[static_cast<std::size_t>(closest)], ping->at)) / 100.0f);
            } else {
                what += " (none here within 2 m: the spot)";
            }
        }
        const std::string name = group.Pair() ? Upper(online_lobby::ShowableName(sendlogs::DecodeName(online_sessions::PartnerName()), "PARTNER"))
                                              : "P" + std::to_string(seat + 1);
        PlayCueOnce(rm::soundmix::Cue::LastEnemy, now);
        OnlinePickupNotice(name + " PINGED", now);
        float here[3] = {};
        if (const auto local = engine::LocalPlayer()) UnitPosition(local, here);
        RM_LOGI("drone view: the partner's ping %u heard: %s, %.0f m from this player", ping->sequence, what.c_str(),
                std::hypot(mark.at[0] - here[0], mark.at[2] - here[2]) / 100.0f);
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
        DroneFlightArenaOver(g->match.inMatch ? "the online arena ended" : "the match ended");
        return;
    }
    const std::uint64_t epoch = g_onlineStageStartup->epoch;
    HearDronePing(epoch, now);
    // The flight's arena: the partner's drone here, this PC's drone's poses to them, the stats at the clear.
    if (g_fly.epoch != epoch) NewDroneArena(epoch);
    DriveDroneBody(epoch, wave.isHost, now);
    SendDronePoses(epoch, wave.isHost, now);
    if (wave.isHost && netprobe::GroupSize() > 2) netprobe::FlushDroneRelays(epoch);
    DriveDroneStats(now);
    for (auto& mark : g_drone.heard.marks)
        if (mark.unit && dv::PingShown(mark.since, now)) FollowDroneMark(mark.unit, mark.at);

    bool down = (wave.downSeats & netprobe::LocalSeatBit(wave.isHost)) != 0;
    if (down && wave.displayPhase == 2) {
        // The clear counts a player dying as it came (at zero health) down till the next arena; one the partner got up in
        // time stands, and has their own camera back.
        const auto local = engine::LocalPlayer();
        const auto hp = local ? engine::ReadHp(local) : std::nullopt;
        if (hp && hp->max > 0 && hp->hp > re5::off::kPlayerDownAtHp) down = false;
    }
    if (DroneViewOn() && g_drone.epoch != epoch) EndDroneView("the next arena", now);
    if (!down && !DroneViewOn()) {
        if (g_drone.sent.epoch == epoch && g_drone.sent.sequence && now - g_drone.sentAt < dv::kPingResendFor && now >= g_drone.resendAt) {
            g_drone.resendAt = now + dv::kPingResendEvery;
            (void)netprobe::SendDronePing(g_drone.sent);
        }
        if (g_drone.sent.epoch == epoch && g_drone.sentUnit && dv::PingShown(g_drone.sentAt,now))
            FollowDroneMark(g_drone.sentUnit,g_drone.sentMark);
        return;
    }
    const auto group = netprobe::CurrentGroup();
    std::uintptr_t partner = group.Pair() ? OnlinePartnerUnit() : 0;
    if (!group.Pair()) {
        for (const auto& actor : engine::ReadPlayers().players) {
            if (!actor.object || actor.control != 2 || IsBackupPartner(actor.object)) continue;
            const int seat = group.RunSeat(actor.number);
            if (seat < 0 || (wave.downSeats & (1u << seat))) continue;
            partner = actor.object;
            g_drone.partnerName = "P" + std::to_string(seat + 1);
            break;
        }
    }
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
        if (group.Pair()) g_drone.partnerName = Upper(online_lobby::ShowableName(sendlogs::DecodeName(online_sessions::PartnerName()), "PARTNER"));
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
        DroneBoxFor(g_drone.eye, partner);
        if (g_drone.view.mode() == dv::Mode::Drone) {
            g_drone.drone.Start(g_drone.eye, g_drone.target);
            DroneFlightStart(g_drone.eye, g_drone.target, now);
        }
        RM_LOGI("drone view: on (%s; the partner's player %08X), the drone's box x %.0f..%.0f z %.0f..%.0f from %s; %s",
                dv::ModeName(g_drone.view.mode()), static_cast<unsigned>(partner), g_drone.box.minX, g_drone.box.maxX, g_drone.box.minZ,
                g_drone.box.maxZ, g_drone.boxFrom.c_str(),
                !engine::Caps().sceneCamera ? "no view hook: the game's own camera stays" : g_drone.camera ? "the camera found" : "no camera yet");
    } else if (changed) {
        if (g_drone.view.mode() == dv::Mode::Drone) {
            // The box again, taking in where the camera and both players are now (the partner may have gone past the one made
            // as the view began: the drone would start outside it and jump to its edge).
            DroneBoxFor(g_drone.eye, partner);
            g_drone.drone.Start(g_drone.eye, g_drone.target);
            DroneFlightStart(g_drone.eye, g_drone.target, now);
            g_drone.walled = g_drone.held = false;
        } else {
            g_drone.chase = {};  // behind them again, as they face now
            DroneFlightOff(false);
        }
        RM_LOGI("drone view: %s%s", dv::ModeName(g_drone.view.mode()), partner ? "" : " (the partner's player is not on this PC)");
    }

    // The drone's own buttons (the mode round, the horn) before it moves: the mode may change this tick.
    const bool droneFlip = g_drone.view.mode() == dv::Mode::Drone && DroneFlightButtons(now);
    const bool fpv = g_drone.view.mode() == dv::Mode::Drone && df::IsFpv(g_fly.flight);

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
    } else if (fpv) {
        // ANGLE and ACRO (drone_flight_drive.inc); held still while a screen or the pause has the buttons.
        if (!in.blocked) DriveFpv(droneFlip, dt, now, wave.isHost);
    } else if (g_drone.view.mode() == dv::Mode::Drone) {
        g_drone.drone.Turn(in, dt);
        const dv::Vec3 want = g_drone.drone.Wanted(in, dt);
        const dv::Vec3 from = g_drone.drone.at;
        const dv::FlyResult r = dv::Fly(from, want, g_drone.box, DroneCollide());
        const bool walled = r.wall && dv::Across(from, want) > 1.0f;
        if (walled && !g_drone.walled && g_drone.wallsTold < 6) {
            ++g_drone.wallsTold;
            RM_LOGI("drone view: a wall stopped the drone at (%.0f %.0f %.0f), %.1f m over the floor; it met it at (%.0f %.0f %.0f)",
                    r.at[0], r.at[1], r.at[2], r.floorSeen ? (r.at[1] - r.floorY) / 100.0f : -1.0f, r.hit[0], r.hit[1], r.hit[2]);
        }
        g_drone.walled = walled;
        if (r.edge && !g_drone.held && g_drone.edgesTold < 6) {
            ++g_drone.edgesTold;
            RM_LOGI("drone view: the arena's edge held the drone at (%.0f %.0f %.0f): %s", r.at[0], r.at[1], r.at[2],
                    r.bounds ? Fmt("its box (x %.0f..%.0f z %.0f..%.0f)", g_drone.box.minX, g_drone.box.maxX, g_drone.box.minZ,
                                   g_drone.box.maxZ).c_str()
                             : "no floor within 20 m under where it went");
        }
        g_drone.held = r.edge;
        if (g_drone.walkedTold < 3 && dv::Across(from, r.at) > 0.5f) {
            // Through a wall only characters meet (the walked mesh's, no longer the drone's): where, for the log.
            const dv::Vec3 level{r.at[0], from[1], r.at[2]};
            dv::Vec3 hit{};
            if (DroneSegmentBlocked(from, level, hit, engine::StageMesh::Walked)) {
                ++g_drone.walkedTold;
                RM_LOGI("drone view: through a wall only the walked mesh has, at (%.0f %.0f %.0f) (the drone %.1f m over the floor)", hit[0],
                        hit[1], hit[2], r.floorSeen ? (r.at[1] - r.floorY) / 100.0f : -1.0f);
            }
        }
        if (dv::Finite(r.at)) g_drone.drone.at = r.at;
        g_drone.floorSeen = r.floorSeen;
        g_drone.floorY = r.floorY;
        g_drone.eye = g_drone.drone.at;
        g_drone.target = g_drone.drone.Target();
        DroneLevelMoved(from, dt);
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
            // Kept before the call: a camera changed starts the scene camera's count again.
            g_drone.gameRoll = std::max(g_drone.gameRoll, areacams::SceneCameraGameRoll());
            if (g_drone.view.mode() == dv::Mode::Drone && df::IsFpv(g_fly.flight)) {
                // The FPV camera: its roll, and a wide lens once the flight set one.
                areacams::SetSceneCameraTurned(g_drone.camera, g_drone.eye.data(), g_drone.target.data(), g_fly.up.data(), g_fly.fov);
            } else {
                areacams::SetSceneCamera(g_drone.camera, g_drone.eye.data(), g_drone.target.data());
            }
            g_drone.scene = true;
            if (!g_drone.toldViews && now - g_drone.since >= 1.0) {
                g_drone.toldViews = true;
                RM_LOGI("drone view: the camera's view built %d times in its first second, level (the game's camera's up would have "
                        "tilted it %.0f degrees)", areacams::SceneCameraViews(), areacams::SceneCameraGameRoll());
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
    // Its whine in the pilot's ears (none while a screen or the pause is up: it fades out by itself).
    if (g_drone.view.mode() == dv::Mode::Drone && !in.blocked) {
        const bool crashed = df::IsFpv(g_fly.flight) && g_fly.fpv.phase == df::Phase::Crashed;
        droneaudio::Motor(0, crashed ? 0.0f : kDroneOwnWhine, DroneWhineThrottle());
    }
}
