#pragma once

#include <cstdint>

// Area cameras (2026-11-08, the user's playtest: on the Volcano "the boulder scene camera
// movement ... doesn't let go until you go off a ledge, which is hard to see when you can't see
// your character"). A campaign area's camera zones (rAHCamera) take the player camera over while
// the player stands in one, and its scripts force one for their scenes. A run's arena is not the
// story: while a run plays a campaign area the zone check answers "no zone" (the game's own path
// for it), and a script's or an object's forced zone camera is refused. Mercenaries stages keep
// theirs. research/re5-engine-map.md "Area cameras".
namespace rmre5::areacams {

enum class Mode {
    Auto,  // off while a run plays a campaign area (SetRunWantsOff)
    Game,  // the game's own, always (developer)
    Off,   // off, always (developer)
};

/// Queues the two hooks (needs engine::Caps().areaCameras).
bool Install();
/// Game thread: true while a run plays a campaign area.
void SetRunWantsOff(bool off);
void SetMode(Mode mode);
Mode GetMode();
/// True while the zone cameras are off.
bool Off();
const char* ModeName(Mode mode);
/// The player camera (uCameraCtrl) the zone check ran on last (0: none yet).
std::uintptr_t LastCamera();

/// The scene camera (a transformation's, 2026-11-24: "with a camera while everyone else is not moving so you get to
/// see the transformation"): while it is set, the view of the camera `camera` (a uCamera, engine::ReadCameraView's)
/// is built from `eye` and `target` and the up of a camera with no roll looking that way (rm::screenfx::LevelUp),
/// written to its +0x30, +0x50 and +0x40 just before its view function (0x00835C20, the uCameraBase +0x34 slot) builds
/// the view, whatever its controller wrote (until 2026-12-25 the controller's up stayed, and the picture turned about
/// its middle: Discord "Spectator Camera Has Withdrawals now"); ClearSceneCamera gives it back. Any thread. Needs
/// engine::Caps().sceneCamera (InstallSceneCamera).
bool InstallSceneCamera();
void SetSceneCamera(std::uintptr_t camera, const float eye[3], const float target[3]);
/// As SetSceneCamera, with the picture's own up (`up`: a drone's roll, desk drone-flight-modes-and-a-drone-you-can-s) and
/// its vertical field of view (`fov` degrees, written to the camera's +0x24 before each view; 0 keeps the game's). The game's
/// own field of view is given back when the scene camera is cleared or set without one.
void SetSceneCameraTurned(std::uintptr_t camera, const float eye[3], const float target[3], const float up[3], float fov);
void ClearSceneCamera();
/// True for a camera currently driven by a scene, the editor or the drone.
bool Overrides(std::uintptr_t camera);
/// The scene camera's views built since it was set (0 while none: the hook is not reached).
int SceneCameraViews();
/// The most the up the camera's controller kept would have turned the scene camera's picture since it was set, in
/// degrees (0 while none: what the scene camera's own up keeps level; the log's).
float SceneCameraGameRoll();
/// A shake of the view (the Uroboros Wesker Oomph workshop, 2026-12-10, "shake and flash": the camera shakes on his big
/// hits, harder the more they reach): for `seconds` (up to 1) the camera `camera`'s eye and target move together by up to
/// `strength` engine units (up to 60), fading out, and are put back once each view is built. A weaker shake does not cut a
/// stronger one still going. Any thread; nothing without the view hook (InstallSceneCamera).
void Shake(std::uintptr_t camera, float strength, double seconds);

}  // namespace rmre5::areacams
