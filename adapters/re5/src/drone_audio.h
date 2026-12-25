// The drone's sounds in the game (drone_sound.h makes them; desk drone-flight-modes-and-a-drone-you-can-s): one waveOut stream
// of its own on a thread of its own, opened only while something is heard and closed a moment after. The game's thread says
// each tick how loud each drone is; a motor not told for a quarter of a second goes quiet by itself (a pause, a loading screen,
// the game stopping), so a whine can never stay on.
#pragma once

namespace rmre5::droneaudio {

/// SOUND's DRONE row (rm::soundmix::DroneGain) and whether the game is in front (behind other windows: silent). Each tick.
void SetMix(double gain, bool front);
/// A drone's whine this tick: `which` 0 this PC's (the pilot's), 1 the partner's; `loud` 0..1 (0 silent), `throttle` 0..1.
void Motor(int which, float loud, float throttle);
/// The horn's buzz at `loud` (the partner's PC: by how far the drone is).
void Horn(float loud);
/// A crash's clatter at `loud`.
void Crash(float loud);
/// The blast's boom at `loud`.
void Boom(float loud);
/// SOUND's DRONE row's sample after a step: the whine rising and falling for a second and a half.
void Sample();

}  // namespace rmre5::droneaudio
