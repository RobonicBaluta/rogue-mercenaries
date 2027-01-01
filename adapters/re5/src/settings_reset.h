#pragma once

#include <memory>
#include "settings.h"

namespace rmre5 {

// Only the local MOD SETTINGS rows. A snapshot can outlive a visit to a child screen.
// Never roll back consents, the last partner, a voice pack from the shop or adapter-only flags.
inline void CopyMenuPreferences(Settings& to, const Settings& from) {
    to.gameplay = from.gameplay;
    to.aiming = from.aiming;
    to.sniperNormalAim = from.sniperNormalAim;
    to.hitShake = from.hitShake;
    to.hourglassSigns = from.hourglassSigns;
    to.gunsGoTo = from.gunsGoTo;
    to.hudLook = from.hudLook;
    to.hudSize = from.hudSize;
    to.splitMenuTextSize = from.splitMenuTextSize;
    to.topRightText = from.topRightText;
    to.sound = from.sound;
    to.voiceMerchantVolume = from.voiceMerchantVolume;
    to.voiceAnnouncerVolume = from.voiceAnnouncerVolume;
    to.music = from.music;
    to.musicOn = from.musicOn;
    to.musicRotation = from.musicRotation;
    to.musicOnSaved = from.musicOnSaved;
    // musicOffered records migrations already applied. Clearing it can switch a disabled tile back on.
    to.droneFlight = from.droneFlight;
    to.dronePad = from.dronePad;
    to.droneKeys = from.droneKeys;
    to.overlayKey = from.overlayKey;
    to.scopeKey = from.scopeKey;
    to.tauntKey = from.tauntKey;
    to.specialKey = from.specialKey;
    to.special2Key = from.special2Key;
    to.special3Key = from.special3Key;
    to.special4Key = from.special4Key;
    to.specialPad = from.specialPad;
    to.special2Pad = from.special2Pad;
    to.special3Pad = from.special3Pad;
    to.special4Pad = from.special4Pad;
    to.formKeys = from.formKeys;
    to.formPads = from.formPads;
    to.keysFromMenu = from.keysFromMenu;
    to.padsFromMenu = from.padsFromMenu;
    to.testGuide = from.testGuide;
}

class MenuReset {
    std::unique_ptr<Settings> saved_;
public:
    bool CanUndo() const { return saved_ != nullptr; }
    void Close() { saved_.reset(); }
    template<class Save>
    bool Apply(Settings& current, Save save) {
        const auto candidate = std::make_unique<Settings>(current);
        if (saved_) {
            CopyMenuPreferences(*candidate, *saved_);
        } else {
            const auto defaults = std::make_unique<Settings>();
            // As with RESET KEYS, override adapter.json's bindings on the next launch.
            defaults->keysFromMenu = defaults->padsFromMenu = (1u << rm::keybinds::kBindCount) - 1u;
            CopyMenuPreferences(*candidate, *defaults);
        }
        if (!save(*candidate)) return false;
        if (saved_) Close();
        else saved_ = std::make_unique<Settings>(current);
        CopyMenuPreferences(current, *candidate);
        return true;
    }
};
}  // namespace rmre5
