#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "hud_names_plan.h"

struct IDirect3DDevice9;

// The characters' own names on the HUD (the user, 2026-11-21: "Try to add the correct names of the
// characters in game"). The health rings draw "Chris" and "Sheva" from the cockpit texture
// id\<language>\cockpit\cp03 (its top left strip; layout cp_life_360(_dc)), "Jill" and "Wesker" from the item picture
// sheet id\jpn\cockpit\cp05 (2026-11-30, the user: "sherry appears as Jill") and the Reunion four's from the Gold
// edition's id\jpn\cockpit\cp26 (Barry's, which Piers wears; Mercenaries' cockpit has them since the code fix
// cockpit_layout_mode, 2026-12-07: before it their rings named nobody), whichever character wears those
// costume slots: Leon and HUNK wear Chris's, Ada, Krauser and Claire Sheva's, Sherry and Claire Jill's, Piers Barry's.
// While a run plays as one of them their name is written over the game's in that texture, in the
// same style (configs\hud_names, made by scripts/hud_names.py), and the game's bytes are put back
// when it ends. Nothing on disk changes: the loaded texture is found from the HUD objects and known
// by the bytes of its name boxes (a fingerprint per language).
//
// Two players on one base character (2026-12-06, hud_names_plan.h): the second name goes in that base's spare spot and
// that player's ring sprites, in each cockpit, show it. The inventory's tabs print each player's own name (the tab name
// hook), and the executable's text tables say the base box's name.
namespace rmre5::hudnames {

/// The folder with hud_names.json and its tiles; read once.
void SetDirectory(const std::filesystem::path& dir);

/// A player the game lists (sPlayer's slot order): the unit, its game character (the class id's), the name picture it
/// wants ("" the game's own) and its name as text ("" the game's).
struct Player {
    std::uintptr_t unit = 0;
    int character = -1;
    std::string name;
    std::string label;
};
/// Mod tick (the game's thread), twice a second: the players listed now (none outside a run's match), the cockpits the
/// texture is found from (0 when none) and the live cockpits whose ring sprites follow the plan (each checked by its class).
void SetPlayers(const std::vector<Player>& players, std::uintptr_t cockpit0, std::uintptr_t cockpit1,
                const std::vector<std::uintptr_t>& liveCockpits);
/// True when `character` has a name of its own here (name tiles, or a text name).
bool HasName(const std::string& character);
/// `character`'s name as text ("HUNK"); "" when it has none here.
std::string Label(const std::string& character);
/// Render thread (the overlay's frame): finds the textures, writes or puts back the boxes.
void OnDraw(IDirect3DDevice9* device);
/// Startup: the inventory tabs' name read (0x00A70529) hooked, so each tab prints its own player's name.
bool InstallTabHook();
/// Developer: the next search logs every texture it meets.
void Probe();
/// Developer: logs every texture within reach of `object` (a worker thread).
void ProbeFrom(std::uintptr_t object);
/// Developer (the UI lab): a PNG written into a loaded DXT5 texture the HUD uses (the first whose
/// path holds `pathPart`) at x, y (multiples of 4), on the render thread; LabRestore puts every
/// written region back.
void LabPut(const std::string& pathPart, int x, int y, const std::filesystem::path& png);
void LabRestore();

}  // namespace rmre5::hudnames
