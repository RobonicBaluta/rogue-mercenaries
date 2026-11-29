#pragma once

// Map pictures taken from the player's own game (map_picture.h): the game thread asks, the next Present saves.

#include <filesystem>

struct IDirect3DDevice9;

namespace rmre5::map_capture {

void Configure(const std::filesystem::path& dataDir);  // pictures in <data>\map_pictures
std::filesystem::path File(int stage);                 // empty before Configure
bool Has(int stage);
// Any thread: the next frame the game draws is this map's picture.
void Request(int stage);
// Present hook, before the overlay draws: a requested picture is cut from the back buffer and saved (logged).
void TakeRequested(IDirect3DDevice9* device);

}  // namespace rmre5::map_capture
