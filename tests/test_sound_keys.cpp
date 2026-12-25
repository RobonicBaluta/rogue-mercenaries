// MOD SETTINGS' SOUND and KEYS tabs (core/include/rm/sound_mix.h, rm/key_binds.h; desk add-options-for-sound-in-game-in-the-
// rog, the user's workshop answers, 2026-12-22): rows that only turn down, MASTER on everything, the dip under a voice, the
// mod's songs quiet behind other windows; the keys' defaults, the swaps, the game's keys asked about, the form's 1-4 shared
// with the bag, the keys that can't be picked.
#include <catch_amalgamated.hpp>

#include <cmath>

#include "rm/key_binds.h"
#include "rm/sound_mix.h"
#include "rm/voices.h"

namespace sm = rm::soundmix;
namespace kb = rm::keybinds;

TEST_CASE("sound: at the top step every sound is as loud as before, OFF is silent, MASTER is on all of them", "[sound]") {
    const sm::Levels top;
    CHECK(sm::GameScale(top.effects, top.master) == 1.0f);
    CHECK(sm::GameMusicScale(top, 1.0f, 1.0f) == 1.0f);
    CHECK(sm::SongMix(top, 1.0f, true) == 1.0f);
    // Wesker's calls: 8 by default, about the 0.85 they always had.
    CHECK(std::abs(sm::StyleGain(top) - 0.85) < 0.02);
    CHECK(sm::VoiceGain(rm::voices::kVolumeDefault, 10) == rm::voices::VolumeGain(rm::voices::kVolumeDefault));

    CHECK(sm::GameScale(0, 10) == 0.0f);
    CHECK(sm::GameScale(10, 0) == 0.0f);
    CHECK(sm::GameScale(5, 10) == 0.5f);
    CHECK(sm::GameScale(5, 5) == 0.25f);
    sm::Levels quiet;
    quiet.master = 5;
    CHECK(sm::StyleGain(quiet) == Catch::Approx(sm::StyleGain(top) * 0.5));
    CHECK(sm::CueGain(quiet) == Catch::Approx(sm::CueGain(top) * 0.5));
    CHECK(sm::DroneGain(top) == rm::voices::VolumeGain(7));  // DRONE comes at 7, as CUES
    CHECK(sm::DroneGain(quiet) == Catch::Approx(sm::DroneGain(top) * 0.5));
    CHECK(sm::VoiceGain(7, 5) == Catch::Approx(rm::voices::VolumeGain(7) * 0.5));
    quiet.master = 0;
    CHECK(sm::SongMix(quiet, 1.0f, true) == 0.0f);
    CHECK(sm::StyleGain(quiet) == 0.0);

    // Never past the top, never under OFF.
    CHECK(sm::Clamp(14) == 10);
    CHECK(sm::Clamp(-3) == 0);
    CHECK(sm::GameScale(30, 30) == 1.0f);
}

TEST_CASE("sound: the game's music goes with the shop songs' fade and the dip; the mod's songs stop behind other windows", "[sound]") {
    sm::Levels l;
    l.music = 6;
    CHECK(sm::GameMusicScale(l, 0.0f, 1.0f) == 0.0f);  // a shop song: the game's music out
    CHECK(sm::GameMusicScale(l, 0.5f, 1.0f) == Catch::Approx(0.3f));
    CHECK(sm::GameMusicScale(l, 1.0f, sm::kDip) == Catch::Approx(0.3f));
    CHECK(sm::SongMix(l, 1.0f, false) == 0.0f);
    CHECK(sm::SongMix(l, sm::kDip, true) == Catch::Approx(0.3f));
}

TEST_CASE("sound: the music dips to half while a voice speaks and comes back after, in kDipSeconds", "[sound]") {
    float dip = 1.0f;
    dip = sm::StepDip(dip, true, sm::kDipSeconds / 2);
    CHECK(dip == Catch::Approx(0.75f));
    dip = sm::StepDip(dip, true, 10.0);
    CHECK(dip == sm::kDip);
    dip = sm::StepDip(dip, false, sm::kDipSeconds / 2);
    CHECK(dip == Catch::Approx(0.75f));
    dip = sm::StepDip(dip, false, 10.0);
    CHECK(dip == 1.0f);
    CHECK(sm::StepDip(1.0f, false, 0.016) == 1.0f);
    CHECK(sm::StepDip(7.0f, false, 0.0) == 1.0f);  // a wild value is kept in range
}

TEST_CASE("sound: the rows' saved names, the cues' files", "[sound]") {
    CHECK(sm::kFields.size() == 9);
    CHECK(sm::kFields[8].key == "sound_drone");
    CHECK(sm::kFields[0].key == "sound_master");
    sm::Levels l;
    l.*(sm::kFields[6].level) = 3;
    CHECK(l.style == 3);
    CHECK(sm::CueId(sm::Cue::SkillReady) == "skill_ready");
    CHECK(sm::CueId(sm::Cue::LastEnemy) == "last_enemy");
    CHECK(sm::CueId(sm::Cue::Hourglass) == "hourglass");
    CHECK(sm::CueId(sm::Cue::Curse) == "curse");
}

TEST_CASE("keys: the defaults are the mod's keys as they were, each id read back", "[keys]") {
    const kb::Keys k = kb::Defaults();
    CHECK(k.key[static_cast<int>(kb::Bind::Skill)] == 0x10);    // Q
    CHECK(k.key[static_cast<int>(kb::Bind::Second)] == 0x2D);   // X
    CHECK(k.key[static_cast<int>(kb::Bind::Third)] == 0x2E);    // C
    CHECK(k.key[static_cast<int>(kb::Bind::Fourth)] == 0x2F);   // V
    CHECK(k.key[static_cast<int>(kb::Bind::Form1)] == 0x02);    // 1
    CHECK(k.key[static_cast<int>(kb::Bind::Form4)] == 0x05);    // 4
    CHECK(k.key[static_cast<int>(kb::Bind::Taunt)] == 0x14);    // T
    CHECK(k.key[static_cast<int>(kb::Bind::Scope)] == 0x2C);    // Z
    CHECK(k.key[static_cast<int>(kb::Bind::RunCard)] == 0x41);  // F7
    CHECK(k.pad[static_cast<int>(kb::Bind::Skill)] == "RB");
    CHECK(k.pad[static_cast<int>(kb::Bind::Fourth)] == "B");
    CHECK(k.pad[static_cast<int>(kb::Bind::Form3)] == "B");     // shared with FOURTH: never at the same moment
    CHECK(k.pad[static_cast<int>(kb::Bind::Taunt)].empty());
    CHECK_FALSE(kb::ModClash(k).has_value());
    for (int i = 0; i < kb::kBindCount; ++i) {
        const auto b = static_cast<kb::Bind>(i);
        CHECK(kb::FromId(kb::Id(b)) == b);
        CHECK_FALSE(kb::Name(b).empty());
    }
    CHECK_FALSE(kb::FromId("jump").has_value());
}

TEST_CASE("keys: a key another of the mod's has swaps with it; FOURTH and the form's attacks never meet", "[keys]") {
    kb::Keys k = kb::Defaults();
    // SKILL on X: SECOND SPECIAL takes Q.
    const kb::Check c = kb::CheckKey(k, kb::Bind::Skill, 0x2D, {});
    CHECK(c.kind == kb::Clash::Mod);
    CHECK(c.other == kb::Bind::Second);
    const auto swapped = kb::AssignKey(k, kb::Bind::Skill, 0x2D);
    REQUIRE(swapped.size() == 1);
    CHECK(swapped[0] == kb::Bind::Second);
    CHECK(k.key[static_cast<int>(kb::Bind::Skill)] == 0x2D);
    CHECK(k.key[static_cast<int>(kb::Bind::Second)] == 0x10);
    CHECK_FALSE(kb::ModClash(k).has_value());

    // FOURTH on 1 (FORM ATTACK 1's): they never fight together, so no swap and no clash.
    CHECK(kb::CheckKey(k, kb::Bind::Fourth, 0x02, {}).kind == kb::Clash::None);
    CHECK(kb::AssignKey(k, kb::Bind::Fourth, 0x02).empty());
    CHECK(k.key[static_cast<int>(kb::Bind::Form1)] == 0x02);
    CHECK_FALSE(kb::ModClash(k).has_value());
    // SKILL on 1 then swaps with both FORM ATTACK 1 and FOURTH (each is wanted with SKILL), and they share X after.
    const auto both = kb::AssignKey(k, kb::Bind::Skill, 0x02);
    CHECK(both.size() == 2);
    CHECK(k.key[static_cast<int>(kb::Bind::Form1)] == 0x2D);
    CHECK(k.key[static_cast<int>(kb::Bind::Fourth)] == 0x2D);
    CHECK_FALSE(kb::ModClash(k).has_value());

    // The same key again: nothing moves.
    CHECK(kb::AssignKey(k, kb::Bind::Skill, 0x02).empty());
}

TEST_CASE("keys: the controller's combos are LB + one of seven, each taken once; fixed pads stay", "[keys]") {
    kb::Keys k = kb::Defaults();
    // SKILL on LB + A: FORM ATTACK 1 takes LB + RB.
    const auto swapped = kb::AssignPad(k, kb::Bind::Skill, "A");
    REQUIRE(swapped.size() == 1);
    CHECK(swapped[0] == kb::Bind::Form1);
    CHECK(k.pad[static_cast<int>(kb::Bind::Skill)] == "A");
    CHECK(k.pad[static_cast<int>(kb::Bind::Form1)] == "RB");
    // SECOND on LB + B: both FOURTH and FORM ATTACK 3 had it; both take LB + R3 (they never meet each other).
    const auto two = kb::AssignPad(k, kb::Bind::Second, "B");
    CHECK(two.size() == 2);
    CHECK(k.pad[static_cast<int>(kb::Bind::Fourth)] == "RS");
    CHECK(k.pad[static_cast<int>(kb::Bind::Form3)] == "RS");
    CHECK_FALSE(kb::ModClash(k).has_value());
    // Not a button of the list, or a fixed pad: nothing.
    CHECK(kb::AssignPad(k, kb::Bind::Skill, "START").empty());
    CHECK(kb::AssignPad(k, kb::Bind::Taunt, "A").empty());
    CHECK(k.pad[static_cast<int>(kb::Bind::Taunt)].empty());
}

TEST_CASE("keys: a game key is asked about, the bag's under a form's attack is shared, a kept one shows", "[keys]") {
    const std::vector<kb::GameKey> game = {{0x13, "RELOAD", false}, {0x02, "BAG 1", true}, {0x03, "BAG 2", true}, {0x12, "ACTION", false}};
    kb::Keys k = kb::Defaults();
    const kb::Check reload = kb::CheckKey(k, kb::Bind::Skill, 0x13, game);
    CHECK(reload.kind == kb::Clash::Game);
    CHECK(reload.action == "RELOAD");
    // The form's attacks on the bag's keys: shared, not a clash.
    const kb::Check bag = kb::CheckKey(k, kb::Bind::Form2, 0x03, game);
    CHECK(bag.kind == kb::Clash::Shared);
    CHECK(bag.action == "BAG 2");
    CHECK(kb::GameClashes(k, game).empty());
    // But SKILL on a bag key is a clash, and once kept it shows.
    CHECK(kb::CheckKey(k, kb::Bind::Skill, 0x03, game).kind == kb::Clash::Mod);  // FORM ATTACK 2 has it first: the mod's swap
    CHECK(kb::CheckKey(k, kb::Bind::Taunt, 0x12, game).kind == kb::Clash::Game);
    kb::AssignKey(k, kb::Bind::Taunt, 0x12);
    const auto kept = kb::GameClashes(k, game);
    REQUIRE(kept.size() == 1);
    CHECK(kept[0] == kb::Bind::Taunt);
}

TEST_CASE("keys: Esc, Enter, Windows, Alt and Print Screen can't be picked; the mouse's three can", "[keys]") {
    for (const int code : {0x01, 0x1C, 0x9C, 0xDB, 0xDC, 0x38, 0xB8, 0xB7, 0, 0x100, 0x200}) {
        CHECK_FALSE(kb::Pickable(code));
        CHECK_FALSE(kb::Refused(code).empty());
    }
    for (const int code : {0x10, 0x2D, 0x02, 0x41, 0x39, 0x1D, kb::kMouseMiddle, kb::kMouse4, kb::kMouse5}) {
        CHECK(kb::Pickable(code));
    }
    CHECK(kb::Refused(0x01) == "ESC");
}

TEST_CASE("keys: two of the mod's keys on one (an adapter.json written by hand) are found", "[keys]") {
    kb::Keys k = kb::Defaults();
    k.key[static_cast<int>(kb::Bind::Taunt)] = 0x10;  // T on Q
    const auto clash = kb::ModClash(k);
    REQUIRE(clash.has_value());
    CHECK(clash->first == kb::Bind::Skill);
    CHECK(clash->second == kb::Bind::Taunt);
    k = kb::Defaults();
    k.pad[static_cast<int>(kb::Bind::Third)] = "RB";
    CHECK(kb::ModClash(k).has_value());
}

TEST_CASE("keys: the camera's while down online meet only each other and RUN CARD; the game's keys are not asked", "[keys]") {
    kb::Keys k = kb::Defaults();
    CHECK(k.key[static_cast<int>(kb::Bind::DroneSwitch)] == 0x21);  // F
    CHECK(k.key[static_cast<int>(kb::Bind::DronePing)] == 0x12);    // E
    CHECK(k.key[static_cast<int>(kb::Bind::DroneUp)] == 0x39);      // Space
    CHECK(k.key[static_cast<int>(kb::Bind::DroneDown)] == 0x1D);    // Ctrl
    CHECK(k.key[static_cast<int>(kb::Bind::DroneFast)] == 0x2A);    // Shift
    CHECK(k.key[static_cast<int>(kb::Bind::DroneMode)] == 0x13);    // R
    CHECK(k.key[static_cast<int>(kb::Bind::DroneFlip)] == 0x10);    // Q (SKILL's too: never wanted together)
    CHECK(k.key[static_cast<int>(kb::Bind::DroneHorn)] == 0x23);    // H
    CHECK(kb::FromId("drone_mode") == kb::Bind::DroneMode);
    CHECK(kb::FromId("drone_horn") == kb::Bind::DroneHorn);
    for (int i = static_cast<int>(kb::Bind::DroneSwitch); i < kb::kBindCount; ++i) {
        const auto b = static_cast<kb::Bind>(i);
        CHECK(kb::IsDrone(b));
        CHECK(kb::PadFixed(b));
        CHECK(k.pad[static_cast<std::size_t>(i)].empty());
    }
    CHECK_FALSE(kb::IsDrone(kb::Bind::RunCard));
    // RE5's ACTION on F and its run on Shift: never asked, never a "!" (the game's keys do nothing while down).
    const std::vector<kb::GameKey> game = {{0x21, "ACTION", false}, {0x2A, "RUN", false}, {0x12, "ITEM MENU", false}};
    CHECK(kb::CheckKey(k, kb::Bind::DronePing, 0x2A, game).kind == kb::Clash::Mod);  // DRONE FASTER has Shift: the mod's swap
    CHECK(kb::CheckKey(k, kb::Bind::DroneSwitch, 0x26, {{0x26, "RELOAD", false}}).kind == kb::Clash::None);
    CHECK(kb::GameClashes(k, game).empty());
    // But RE5's move keys fly the drone: PING on W asks first, and DRONE UP kept on W is a "!".
    const std::vector<kb::GameKey> moves = {{0x11, "MOVE FORWARD", false, true}, {0x1E, "TURN LEFT", false, true}, {0x21, "ACTION", false}};
    const kb::Check onW = kb::CheckKey(k, kb::Bind::DronePing, 0x11, moves);
    CHECK(onW.kind == kb::Clash::Game);
    CHECK(onW.action == "MOVE FORWARD");
    CHECK(kb::CheckKey(k, kb::Bind::DroneSwitch, 0x21, moves).kind == kb::Clash::None);  // F is RE5's ACTION: nothing
    kb::Keys onMove = k;
    onMove.key[static_cast<int>(kb::Bind::DroneUp)] = 0x1E;
    CHECK(kb::GameClashes(onMove, moves) == std::vector<kb::Bind>{kb::Bind::DroneUp});
    // SKILL on F: no swap with SWITCH CAMERA (never wanted together), and no clash between them.
    CHECK(kb::AssignKey(k, kb::Bind::Skill, 0x21).empty());
    CHECK(k.key[static_cast<int>(kb::Bind::DroneSwitch)] == 0x21);
    CHECK_FALSE(kb::ModClash(k).has_value());
    // PING on Space: DRONE UP takes E.
    const auto swapped = kb::AssignKey(k, kb::Bind::DronePing, 0x39);
    REQUIRE(swapped.size() == 1);
    CHECK(swapped[0] == kb::Bind::DroneUp);
    CHECK(k.key[static_cast<int>(kb::Bind::DroneUp)] == 0x12);
    // SWITCH CAMERA on F7: RUN CARD (open while down too) takes F.
    k = kb::Defaults();
    const auto card = kb::AssignKey(k, kb::Bind::DroneSwitch, 0x41);
    REQUIRE(card.size() == 1);
    CHECK(card[0] == kb::Bind::RunCard);
    CHECK_FALSE(kb::ModClash(k).has_value());
    // Their pads are fixed (Y, A, RT, LT, LB): no combo to pick.
    CHECK(kb::AssignPad(k, kb::Bind::DronePing, "B").empty());
}
