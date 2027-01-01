#pragma once

#include "gameplay_options.h"
#include "aim_options.h"

namespace rmre5::gameplay {

void Install();
void PublishReady(bool applied);
bool ViewReady();
void SetEmHooksOff(bool disabled);
bool EmControlsMovement();
bool WalkReady();
bool TintReady();
bool SightReady();
bool AimReady();
void SyncAim(const aim::Profiles& options);
void DrawAim();
void Sync(const Options& options, Movement movement);
float ViewDegrees(std::uintptr_t camera, float base);
void ApplyTint(unsigned view, std::uintptr_t light);

}  // namespace rmre5::gameplay
