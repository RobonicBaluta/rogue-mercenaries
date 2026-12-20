#include "online_identity.h"

#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <limits>
#include <vector>

#include "rm/rule_files.h"

namespace rmre5::online {
namespace {

std::string Hex(const std::vector<UCHAR>& bytes) {
    static constexpr char kDigits[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(bytes.size() * 2);
    for (UCHAR byte : bytes) {
        out.push_back(kDigits[byte >> 4]);
        out.push_back(kDigits[byte & 0x0F]);
    }
    return out;
}

bool FeedU32(BCRYPT_HASH_HANDLE hash, std::uint32_t value) {
    const std::array<UCHAR, 4> bytes{
        static_cast<UCHAR>(value), static_cast<UCHAR>(value >> 8),
        static_cast<UCHAR>(value >> 16), static_cast<UCHAR>(value >> 24)};
    return BCryptHashData(hash, const_cast<PUCHAR>(bytes.data()), static_cast<ULONG>(bytes.size()), 0) >= 0;
}

bool FeedU64(BCRYPT_HASH_HANDLE hash, std::uint64_t value) {
    std::array<UCHAR, 8> bytes{};
    for (std::size_t i = 0; i < bytes.size(); ++i) bytes[i] = static_cast<UCHAR>(value >> (i * 8));
    return BCryptHashData(hash, bytes.data(), static_cast<ULONG>(bytes.size()), 0) >= 0;
}

}  // namespace

std::optional<std::array<std::uint8_t, 32>> HashCatalog(const std::vector<std::uint8_t>& bytes) {
    if (bytes.size() > std::numeric_limits<ULONG>::max()) return std::nullopt;
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    DWORD length = 0, written = 0;
    NTSTATUS status = BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
    if (status >= 0) status = BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&length),
                                               sizeof(length), &written, 0);
    std::vector<UCHAR> object(status >= 0 ? length : 0);
    if (status >= 0) status = BCryptCreateHash(algorithm, &hash, object.data(), length, nullptr, 0, 0);
    if (status >= 0 && !bytes.empty())
        status = BCryptHashData(hash, const_cast<PUCHAR>(bytes.data()), static_cast<ULONG>(bytes.size()), 0);
    std::array<std::uint8_t, 32> digest{};
    if (status >= 0) status = BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0);
    if (hash) BCryptDestroyHash(hash);
    if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    if (status < 0) return std::nullopt;
    return digest;
}

Identity ComputeIdentity(const std::filesystem::path& configDir, const char* modVersion, const char* adapterVersion,
                         const std::filesystem::path& binary) {
    Identity identity;
    identity.modVersion = modVersion ? modVersion : "unknown";
    identity.adapterVersion = adapterVersion ? adapterVersion : "unknown";

    std::error_code ec;
    if (!std::filesystem::is_directory(configDir, ec) || ec) {
        identity.error = "config folder is unavailable";
        return identity;
    }

    // Only files that define a run's shared gameplay content. adapter.* files are
    // local settings and developer presets; UI art/localization can differ safely.
    static constexpr const wchar_t* kGameplayFiles[] = {
        L"characters.json", L"economy.json", L"loadouts.json", L"maps.json",
        L"perks.json", L"routes.json", L"weapons.json",
        L"stops.json",   // "?" stops online (2026-12-09): both machines draw and settle the same stops
        L"skills.json"}; // the character skills (2026-12-10): both machines play the same skills and charges
    std::vector<std::filesystem::path> files;
    for (const wchar_t* name : kGameplayFiles) {
        const auto file = configDir / name;
        const bool exists = std::filesystem::exists(file, ec);
        if (ec) {
            identity.error = "could not read config file metadata";
            return identity;
        }
        if (!exists) continue;  // Missing optional files resolve to the same built-in defaults.
        if (!std::filesystem::is_regular_file(file, ec) || ec) {
            identity.error = "could not read config file metadata";
            return identity;
        }
        files.push_back(file);
    }
    if (files.empty()) {
        identity.error = "no JSON config files found";
        return identity;
    }
    const std::size_t configCount = files.size();
    // The adapter's own bytes: two builds that differ only in code never match.
    if (!binary.empty()) {
        if (!std::filesystem::is_regular_file(binary, ec) || ec) {
            identity.error = "could not read the adapter's own file";
            return identity;
        }
        files.push_back(binary);
    }
    if (files.size() > std::numeric_limits<std::uint32_t>::max()) {
        identity.error = "too many JSON config files";
        return identity;
    }

    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    DWORD objectLength = 0;
    DWORD resultLength = 0;
    NTSTATUS status = BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
    if (status >= 0) {
        status = BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objectLength),
                                   sizeof(objectLength), &resultLength, 0);
    }
    if (status < 0 || objectLength == 0) {
        if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
        identity.error = "SHA-256 is unavailable";
        return identity;
    }

    std::vector<UCHAR> object(objectLength);
    std::vector<UCHAR> digest(32);
    status = BCryptCreateHash(algorithm, &hash, object.data(), objectLength, nullptr, 0, 0);
    auto finish = [&] {
        if (hash) BCryptDestroyHash(hash);
        if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    };
    if (status < 0) {
        finish();
        identity.error = "could not start SHA-256";
        return identity;
    }

    auto feed = [&](const void* data, std::size_t size) {
        return size <= std::numeric_limits<ULONG>::max() && BCryptHashData(hash, reinterpret_cast<PUCHAR>(const_cast<void*>(data)),
                                                   static_cast<ULONG>(size), 0) >= 0;
    };
    const std::uint32_t count = static_cast<std::uint32_t>(files.size());
    bool ok = FeedU32(hash, count);
    std::array<char, 64 * 1024> buffer{};
    for (std::size_t i = 0; i < files.size(); ++i) {
        const auto& file = files[i];
        if (!ok) break;
        // The adapter's file under one name whatever it is installed as: Rogue Launcher's PLUGIN switch puts the same bytes in
        // plugins\RogueMercenaries.dll (or .asi) instead of dinput8.dll, and the loader may give the name in other capitals.
        const std::string relative = i < configCount ? file.filename().generic_string() : std::string("adapter");
        if (relative.size() > std::numeric_limits<std::uint32_t>::max()) {
            ok = false;
            break;
        }
        const std::uint32_t pathLength = static_cast<std::uint32_t>(relative.size());
        if (i < configCount) {
            // A config's text as the rule files' fingerprints read it (rm::CanonicalRuleText): its CRs and a BOM out, and
            // economy.json's fan maps switch read as on. Fan maps play only offline (RunController::FanMapsPlay), and Rogue
            // Launcher's FAN MAPS switch turns that line: two testers' 0.3.9j installs, one with it on, saw each other as OTHER
            // FILES and could not join (2026-12-20).
            const std::uint64_t size = std::filesystem::file_size(file, ec);
            std::ifstream input(file, std::ios::binary);
            if (ec || !input || size > (64ull << 20)) {
                ok = false;
                break;
            }
            std::string text(static_cast<std::size_t>(size), '\0');
            if (size > 0 && (!input.read(text.data(), static_cast<std::streamsize>(size)) ||
                             input.gcount() != static_cast<std::streamsize>(size))) {
                ok = false;  // a short read is no identity: never half a file's hash
                break;
            }
            const std::string canonical = rm::CanonicalRuleText(relative, text);
            if (!FeedU32(hash, pathLength) || !feed(relative.data(), relative.size()) || !FeedU64(hash, canonical.size()) ||
                !feed(canonical.data(), canonical.size())) {
                ok = false;
                break;
            }
            continue;
        }
        const std::uint64_t fileSize = std::filesystem::file_size(file, ec);
        if (ec || !FeedU32(hash, pathLength) || !feed(relative.data(), relative.size()) || !FeedU64(hash, fileSize)) {
            ok = false;
            break;
        }

        std::ifstream input(file, std::ios::binary);
        if (!input) {
            ok = false;
            break;
        }
        while (input) {
            input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
            const std::streamsize read = input.gcount();
            if (read > 0 && !feed(buffer.data(), static_cast<std::size_t>(read))) {
                ok = false;
                break;
            }
        }
        if (!input.eof()) ok = false;
    }

    if (ok) status = BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0);
    finish();
    if (!ok || status < 0) {
        identity.error = "could not hash config files";
        return identity;
    }
    identity.configSha256 = Hex(digest);
    return identity;
}

}  // namespace rmre5::online
