// Drone flight modes and a drone you can see (desk drone-flight-modes-and-a-drone-you-can-s; drone_flight.h has the rules and
// the user's answers, drone_sound.h the sounds): the game's side. Included in drone_view_drive.inc's unnamed namespace, after
// DroneBoxFor.
//   The pilot's PC (this PC's player down, the drone camera on): LEVEL (the drone view as it was), ANGLE and ACRO
//   (dronefly::Step), the mode round (D-pad up and down, DRONE MODE), the FPV camera (its roll, a wide lens through
//   areacams::SetSceneCameraTurned), crashes, the flip, the horn, the bump into an enemy, the blast (ANGLE and ACRO, once
//   every 30 s: desk drone-explodes-on-impact-every-30-s), its whine, the stats, and its
//   pose to the partner's PC about 15 times a second ("RMD3", netprobe::SendDronePose).
//   The partner's PC: the drone's body (rmDrone.arc's model as a prop on the downed player's body), smoothed between the
//   poses; its whine by how near it is, its horn, its crashes, its blasts' explosions (their hits are the pilot's PC's, the
//   guest's through the host as its specials' are); on the host, the enemy it flew into flinches.
//   Both: the stats' line at the clear.
// Every step logs a line beginning "drone flight:".
namespace df = rmre5::dronefly;

constexpr const char* kDroneArchive = df::kArchive;  // Image\Archive\rmDrone.arc (UpdateModRedirects, UpdatePreloads)
constexpr const char* kDroneModel = df::kModel;      // its model inside
constexpr float kDroneOwnWhine = 0.45f;  // the pilot's own whine (the partner's goes by how near: dronefly::HeardAt)
constexpr float kDroneOwnHorn = 0.4f;
constexpr float kDroneHornLeast = 0.35f;  // the partner hears the horn wherever the drone is ("buzzes on your partner's PC")
constexpr double kDroneStatsShown = 8.0;
constexpr double kDroneHornShown = 1.2;
constexpr double kDroneArchiveWait = 3.0;            // its model missing this long once wanted: its archive loaded here
constexpr std::uint64_t kDroneLoadRoom = 8ull << 20;  // the resource heap's room that load wants (the archive is small)

struct RemoteDrone {
    std::uintptr_t body = 0, bodyParent = 0;
    double partnerSeenAt = -100.0;
    df::Shown shown;
    double bodyTickAt = -1.0;
    bool heardAny = false;
    std::uint32_t heardSequence = 0;
    std::uint8_t heardHorns = 0, heardBumps = 0, heardCrashes = 0, heardBlasts = 0;
    double heardAt = -1.0;
    bool heardFlying = false;
    df::Flight heardFlight = df::Flight::Level;
    df::Stats partnerStats;
};
struct DroneFlyState {
    // ---- the pilot's (this PC's drone), while the drone view is on ----
    df::Flight flight = df::Flight::Level;
    bool flightSet = false;  // taken from DRONE FLIGHT as the view began; the D-pad's after that
    df::Fpv fpv;
    df::KeyThrottle keyThrottle;
    df::MouseStick mouse;
    df::Buttons buttons;
    df::FlyInput in;          // this tick's (DroneInput)
    df::Sticks sticks;        // ... as flown (the screen's throttle bar)
    dv::Vec3 up{0.0f, 1.0f, 0.0f};
    float fov = 0.0f;         // the FPV lens's vertical field of view (0: the game's)
    float gameFov = 0.0f, gameAspect = 0.0f;  // the camera's own as the view began (the log's)
    double lastHorn = -100.0, lastBump = -100.0, hornAt = -100.0;
    std::uint8_t horns = 0, bumps = 0;
    dv::Vec3 bumpAt{};
    dv::Vec3 levelLast{}, levelVel{};  // LEVEL's motion (the body's lean on the partner's PC)
    bool levelSeen = false;
    int crashesTold = 0, slidesTold = 0, flipsTold = 0, hornsTold = 0, earlyHornTold = 0;
    bool slid = false;
    bool blastCrash = false;      // the crash now is a blast's: the screen says BOOM
    bool blastOff = false;        // a guest whose specials have no way to the host: no blast (its hits would go nowhere)
    bool blastOffTold = false;
    // ---- the arena's (kept while the view goes off and on: its stats at the clear) ----
    double lastBlast = -100.0;    // the blast's charge: ready after the group's cooldown after the last (charged at the arena's start)
    dv::Vec3 blastAt{};           // the last blast's place (the pose's)
    int posesSent = 0, posesHeld = 0;  // this arena's poses (the log's: how much the drone adds to RE5's queue)
    std::uint64_t epoch = 0;
    df::Stats stats;
    std::uint32_t sequence = 0;  // the poses'
    double sentAt = -100.0;
    int offLeft = 0;             // "put away" poses still to send after the drone camera went off
    df::Pose last{};             // the last pose sent
    int sendsTold = 0, unsentTold = 0;
    double unsentAt = -100.0;
    std::array<RemoteDrone, 4> remote{};
    std::uintptr_t model = 0, archive = 0;
    double modelWantedAt = -1.0;
    bool archiveTried = false, modelTold = false;
    int posesHeard = 0;
    double longestGap = 0.0;
    double partnerHornAt = -100.0;
    // ---- the line at the clear ----
    bool statsTold = false;
    double statsAt = -100.0;
    std::vector<std::string> statsLines;
};
DroneFlyState g_fly;

df::PadLayout DronePadLayout() { return df::LayoutFromIndex(g->settings.dronePad); }

// ---- the partner's drone on this PC ---------------------------------------------------------------------------------------

// The body taken away while its parent is (else it went with the stage).
void DropDroneBody(RemoteDrone& drone, const char* why) {
    if (!drone.body) return;
    bool taken = false;
    if (drone.bodyParent && engine::PropAttachedTo(drone.body, drone.bodyParent)) {
        engine::SetUnitDrawn(drone.body, false);
        taken = engine::DeleteUnit(drone.body);
    }
    RM_LOGI("drone flight: the partner's drone put away (%s)%s", why, taken ? "" : "; it went with its parent");
    drone.body = drone.bodyParent = 0;
    drone.shown = {};
}

// The arena over (or a new one): the body away, the references let go; the arena's poses told once.
void DroneFlightArenaOver(const char* why) {
    if (g_fly.posesSent + g_fly.posesHeld > 0) {
        RM_LOGI("drone flight: this arena's poses: %d sent, %d held back (RE5's queue to the partner over 1 KB, or no session) (%s)",
                g_fly.posesSent, g_fly.posesHeld, why);
    }
    if (g_fly.posesHeard > 0) {
        RM_LOGI("drone flight: the partner's poses heard this arena: %d, the longest wait between two while it flew %.2f s (%s)",
                g_fly.posesHeard, g_fly.longestGap, why);
    }
    g_fly.posesSent = g_fly.posesHeld = g_fly.posesHeard = 0;
    g_fly.longestGap = 0.0;
    for (auto& drone : g_fly.remote) DropDroneBody(drone, why);
    if (g_fly.model) engine::ReleaseResource(g_fly.model);
    if (g_fly.archive) engine::ReleaseResource(g_fly.archive);
    g_fly.model = g_fly.archive = 0;
}

// A new arena: its own stats, poses and partner's drone.
void NewDroneArena(std::uint64_t epoch) {
    DroneFlightArenaOver("a new arena");
    const std::uint32_t sequence = g_fly.sequence;
    const df::Flight flight = g_fly.flight;
    const bool flightSet = g_fly.flightSet;
    g_fly = {};
    g_fly.sequence = sequence;  // the partner keeps only newer ones in an arena; a new arena's start again anyway
    g_fly.flight = flight;
    g_fly.flightSet = flightSet;
    g_fly.epoch = epoch;
}

// The drone's model in memory (rmDrone.arc goes with the online arenas' loads); not there a few seconds after it was first
// wanted: its archive loaded here, once an arena, with room on the game's resource heap.
std::uintptr_t DroneModel(double now) {
    if (g_fly.model) return g_fly.model;
    g_fly.model = engine::LoadedModel(kDroneModel);
    if (g_fly.model) return g_fly.model;
    if (g_fly.modelWantedAt < 0.0) g_fly.modelWantedAt = now;
    if (!g_fly.archiveTried && now - g_fly.modelWantedAt >= kDroneArchiveWait) {
        g_fly.archiveTried = true;
        if (!resources::ArchiveFileThere(kDroneArchive)) {
            RM_LOGW("drone flight: %s.arc is not in the mod's folder (configs\\models\\rmDrone.arc): the partner's drone is not drawn", kDroneArchive);
        } else if (const std::uint64_t room = resourceheap::LargestFree(); room < kDroneLoadRoom) {
            RM_LOGW("drone flight: the drone's archive not loaded here: the resource heap has %.1f MB in one piece", static_cast<double>(room) / 1048576.0);
        } else {
            bool loaded = false;
            g_fly.archive = engine::ArchiveResource((std::string("Image\\Archive\\") + kDroneArchive).c_str(), loaded);
            g_fly.model = engine::LoadedModel(kDroneModel);
            RM_LOGI("drone flight: its model was not in memory %.0f s on: the archive %s (%08X), the model %08X", kDroneArchiveWait,
                    g_fly.archive ? (loaded ? "loaded here" : "found in memory") : "could not be loaded", static_cast<unsigned>(g_fly.archive),
                    static_cast<unsigned>(g_fly.model));
        }
    }
    if (!g_fly.model && g_fly.archiveTried && !g_fly.modelTold) {
        g_fly.modelTold = true;
        std::string under;
        for (const std::string& r : engine::ResourcesUnder("pawn\\wp\\rm\\drone\\", 6)) under += (under.empty() ? "" : ", ") + r;
        RM_LOGW("drone flight: the drone's model %s is not in memory (under its folder: %s): the partner's drone is not drawn this arena", kDroneModel,
                under.empty() ? "nothing" : under.c_str());
    }
    return g_fly.model;
}

// The body where the partner's drone is shown: a prop on the downed player's body here (it lies still: no shake), else on
// this PC's player; its place and turn written in its parent's frame.
void PlaceDroneBody(RemoteDrone& drone, int seat, double now) {
    if (!engine::Caps().models) return;
    const auto group = netprobe::CurrentGroup();
    std::uintptr_t partner = group.Pair() ? OnlinePartnerUnit() : 0;
    if (!group.Pair()) {
        for (const auto& actor : engine::ReadPlayers().players)
            if (actor.object && actor.control == 2 && group.RunSeat(actor.number) == seat && !IsBackupPartner(actor.object))
                partner = actor.object;
    }
    if (partner) drone.partnerSeenAt = now;
    // Their player not found for a tick (as the drone view allows, a second): the body stays on them, untouched.
    if (!partner && drone.body && drone.bodyParent != engine::LocalPlayer() && now - drone.partnerSeenAt < 1.0) return;
    const std::uintptr_t parent = partner ? partner : engine::LocalPlayer();
    if (drone.body && (parent != drone.bodyParent || !engine::PropAttachedTo(drone.body, drone.bodyParent))) DropDroneBody(drone, "its parent changed");
    if (!drone.body) {
        if (!parent) return;
        const std::uintptr_t model = DroneModel(now);
        if (!model) return;
        drone.body = engine::CreateProp(model, parent, -1);
        drone.bodyParent = drone.body ? parent : 0;
        RM_LOGI("drone flight: the partner's drone drawn: %08X on %s (%08X)%s", static_cast<unsigned>(drone.body),
                partner ? "their player" : "this player", static_cast<unsigned>(parent), drone.body ? "" : " REFUSED");
        if (!drone.body) return;
    }
    const std::array<float, 3> world{drone.shown.at[0], drone.shown.at[1], drone.shown.at[2]};
    float local[3];
    if (!ToParentFrame(parent, world, local)) return;
    for (int k = 0; k < 3; ++k) SafeStore<float>(drone.body + re5::off::kUnitPosition + k * 4, local[k]);
    df::Quat pq{};
    pq.x = ReadOr<float>(parent + re5::off::kUnitRotation, 0.0f);
    pq.y = ReadOr<float>(parent + re5::off::kUnitRotation + 4, 0.0f);
    pq.z = ReadOr<float>(parent + re5::off::kUnitRotation + 8, 0.0f);
    pq.w = ReadOr<float>(parent + re5::off::kUnitRotation + 12, 1.0f);
    const df::Quat turn = df::Normalised(df::Mul(df::Conj(df::Normalised(pq)), drone.shown.q));
    const float q[4] = {turn.x, turn.y, turn.z, turn.w};
    for (int k = 0; k < 4; ++k) SafeStore<float>(drone.body + re5::off::kUnitRotation + k * 4, q[k]);
}

// The partner's drone blew up: the hand grenade's look where it says and the boom (at least half loud: "you hear it"); its
// hits are its own PC's (a guest's reach the host as its specials' do).
void PartnerDroneBlast(const df::Pose& pose, const float here[3], double now) {
    const float place[3] = {pose.blastAt[0], pose.blastAt[1] - realblast::kLift, pose.blastAt[2]};
    const bool shown = RealBlast(place, 0, "the partner's drone blast", now, true);  // its boom below, not the grenade's too
    const float heard = std::max(df::HeardAt(dv::Length(dv::Sub(pose.blastAt, {here[0], here[1], here[2]}))), 0.5f);
    droneaudio::Boom(heard);
    RM_LOGI("drone flight: the partner's drone blew up (blast %u) at (%.0f %.0f %.0f): %s here, the boom %.0f%% loud (its hits are its PC's)",
            pose.blasts, pose.blastAt[0], pose.blastAt[1], pose.blastAt[2], shown ? "its explosion" : "no explosion", heard * 100.0f);
}

// The enemy the partner's drone flew into, on the host: the one within 2 m of where it says (bosses ignore it).
void HostDroneBump(const df::Pose& pose, double now) {
    std::vector<dv::Vec3> feet;
    std::vector<std::uintptr_t> units;
    for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
        if (e.hp <= 0 || !e.object || IsArenaBoss(e.object)) continue;
        const dv::Vec3 at = DroneUnitAt(e.object);
        if (!dv::Finite(at)) continue;
        feet.push_back(at);
        units.push_back(e.object);
    }
    const int i = dv::Snap(pose.bumpAt, feet);
    if (i < 0) {
        RM_LOGI("drone flight: the partner's drone bump %u: no enemy here within 2 m of (%.0f %.0f %.0f)", pose.bumps, pose.bumpAt[0],
                pose.bumpAt[1], pose.bumpAt[2]);
        return;
    }
    const std::uintptr_t unit = units[static_cast<std::size_t>(i)];
    const bool flinched = React(unit, Reaction::Yoroke, now, true);
    RM_LOGI("drone flight: the partner's drone bump %u: %s %s", pose.bumps, engine::ClassName(unit).c_str(),
            flinched ? "flinches" : "could not flinch now (busy)");
}

// Each tick of an online arena on every PC: the partner's drone, as its poses say.
void DriveRemoteDrone(std::uint64_t epoch, bool host, int seat, double now, float& loudest, float& throttle) {
    auto& drone = g_fly.remote[seat];
    double age = 100.0;
    const std::optional<df::Pose> pose = netprobe::LatestDronePose(epoch, seat, &age);
    const double dt = drone.bodyTickAt >= 0.0 ? std::clamp(now - drone.bodyTickAt, 0.0, 0.25) : 1.0 / 60.0;
    drone.bodyTickAt = now;
    float here[3] = {};
    if (const auto local = engine::LocalPlayer()) UnitPosition(local, here);
    here[1] += 150.0f;  // the ears
    if (pose && pose->sequence != drone.heardSequence) {
        if (host && netprobe::GroupSize() > 2 && age < df::kGoneAfter) {
            df::Pose forwarded = *pose;
            forwarded.fromHost = true;
            forwarded.relayedSeat = static_cast<std::uint8_t>(seat);
            (void)netprobe::SendDronePose(forwarded);
        }
        const float heard = df::HeardAt(dv::Length(dv::Sub(pose->at, {here[0], here[1], here[2]})));
        if (drone.heardAny) {
            if (pose->horns != drone.heardHorns && pose->flying) {
                droneaudio::Horn(std::max(heard, kDroneHornLeast));
                g_fly.partnerHornAt = now;
                if (g_fly.hornsTold++ < 20) RM_LOGI("drone flight: the partner's horn (%u), %.0f%% loud here", pose->horns, std::max(heard, kDroneHornLeast) * 100.0f);
            }
            if (pose->crashes != drone.heardCrashes && heard > 0.0f) droneaudio::Crash(heard);
            if (pose->bumps != drone.heardBumps && host) HostDroneBump(*pose, now);
            if (pose->blasts != drone.heardBlasts && df::BlastFresh(pose->blastTenths)) PartnerDroneBlast(*pose, here, now);
            else if (pose->blasts != drone.heardBlasts) {
                RM_LOGI("drone flight: the partner's drone blast %u heard %.1f s late (its poses held back): not shown", pose->blasts,
                        pose->blastTenths / 10.0);
            }
            if (pose->flying && drone.heardFlying && drone.heardAt >= 0.0) g_fly.longestGap = std::max(g_fly.longestGap, now - drone.heardAt);
        }
        ++g_fly.posesHeard;
        drone.heardAt = now;
        if (!drone.heardAny || pose->flying != drone.heardFlying || pose->flight != drone.heardFlight) {
            RM_LOGI("drone flight: the partner's drone %s (%s), at (%.0f %.0f %.0f), P%d pose %u", pose->flying ? "flies" : "is put away",
                    df::FlightName(pose->flight), pose->at[0], pose->at[1], pose->at[2], seat + 1, pose->sequence);
        }
        drone.heardAny = true;
        drone.heardSequence = pose->sequence;
        drone.heardHorns = pose->horns;
        drone.heardBumps = pose->bumps;
        drone.heardCrashes = pose->crashes;
        drone.heardBlasts = pose->blasts;
        drone.heardFlying = pose->flying;
        drone.heardFlight = pose->flight;
        drone.partnerStats = df::StatsOf(*pose);
    }
    const bool show = pose && pose->flying && age < df::kGoneAfter;
    if (!show) {
        if (drone.body) DropDroneBody(drone, pose && !pose->flying ? "they put it away" : "no word from it for a second");
        drone.shown = {};
        return;
    }
    drone.shown.Toward(pose->at, df::Normalised(pose->q), dt);
    PlaceDroneBody(drone, seat, now);
    const float heard = df::HeardAt(dv::Length(dv::Sub(drone.shown.at, {here[0], here[1], here[2]})));
    if (!pose->crashed && heard > loudest) {
        loudest = heard;
        throttle = static_cast<float>(pose->throttle) / 255.0f;
    }
}

void DriveDroneBody(std::uint64_t epoch, bool host, double now) {
    const auto group = netprobe::CurrentGroup();
    const int local = group.Pair() ? (host ? 0 : 1) : group.localRunSeat;
    float loudest = 0.0f, throttle = 0.0f;
    for (int seat = 0; seat < group.players; ++seat) {
        if (seat == local) continue;
        netprobe::PeerScope select(host && seat ? seat - 1 : 0);
        DriveRemoteDrone(epoch, host, seat, now, loudest, throttle);
    }
    // The synthesizer has one remote motor channel.
    if (!GamePaused()) droneaudio::Motor(1, loudest, throttle);
}

// ---- the pilot's drone ----------------------------------------------------------------------------------------------------

// The flight as the drone camera starts (the view's start, or from behind the partner): DRONE FLIGHT's mode the first time.
void DroneFlightStart(const dv::Vec3& eye, const dv::Vec3& target, double now) {
    const bool first = !g_fly.flightSet;
    if (first) {
        g_fly.flight = df::FlightFromIndex(g->settings.droneFlight);
        g_fly.flightSet = true;
    }
    const dv::Vec3 d = dv::Sub(target, eye);
    const float yaw = std::hypot(d[0], d[2]) > 1.0f ? std::atan2(d[0], d[2]) : 0.0f;
    df::Start(g_fly.fpv, eye, yaw, g_fly.flight);
    g_fly.keyThrottle = {};
    g_fly.mouse = {};
    g_fly.buttons.Hold();
    g_fly.levelSeen = false;
    g_fly.slid = false;
    g_fly.blastCrash = false;
    engine::CameraView view;
    if (engine::ReadCameraView(view)) {
        g_fly.gameFov = view.fov;
        g_fly.gameAspect = view.aspect;
    }
    RM_LOGI("drone flight: the drone in %s%s (DRONE PAD %s; the game's lens %.0f degrees high, %.2f wide to high)", df::FlightName(g_fly.flight),
            first ? " (DRONE FLIGHT)" : "", df::LayoutName(DronePadLayout()), g_fly.gameFov, g_fly.gameAspect);
    (void)now;
}

// The view off (back on their feet, the arena over, behind the partner): its state for the next time, the stats kept.
void DroneFlightOff(bool viewEnds) {
    if (viewEnds) g_fly.flightSet = false;  // the next time the player is down: DRONE FLIGHT's again
    g_fly.fov = 0.0f;
    g_fly.up = {0.0f, 1.0f, 0.0f};
}

// D-pad up and down (DRONE MODE): the next mode from where the drone is, facing as it faces, its throttle at 0.
void DroneFlightSwitch(df::Flight to, const char* why) {
    const df::Flight was = g_fly.flight;
    if (to == was) return;
    dv::Vec3 at{};
    float yaw = 0.0f;
    if (df::IsFpv(was)) {
        at = g_fly.fpv.at;
        yaw = df::YawOf(g_fly.fpv.q);
        if (g_fly.fpv.floorSeen) at[1] = std::max(at[1], g_fly.fpv.floorY + dv::kDroneFloorGap);  // LEVEL's least height
    } else {
        at = g_drone.drone.at;
        yaw = g_drone.drone.yaw;
    }
    g_fly.flight = to;
    g_fly.keyThrottle = {};
    g_fly.mouse = {};
    if (df::IsFpv(to)) df::Start(g_fly.fpv, at, yaw, to);
    else g_drone.drone.Start(at, dv::AddScaled(at, dv::Ahead(yaw, 0.0f), dv::kDroneLook));
    g_fly.levelSeen = false;
    RM_LOGI("drone flight: %s to %s (%s) at (%.0f %.0f %.0f)%s", df::FlightName(was), df::FlightName(to), why, at[0], at[1], at[2],
            to == df::Flight::Acro ? ": it waits there until the throttle is pushed" : "");
}

// The drone's own buttons this tick (the drone camera on): the mode round and the horn; the flip's press for ACRO.
bool DroneFlightButtons(double now) {
    const df::Buttons::Pressed p = g_fly.buttons.Tick(g_fly.in);
    if ((p.next || p.prev) && df::IsFpv(g_fly.flight) && g_fly.fpv.phase == df::Phase::Crashed) {
        // CRASHED keeps its mode until it is up (a mode's start would lift it at once).
        RM_LOGI("drone flight: %s pressed while CRASHED: the mode stays %s", p.next ? "D-pad up or DRONE MODE" : "D-pad down",
                df::FlightName(g_fly.flight));
    } else if (p.next || p.prev) {
        DroneFlightSwitch(df::NextFlight(g_fly.flight, p.next ? 1 : -1), p.next ? "D-pad up or DRONE MODE" : "D-pad down");
    }
    if (p.horn) {
        if (now - g_fly.lastHorn >= df::kHornEvery) {
            g_fly.lastHorn = now;
            g_fly.hornAt = now;
            ++g_fly.horns;
            droneaudio::Horn(kDroneOwnHorn);
            if (g_fly.hornsTold++ < 20) RM_LOGI("drone flight: horn %u (the partner's PC buzzes)", g_fly.horns);
        } else if (g_fly.earlyHornTold++ < 3) {
            RM_LOGI("drone flight: the horn again %.1f s after the last: it waits %.0f s", now - g_fly.lastHorn, df::kHornEvery);
        }
    }
    return p.flip;
}

// The arena's enemies alive here: each one's feet, unit and whether it is a boss.
void DroneEnemies(std::vector<dv::Vec3>& feet, std::vector<std::uintptr_t>& units, std::vector<char>& bosses) {
    for (const engine::EnemyState& e : engine::ReadEnemyStates()) {
        if (e.hp <= 0 || !e.object) continue;
        const dv::Vec3 at = DroneUnitAt(e.object);
        if (!dv::Finite(at)) continue;
        feet.push_back(at);
        units.push_back(e.object);
        bosses.push_back(IsArenaBoss(e.object) ? 1 : 0);
    }
}

// Whether the blast can hit: the host's are its own; a guest's go to the host as its specials' hits do (WithSpecialsRun's side),
// and a guest with no way there has no blast (the screen says BOMB OFF).
bool DroneBlastCanHit(bool host) {
    if (host) return true;
    bool can = false;
    WithSpecialsRun([&] { can = g_specialsSide == SpecialsSide::OnlineGuest; });
    if (!can && !g_fly.blastOffTold) {
        g_fly.blastOffTold = true;
        RM_LOGW("drone flight: no blast on this guest: its specials have no way to the host (their hits would go nowhere)");
    }
    return can;
}

// The blast (desk drone-explodes-on-impact-every-30-s): at `at`, each enemy in reach takes dronefly::kBlastDamage as this PC's
// player's hit (WithSpecialsRun: the host's own; a guest's go to the host as its specials' hits do; DroneBlastCanHit first), the
// hand grenade's look and the boom here; the partner's PC shows it from the pose (blasts, blastAt, blastTenths), sent at once.
// The caller crashes the drone.
void DroneBlast(const dv::Vec3& at, const std::vector<dv::Vec3>& feet, const std::vector<std::uintptr_t>& units,
                const std::vector<char>& bosses, double now, const std::string& how) {
    g_fly.lastBlast = now;
    g_fly.blastAt = at;
    g_fly.blastCrash = true;
    ++g_fly.stats.blasts;
    g_fly.sentAt = -100.0;  // the next tick's pose carries it (before the view can end)
    const float place[3] = {at[0], at[1] - realblast::kLift, at[2]};
    const bool shown = RealBlast(place, 0, "the drone's blast", now, true);  // its boom below, not the grenade's too
    droneaudio::Boom(1.0f);
    const std::vector<int> reach = df::BlastTargets(at, feet);
    std::string results;
    const online_specials::Move before = g_specialsMove;
    WithSpecialsRun([&] {
        g_specialsMove = online_specials::Move::Other;
        for (const int i : reach) {
            const std::size_t k = static_cast<std::size_t>(i);
            results += " " + engine::ClassName(units[k]) + " " +
                       StrikeEnemy(units[k], df::kBlastDamage, bosses[k] ? -1 : re5::off::kEm10DmgFlyoff, now);
        }
    });
    g_specialsMove = before;
    RM_LOGI("drone flight: blast %d (%s) at (%.0f %.0f %.0f): %s, %d each within %.0f m:%s; charged again in %.0f s", g_fly.stats.blasts,
            how.c_str(), at[0], at[1], at[2], shown ? "its explosion" : "no explosion", df::kBlastDamage, df::kBlastRadius / 100.0f,
            results.empty() ? " nobody in reach" : results.c_str(), df::BlastEvery(netprobe::GroupSize()));
}

// A flight into an enemy faster than a run: with the blast charged it blows up there (a boss too); else the bump (not a boss:
// it flies through them), once every dronefly::kBumpEvery (dronefly::PickContact).
void DroneContact(double now, bool host) {
    std::vector<dv::Vec3> feet;
    std::vector<std::uintptr_t> units;
    std::vector<char> bosses;
    DroneEnemies(feet, units, bosses);
    const float kmh = dv::Length(g_fly.fpv.v) * 0.036f;
    const df::ContactPick pick = df::PickContact(g_fly.flight, g_fly.lastBlast, g_fly.lastBump, now, g_fly.fpv.at, feet, bosses, !g_fly.blastOff, netprobe::GroupSize());
    if (pick.kind == df::Contact::None) return;
    const std::size_t k = static_cast<std::size_t>(pick.target);
    const std::uintptr_t unit = units[k];
    const dv::Vec3 at = g_fly.fpv.at;  // where it met them
    df::Bumped(g_fly.fpv, now);
    ++g_fly.stats.crashes;
    droneaudio::Crash(0.8f);
    if (pick.kind == df::Contact::Blast) {
        char how[96];
        std::snprintf(how, sizeof(how), "flew into %s at %.0f km/h", engine::ClassName(unit).c_str(), kmh);
        DroneBlast(at, feet, units, bosses, now, how);
        return;
    }
    g_fly.blastCrash = false;
    g_fly.lastBump = now;
    ++g_fly.bumps;
    g_fly.bumpAt = feet[k];
    const bool flinched = host && React(unit, Reaction::Yoroke, now, true);
    RM_LOGI("drone flight: bump %u: flew into %s at %.0f km/h: %s; the drone crashed (%d crashes)", g_fly.bumps, engine::ClassName(unit).c_str(), kmh,
            host ? (flinched ? "it flinches" : "it could not flinch now (busy)") : "the host makes it flinch", g_fly.stats.crashes);
}

// One tick of ANGLE or ACRO: the flight, its crashes and bumps, the stats, the camera in its nose.
void DriveFpv(bool flip, double dt, double now, bool host) {
    df::Fpv& s = g_fly.fpv;
    df::Sticks sticks = df::Combine(g_fly.in, g_fly.flight, DronePadLayout(), g_fly.keyThrottle, g_fly.mouse, dt);
    sticks.flip = flip && g_fly.flight == df::Flight::Acro;
    g_fly.sticks = sticks;
    const dv::Vec3 from = s.at;
    const df::Phase before = s.phase;
    const float speedBefore = dv::Length(s.v);
    const bool charged = df::BlastReady(g_fly.flight, g_fly.lastBlast, now, netprobe::GroupSize());
    g_fly.blastOff = charged && !DroneBlastCanHit(host);
    const df::StepResult r = df::Step(s, g_fly.flight, sticks, dt, now, g_drone.box, DroneCollide());
    if (sticks.flip && s.flipLeft > 0.0f && g_fly.flipsTold++ < 10) RM_LOGI("drone flight: a flip (%s)", s.flipAxis[0] != 0.0f ? "over its nose" : "a roll");
    if (before == df::Phase::Waiting && s.phase == df::Phase::Flying) RM_LOGI("drone flight: ACRO took off (throttle %.0f%%)", s.throttle * 100.0f);
    if (before == df::Phase::Crashed && s.phase != df::Phase::Crashed) {
        RM_LOGI("drone flight: up again after its %s at (%.0f %.0f %.0f), the throttle at 0%s", g_fly.blastCrash ? "blast" : "crash", s.at[0],
                s.at[1], s.at[2], s.phase == df::Phase::Waiting ? " (ACRO waits for it)" : "");
        g_fly.blastCrash = false;
    }
    if (r.crashed) {
        ++g_fly.stats.crashes;
        g_fly.blastCrash = false;
        droneaudio::Crash(0.8f);
        const bool floor = r.hit[1] <= s.floorY + 20.0f && s.floorSeen;
        if (g_fly.crashesTold++ < 20) {
            RM_LOGI("drone flight: crash %d: %s at %.0f km/h at (%.0f %.0f %.0f), %.1f m over the floor", g_fly.stats.crashes,
                    floor ? "onto the floor" : "into a wall", r.impact * 0.036f, r.hit[0], r.hit[1], r.hit[2],
                    s.floorSeen ? (s.at[1] - s.floorY) / 100.0f : -1.0f);
        }
        // Charged and an enemy in reach: the crash blows it up where it met the wall or the floor.
        if (charged && !g_fly.blastOff) {
            std::vector<dv::Vec3> feet;
            std::vector<std::uintptr_t> units;
            std::vector<char> bosses;
            DroneEnemies(feet, units, bosses);
            if (df::BlastsAt(g_fly.flight, g_fly.lastBlast, now, r.hit, feet, netprobe::GroupSize())) {
                char how[64];
                std::snprintf(how, sizeof(how), "a crash %s at %.0f km/h", floor ? "onto the floor" : "into a wall", r.impact * 0.036f);
                DroneBlast(r.hit, feet, units, bosses, now, how);
            }
        }
    } else if (s.phase == df::Phase::Flying && speedBefore > df::kCrashSpeed &&
               (df::BumpReady(g_fly.lastBump, now) || (charged && !g_fly.blastOff))) {
        DroneContact(now, host);
    }
    const bool slid = r.wall && !r.crashed;
    if (slid && !g_fly.slid && g_fly.slidesTold++ < 6) {
        RM_LOGI("drone flight: a wall met at %.0f km/h at (%.0f %.0f %.0f): it slides along", r.impact * 0.036f, r.hit[0], r.hit[1], r.hit[2]);
    }
    g_fly.slid = slid;
    if (s.phase != df::Phase::Crashed) {
        g_fly.stats.Moved(from, s.at);
        g_fly.stats.Speed(dv::Length(s.v));
    }
    dv::Vec3 eye{}, target{}, up{};
    df::Camera(s, g_fly.flight, eye, target, up);
    dv::Vec3 hit{};
    if (DroneSegmentBlocked(s.at, eye, hit, engine::StageMesh::Seen)) eye = s.at;  // its nose through a wall it is against
    if (dv::Finite(eye) && dv::Finite(target) && dv::Finite(up)) {
        g_drone.eye = eye;
        g_drone.target = target;
        g_fly.up = up;
    }
    g_drone.floorSeen = s.floorSeen;
    g_drone.floorY = s.floorY;
    g_drone.drone.at = s.at;  // LEVEL from here if the mode goes round
    g_drone.drone.yaw = df::YawOf(s.q);
    // The lens: about 100 degrees across at the camera's own aspect.
    const float aspect = g_fly.gameAspect > 0.1f ? g_fly.gameAspect : 16.0f / 9.0f;
    g_fly.fov = df::VerticalFov(df::kFpvFovAcross, aspect);
}

// LEVEL's tick after drone_view_drive.inc moved it: its motion (the body's lean), the stats.
void DroneLevelMoved(const dv::Vec3& from, double dt) {
    const dv::Vec3 at = g_drone.drone.at;
    if (g_fly.levelSeen && dt > 1.0e-4) {
        const dv::Vec3 v = df::Scale(dv::Sub(at, from), static_cast<float>(1.0 / dt));
        for (std::size_t k = 0; k < 3; ++k) g_fly.levelVel[k] += (v[k] - g_fly.levelVel[k]) * 0.2f;
        g_fly.stats.Speed(dv::Length(g_fly.levelVel));
    }
    g_fly.levelSeen = true;
    g_fly.stats.Moved(from, at);
    g_fly.fov = 0.0f;
}

// What its motors run at (0..1): the whine's pitch here and on the partner's PC.
float DroneWhineThrottle() {
    if (df::IsFpv(g_fly.flight)) {
        const df::Fpv& s = g_fly.fpv;
        if (s.phase == df::Phase::Crashed) return 0.0f;
        if (s.phase == df::Phase::Waiting) return 0.33f;  // it holds there
        if (g_fly.flight == df::Flight::Angle) return std::clamp(0.33f + 0.6f * s.throttle + 0.15f * df::Lean(s.q), 0.0f, 1.0f);
        return std::clamp(0.08f + 0.92f * s.throttle, 0.0f, 1.0f);
    }
    const float speed = dv::Length(g_fly.levelVel) / (dv::kDroneSpeed * dv::kDroneFast);
    return std::clamp(0.33f + 0.6f * speed, 0.0f, 1.0f);
}

// The pose as it is now (the drone camera on).
df::Pose DronePoseNow(std::uint64_t epoch, bool host, double now) {
    df::Pose p;
    p.epoch = epoch;
    p.fromHost = host;
    p.flying = true;
    p.flight = g_fly.flight;
    if (df::IsFpv(g_fly.flight)) {
        p.at = g_fly.fpv.at;
        p.q = g_fly.fpv.q;
        p.crashed = g_fly.fpv.phase == df::Phase::Crashed;
        p.waiting = g_fly.fpv.phase == df::Phase::Waiting;
    } else {
        p.at = g_drone.drone.at;
        p.q = df::LevelBody(g_drone.drone.yaw, g_fly.levelVel);
    }
    p.q = df::Normalised(p.q);
    p.throttle = static_cast<std::uint8_t>(std::lround(std::clamp(DroneWhineThrottle(), 0.0f, 1.0f) * 255.0f));
    p.horns = g_fly.horns;
    df::PutStats(p, g_fly.stats);
    p.bumps = g_fly.bumps;
    p.bumpAt = g_fly.bumpAt;
    p.blastAt = g_fly.blastAt;  // its count with the stats (PutStats)
    p.blastTenths = df::BlastTenths(g_fly.lastBlast, now);
    return p;
}

// Each tick of an online arena: the drone's pose to the partner's PC about 15 times a second while the drone camera is on, and
// a few "put away" after.
void SendDronePoses(std::uint64_t epoch, bool host, double now) {
    const bool flying = DroneViewOn() && g_drone.view.mode() == dv::Mode::Drone && g_drone.epoch == epoch;
    if (flying) g_fly.offLeft = 5;
    else if (g_fly.offLeft <= 0 || !g_fly.last.sequence) return;
    if (now - g_fly.sentAt < df::kSendEvery) return;
    g_fly.sentAt = now;
    df::Pose p = flying ? DronePoseNow(epoch, host, now) : g_fly.last;
    if (!flying) {
        p.flying = false;
        --g_fly.offLeft;
        // The stats and the last blast as they are now (a blast the tick before the view ended still reaches the partner).
        df::PutStats(p, g_fly.stats);
        p.blastAt = g_fly.blastAt;
        p.blastTenths = df::BlastTenths(g_fly.lastBlast, now);
    }
    p.epoch = epoch;
    p.fromHost = host;
    p.sequence = ++g_fly.sequence;
    if (!df::Valid(p)) return;
    g_fly.last = p;
    const bool sent = netprobe::SendDronePose(p);
    ++(sent ? g_fly.posesSent : g_fly.posesHeld);
    if (sent && g_fly.sendsTold < 2) {
        ++g_fly.sendsTold;
        RM_LOGI("drone flight: its pose %u %s (%s, %s)", p.sequence, host && netprobe::GroupSize() > 2 ? "queued for teammates" : "sent to the partner's PC",
                df::FlightName(p.flight), p.flying ? "flying" : "put away");
    }
    if (!sent && now - g_fly.unsentAt > 10.0 && g_fly.unsentTold < 6) {
        ++g_fly.unsentTold;
        g_fly.unsentAt = now;
        RM_LOGI("drone flight: its pose %u not sent (no session, or RE5's queue to the partner is busy: the fight's messages first)", p.sequence);
    }
}

// The stats' line at the clear, on both PCs: this PC's drone, and the partner's from its poses.
void DriveDroneStats(double now) {
    if (g->onlineWave.displayPhase != 2 || g_fly.statsTold) return;
    g_fly.statsTold = true;
    g_fly.statsLines.clear();
    if (g_fly.stats.Any()) g_fly.statsLines.push_back(df::StatsLine(g_fly.stats));
    for (int seat = 0; seat < netprobe::GroupSize(); ++seat) {
        const auto& stats = g_fly.remote[seat].partnerStats;
        if (!stats.Any()) continue;
        const std::string name = netprobe::GroupSize() > 2 ? "P" + std::to_string(seat + 1) :
            Upper(online_lobby::ShowableName(sendlogs::DecodeName(online_sessions::PartnerName()), "PARTNER"));
        g_fly.statsLines.push_back(name + "'S " + df::StatsLine(stats));
    }
    if (g_fly.statsLines.empty()) return;
    g_fly.statsAt = now;
    for (const std::string& line : g_fly.statsLines) RM_LOGI("drone flight: at the clear: %s", line.c_str());
}
