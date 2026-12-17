#pragma once

// Rogue Launcher's signatures (roadmap a-mod-launcher): what the launcher installs is signed by tools/launcher/publish.py with
// a key that stays on the desk's PC (G:/Projects/re5modbot/rm_launcher_sign_key.pem), and checked here with its public half.
// A server reached through a name someone else controls (152-70-9-24.nip.io's DNS, the second address) can then hide versions
// or offer an older one of ours (the lists are not signed); a file it made itself is never installed. Ed25519 (TweetNaCl, third_party/tweetnacl). Its own library (rm_launcher_sign): only
// RogueLauncher.exe and the tests link it, not the game's DLL.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace rm::launcher {

/// The signing key's public half (publish.py keygen printed it, 2026-12-17). A new key leaves every launcher already out
/// there unable to update itself: keep the private one backed up with the other keys.
inline constexpr std::string_view kSignKey = "38e8302bf20819d3c213cc0002c07b0eefa21a98665e764c31eb2faec12607b2";

/// True when `sigHex` (128 hex digits) is the Ed25519 signature of `message` by `keyHex` (64 hex digits).
bool VerifySignature(std::string_view message, std::string_view sigHex, std::string_view keyHex = kSignKey);

/// The texts the launcher's exe and a weapon pack are signed as (publish.py launcher_signed and pack_signed, the same bytes).
std::string LauncherSigned(std::string_view version, std::string_view sha256, std::uint64_t size);
struct SignedFile {
    std::string name;
    std::string sha256;
    std::uint64_t size = 0;
};
std::string PackSigned(std::string_view id, std::string_view folder, const std::vector<SignedFile>& files);

}  // namespace rm::launcher
