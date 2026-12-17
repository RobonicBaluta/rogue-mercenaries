#pragma once

// Character portraits: the busts the game's own Mercenaries character select shows, read at
// runtime from the player's game archives (MerceResource.arc, Merce2Resource.arc; nothing of
// the game is shipped) into D3D9 textures, the first time each one is drawn (see portraits.cpp).

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "stage_pictures.h"

struct IDirect3DDevice9;

namespace rmre5::portraits {

void SetGameDirectory(const std::filesystem::path& gameDir);

struct Portrait {
    unsigned long long texture = 0;  // ImGui texture id; 0 = none
    int width = 0;
    int height = 0;
};

/// Render thread, inside the overlay's frame: the bust for a costume slot (0..17), or a mod
/// skin's picture (kModPortraitBase and up, SetModPortrait), or none if the slot has no bust or
/// its file cannot be read (logged once per slot).
Portrait Get(IDirect3DDevice9* device, int costume);

/// Render thread: a map's picture by its stage number (stage_pictures.h: the one configs/map_pictures.json names, the game's or
/// the mod's own; else a fan-made map's own, SetMapPicture; else the one the mod took from the player's game, map_picture.h), or none (texture
/// 0). Its picture lies between (u0, v0)
/// and (u1, v1), kStageAspect wide to 1 high.
struct StagePicture {
    unsigned long long texture = 0;  // ImGui texture id; 0 = none
    float u0 = 0.0f, v0 = 0.0f, u1 = 1.0f, v1 = 1.0f;
};
StagePicture Stage(IDirect3DDevice9* device, int stage);
/// At start: a fan-made map's picture by its key, an image of the mod's, and its maker's line for the picture's corner
/// ("by Cixon64"; empty: not known).
void SetMapPicture(int key, const std::filesystem::path& file, const std::string& credit);
bool HasMapPicture(int key);
const std::string& MapCredit(int key);
/// Render thread: a part of a texture in one of the player's archives (an achievement's banner or emblem, configs/
/// achievements.json's `pictures`): x0, y0, x1, y1 on a texture of width x height (a texture of another size shows the
/// same share), read once a device; none (texture 0) when it cannot be read (logged once).
StagePicture ArchivePicture(IDirect3DDevice9* device, const std::string& archive, const std::string& entry, const int rect[4], int width,
                            int height);
/// At start: each map's picture from configs/map_pictures.json (logged; a missing or bad file leaves the taken ones).
void LoadStagePictures(const std::filesystem::path& file);
constexpr float kStageAspect = kStagePictureAspect;

/// Render thread: the game's item picture sheet (`entry`, from the player's ShopResource.arc), the mod's own copy for the
/// menus when the game has none loaded; read once (a failure is logged once). 0 when it cannot be had.
unsigned long long ItemSheet(IDirect3DDevice9* device, const std::string& entry, int& width, int& height);

/// Any thread: a region of an archive's texture (its first level; DXT1 or DXT5) as straight alpha RGBA, row by row, and
/// the texture's size; false when it cannot be read. A named gun's cut of its weapon mod's own item picture sheet (2026-12-01).
bool ReadTextureRegion(const std::filesystem::path& archive, const std::string& entry, int x0, int y0, int width, int height,
                       std::vector<std::uint8_t>& rgba, int& textureWidth, int& textureHeight);

/// A supported mod's own picture, read from the player's copy of the mod (never shipped): a
/// texture entry of an archive, or a region of an image (crop x, y, width, height; empty: all).
constexpr int kModPortraitBase = 100;
struct ModPortrait {
    std::filesystem::path file;
    std::string entry;            // an archive's texture entry; empty: file is an image (WIC: jpg, png)
    std::array<int, 4> crop{};    // width 0: the whole image
};
/// Any thread: the picture shown for portrait slot `slot` (kModPortraitBase and up) from now on.
void SetModPortrait(int slot, ModPortrait source);

}  // namespace rmre5::portraits
