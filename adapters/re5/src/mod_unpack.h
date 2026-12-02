// The mods folder's downloads as they are unpacked (mod.cpp's RunUnpack; a tester's report of 2026-12-02 on 0.3.4c: "the
// game's 'could not unpack' notes keep the text of the last thing it tried: it keeps saying it could not unpack the RE4 VR
// weapon pack"): what kind of archive a download is, read from its first bytes rather than its name (Jack Krauser
// Reimagined's ".rar" is a ZIP), and the line a mod's own MOD screen shows: only the downloads in that mod's folder, with
// what to do when one could not be unpacked.
#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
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
    bool tarMissing = false;  // no System32\tar.exe (a Steam Deck's Proton)
    std::string why;          // the unpacker's own first line when it failed ("" none)
};

/// tar's words for a format it cannot read (Windows 10's and early Windows 11's tar.exe read ZIP, not RAR or 7z).
inline bool UnreadableFormat(const std::string& why) {
    return why.find("Unrecognized archive format") != std::string::npos || why.find("nsupported") != std::string::npos ||
           why.find("not supported") != std::string::npos;
}

/// What a failed download's MOD screen line says to do.
inline std::string FailureText(const Status& s) {
    const std::string name = rm::PathText(s.archive.filename());
    const std::string tail = " Extract it into this folder yourself, then press CHECK AGAIN.";
    if (s.kind == Kind::Unknown) return name + " is not a ZIP, RAR or 7z file: download it again.";
    if (s.kind != Kind::Zip && s.tarMissing)
        return "Could not unpack " + name + ": on a Steam Deck the mod opens ZIP files only." +
               " Extract it into this folder in Desktop Mode (Dolphin, Extract here), then press CHECK AGAIN.";
    if (s.kind != Kind::Zip && UnreadableFormat(s.why))
        return "Could not unpack " + name + ": this PC's Windows cannot open " + KindName(s.kind) + " files (7-Zip or WinRAR can)." + tail;
    return "Could not unpack " + name + (s.why.empty() ? std::string(".") : " (" + s.why + ").") + tail;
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
