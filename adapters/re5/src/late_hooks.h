#pragma once

// Our hooks on functions another mod checks before it hooks (shared_hooks.h: RE5 Photo Mode, Enhanced Movement): made at
// once like every other, or, with such a mod loaded, kept until it has checked and made after (ApplyLate).

#include <MinHook.h>

#include <cstdint>
#include <string>

namespace rmre5::latehooks {

/// MH_CreateHook and MH_QueueEnableHook now (the first batch), or kept for ApplyLate when a loaded mod checks `target`.
/// `what` names it in the log. Optional startup storage `lateFailure` must live through ApplyLate.
/// A group can share a flag to stay inactive if any deferred hook fails.
MH_STATUS Queue(std::uintptr_t target, void* detour, void** original, const char* what, bool* lateFailure = nullptr);
/// Whether hooks are being kept for later (a checking mod is loaded).
bool Waiting();
/// From the startup thread after the first batch: waits until each loaded mod that checks a kept hook has checked (its log,
/// each deadline measured from the start of the wait), then makes, enables and applies the kept hooks in one batch.
void ApplyLate();
/// The log a loaded module writes beside itself (`logName`), as written since this process started ("" when the module is
/// not loaded, the file is older or unreadable).
std::string ModuleLog(const wchar_t* module, const wchar_t* logName);

}  // namespace rmre5::latehooks
