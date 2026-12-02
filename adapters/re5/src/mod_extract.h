#pragma once

// The mod's own unpacker for the mods folder's downloads (the user's pick on the Mod Downloads Fix page, 2026-12-02:
// "yes, build it into the mod"; https://claude.ai/artifact/Mv1ni2fGNAjAW2RttGMU7K). Windows' tar.exe opens RAR and 7z only
// on Windows 11 since its 2023 update, and a Steam Deck has no tar: RAR comes from UnRAR 7.3.2's own reader
// (third_party/unrar), 7z from the LZMA SDK 26.06's decoder (third_party/lzma). The mod writes every file itself, under
// a name made safe below the folder it unpacks into, through paths that may pass 260 characters.
//
// UnRAR source code may be used in any software to handle RAR archives without limitations free of charge, but cannot
// be used to develop RAR (WinRAR) compatible archiver and to re-create RAR compression algorithm, which is proprietary.
// Distribution of modified UnRAR source code in separate form or as a part of other software is permitted, provided
// that full text of this paragraph, starting from "UnRAR source code" words, is included in license, or in documentation
// if license is not available, and in source code comments of resulting package.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace rmre5::modextract {

struct Result {
    bool ok = false;
    std::size_t files = 0;
    std::string error;  // what went wrong, in a player's words ("" when ok)
};

/// An entry's name as a path below the folder it unpacks into: '/' and '\' both separate, a drive, a root and "." go,
/// characters Windows refuses become '_', trailing dots and spaces go, a device name (CON, NUL, COM1...) gets a '_' in
/// front. Empty when nothing is left or a part is ".." (that entry is not written).
std::filesystem::path SafeRelative(std::wstring_view name);

/// `p` as Windows' long form ("\\?\C:\..."), so paths past 260 characters open.
std::wstring LongPath(const std::filesystem::path& p);

/// A RAR archive (RAR 1.5 to 7) into `dest`: its files and folders; links are left out, a hard link or file copy is
/// copied from its target. A password, a missing next part or a dictionary over `maxDictMb` refuses it. The first part
/// of a multi-part set unpacks the set; a later part does nothing and is ok.
Result ExtractRar(const std::filesystem::path& archive, const std::filesystem::path& dest, unsigned maxDictMb = 1024);

/// A 7z archive into `dest` (LZMA, LZMA2, PPMd, BCJ, BCJ2, ARM and Delta; no password, no bzip2 or Deflate). Each solid
/// block is unpacked in memory: one over `maxBlock` bytes refuses the archive.
Result Extract7z(const std::filesystem::path& archive, const std::filesystem::path& dest, std::uint64_t maxBlock);

}  // namespace rmre5::modextract
