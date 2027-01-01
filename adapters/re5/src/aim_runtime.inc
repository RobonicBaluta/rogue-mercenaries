// Included by gameplay.cpp. Keep the controller, render and camera hooks off the menu lock.
// Never hold aimLock across calls to RE5. Only the normal, local shoulder camera owns a sight.
using AimControls = void(__fastcall*)(Ptr, void*, Ptr, float, float, float, float);
using SightPass = void(__fastcall*)(Ptr, void*, Ptr);
AimControls originalControls = nullptr;
SightPass originalAngles = nullptr, originalBeam = nullptr;
Update originalRay = nullptr, originalReticle = nullptr, originalLaserUpdate = nullptr;
bool sightFailed = true, aimFailed = true;
std::atomic<bool> sightReady{false}, aimReady{false}, showSight{false}, freeControl{false};
std::array<std::atomic<DWORD>, 4> lastSight{};
std::mutex aimLock;
aim::Profiles profiles;

struct AimFrame {
    Ptr player = 0, camera = 0, owner = 0, gun = 0;
    aim::Weapon weapon = aim::Weapon::None;
    int slot = -1, view = -1, seat = 0;
    bool mouse = false;
    float fov = 0, aspect = 0;
    std::array<int, 4> box{};
    aim::Options options;
};

struct AimState {
    Ptr player = 0, camera = 0, owner = 0, gun = 0;
    bool mouse = false;
    DWORD tick = 0;
    float pitch = 0;
    aim::Sweep sweep;

    bool Current(const AimFrame& f) const {
        return player == f.player && camera == f.camera && owner == f.owner && gun == f.gun && mouse == f.mouse;
    }
};
std::array<AimState, 4> tracking;

bool AimView(AimFrame& f) {
    const auto system = ReadOr<Ptr>(addr::kSCameraInstance, 0);
    if (!system) return false;
    std::array<int, 4> other{};
    bool split = false;
    for (int i = 0; i < 2; ++i) {
        const auto v = system + off::kSCameraViewports + i * off::kViewportSize;
        if (!ReadOr<std::uint8_t>(v + off::kViewportActive, 0)) continue;
        const auto cam = ReadOr<Ptr>(v + off::kViewportCamera, 0);
        const auto rect = ReadOr<std::array<int, 4>>(v + off::kViewportRegion, {});
        if (rect[0] < 0 || rect[1] < 0 || rect[2] <= rect[0] || rect[3] <= rect[1] ||
            rect[2] > 32768 || rect[3] > 32768) continue;
        // A dying or scripted camera can temporarily appear in the other half too.
        const int number = ReadOr<int>(system + off::kSCameraViewPlayer + i * 4, -1);
        if (number == f.slot && cam == f.camera) {
            f.view = i;
            f.box = rect;
        } else if (number >= 0 && number < 4 && number != f.slot) {
            other = rect;
            split = true;
        }
    }
    if (f.view < 0) return false;
    if (split && (other[1] < f.box[1] || (other[1] == f.box[1] && other[0] < f.box[0]))) f.seat = 1;
    return true;
}

bool Aiming(Ptr player, AimFrame& f) {
    if (!Local(player) || !Playing(Mode()) ||
        !aim::ShoulderAction(ReadOr<int>(player + off::kCharActionRequest, -1)) ||
        !FreeStance(ReadOr<unsigned>(player + off::kPlayerStateFlags, ~0u)) ||
        ReadOr<Ptr>(player + off::kUnitAttachParent, 1)) return false;
    f.player = player;
    f.slot = ReadOr<std::uint8_t>(player + off::kPlayerNumber, 0xff);
    f.camera = ReadOr<Ptr>(player + off::kPlayerCamera, 0);
    f.owner = ReadOr<Ptr>(player + off::kPlayerDodgeOwner, 0);
    f.gun = ShoulderGun(player, &f.weapon);
    if (f.slot >= 4 || !f.owner || !f.gun || !Normal(f.camera, player) ||
        ReadOr<int>(f.camera + off::kCamCtrlZoneCamera, -1) != -1 || !AimView(f)) return false;
    const auto pads = ReadOr<Ptr>(addr::kPadInstance, 0);
    const auto app = ReadOr<Ptr>(addr::kGameRoot, 0);
    if (!pads || !app || ReadOr<std::uint8_t>(pads + off::kPadsInputOff, 1) ||
        !InputOpen(ReadOr<unsigned>(app + off::kAppFlags, ~0u), ReadOr<unsigned>(app + off::kAppRequests, ~0u),
                   false, ReadOr<std::uint8_t>(f.owner + off::kLocalInput + off::kInputBlocked, 1) != 0,
                   ReadOr<std::uint8_t>(player + off::kPlayerFrozen, 1) != 0)) return false;
    f.mouse = ReadOr<int>(pads + off::kPadsKeyboardPlayer, -1) == f.slot && !ReadOr<std::uint8_t>(pads + off::kPadsGamepad, 1);
    f.fov = ViewDegrees(f.camera, ReadOr<float>(f.camera + off::kCameraFov, 0));
    f.aspect = ReadOr<float>(f.camera + off::kCameraAspect, 0);
    if (!(f.fov > 1 && f.fov < 179 && f.aspect > .1f && f.aspect < 10)) return false;
    std::lock_guard lock(aimLock);
    f.options = profiles[f.seat];
    return f.options.Custom() || f.options.free;
}

AimState BeginAim(const AimFrame& f) {
    std::lock_guard lock(aimLock);
    auto state = tracking[f.slot];
    if (!state.Current(f)) {
        state = {f.player, f.camera, f.owner, f.gun, f.mouse};
        const float initial = -ReadOr<float>(f.camera + off::kCameraAimPitch, 0);
        if (std::isfinite(initial)) state.pitch = std::clamp(initial, -1.0f, 1.0f);
    }
    state.tick = GetTickCount();
    return state;
}

void RememberAim(const AimFrame& f, const AimState& state) {
    std::lock_guard lock(aimLock);
    if (profiles[f.seat].free) tracking[f.slot] = state;
}

float PitchLimit(const AimFrame& f, float direction) {
    const float limit = ReadOr<float>(f.gun + (direction < 0 ? off::kGunPitchUp : off::kGunPitchDown), 0);
    return limit > 1 && limit < 180 ? limit : 60.0f;
}

// RE5 has already applied the stick layout, speed, inversion and recoil. Recombine the two
// halves of the yaw, then hand only excess displacement back to the body's turn channel.
void __fastcall Steer(Ptr input, void* edx, Ptr player, float a, float b, float c, float d) {
    originalControls(input, edx, player, a, b, c, d);
    if (!freeControl.load()) return;
    AimFrame f;
    if (!Aiming(player, f) || !f.options.free || f.mouse || input != f.owner + off::kLocalInput) return;
    float raw, turn, pose, pitch;
    if (!SafeRead(input + off::kAimRawYaw, raw) || !SafeRead(input + off::kAimTurn, turn) ||
        !SafeRead(input + off::kAimYaw, pose) || !SafeRead(input + off::kAimRawPitch, pitch) ||
        !std::isfinite(raw + turn) || !std::isfinite(pose) || !std::isfinite(pitch)) return;
    auto state = BeginAim(f);
    float yaw = raw + turn;
    const float spill = aim::Spill(yaw, std::min(45.0f, aim::Extent(f.fov, f.aspect)));
    state.pitch = aim::Follow(state.pitch, pitch, aim::Extent(f.fov, 1) / PitchLimit(f, pitch - state.pitch));
    SafeStore(input + off::kAimRawYaw, yaw);
    SafeStore(input + off::kAimTurn, spill);
    SafeStore(input + off::kAimYaw, yaw + std::clamp(pose - raw, -2.0f, 2.0f));
    RememberAim(f, state);
}

// Select RE5's own pixel ray for this calculation alone. Its native hit test, weapon pose,
// projectile, and online update then use the same result. The old pointer has its own turning
// bands, so replace that turn with exactly the overflow of this player's sweep.
void __fastcall MouseRay(Ptr player) {
    AimFrame f;
    if (!freeControl.load() || !Aiming(player, f) || !f.options.free || !f.mouse ||
        !ReadOr<std::uint8_t>(player + off::kAimMouseLive, 0)) return originalRay(player);
    aim::Cursor delta, old;
    std::uint8_t mode;
    float heading;
    const auto clock = ReadOr<Ptr>(addr::kStepClock, 0);
    const float seconds = ReadOr<float>(clock + off::kStepSeconds, 0) * ReadOr<float>(player + off::kUnitTimeRate, 0);
    if (!(seconds > 0 && seconds <= .25f) || !SafeRead(player + off::kAimMouseMode, mode) || mode > 1 ||
        !SafeRead(f.owner + off::kAimMouseDelta, delta) || !SafeRead(player + off::kAimMousePoint, old) ||
        !SafeRead(player + off::kAimMouseHeading, heading) || !std::isfinite(heading)) return originalRay(player);
    auto state = BeginAim(f);
    const float halfW = .5f * (f.box[2] - f.box[0]), halfH = .5f * (f.box[3] - f.box[1]);
    delta = aim::MouseMotion(delta, engine::AimInversion(), f.options.pointer);
    const auto turn = state.sweep.Move({delta.x / halfW, delta.y / halfH}, f.options.pointer, seconds);
    const aim::Cursor cursor{f.box[0] + halfW * (1 + state.sweep.cursor.x), f.box[1] + halfH * (1 + state.sweep.cursor.y)};
    if (!SafeStore(player + off::kAimMousePoint, cursor)) return originalRay(player);
    const bool live = SafeStore(player + off::kAimMouseMode, std::uint8_t{1});
    originalRay(player);
    SafeStore(player + off::kAimMousePoint, old);
    if (!live) return;
    SafeStore(player + off::kAimMouseMode, mode);
    const float tangent = std::tan(.5f * f.fov * aim::kRad);
    const float pitch = std::atan(turn.y * tangent) / (aim::kRad * PitchLimit(f, turn.y));
    state.pitch = std::clamp(state.pitch + pitch, -1.0f, 1.0f);
    SafeStore(player + off::kAimMouseHeading, heading - std::atan(turn.x * tangent * f.aspect));
    SafeStore(player + off::kAimMousePitch, state.pitch);
    SafeStore(player + off::kAimMouseStoredPitch, state.pitch);
    RememberAim(f, state);
}

void __fastcall HoldView(Ptr camera, void* edx, Ptr player) {
    originalAngles(camera, edx, player);
    if (!freeControl.load() || !Local(player) || !Playing(Mode()) || !Normal(camera, player)) return;
    const unsigned slot = ReadOr<std::uint8_t>(player + off::kPlayerNumber, 0xff);
    if (slot >= tracking.size()) return;
    aim::Weapon weapon = aim::Weapon::None;
    const auto gun = ShoulderGun(player, &weapon);
    const bool aimed = gun && aim::ShoulderAction(ReadOr<int>(player + off::kCharActionRequest, -1));
    const auto owner = ReadOr<Ptr>(player + off::kPlayerDodgeOwner, 0);
    AimState state;
    {
        std::lock_guard lock(aimLock);
        state = tracking[slot];
        if (!aimed) tracking[slot] = {};
    }
    if (!owner || state.player != player || state.camera != camera || state.owner != owner || state.gun != gun ||
        GetTickCount() - state.tick >= 250) return;
    if (!aimed) {
        if (!state.mouse) {
            SafeStore(owner + off::kLocalInput + off::kAimRawYaw, 0.0f);
            SafeStore(owner + off::kLocalInput + off::kAimRawPitch, state.pitch);
        }
        return;
    }
    AimFrame f;
    if (ReadOr<std::uint8_t>(camera + off::kCameraAiming, 0) && Aiming(player, f) && f.options.free && state.Current(f))
        SafeStore(camera + off::kCameraAimPitch, -state.pitch);
}

// The standard laser is a world unit. Its update positions the materials and scales the
// impact effect. Its draw handles occlusion, visibility, length, fade and the other view.
struct LaserMemory {
    template<class T> bool Read(Ptr p, T& value) const { return SafeRead(p, value); }
    template<class T> bool Write(Ptr p, const T& value) const { return SafeStore(p, value); }
};

bool MouseHit(const AimFrame& f, Point& hit);

aim::Presentation SightFor(const AimFrame& f, Ptr laser, Point* mouseEnd = nullptr) {
    const bool ready = ReadOr<std::uint8_t>(f.player + off::kPlayerSightReady, 0) != 0 &&
                       !ReadOr<std::uint8_t>(f.player + off::kPlayerSightBlocked, 1);
    const bool active = laser && ReadOr<int>(laser + off::kLaserSeat, -1) == f.slot &&
                        ReadOr<std::uint8_t>(laser + off::kLaserActive, 0) == 1;
    const auto sight = aim::Present(f.options, f.weapon, f.mouse, ready, active);
    if (f.mouse && aim::NativeBeam(sight)) {
        Point hit, start;
        if (!MouseHit(f, hit) || !SafeRead(laser + off::kLaserStart, start) || !aim::ValidSegment(start, hit))
            return aim::Presentation::Original;
        if (mouseEnd) *mouseEnd = hit;
    }
    return sight;
}

bool LaserOwner(Ptr laser, AimFrame& f) {
    if (!showSight.load() || !laser || !ReadOr<std::uint8_t>(laser + off::kLaserActive, 0)) return false;
    const auto players = ReadOr<Ptr>(addr::kSPlayerInstance, 0);
    const auto slot = ReadOr<unsigned>(laser + off::kLaserSeat, 4);
    const auto player = players && slot < 4 ? ReadOr<Ptr>(players + off::kSPlayerList + 4 * slot, 0) : 0;
    return player && ReadOr<Ptr>(player + off::kAimLaser, 0) == laser && Aiming(player, f) &&
           f.options.Custom() && f.weapon == aim::Weapon::Gun;
}

bool MouseHit(const AimFrame& f, Point& hit) {
    return SafeRead(f.player + off::kAimHit, hit) &&
           std::isfinite(hit[0]) && std::isfinite(hit[1]) && std::isfinite(hit[2]);
}

void __fastcall LaserUpdate(Ptr laser) {
    AimFrame f;
    Point hit;
    if (!LaserOwner(laser, f) || !aim::NativeBeam(SightFor(f, laser, &hit)))
        return originalLaserUpdate(laser);
    LaserMemory access;
    aim::NativeLaser edit(access, laser, f.options.laser.Value(), f.mouse ? &hit : nullptr, aim::LaserStage::Update);
    originalLaserUpdate(laser);
}

void __fastcall LaserPass(Ptr laser, void* edx, Ptr context) {
    AimFrame f;
    if (!context || !LaserOwner(laser, f)) return originalBeam(laser, edx, context);
    const int view = ReadOr<int>(context + off::kLaserDrawView, -1);
    if (view < 0 || view > 1) return originalBeam(laser, edx, context);
    const bool own = view == f.view;
    Point hit;
    const auto sight = SightFor(f, laser, &hit);
    if (own && sight == aim::Presentation::Mark && aim::RecentDraw(GetTickCount(), lastSight[f.slot].load())) return;
    if (!aim::NativeBeam(sight) || (!own && !f.mouse)) return originalBeam(laser, edx, context);
    const unsigned bit = 2048u << f.slot;
    if (own && !(g_logged.fetch_or(bit) & bit))
        RM_LOGI("aiming: P%d native laser, view %d, %s", f.seat + 1, f.view, f.mouse ? "mouse" : "pad");
    LaserMemory access;
    aim::NativeLaser edit(access, laser, f.options.laser.Value(), f.mouse ? &hit : nullptr,
                          own ? aim::LaserStage::Owner : aim::LaserStage::OtherView);
    originalBeam(laser, edx, context);
}

void __fastcall ReticlePass(Ptr cockpit) {
    AimFrame f;
    if (!showSight.load() || !cockpit || !Aiming(ReadOr<Ptr>(cockpit + addr::kCockpitPlayer, 0), f))
        return originalReticle(cockpit);
    const auto sight = SightFor(f, ReadOr<Ptr>(f.player + off::kAimLaser, 0));
    // A native laser is independent of the mod's overlay. Only a drawn crosshair
    // can replace the original sight when the player chose CROSSHAIR alone.
    if (!aim::NativeBeam(sight) &&
        !(aim::DrawMark(sight) && aim::RecentDraw(GetTickCount(), lastSight[f.slot].load())))
        return originalReticle(cockpit);
    // Keep the cockpit's own animation and layout updates. It copies visibility to the
    // four moving pieces. For the single sprite it only writes when visible.
    const auto flag = cockpit + off::kCockpitSightVisible;
    const auto visible = ReadOr<std::uint8_t>(flag, 0);
    if (!visible || !SafeStore(flag, std::uint8_t{0})) return originalReticle(cockpit);
    originalReticle(cockpit);
    SafeStore(flag, visible);
    if (ReadOr<std::uint8_t>(cockpit + off::kCockpitSightType, 0xff) < 2) {
        const auto sprite = ReadOr<Ptr>(cockpit + off::kCockpitSightSprite, 0);
        if (sprite) SafeStore(sprite + off::kSightSpriteVisible, std::uint8_t{0});
    }
}

void InstallAim(const engine::Verified& caps) {
    sightFailed = !caps.gameplaySight ||
        latehooks::Queue(re5::addr::kFnLaserUpdate, reinterpret_cast<void*>(&LaserUpdate), reinterpret_cast<void**>(&originalLaserUpdate),
                         "aim laser update", &sightFailed) != MH_OK ||
        latehooks::Queue(re5::addr::kFnLaserDraw, reinterpret_cast<void*>(&LaserPass), reinterpret_cast<void**>(&originalBeam),
                         "aim laser", &sightFailed) != MH_OK ||
        latehooks::Queue(re5::addr::kFnReticleUpdate, reinterpret_cast<void*>(&ReticlePass), reinterpret_cast<void**>(&originalReticle),
                         "aim reticle", &sightFailed) != MH_OK;
    aimFailed = !caps.gameplayAim ||
        latehooks::Queue(re5::addr::kFnAimControls, reinterpret_cast<void*>(&Steer), reinterpret_cast<void**>(&originalControls),
                         "aim controls", &aimFailed) != MH_OK ||
        latehooks::Queue(re5::addr::kFnAimAngles, reinterpret_cast<void*>(&HoldView), reinterpret_cast<void**>(&originalAngles),
                         "aim camera", &aimFailed) != MH_OK ||
        latehooks::Queue(re5::addr::kFnAimRay, reinterpret_cast<void*>(&MouseRay), reinterpret_cast<void**>(&originalRay),
                         "aim pointer", &aimFailed) != MH_OK;
}
