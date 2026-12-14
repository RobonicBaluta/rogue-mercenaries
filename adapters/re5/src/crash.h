#pragma once

// Crash and exit diagnostics: logs fatal-class exceptions (with module and
// offset) before the game's own handlers run.

#include <filesystem>

namespace rmre5 {

// `dumpDir` (the logs folder): an unhandled exception or the game's fatal error writes crash-<time>.dmp there, a small
// minidump (threads' stacks, registers and the module list; no heap) that scripts/crash_read.py names address by address
// (the Next Improvements workshop, 2026-12-10, T1: "the crash reader first"). The three newest are kept.
void InstallCrashDiagnostics(const std::filesystem::path& dumpDir);
// Developer: logs where the game's main thread is when it stops presenting frames.
void StartHangWatchdog(bool developer);  // log only; everyone's since 2026-12-09
// Logs the message of the engine's fatal error handler (FUN_006CFEF0) before the game shows it
// and exits. Queued with the other hooks.
bool InstallFatalErrorHook();
// Marks the current thread as inside a guarded memory access so expected
// faults from SafeRead/SafeWrite are not reported.
void SetGuardedAccess(bool active);
// Marks the current thread's faults as its own to catch and report (the resource heap's start-up watch, fault_guard.h): the
// first-chance log leaves them out, so they never use up its 40 lines and it calls nothing while a system DLL's page is held.
// Returns what it was before.
bool SetQuietFaults(bool quiet);

}  // namespace rmre5
