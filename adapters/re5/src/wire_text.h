// The text the online messages carry: printable ASCII and the Naira sign (U+20A6 as UTF-8 E2 82 A6; the user,
// 2026-11-29: "Make naira the actual symbol instead of the name"), nothing else. Both machines run the same build (the
// online identity hashes the DLL), so both read it the same way.
#pragma once

#include <cstddef>
#include <string>

namespace rmre5::wiretext {

inline bool Allowed(const std::string& s) {
    for (std::size_t i = 0; i < s.size(); ++i) {
        const auto c = static_cast<unsigned char>(s[i]);
        if (c >= 0x20 && c <= 0x7E) continue;
        if (c == 0xE2 && i + 2 < s.size() && static_cast<unsigned char>(s[i + 1]) == 0x82 && static_cast<unsigned char>(s[i + 2]) == 0xA6) {
            i += 2;
            continue;
        }
        return false;
    }
    return true;
}

}  // namespace rmre5::wiretext
