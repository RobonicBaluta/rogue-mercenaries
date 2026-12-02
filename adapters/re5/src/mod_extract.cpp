// The mod's own unpacker for the mods folder's downloads (mod_extract.h).
//
// UnRAR source code may be used in any software to handle RAR archives without limitations free of charge, but cannot
// be used to develop RAR (WinRAR) compatible archiver and to re-create RAR compression algorithm, which is proprietary.
// Distribution of modified UnRAR source code in separate form or as a part of other software is permitted, provided
// that full text of this paragraph, starting from "UnRAR source code" words, is included in license, or in documentation
// if license is not available, and in source code comments of resulting package.
#include "mod_extract.h"

#include <windows.h>

#include <algorithm>
#include <cwctype>
#include <map>
#include <mutex>
#include <vector>

#include "dll.hpp"  // UnRAR's own interface (third_party/unrar)

extern "C" {
#include "7z.h"
#include "7zAlloc.h"
#include "7zCrc.h"
#include "7zFile.h"
}

namespace rmre5::modextract {

namespace {

bool DeviceName(std::wstring part) {
    const auto dot = part.find(L'.');
    if (dot != std::wstring::npos) part.resize(dot);
    for (wchar_t& c : part) c = static_cast<wchar_t>(std::towupper(c));
    static const wchar_t* kNames[] = {L"CON", L"PRN", L"AUX", L"NUL"};
    for (const wchar_t* n : kNames) {
        if (part == n) return true;
    }
    return part.size() == 4 && (part.compare(0, 3, L"COM") == 0 || part.compare(0, 3, L"LPT") == 0) && part[3] >= L'1' && part[3] <= L'9';
}

// The folders of `rel` below `dest`, made one by one in long form.
bool MakeFolders(const std::filesystem::path& dest, const std::filesystem::path& rel) {
    std::filesystem::path at = dest;
    CreateDirectoryW(LongPath(at).c_str(), nullptr);
    for (const auto& part : rel) {
        at /= part;
        if (!CreateDirectoryW(LongPath(at).c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return false;
    }
    return true;
}

HANDLE OpenOutput(const std::filesystem::path& dest, const std::filesystem::path& rel) {
    if (!MakeFolders(dest, rel.parent_path())) return INVALID_HANDLE_VALUE;
    return CreateFileW(LongPath(dest / rel).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
}

bool WriteAll(HANDLE out, const unsigned char* data, std::size_t size) {
    while (size > 0) {
        const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(size, 1u << 30));
        DWORD done = 0;
        if (!WriteFile(out, data, chunk, &done, nullptr) || done != chunk) return false;
        data += done;
        size -= done;
    }
    return true;
}

// ---- RAR ---------------------------------------------------------------------------------------------------------------

struct RarCtx {
    HANDLE out = INVALID_HANDLE_VALUE;
    bool writeFailed = false;
    bool password = false;
    bool missingPart = false;
    bool largeDict = false;
};

int CALLBACK RarCallback(UINT msg, LPARAM user, LPARAM p1, LPARAM p2) {
    auto* c = reinterpret_cast<RarCtx*>(user);
    switch (msg) {
        case UCM_PROCESSDATA:
            if (c->out == INVALID_HANDLE_VALUE) return 1;
            if (!WriteAll(c->out, reinterpret_cast<const unsigned char*>(p1), static_cast<std::size_t>(p2))) {
                c->writeFailed = true;
                return -1;
            }
            return 1;
        case UCM_NEEDPASSWORD:
        case UCM_NEEDPASSWORDW:
            c->password = true;
            return -1;
        case UCM_CHANGEVOLUME:
        case UCM_CHANGEVOLUMEW:
            if (p2 == RAR_VOL_ASK) {
                c->missingPart = true;
                return -1;
            }
            return 1;  // the next part is there: go on
        case UCM_LARGEDICT:
            c->largeDict = true;
            return 0;  // over the limit a 32-bit game can hold
        default:
            return 0;
    }
}

std::string RarError(int code, const RarCtx& c) {
    if (c.password) return "it has a password";
    if (c.missingPart) return "its next part is missing (put every part in the folder)";
    if (c.largeDict) return "it needs more memory than the game has";
    if (c.writeFailed) return "a file could not be written (is the disk full?)";
    switch (code) {
        case ERAR_NO_MEMORY: return "out of memory";
        case ERAR_BAD_DATA: return "it is damaged (download it again)";
        case ERAR_BAD_ARCHIVE: return "it is not a valid RAR file (download it again)";
        case ERAR_UNKNOWN_FORMAT: return "its RAR format is unknown";
        case ERAR_EOPEN: return "it could not be opened";
        case ERAR_ECREATE: return "a file could not be created";
        case ERAR_EREAD: return "it could not be read";
        case ERAR_EWRITE: return "a file could not be written";
        case ERAR_MISSING_PASSWORD:
        case ERAR_BAD_PASSWORD: return "it has a password";
        case ERAR_LARGE_DICT: return "it needs more memory than the game has";
        default: return "RAR error " + std::to_string(code);
    }
}

// UnRAR keeps state of its own: one archive at a time in this process.
std::mutex g_rar;

// ---- 7z ----------------------------------------------------------------------------------------------------------------

std::string SevenError(SRes r) {
    switch (r) {
        case SZ_ERROR_MEM: return "out of memory";
        case SZ_ERROR_DATA:
        case SZ_ERROR_CRC: return "it is damaged (download it again)";
        case SZ_ERROR_UNSUPPORTED: return "it uses a 7z method the mod does not read (a password, bzip2 or Deflate)";
        case SZ_ERROR_NO_ARCHIVE: return "it is not a valid 7z file (download it again)";
        case SZ_ERROR_ARCHIVE: return "it is damaged (download it again)";
        case SZ_ERROR_INPUT_EOF: return "it is cut short (download it again)";
        case SZ_ERROR_READ: return "it could not be read";
        default: return "7z error " + std::to_string(r);
    }
}

}  // namespace

std::filesystem::path SafeRelative(std::wstring_view name) {
    std::wstring text(name);
    // "\\?\" and "\\.\" prefixes, then a drive ("C:"), then leading separators.
    for (const wchar_t* prefix : {L"\\\\?\\", L"\\\\.\\", L"//?/", L"//./"}) {
        if (text.rfind(prefix, 0) == 0) text.erase(0, 4);
    }
    if (text.size() >= 2 && text[1] == L':' && std::iswalpha(text[0])) text.erase(0, 2);
    std::filesystem::path out;
    std::size_t start = 0;
    while (start <= text.size()) {
        std::size_t end = text.find_first_of(L"/\\", start);
        if (end == std::wstring::npos) end = text.size();
        std::wstring part = text.substr(start, end - start);
        start = end + 1;
        if (part.empty() || part == L".") continue;
        if (part == L"..") return {};
        for (wchar_t& c : part) {
            if (c < 0x20 || c == L'<' || c == L'>' || c == L':' || c == L'"' || c == L'|' || c == L'?' || c == L'*') c = L'_';
        }
        while (!part.empty() && (part.back() == L'.' || part.back() == L' ')) part.pop_back();
        if (part.empty()) continue;
        if (DeviceName(part)) part.insert(part.begin(), L'_');
        out /= part;
    }
    return out;
}

std::wstring LongPath(const std::filesystem::path& p) {
    std::wstring w = std::filesystem::absolute(p).lexically_normal().make_preferred().wstring();
    if (w.rfind(L"\\\\?\\", 0) == 0) return w;
    if (w.rfind(L"\\\\", 0) == 0) return L"\\\\?\\UNC\\" + w.substr(2);
    return L"\\\\?\\" + w;
}

Result ExtractRar(const std::filesystem::path& archive, const std::filesystem::path& dest, unsigned maxDictMb) {
    std::lock_guard one(g_rar);
    Result result;
    RarCtx ctx;
    std::wstring arcName = archive.wstring();
    RAROpenArchiveDataEx open{};
    open.ArcNameW = arcName.data();
    open.OpenMode = RAR_OM_EXTRACT;
    open.Callback = RarCallback;
    open.UserData = reinterpret_cast<LPARAM>(&ctx);
    open.MaxAllocate = maxDictMb;
    HANDLE h = RAROpenArchiveEx(&open);
    if (h == nullptr || open.OpenResult != ERAR_SUCCESS) {
        result.error = RarError(static_cast<int>(open.OpenResult), ctx);
        if (h != nullptr) RARCloseArchive(h);
        return result;
    }
    if ((open.Flags & ROADF_VOLUME) != 0 && (open.Flags & ROADF_FIRSTVOLUME) == 0) {
        RARCloseArchive(h);
        result.ok = true;  // a later part of a set: the first part unpacks it
        return result;
    }
    if (!MakeFolders(dest, {})) {
        RARCloseArchive(h);
        result.error = "the folder to unpack into could not be made";
        return result;
    }
    // Hard links and file copies, copied from their targets once all is out.
    std::vector<std::pair<std::filesystem::path, std::filesystem::path>> copies;
    std::vector<wchar_t> redir(4096);
    std::vector<wchar_t> nameEx(4096);
    int code = ERAR_SUCCESS;
    for (;;) {
        RARHeaderDataEx head{};
        head.RedirName = redir.data();
        head.RedirNameSize = static_cast<unsigned>(redir.size());
        head.FileNameEx = nameEx.data();
        head.FileNameExSize = static_cast<unsigned>(nameEx.size());
        code = RARReadHeaderEx(h, &head);
        if (code == ERAR_END_ARCHIVE) {
            code = ERAR_SUCCESS;
            break;
        }
        if (code != ERAR_SUCCESS) break;
        const std::filesystem::path rel = SafeRelative(nameEx[0] != 0 ? nameEx.data() : head.FileNameW);
        if (rel.empty()) {
            code = RARProcessFileW(h, RAR_SKIP, nullptr, nullptr);
            if (code != ERAR_SUCCESS) break;
            continue;
        }
        if ((head.Flags & RHDF_DIRECTORY) != 0) {
            MakeFolders(dest, rel);
            code = RARProcessFileW(h, RAR_SKIP, nullptr, nullptr);
            if (code != ERAR_SUCCESS) break;
            continue;
        }
        if (head.RedirType != 0) {
            // 4 a hard link, 5 a file copy (headers.hpp FILE_SYSTEM_REDIRECT): its target's bytes; symbolic links and
            // junctions are left out.
            if (head.RedirType == 4 || head.RedirType == 5) {
                const std::filesystem::path target = SafeRelative(redir.data());
                if (!target.empty()) copies.emplace_back(rel, target);
            }
            code = RARProcessFileW(h, RAR_SKIP, nullptr, nullptr);
            if (code != ERAR_SUCCESS) break;
            continue;
        }
        ctx.out = OpenOutput(dest, rel);
        if (ctx.out == INVALID_HANDLE_VALUE) {
            code = ERAR_ECREATE;
            break;
        }
        code = RARProcessFileW(h, RAR_TEST, nullptr, nullptr);
        CloseHandle(ctx.out);
        ctx.out = INVALID_HANDLE_VALUE;
        if (code != ERAR_SUCCESS || ctx.writeFailed) {
            DeleteFileW(LongPath(dest / rel).c_str());  // never a half-written file
            if (code == ERAR_SUCCESS) code = ERAR_EWRITE;
            break;
        }
        ++result.files;
    }
    RARCloseArchive(h);
    if (code != ERAR_SUCCESS) {
        result.error = RarError(code, ctx);
        return result;
    }
    for (const auto& [rel, target] : copies) {
        if (MakeFolders(dest, rel.parent_path()) && CopyFileW(LongPath(dest / target).c_str(), LongPath(dest / rel).c_str(), FALSE)) ++result.files;
    }
    result.ok = true;
    return result;
}

Result Extract7z(const std::filesystem::path& archive, const std::filesystem::path& dest, std::uint64_t maxBlock) {
    Result result;
    static std::once_flag crc;
    std::call_once(crc, [] { CrcGenerateTable(); });
    ISzAlloc alloc = {SzAlloc, SzFree};
    ISzAlloc allocTemp = {SzAllocTemp, SzFreeTemp};
    CFileInStream stream;
    CLookToRead2 look;
    if (InFile_OpenW(&stream.file, archive.c_str()) != 0) {
        result.error = "it could not be opened";
        return result;
    }
    FileInStream_CreateVTable(&stream);
    stream.wres = 0;
    LookToRead2_CreateVTable(&look, False);
    constexpr std::size_t kInput = std::size_t{1} << 18;
    look.buf = static_cast<Byte*>(ISzAlloc_Alloc(&alloc, kInput));
    if (look.buf == nullptr) {
        File_Close(&stream.file);
        result.error = "out of memory";
        return result;
    }
    look.bufSize = kInput;
    look.realStream = &stream.vt;
    LookToRead2_INIT(&look)
    CSzArEx db;
    SzArEx_Init(&db);
    SRes res = SzArEx_Open(&db, &look.vt, &alloc, &allocTemp);
    UInt32 blockIndex = 0xFFFFFFFF;
    Byte* outBuffer = nullptr;
    size_t outBufferSize = 0;
    std::vector<UInt16> name;
    if (res == SZ_OK && !MakeFolders(dest, {})) {
        result.error = "the folder to unpack into could not be made";
        res = SZ_ERROR_WRITE;
    }
    for (UInt32 i = 0; res == SZ_OK && i < db.NumFiles; ++i) {
        const size_t len = SzArEx_GetFileNameUtf16(&db, i, nullptr);
        name.assign(len + 1, 0);
        SzArEx_GetFileNameUtf16(&db, i, name.data());
        const std::wstring wide(reinterpret_cast<const wchar_t*>(name.data()));
        const std::filesystem::path rel = SafeRelative(wide);
        if (rel.empty()) continue;
        if (SzArEx_IsDir(&db, i)) {
            MakeFolders(dest, rel);
            continue;
        }
        const UInt32 folder = db.FileToFolder[i];
        if (folder != 0xFFFFFFFF && SzAr_GetFolderUnpackSize(&db.db, folder) > maxBlock) {
            result.error = "a block of it is bigger than the game can unpack in memory (" +
                           std::to_string(SzAr_GetFolderUnpackSize(&db.db, folder) >> 20) + " MB)";
            res = SZ_ERROR_MEM;
            break;
        }
        size_t offset = 0, size = 0;
        if (folder != 0xFFFFFFFF) {
            res = SzArEx_Extract(&db, &look.vt, i, &blockIndex, &outBuffer, &outBufferSize, &offset, &size, &alloc, &allocTemp);
            if (res != SZ_OK) break;
        }
        HANDLE out = OpenOutput(dest, rel);
        if (out == INVALID_HANDLE_VALUE) {
            result.error = "a file could not be created";
            res = SZ_ERROR_WRITE;
            break;
        }
        const bool written = WriteAll(out, outBuffer != nullptr ? outBuffer + offset : nullptr, size);
        CloseHandle(out);
        if (!written) {
            DeleteFileW(LongPath(dest / rel).c_str());
            result.error = "a file could not be written (is the disk full?)";
            res = SZ_ERROR_WRITE;
            break;
        }
        ++result.files;
    }
    ISzAlloc_Free(&alloc, outBuffer);
    SzArEx_Free(&db, &alloc);
    ISzAlloc_Free(&alloc, look.buf);
    File_Close(&stream.file);
    if (res != SZ_OK) {
        if (result.error.empty()) result.error = SevenError(res);
        return result;
    }
    result.ok = true;
    return result;
}

}  // namespace rmre5::modextract
