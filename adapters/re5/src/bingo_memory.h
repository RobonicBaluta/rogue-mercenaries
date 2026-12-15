#pragma once

// Whether Project Bingo's enemies fit in the game's memory (bingo_units.cpp; desk project-bingo-re4-enemies). No Windows and
// no game memory here: the tests run it.
//
// Its archives are big and stay for the session (the mod never lets one go): zealot.arc is 83.5 MB on disk, read whole into
// one block, and unpacks to 105 MB of textures (Direct3D's) and 31 MB of models, motions and sounds (the game's Resource
// heap). In a game that may use 2 GB that heap is 210 MB and a run's stage loads alone took it to 171 (desktop-rjc1qut's logs,
// 2026-12-14): with the Zealots' 31 MB in it a later load ends in "inflate: ??? : -2" (resource_heap_plan.h). So they ask for
// the 4GB Patch, with which the heap is 360 MB; the Sisters and El Gigante come where the room measured at that moment has them.

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace rmre5::bingomemory {

/// What one part of the mod (the Zealots, the Sisters, El Gigante) takes, from its archives' own headers.
struct Needs {
    double biggestFileMb = 0;      // the biggest archive: read whole into one block, given back after
    double texturesMb = 0;         // Direct3D's, for the session
    double heapMb = 0;             // the game's Resource heap, for the session
    double biggestInHeapMb = 0;    // its biggest single resource there
    int archives = 0;              // read
};

inline constexpr std::uint32_t kTextureType = 0x241F5DEB;  // rTexture
inline constexpr std::size_t kHeaderBytes = 8;
inline constexpr std::size_t kEntryBytes = 80;  // name 64, type, packed size, size (its top three bits are flags), offset
inline constexpr double kMb = 1048576.0;

/// The entries an archive's first 8 bytes say it has; 0 when it is no archive of the game's.
inline std::size_t Entries(const std::uint8_t* head) {
    if (std::memcmp(head, "ARC\0", 4) != 0) return 0;
    std::uint16_t n = 0;
    std::memcpy(&n, head + 6, sizeof(n));
    return n <= 0xFFF ? n : 0;
}

/// Adds an archive of `fileBytes` whose header and entry table are `data` (Entries() * 80 + 8 bytes); false: not one.
inline bool Add(Needs& needs, const std::uint8_t* data, std::size_t size, std::uint64_t fileBytes) {
    const std::size_t n = size >= kHeaderBytes ? Entries(data) : 0;
    if (n == 0 || size < kHeaderBytes + n * kEntryBytes) return false;
    const double file = static_cast<double>(fileBytes) / kMb;
    if (file > needs.biggestFileMb) needs.biggestFileMb = file;
    for (std::size_t i = 0; i < n; ++i) {
        std::uint32_t type = 0, bytes = 0;
        std::memcpy(&type, data + kHeaderBytes + i * kEntryBytes + 64, sizeof(type));
        std::memcpy(&bytes, data + kHeaderBytes + i * kEntryBytes + 72, sizeof(bytes));
        const double mb = (bytes & 0x1FFFFFFFu) / kMb;
        if (type == kTextureType) {
            needs.texturesMb += mb;
        } else {
            needs.heapMb += mb;
            if (mb > needs.biggestInHeapMb) needs.biggestInHeapMb = mb;
        }
    }
    ++needs.archives;
    return true;
}

/// The room there is now.
struct Room {
    double limitMb = 0;        // what the game may use: 2048, or 4096 with the 4GB Patch
    double freeMb = 0;         // not reserved by anything
    double largestFreeMb = 0;  // its biggest piece
    double heapMb = 0;         // the Resource heap's size (0: not read)
    double heapLargestMb = 0;  // its biggest free block
    double heapPeakMb = 0;     // the most it has held this session
};

inline constexpr double kPatchedLimitMb = 3000;  // a game that may use more than 2 GB
inline constexpr double kMostInTwoGb = 100;      // a part bigger than this (unpacked) asks for the 4GB Patch
inline constexpr double kKeepFreeMb = 200;       // left for Direct3D, the driver and the other mods
inline constexpr double kKeepInHeapMb = 15;      // left in the Resource heap over the session's fullest moment

enum class Verdict { Fits, NeedsPatch, NoRoom };

/// Whether a part may ever come in a game with this limit (the run is planned by it).
inline bool Possible(const Needs& needs, double limitMb) {
    return limitMb >= kPatchedLimitMb || needs.texturesMb + needs.heapMb <= kMostInTwoGb;
}

inline Verdict Judge(const Needs& needs, const Room& room) {
    if (!Possible(needs, room.limitMb)) return Verdict::NeedsPatch;
    if (room.largestFreeMb < needs.biggestFileMb + 1) return Verdict::NoRoom;
    if (room.freeMb - needs.biggestFileMb - needs.texturesMb < kKeepFreeMb) return Verdict::NoRoom;
    if (room.heapMb > 0) {
        if (room.heapPeakMb + needs.heapMb + kKeepInHeapMb > room.heapMb) return Verdict::NoRoom;
        if (room.heapLargestMb < needs.biggestInHeapMb + 1) return Verdict::NoRoom;
    }
    return Verdict::Fits;
}

}  // namespace rmre5::bingomemory
