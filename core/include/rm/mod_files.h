// A third-party mod's files the adapter reads from RogueMercenaries\mods in place of the game's (the supported mods,
// 2026-11-08): a skin's costume (SkinDef::mod) or a unique gun's look (NamedWeaponDef::mod; the user, 2026-12-01: "I don't
// want to overwrite the weapons ... make uniques with their stats, new weapon as a pack"). The player gets the mod from its
// creator's page and unzips it into the mods folder; nothing in the game folder is written.
#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace rm {

struct SkinModFile {
    std::string name;       // the archive's file name ("uPl05ExcellaNormal.arc", under nativePC_MT\Image\Archive)
    std::int64_t size = 0;  // its size in the supported version (0: any)
    std::vector<std::int64_t> sizes;  // or one of these (a mod's variants of the file)
    /// Entries of the archive the game must not load, by their names in it: a leftover of the mod's that names another
    /// costume's textures (Claire Ultimate II's pl2100x, 2026-12-01). The game reads a copy of the player's file without
    /// them, made when the game starts (rm::fx::DropArchiveEntries; nothing of the mod's ships, its own file stays as it is).
    std::vector<std::string> drop;
    /// Entries of the archive the costume slot's class asks for under another name (2026-12-18, Discord "Jacket Leon has
    /// the wrong voice", brody): Leon Definitive Edition's Jacket (uPl00ChrisCos2.arc) carries its motion sounds as
    /// "sound\se\pl\se_pl00" (DSC's, the Normal slot's name), while the Cos2 class asks for "sound\se\pl\se_pl0006" and
    /// read the game's loose file instead: the one way its sounds differ from DSC's, whose voice is right. The game reads a
    /// copy of the player's file with the entry renamed (rm::fx::RenameArchiveEntries, beside `drop`'s), made when the game
    /// starts.
    struct Rename {
        std::string from;  // the entry's name in the archive
        std::string type;  // its resource type ("rSoundMotionSe")
        std::string to;    // the name the class asks for
    };
    std::vector<Rename> rename;
    [[nodiscard]] bool Accepts(std::int64_t bytes) const {
        if (!sizes.empty()) return std::find(sizes.begin(), sizes.end(), bytes) != sizes.end();
        return size <= 0 || bytes == size;
    }
};

/// The mod's own picture for the SKINS screen, read from the player's copy of the mod (never
/// shipped): a texture entry of one of its archives, or a region of an image it comes with.
struct SkinModPortrait {
    std::string file;   // its name in the mod's folder ("Merce2Resource.arc", "A.jpg"), or the end of its path ("Leon dsc\\kreedpic.jpg")
    std::string entry;  // an archive's texture entry ("id\jpn\merce_dc\versus_22_360_NOMIP_BM"); empty: an image
    std::vector<int> crop;  // an image's x, y, width, height (empty: all of it)
};

struct SkinMod {
    std::string name;    // the mod's title on its page
    std::string author;  // its creator (empty: unknown)
    std::string url;     // its page (https://www.nexusmods.com/...)
    /// The file to get on its page's Files tab, with its version ("Chris Western Gunslinger, version 1.1.2"; the user,
    /// 2026-12-01: "people download the incorrect version of mods sometimes, can we specify?"). Empty: its main file.
    std::string download;
    std::vector<SkinModFile> files;
    /// Folders of new files the costume asks for (its voice lines), under nativePC_MT
    /// ("sound\\bgm\\oto\\emo_voice\\mod\\leon"): read from the mod's copy, and required (a file the
    /// game cannot find ends it).
    std::vector<std::string> folders;
    std::optional<SkinModPortrait> portrait;
    /// The folder the package makes for its download (the user, 2026-12-01: "a clear way for people to add the mods, the
    /// weapon ones too, maybe with already created directories where they only have to drop the zips? and some info"):
    /// mods\Skins\<drop_folder> for a skin's, mods\Weapons\<drop_folder> for a gun's, a note in it saying what to get
    /// (scripts/mod_folders.py). A download dropped there is unpacked there; its files are found anywhere in the mods folder.
    /// Mods that share a download share it.
    std::string drop_folder;
};

}  // namespace rm
