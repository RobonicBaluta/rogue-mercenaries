// Unpacks a RAR or 7z archive with the mod's own readers (adapters/re5/src/mod_extract.h), for tools/bugdesk: testers
// send their logs as .rar or .7z, which Windows 10's tar.exe cannot open (2026-12-06).
//     rm_unpack <archive> <folder>      exit 0 and "N files" when unpacked, 1 when the reader refused it (why on stderr),
//                                       2 for bad arguments, 3 when the file is neither RAR nor 7z
// Entry names are made safe below <folder> by the readers themselves (SafeRelative): nothing is written outside it.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "../adapters/re5/src/mod_extract.h"

int wmain(int argc, wchar_t** argv) {
    if (argc != 3) {
        std::fputs("usage: rm_unpack <archive.rar|archive.7z> <folder>\n", stderr);
        return 2;
    }
    const std::filesystem::path archive = argv[1];
    const std::filesystem::path dest = argv[2];
    char head[6] = {};
    {
        std::ifstream f(archive, std::ios::binary);
        if (!f.read(head, sizeof head)) {
            std::fputs("cannot read the archive\n", stderr);
            return 2;
        }
    }
    rmre5::modextract::Result r;
    if (std::memcmp(head, "Rar!\x1A\x07", 6) == 0) {
        r = rmre5::modextract::ExtractRar(archive, dest);
    } else if (std::memcmp(head, "7z\xBC\xAF\x27\x1C", 6) == 0) {
        r = rmre5::modextract::Extract7z(archive, dest, 512ull << 20);  // a solid block over 512 MB is not a log
    } else {
        std::fputs("not a RAR or 7z archive\n", stderr);
        return 3;
    }
    if (!r.ok) {
        std::fprintf(stderr, "%s\n", r.error.c_str());
        return 1;
    }
    std::printf("%zu files\n", r.files);
    return 0;
}
