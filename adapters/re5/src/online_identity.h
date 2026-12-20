#pragma once

#include <filesystem>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace rmre5::online {

struct Identity {
    std::string modVersion;
    std::string adapterVersion;
    std::string configSha256;
    std::string error;

    bool valid() const { return error.empty() && !configSha256.empty(); }
};

/// Build the stable compatibility identity used by the online preflight.
/// The fingerprint covers the shared gameplay JSON files' names and texts as the rule files' fingerprints read them
/// (rm::CanonicalRuleText: CRs and a BOM out, economy.json's offline-only fan maps switch read as on), and `binary` (the adapter DLL's bytes, whatever its file is called, when given: test
/// builds share one version string, M11b A4); local adapter settings and UI art are excluded.
Identity ComputeIdentity(const std::filesystem::path& configDir, const char* modVersion, const char* adapterVersion,
                         const std::filesystem::path& binary = {});

/// SHA-256 of a bounded, canonical online catalog payload; nullopt on failure.
std::optional<std::array<std::uint8_t, 32>> HashCatalog(const std::vector<std::uint8_t>& bytes);

}  // namespace rmre5::online
