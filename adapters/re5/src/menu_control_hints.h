#pragma once

#include <string>

namespace rmre5::menucontrols {
enum class Device { Unknown, Pad, Keyboard, Mouse };

// RE5 supplies the meaning of a press (confirm/back), while XInput or Windows
// supplies its physical label. Rebinding invalidates previously observed labels.
struct Hints {
    unsigned confirmMask = 0, backMask = 0;
    Device device = Device::Unknown;
    std::string padConfirm, padBack, keyConfirm, keyBack;

    void UpdateMasks(unsigned confirm, unsigned back) {
        if (confirm == confirmMask && back == backMask) return;
        confirmMask = confirm;
        backMask = back;
        padConfirm.clear();
        padBack.clear();
        keyConfirm.clear();
        keyBack.clear();
    }

    void Press(Device source, bool confirm, const char* physical) {
        device = source;
        if (source == Device::Pad) (confirm ? padConfirm : padBack) = physical;
        if (source == Device::Keyboard) (confirm ? keyConfirm : keyBack) = physical;
    }

    std::string Legend(bool select, const std::string& backAction) const {
        const std::string confirm = device == Device::Mouse ? "Click" : device == Device::Pad ? padConfirm :
                                    device == Device::Keyboard ? keyConfirm : "";
        const std::string back = device == Device::Mouse ? "Right click" : device == Device::Pad ? padBack :
                                 device == Device::Keyboard ? keyBack : "";
        std::string result;
        if (select) result = confirm.empty() ? "Confirm to select" : confirm + "  Select";
        if (!backAction.empty()) {
            if (!result.empty()) result += "      ";
            result += back.empty() ? (backAction == "Back" ? "Back" : "Back  " + backAction) : back + "  " + backAction;
        }
        return result;
    }
};
}  // namespace rmre5::menucontrols
