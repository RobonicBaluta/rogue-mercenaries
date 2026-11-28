#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>

namespace rmre5::online_lobby {

// RE5's result list displays up to ten sorted rows. The Steam callback index is
// an index into the unfiltered results, not the cursor sent on a native join.
constexpr int kMaxRows = 10;

struct Row {
    std::array<char, 32> name{};
    std::uint8_t members = 0;
    std::uint8_t capacity = 0;
    bool operator==(const Row&) const = default;

    std::string DisplayName(int index) const {
        std::string result(name.begin(), std::find(name.begin(), name.end(), '\0'));
        for (char& ch : result) {
            if (static_cast<unsigned char>(ch) < 32 || ch == 127) ch = ' ';
        }
        if (result.find_first_not_of(' ') == std::string::npos)
            return "Rogue lobby " + std::to_string(index + 1);
        return result;
    }
};

enum class State { Hidden, Searching, Browsing, Joining };

// An empty list can be refreshed once per press. Quick Join also retries
// automatically. Share the cooldown across both sources and in-flight searches.
struct SearchRetry {
    std::uint64_t automaticAt = 0, nextAllowed = 0;
    bool buttonHeld = false;
    bool Due(bool empty, bool quick, bool button, bool clicked, std::uint64_t now) {
        const bool manual = (button && !buttonHeld) || clicked;
        buttonHeld = button;
        if (!empty) {
            automaticAt = 0;
            return false;
        }
        if (!automaticAt) automaticAt = now + 5000;
        if (now < nextAllowed || (!manual && (!quick || now < automaticAt))) return false;
        nextAllowed = automaticAt = now + 5000;
        return true;
    }
};

struct Browser {
    State state = State::Hidden;
    std::uint64_t revision = 0;
    int count = 0;
    int cursor = 0;
    bool timedOut = false;
    std::array<Row, kMaxRows> rows{};
};

enum class PointerAction { Focus, Choose, Refresh, Back };

struct PointerRequest {
    std::uint64_t revision = 0;
    PointerAction action = PointerAction::Focus;
    int row = -1;
    bool Matches(const Browser& view) const {
        if (!revision || revision != view.revision || view.state != State::Browsing) return false;
        if (action == PointerAction::Back) return true;
        if (action == PointerAction::Refresh) return view.count == 0;
        return row >= 0 && row < view.count;
    }
};

inline bool CanSelect(int state, bool filtered, int count, int row) {
    return state == 3 && filtered && count > 0 && count <= kMaxRows && row >= 0 && row < count;
}

// States 5 and 10's dialog substates require a decide before RE5 releases its
// session. The common lobby flow owns the return to the Rogue menu afterwards.
inline bool ErrorDialog(int state, int substate) {
    return state == 5 || (state == 10 && (substate == 10 || substate == 20));
}

}  // namespace rmre5::online_lobby
