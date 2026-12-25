// The mods folder's downloads as they are unpacked (mod.cpp's RunUnpack; a tester's report of 2026-12-02 on 0.3.4c: "the
// game's 'could not unpack' notes keep the text of the last thing it tried: it keeps saying it could not unpack the RE4 VR
// weapon pack"): what kind of archive a download is, read from its first bytes rather than its name (Jack Krauser
// Reimagined's ".rar" is a ZIP), and the line a mod's own MOD screen shows: only the downloads in that mod's folder, with
// what to do when one could not be unpacked.
#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "mod_file_scan.h"
#include "rm/common.h"

namespace rmre5::modunpack {

enum class Kind { Zip, Rar, SevenZip, Unknown };

/// By the first bytes: "PK\3\4" (or an empty ZIP's "PK\5\6"), "Rar!\x1A\x07" (RAR 4 and 5), "7z\xBC\xAF\x27\x1C".
inline Kind KindOf(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    unsigned char b[6] = {};
    in.read(reinterpret_cast<char*>(b), 6);
    const auto n = in.gcount();
    if (n >= 4 && b[0] == 'P' && b[1] == 'K' && ((b[2] == 3 && b[3] == 4) || (b[2] == 5 && b[3] == 6))) return Kind::Zip;
    if (n >= 6 && b[0] == 'R' && b[1] == 'a' && b[2] == 'r' && b[3] == '!' && b[4] == 0x1A && b[5] == 0x07) return Kind::Rar;
    if (n >= 6 && b[0] == '7' && b[1] == 'z' && b[2] == 0xBC && b[3] == 0xAF && b[4] == 0x27 && b[5] == 0x1C) return Kind::SevenZip;
    return Kind::Unknown;
}

inline const char* KindName(Kind k) {
    switch (k) {
        case Kind::Zip: return "ZIP";
        case Kind::Rar: return "RAR";
        case Kind::SevenZip: return "7z";
        default: return "unknown";
    }
}

/// A download being unpacked, or done.
struct Status {
    std::filesystem::path archive;
    bool done = false, ok = false;
    Kind kind = Kind::Unknown;
    std::string why;  // why it failed, the mod's reader's or tar's words ("" none)
};

/// What a failed download's MOD screen line says to do. The mod opens ZIP, RAR and 7z itself on every system (its own
/// readers, mod_extract.cpp, since 2026-12-02): what is left is a damaged, locked or unknown file.
inline std::string FailureText(const Status& s) {
    const std::string name = rm::PathText(s.archive.filename());
    if (s.kind == Kind::Unknown) return name + " is not a ZIP, RAR or 7z file: download it again.";
    return "Could not unpack " + name + (s.why.empty() ? std::string(".") : " (" + s.why + ").") +
           " Extract it into this folder yourself, then press CHECK AGAIN.";
}

/// The MOD screen's line for one mod's folder: the downloads in it (or below it) being unpacked, else the first that
/// failed; "" when none of its downloads is under way or failed. Another folder's never shows here.
inline std::string FolderNote(const std::vector<Status>& unpacks, const std::filesystem::path& folder) {
    for (const Status& u : unpacks) {
        if (!u.done && modfiles::IsBelowFolder(u.archive, folder)) return "Unpacking " + rm::PathText(u.archive.filename()) + "...";
    }
    for (const Status& u : unpacks) {
        if (u.done && !u.ok && modfiles::IsBelowFolder(u.archive, folder)) return FailureText(u);
    }
    return {};
}

/// A download as the mods folder's walk finds it: .zip, .7z or .rar.
inline bool IsModArchive(const std::filesystem::path& p) {
    const std::wstring ext = p.extension().wstring();
    return _wcsicmp(ext.c_str(), L".zip") == 0 || _wcsicmp(ext.c_str(), L".7z") == 0 || _wcsicmp(ext.c_str(), L".rar") == 0;
}

/// The note in a folder made from a download: which archive, its size and time (ArchiveStamp). The game unpacks an archive
/// again only when its folder's note differs; Rogue Launcher writes the same note, so the game takes its unpacking as done.
inline std::filesystem::path UnpackMarker(const std::filesystem::path& folder) { return folder / L".rm-unpacked"; }

inline std::string ArchiveStamp(const std::filesystem::path& archive) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(archive, ec);
    if (ec) return {};
    const auto time = std::filesystem::last_write_time(archive, ec).time_since_epoch().count();
    if (ec) return {};
    return "RM-MOD-UNPACK-V2\n" + rm::PathText(archive.lexically_normal()) + "\n" + std::to_string(size) + "\n" +
           std::to_string(time) + "\n";
}

/// A path as two spellings of one file compare: ASCII case folded (Windows' paths ignore case) and without a long-path
/// "\\?\" in front. Rogue Launcher spells the game's folder as Steam's files have it, the game as Windows started it.
inline std::string PathKey(std::string s) {
    if (s.rfind("\\\\?\\UNC\\", 0) == 0) s = "\\\\" + s.substr(8);
    else if (s.rfind("\\\\?\\", 0) == 0) s = s.substr(4);
    return modfiles::LowerAscii(std::move(s));
}

/// Whether a folder's .rm-unpacked note is this stamp: the same archive (its path spelled either way), size and time.
inline bool SameStamp(const std::string& note, const std::string& stamp) {
    if (note.empty() || stamp.empty()) return false;
    const auto key = [](const std::string& s) {
        const std::size_t a = s.find('\n'), b = a == std::string::npos ? a : s.find('\n', a + 1);
        if (b == std::string::npos) return s;
        return s.substr(0, a + 1) + PathKey(s.substr(a + 1, b - a - 1)) + s.substr(b);
    };
    return key(note) == key(stamp);
}

inline std::string ReadUnpackMarker(const std::filesystem::path& folder) {
    std::ifstream in(UnpackMarker(folder), std::ios::binary);
    if (!in) return {};
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

inline bool MarkerBelongsToArchive(const std::filesystem::path& folder, const std::filesystem::path& archive) {
    using modfiles::LowerAscii;
    const std::string note = ReadUnpackMarker(folder);
    if (note.empty()) return false;
    if (note.rfind("RM-MOD-UNPACK-V2\n", 0) == 0) {
        const std::size_t end = note.find('\n', 17);
        if (end == std::string::npos) return false;
        return PathKey(note.substr(17, end - 17)) == PathKey(rm::PathText(archive.lexically_normal()));
    }
    // Older releases stored only the archive's file name. Keep their extraction folders reusable.
    return LowerAscii(note) == LowerAscii(rm::PathText(archive.filename())) ||
           LowerAscii(note) == LowerAscii(rm::PathText(archive.filename()) + "\n");
}

/// Where an archive in `folder` unpacks: a folder of its name beside it, or, when one of that name is someone else's (a
/// player's own extraction), "<name> (Rogue Mercenaries)".
inline std::filesystem::path UnpackDestination(const std::filesystem::path& folder, const std::filesystem::path& archive) {
    const std::filesystem::path base = folder / archive.stem();
    std::error_code ec;
    if (!std::filesystem::exists(base, ec) || MarkerBelongsToArchive(base, archive)) return base;
    // A user may already have manually extracted the archive into a same-named folder. Preserve it and
    // keep the automatic extraction in a separate, stable folder beside it.
    const std::wstring name = archive.stem().wstring() + L" (Rogue Mercenaries)";
    for (unsigned int suffix = 0; suffix < 1000; ++suffix) {
        const std::filesystem::path candidate = folder / (suffix == 0 ? name : name + L" " + std::to_wstring(suffix + 1));
        if (!std::filesystem::exists(candidate, ec) || MarkerBelongsToArchive(candidate, archive)) return candidate;
    }
    return folder / (name + L" " + std::to_wstring(GetTickCount64()));
}

/// The unpacker's output, cut to its first non-empty line (at most 160 characters) for the log and the MOD screen.
inline std::string FirstLine(const std::string& text) {
    std::size_t start = 0;
    while (start < text.size()) {
        std::size_t end = text.find_first_of("\r\n", start);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(start, end - start);
        while (!line.empty() && (line.back() == ' ' || line.back() == '\t')) line.pop_back();
        if (!line.empty()) return line.size() > 160 ? line.substr(0, 157) + "..." : line;
        start = end + 1;
    }
    return {};
}

}  // namespace rmre5::modunpack
