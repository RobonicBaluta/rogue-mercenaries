// Which character and skin a player plays from what the game shows (M11b B4, 2026-11-29, the user's first online pick:
// "Every character and skin online"). Offline and online share the rule: a player class (uPl00 Chris, uPl01 Sheva, ...)
// shows its own character in any of its skins, or a mod skin (or a tester's character) worn in that class's costume
// (Leon in Chris's, Ada in Sheva's). Online it replaces the first version's two BSAA classes: the owner picks from its
// menu choice and the costume, and claims the character and skin as it claims its perks; the host checks the claim
// against the peer's actor class and runs it through the run's own gates.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rm/characters.h"
#include "rm/content.h"
#include "rm/run_controller.h"

namespace rmre5 {

// The character whose own (not mod) skins include costume slot `costume`.
inline std::string CostumeOwnerIn(const rm::Content& content, std::int64_t costume) {
    for (const rm::CharacterDef& c : content.characters()) {
        for (const rm::SkinDef& s : c.skins) {
            if (!s.mod && s.costume_index == costume) return c.id;
        }
    }
    return {};
}

// True when `characterId` in `skinId` is what a player class of `classCharacter` shows. An empty class says nothing
// (offline's lenient case); online callers refuse it first.
inline bool ClassShows(const rm::Content& content, std::string_view classCharacter, std::string_view characterId,
                       std::string_view skinId) {
    if (classCharacter.empty() || classCharacter == characterId) return true;
    const rm::CharacterDef* def = content.FindCharacter(characterId);
    const rm::SkinDef* skin = def != nullptr ? rm::FindSkin(*def, skinId) : nullptr;
    return skin != nullptr && (skin->mod || def->tester_only) && CostumeOwnerIn(content, skin->costume_index) == classCharacter;
}

struct OnlinePick {
    std::string character;
    std::string skin;
};

// What the other player's RE5 lobby seat shows when only its costume slot is known (the lobby, before the arena's startup
// sends the pick): the character whose own skin that costume is. A slot is shared (Chris BSAA's 0 is Leon's Darkside
// Chronicles skin too, S.T.A.R.S. Barry's 16 six Piers skins): the last match was taken, so a partner's Chris showed as
// Leon (the user, 2026-12-05). A slot only mod skins use names the first of them. Empty when nothing wears it.
inline OnlinePick LobbyPickForCostume(const rm::Content& content, std::int64_t costume) {
    for (const rm::CharacterDef& c : content.characters()) {
        for (const rm::SkinDef& s : c.skins) {
            if (!s.mod && s.costume_index == costume) return {c.id, s.id};
        }
    }
    for (const rm::CharacterDef& c : content.characters()) {
        for (const rm::SkinDef& s : c.skins) {
            if (s.costume_index == costume) return {c.id, s.id};
        }
    }
    return {};
}

// The local player's character and skin online: the menu's choice when the actor's class shows it, else the class's own
// skin for the costume slot the game shows (or its first). A choice the menu would not start (locked, disabled, or a mod
// skin whose files are missing) is refused, with `why`.
inline std::optional<OnlinePick> PickOnlineCharacter(const rm::Content& content, const std::vector<rm::CharacterAvailability>& menu,
                                                     std::string_view classCharacter, std::string_view chosenCharacter,
                                                     std::string_view chosenSkin, std::int64_t costume, std::string& why) {
    if (classCharacter.empty()) {
        why = "the player's class names no character";
        return std::nullopt;
    }
    OnlinePick pick;
    if (!chosenCharacter.empty() && !chosenSkin.empty() && ClassShows(content, classCharacter, chosenCharacter, chosenSkin)) {
        pick = {std::string(chosenCharacter), std::string(chosenSkin)};
    } else if (const rm::CharacterDef* def = content.FindCharacter(classCharacter)) {
        for (const rm::SkinDef& s : def->skins) {
            if (!s.mod && s.costume_index == costume) {
                pick = {def->id, s.id};
                break;
            }
        }
        for (const rm::SkinDef& s : def->skins) {
            if (pick.skin.empty() && !s.mod) pick = {def->id, s.id};
        }
    }
    if (pick.skin.empty()) {
        why = "no skin of " + std::string(classCharacter);
        return std::nullopt;
    }
    for (const rm::CharacterAvailability& c : menu) {
        if (c.id != pick.character) continue;
        if (c.gate != rm::CharacterGate::Selectable) {
            why = pick.character + (c.gate == rm::CharacterGate::Locked ? " is locked" : " is not available");
            return std::nullopt;
        }
        for (const rm::SkinAvailability& s : c.skins) {
            if (s.id != pick.skin) continue;
            if (s.gate == rm::CharacterGate::Selectable) return pick;
            why = pick.skin + (s.gate == rm::CharacterGate::Locked ? " is locked" : s.gate == rm::CharacterGate::NotInstalled ? " needs its mod" : " is not available");
            return std::nullopt;
        }
    }
    why = pick.character + " (" + pick.skin + ") is not in the menu";
    return std::nullopt;
}

// ---- The other player's pick before the arena loads (2026-12-06) ----
// The user, after a two-machine session: "I took hunk Mr Death and the other player was Leon Darkside Chronicles and we
// appeared as Chris on eachothers screen and the UI said Chris". Only RE5's costume slot crossed to the other machine (HUNK
// Mr. Death is Chris's slot 14, Leon's Darkside Chronicles skin Chris's 0), so each machine loaded that slot's own Chris and
// named him so. Each player now publishes "character/skin" in the Steam lobby (online_sessions::DriveWear) before the arena
// loads; the other machine names that pick and reads its mod skin's files from its own mods folder.

// A skin of any character, with the character it belongs to (null: none).
inline const rm::SkinDef* FindAnySkin(const rm::Content& content, std::string_view skinId, const rm::CharacterDef** owner = nullptr) {
    for (const rm::CharacterDef& c : content.characters()) {
        for (const rm::SkinDef& s : c.skins) {
            if (s.id != skinId) continue;
            if (owner != nullptr) *owner = &c;
            return &s;
        }
    }
    return nullptr;
}

// The costume slot a skin is worn in (-1: none).
inline std::int64_t SkinCostume(const rm::Content& content, std::string_view skinId) {
    const rm::CharacterDef* owner = nullptr;
    const rm::SkinDef* s = FindAnySkin(content, skinId, &owner);
    if (s == nullptr) return -1;
    return s->costume_index >= 0 ? s->costume_index : owner->costume_index;
}

// "character/skin" as the lobby carries it (empty when either is missing).
inline std::string WearText(std::string_view character, std::string_view skin) {
    if (character.empty() || skin.empty()) return {};
    return std::string(character) + "/" + std::string(skin);
}

// A lobby value as a pick: two ids of a-z, 0-9 and _, each 1..48 long, joined by one '/'. Anything else is nothing.
inline std::optional<OnlinePick> ParseWear(std::string_view text) {
    const auto slash = text.find('/');
    if (slash == std::string_view::npos) return std::nullopt;
    const std::string_view character = text.substr(0, slash), skin = text.substr(slash + 1);
    const auto id = [](std::string_view s) {
        if (s.empty() || s.size() > 48) return false;
        for (const char c : s) {
            if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
        }
        return true;
    };
    if (!id(character) || !id(skin)) return std::nullopt;
    return OnlinePick{std::string(character), std::string(skin)};
}

// The other player's pick to name and load: what they published when this content has it and it is worn in the costume slot
// RE5's lobby holds for their seat (or that slot is not known: -1), else the slot's own skin (LobbyPickForCostume).
inline OnlinePick PartnerPick(const rm::Content& content, std::string_view wear, std::int64_t partnerCostume) {
    if (const auto pick = ParseWear(wear)) {
        const rm::CharacterDef* def = content.FindCharacter(pick->character);
        if (def != nullptr && rm::FindSkin(*def, pick->skin) != nullptr &&
            (partnerCostume < 0 || SkinCostume(content, pick->skin) == partnerCostume)) return *pick;
    }
    return partnerCostume >= 0 ? LobbyPickForCostume(content, partnerCostume) : OnlinePick{};
}

// Whether this machine reads the partner's mod skin's files: a mod skin, worn in a costume slot no local skin wears (one slot
// is one model for both players there, and the local player's own look stays theirs).
inline bool PartnerSkinLoads(const rm::Content& content, const OnlinePick& partner, const std::vector<std::string>& localSkins) {
    const rm::CharacterDef* def = content.FindCharacter(partner.character);
    const rm::SkinDef* skin = def != nullptr ? rm::FindSkin(*def, partner.skin) : nullptr;
    if (skin == nullptr || !skin->mod) return false;
    const std::int64_t costume = SkinCostume(content, partner.skin);
    for (const std::string& local : localSkins) {
        if (local == partner.skin) return false;  // already worn
        if (costume >= 0 && SkinCostume(content, local) == costume) return false;
    }
    return true;
}

// ---- The partner's mod skin that came after their arena loaded (2026-12-10) ----
// The user: "Hunk was Chris STARS the first stage". On the 2026-12-09 host the guest's pick never crossed in the lobby, so the
// host's machine first heard "hunk_re2r" from the arena startup's selection exchange, 4 s after the stage had made the guest
// from costume slot 2's own Chris S.T.A.R.S. archive; the next arenas loaded with the mod's files. Each match's first look says
// whether the partner's skin was worn as its stage loaded; a skin worn later in that match's first minute came after the load
// (later in a match it is the next arena's, set during this one's results, which is in time).
struct LateLook {
    static constexpr double kWindowSeconds = 60.0;
    int generation = -1;
    double since = 0.0;
    bool wornAtStart = false;
    bool told = false;

    // True once a match, the first time the partner's skin is worn in a match that began without it.
    bool Observe(int matchGeneration, bool inMatch, bool worn, double now) {
        if (!inMatch) return false;
        if (matchGeneration != generation) {
            generation = matchGeneration;
            since = now;
            wornAtStart = worn;
            told = false;
            return false;
        }
        if (!worn || wornAtStart || told || now - since > kWindowSeconds) return false;
        told = true;
        return true;
    }
};

// What a seat's own profile holds for its character and skin, claimed by its owner like its perks: the run's online
// gates (CheckCharacter, CheckSkin, a mod skin's files) then accept that pick and nothing else.
inline void ClaimCharacter(const rm::Content& content, std::string_view character, std::string_view skin, rm::OnlineSeatContext& context) {
    context.unlocked_characters.insert(std::string(character));
    context.unlocked_characters.insert(std::string(skin));
    const rm::CharacterDef* def = content.FindCharacter(character);
    const rm::SkinDef* s = def != nullptr ? rm::FindSkin(*def, skin) : nullptr;
    if (s != nullptr && s->mod) context.installed_mod_skins.insert(std::string(skin));
}

}  // namespace rmre5
