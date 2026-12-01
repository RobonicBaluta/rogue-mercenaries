#pragma once

// Our hooks on functions another mod checks before it hooks (shared_hooks.h: RE5 Photo Mode): made at once like every other,
// or, with that mod loaded, kept until it has checked and made after (ApplyLate).

#include <MinHook.h>

#include <cstdint>

namespace rmre5::latehooks {

/// MH_CreateHook and MH_QueueEnableHook now (the first batch), or kept for ApplyLate when a mod that checks it is loaded.
/// `what` names it in the log.
MH_STATUS Queue(std::uintptr_t target, void* detour, void** original, const char* what);
/// Whether hooks are being kept for later (a checking mod is loaded).
bool Waiting();
/// From the startup thread after the first batch: waits until the checking mod has checked (its log, at most
/// shared_hooks.h kLateHookWaitMs), then makes, enables and applies the kept hooks in one batch.
void ApplyLate();

}  // namespace rmre5::latehooks
