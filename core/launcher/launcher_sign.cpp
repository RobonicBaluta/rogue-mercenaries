#include "rm/launcher_sign.h"

#include <cstdlib>

extern "C" {
#include "tweetnacl.h"
// TweetNaCl's key making wants random bytes; only its signature check is used here, which needs none.
void randombytes(unsigned char*, unsigned long long) { std::abort(); }
}

namespace rm::launcher {

namespace {

bool FromHex(std::string_view hex, std::vector<unsigned char>& out) {
    if (hex.size() % 2) return false;
    out.clear();
    for (std::size_t i = 0; i < hex.size(); i += 2) {
        int v = 0;
        for (std::size_t k = 0; k < 2; ++k) {
            const char c = hex[i + k];
            const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0) return false;
            v = v * 16 + d;
        }
        out.push_back(static_cast<unsigned char>(v));
    }
    return true;
}

}  // namespace

bool VerifySignature(std::string_view message, std::string_view sigHex, std::string_view keyHex) {
    std::vector<unsigned char> sig, key;
    if (!FromHex(sigHex, sig) || sig.size() != crypto_sign_BYTES || !FromHex(keyHex, key) || key.size() != crypto_sign_PUBLICKEYBYTES)
        return false;
    // TweetNaCl checks a signed message: the signature, then the message.
    std::vector<unsigned char> signedMessage(sig.begin(), sig.end());
    signedMessage.insert(signedMessage.end(), message.begin(), message.end());
    std::vector<unsigned char> opened(signedMessage.size());
    unsigned long long openedSize = 0;
    return crypto_sign_open(opened.data(), &openedSize, signedMessage.data(), signedMessage.size(), key.data()) == 0 &&
           openedSize == message.size();
}

std::string LauncherSigned(std::string_view version, std::string_view sha256, std::uint64_t size) {
    return "RogueLauncher 1\n" + std::string(version) + "\n" + std::string(sha256) + "\n" + std::to_string(size) + "\n";
}

std::string PackSigned(std::string_view id, std::string_view folder, const std::vector<SignedFile>& files) {
    std::string out = "RoguePack 1\n" + std::string(id) + "\n" + std::string(folder) + "\n";
    for (const auto& f : files) out += f.name + "\n" + f.sha256 + "\n" + std::to_string(f.size) + "\n";
    return out;
}

}  // namespace rm::launcher
