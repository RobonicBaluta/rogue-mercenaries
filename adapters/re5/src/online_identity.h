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
/// The fingerprint covers the shared gameplay JSON paths and bytes, and `binary` (the adapter DLL itself, when given: test
/// builds share one version string, M11b A4); local adapter settings and UI art are excluded.
Identity ComputeIdentity(const std::filesystem::path& configDir, const char* modVersion, const char* adapterVersion,
                         const std::filesystem::path& binary = {});

/// SHA-256 of a bounded, canonical online catalog payload; nullopt on failure.
std::optional<std::array<std::uint8_t, 32>> HashCatalog(const std::vector<std::uint8_t>& bytes);

}  // namespace rmre5::online
