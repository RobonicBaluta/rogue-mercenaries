#pragma once

#include <windows.h>

#include <d3d9.h>

#include <filesystem>
#include <string>

// The night's sky (desk visibility-during-night): while the arena is in a look of configs/look_skies.json (night), the
// stage's own sky pictures are drawn again in memory from Desperate Escape's night sky (night_sky_math.h), and given back
// when the look goes. Nothing on disk changes. Solo, split screen and online alike: both PCs know the arena's look
// (map_look_drive.inc) and dress their own stage.
namespace rmre5::nightsky {

/// Where look_skies.json is (the mod's configs) and the game (its nativePC_MT\Image\Archive); read when first wanted.
void SetDirectories(const std::filesystem::path& configDir, const std::filesystem::path& gameDir);
/// The look the arena is in now (economy.json map_looks' id; "" none, the match over): its sky pictures night, the others
/// the game's own.
void Want(const std::string& look);
/// The render thread, each frame (the overlay's): the sky pictures the stage has loaded made night, or given back.
void OnDraw(IDirect3DDevice9* device);

}  // namespace rmre5::nightsky
