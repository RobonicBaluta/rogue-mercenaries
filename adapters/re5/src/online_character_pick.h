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
