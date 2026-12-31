#pragma once

#include "gameplay_options.h"

namespace rmre5::gameplay {

void Install();
void PublishReady(bool applied);
bool ViewReady();
void SetEmHooksOff(bool disabled);
bool EmControlsMovement();
bool WalkReady();
bool TintReady();
void Sync(const Options& options, bool rogue, bool enhancedMovement);
float ViewDegrees(std::uintptr_t camera, float base);
void ApplyTint(unsigned view, std::uintptr_t light);

}  // namespace rmre5::gameplay
