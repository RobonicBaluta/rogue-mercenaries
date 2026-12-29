#pragma once

#include <filesystem>
#include <string>

#include "rm/crates.h"
#include "settings.h"

// A stage clear pose's motion list (rm/crates.h Pose; the Credits Shop and Crate workshop, 2026-12-27): <data>\generated\pose\
// <rm::crates::PoseArchiveName>.arc, its one list copied from the player's own copy of the game's archive of it
// (nativePC_MT\Image\Archive\<Pose::archive>.arc, read, never written) under rm::crates::PoseListPath, on a thread of its own the
// first time a pose is worn here (this player's, or the online partner's), kept while that file is unchanged. The game reads
// it as Image\Archive\rmPose_<id>.arc (a file redirect) with a run's loads; the clear pose binds the list and plays its motion.
namespace rmre5::posepack {

/// Asks for the pose's archive: at once when built before from the same file, else on a thread of its own. Asking again is nothing.
void Request(const Paths& paths, const rm::crates::Pose& pose);
/// The archive once it is there; empty before, or when it could not be built (said in the log once). Taunts borrowed from one
/// list share one archive (rm::crates::PoseArchiveName).
std::filesystem::path Ready(const rm::crates::Pose& pose);

}  // namespace rmre5::posepack
