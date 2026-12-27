#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "rm/gun_finish.h"

struct IDirect3DDevice9;

// An element gun shows its element (the user's item 4, 2026-11-24: "modifying the items either
// textures or adding some effect and changing the item image to reflect the element"):
//  - its picture, a 102x102 cut of the item picture sheet (id\jpn\cockpit\cp05_360_NOMIP_BM, which
//    the match's inventory, its rings and the item box draw from), takes the element's colour and
//    its badge in the top right corner (configs\element_badges, scripts/element_badges.py);
//  - its model's colour maps (pawn\wp\wpNN\model\*_BM) take the element's colour.
// The colour moves each DXT block's two colours (rm/dxt.h), so the game's own detail stays; the
// badge's blocks are encoded again. Where each gun's picture sits and its model's folder:
// configs\item_pictures.json (scripts/item_pictures.py). The game's bytes go back when the run's
// guns change or the run ends; a texture the game loads again is its own again. Nothing on disk
// changes.
namespace rmre5::gunlooks {

struct Gun {
    std::uint32_t item = 0;  // the game's item (0x01NN)
    std::string element;     // rm::ElementName ("incendiary")
    bool evolved = false;
};

struct Options {
    bool pictures = true;
    bool models = true;
    float pictureTint = 0.45f;   // how far the picture's colours move to the element's
    float modelTint = 0.3f;      // the model's
    float evolvedExtra = 0.15f;  // more for an evolved element
};

/// The mod's configs folder (item_pictures.json, element_badges\); read once.
void SetDirectory(const std::filesystem::path& configDir);
void SetOptions(const Options& options);
/// Mod tick: the guns that show their element now, the first player's first (a picture two guns
/// share shows the first's). Empty: every look is the game's own.
void SetWanted(std::vector<Gun> guns);
/// An item's picture of its own (a charm's, over the treasure it stands for; configs\charms), the size of the item's cut
/// (102x102), drawn in place of the game's while wanted: a PNG of the mod's, or a picture made_pictures.h makes when the
/// game runs from the player's own item pictures and the mod's parts (named as its file would be: "uroboros_virus.png").
struct Picture {
    std::uint32_t item = 0;
    std::filesystem::path png;
};
/// The special guns' own pictures, in the treasures' cuts item_pictures.json gives them: the flamethrower's file and the
/// Samurai Edge's, made from the player's M92F picture. A run paints them; the menus show them always.
struct SpecialPicture {
    std::uint32_t item;
    const wchar_t* name;  // in configs\charms
};
inline constexpr SpecialPicture kSpecialPictures[] = {
    {0x0121, L"flamethrower.png"}, {0x0129, L"samurai_edge.png"}, {0x0112, L"samurai_edge.png"}};
/// Mod tick: the items that show a picture of their own now. Empty: none.
void SetPictures(std::vector<Picture> pictures);
/// The overlay's thread: an item's own picture for the menus, its cut of the item picture sheet (configs\item_pictures.json):
/// the game's own loaded sheet when there is one (a match's, with the run's looks and pictures painted on it), else the
/// mod's copy read from the player's archives (portraits::ItemSheet, the plain pictures). An item with a picture of its own
/// (the special guns, the run's charms) shows it: the loaded sheet's cut when it is painted there, else a texture of its own.
/// False: no picture for the item.
struct MenuPicture {
    unsigned long long texture = 0;  // ImGui texture id
    float u0 = 0.0f, v0 = 0.0f, u1 = 0.0f, v1 = 0.0f;
};
bool MenuPictureOf(IDirect3DDevice9* device, std::uint32_t item, MenuPicture& out);

/// The named guns' own pictures (the user, 2026-12-01: "the mod guns need to have their own icons"), by named gun id: the
/// ones whose mod the last scan found (mod.cpp). Each a picture file of the mod's (configs\guns, the renders of the mods'
/// models) or a name ProvidePicture gave pixels.
void SetNamedPictures(std::map<std::string, std::filesystem::path> pictures);
/// A named gun's picture now ("": none: its base gun's then).
std::filesystem::path NamedPicture(const std::string& named);
/// Pixels the mod has when the game runs, under `name` (never read from disk): a named gun's cut of its weapon mod's own
/// item picture sheet (read from the player's copy). 102x102, straight alpha RGBA row by row; replaces what was there.
void ProvidePicture(const std::filesystem::path& name, const std::vector<std::uint8_t>& rgba);
/// Where `item`'s picture sits in the item picture sheet (configs\item_pictures.json), and the sheet's entry and size;
/// false for an item with none.
struct Cut {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    std::string sheetEntry;  // "id\jpn\cockpit\cp05_360_NOMIP_BM"
    int sheetWidth = 0, sheetHeight = 0;
};
bool PictureCut(std::uint32_t item, Cut& out);
/// The item picture sheet's spare spots (2026-12-07): 102x102 cuts no item draws from, empty in the game's sheet and clear
/// of hud_names' spare boxes (configs\hud_names\hud_names.json "spares"). A unique beside its base gun shows its own picture
/// in one (research/beside.md: the HUD draws its record from there) while its base gun keeps the item's cut. Top left corners.
inline constexpr int kSpareSpots = 2;
inline constexpr int kSpareSpotXY[kSpareSpots][2] = {{772, 1628}, {876, 1628}};
inline constexpr int kSpareSpotSize = 102;
struct SparePicture {
    int spot = 0;
    std::filesystem::path png;  // a named gun's picture (NamedPicture)
    std::string element;        // its element's colours and badge ("": none)
    bool evolved = false;
};
/// Mod tick: the spare spots' pictures now. Empty: every spot the sheet's own (empty) again.
void SetSparePictures(std::vector<SparePicture> pictures);
/// Whether a loaded sheet shows spot `spot`'s wanted picture now.
bool SpareShown(int spot);
/// The season's gun finishes' pictures (the SHOP's FINISHES and WARDROBE tiles; desk card seasonal-shop): by key
/// ("finish:<item>", seasonmenus::FinishPictureKey), the gun's item and the finish's paint. Each is the player's own picture
/// of the gun (the mod's copy of the item picture sheet) painted as its model is (rm::gunfinish::PaintPicture).
struct FinishPicture {
    std::uint32_t item = 0;
    rm::gunfinish::Paint paint;
};
void SetFinishPictures(std::map<std::string, FinishPicture> pictures);
/// The Credits crate's finish pictures beside the season's ("crate:<gun>.<finish>.<pattern>.<wear>", crate_menus.h PictureKey),
/// added as they are first wanted (the crate's contents, each drop kept or drawn); SetFinishPictures leaves them.
void AddFinishPictures(const std::map<std::string, FinishPicture>& pictures);
/// The overlay's thread: a named gun's own picture for the menus (or a finish's, by its key), a whole texture; false when
/// it has none now (its base gun's then, MenuPictureOf).
bool MenuPictureOfNamed(IDirect3DDevice9* device, const std::string& named, MenuPicture& out);
/// The game's thread, in the overlay's frame: finds the textures (once a second while there is
/// something to show or put back), writes and puts back.
void OnDraw(IDirect3DDevice9* device);

}  // namespace rmre5::gunlooks
