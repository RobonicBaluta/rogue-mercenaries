#pragma once

// adapter.json (next to the mod's configs in <game>\RogueMercenaries\).
// Missing or invalid files fall back to these defaults and log why.

#include <array>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "gun_cells.h"
#include "gameplay_options.h"
#include "aim_options.h"
#include "rm/key_binds.h"
#include "rm/sound_mix.h"
#include "hourglass_signs.h"
#include "top_right_text.h"

namespace rmre5 {

struct Paths {
    std::filesystem::path gameDir;     // folder containing re5dx9.exe and this DLL
    std::filesystem::path modDir;      // <game>\RogueMercenaries
    std::filesystem::path configDir;   // <game>\RogueMercenaries\configs
    std::filesystem::path dataDir;     // %LOCALAPPDATA%\RogueMercenaries
    std::filesystem::path logDir;      // <data>\logs
};

struct Settings {
    std::string logLevel = "info";
    int overlayKey = 0x76;  // VK_F7
    bool developerMode = false;
    // Diagnostics: log engine state every N ms (0 = off) and every hit/kill.
    int probeIntervalMs = 0;
    bool probeHits = false;
    // Silences this process' audio session; for unattended test launches.
    bool muteAudio = false;
    // Component switches for bisecting startup problems.
    bool disableInputHooks = false;
    bool disableD3d9Hooks = false;
    bool disableCombatHooks = false;
    bool disableOverlayDraw = false;
    // Scripted run with synthetic kills on a sandbox profile, for UI captures.
    bool uiDemo = false;
    // Test aids for automated play: no damage taken, extra outgoing damage.
    bool devInvulnerable = false;
    bool devOnlineLocalInvulnerable = false;  // test only the human on this machine in Rogue online
    bool devOnlineTestHydra = false; // local owner's online starting weapon, on either seat
    // dev "online_stand_in" (2026-12-21, the "Online: the next steps" workshop's T1): this machine answers the screens between
    // arenas by itself in an online run, so one player can test both seats (online_stand_in.h)
    bool devOnlineStandIn = false;
    int devOnlineTestStuck = 0;      // the host's first so many loads of an online arena never start (online_stuck.h: 1 its retry, 2 the card)
    bool devHideLabel = false;  // dev "hide_label": no status line at the top right (screenshots for the mod page)
    float devOutgoingMultiplier = 1.0f;
    float devIncomingMultiplier = 1.0f;
    // Perks granted (under normal rules) right after a run starts.
    std::vector<std::string> devGrantPerks;
    // Hooks every menu screen (uId*) to log which ones are live.
    bool devMenuProbe = false;
    // Test aids for a PC unlike the developer's: the game told it owns no Extra Content, and the
    // save's The Mercenaries row closed.
    bool devNoExtraContent = false;
    bool devMercenariesLocked = false;
    // Adds ROGUE MERCENARIES to the game's Play menu.
    bool nativeMenu = true;
    // START RUN drives the game's setup screens itself: Solo, a random stage
    // among the first stageCount, and the selected character's costume slot.
    bool directStart = true;
    int stageCount = 8;
    // Minimum native countdown during a solo or split-screen Rogue run.
    float timerHoldSeconds = 90.0f;
    // The game's Mercenaries clock and score panels during a run (off: only the mod's HUD).
    bool mercHud = false;
    // End the Mercenaries match (timer -> 0) once the arena's kill budget is met.
    bool endMatchOnClear = false;  // true: the game's time-up ends the match after every arena
    // Each route leads to a new random stage: the match is ended by the game's time-up, its
    // results screen is accepted behind a black fade, the title-flow script restarts the
    // match on the next stage and the inventory is carried over. false: one map per run.
    bool stagePerArena = true;
    // Runs also pick the campaign areas listed in maps.json (stage numbers 100 and up), loaded
    // in place of a Mercenaries stage. false: Mercenaries stages only.
    bool campaignArenas = true;
    // The SHOP's organize row opens the game's own Organize/Buy screen with the run in it (the
    // campaign save data is copied before and restored after). false: the mod's grid screen.
    bool nativeItemBox = true;
    // Every character's HUD on the right of the screen, where the game puts only Sheva's (the user, 2026-11-30: "when
    // everything is on the left our UI kinda falls apart"). Split screen keeps the game's sides. false: the game's.
    bool hudRight = true;
    // Use the game's HUD in combat. Between-arena decisions always use the Rogue menus.
    bool nativeMatchUi = true;
    // Arenas on stages listed in maps.json are run by the mod's director: the game's own
    // spawns stay off for the whole match and the run spawns exactly the enemies it counts.
    bool director = true;
    // A build's special move (M8): the keyboard key (DirectInput scancode, default Q) and the
    // controller buttons pressed together (names: A B X Y LB RB BACK START LS RS; XInput pads,
    // and DirectInput pads through the game's config.ini [JOYPAD] numbers).
    int specialKey = 0x10;
    std::vector<std::string> specialPad = {"LB", "RB"};
    // A build's second special (Wesker's burst): X, and LB held with the right stick's click (the user, 2026-11-30: option
    // A, "hold LB, then RB, R3 or L3"; both sticks together before).
    int special2Key = 0x2D;
    std::vector<std::string> special2Pad = {"LB", "RS"};
    // The third button, a charm's transformation of its own (Midnight Wesker's Uroboros): C, and LB with the left stick's
    // click. C is not checked against the game's own keys; adapter.json "special3_key_scancode" moves it.
    int special3Key = 0x2E;
    std::vector<std::string> special3Pad = {"LB", "LS"};
    // A build's fourth special (Battle Suit Jill's stream): V, and LB with B. It was the form's first button, 1 and LB + A,
    // until the user's playtest (2026-12-14: "1 is an inventory slot on keyboard", A's reload and quick turn blocked). V is
    // not checked against the game's own keys either; adapter.json "special4_key_scancode" and "special4_pad" move it.
    int special4Key = 0x2F;
    std::vector<std::string> special4Pad = {"LB", "B"};
    // The keyboard's taunt (taunt_key.h; Discord "Taunt botton not present for a timer", 2026-12-18): RE5's own is a pad's R3 + L3
    // alone, so this key (DirectInput scancode, default T) starts the game's taunt for the keyboard's player in an arena. 0: off.
    // Not checked against the game's own keys; adapter.json "taunt_key_scancode" moves it.
    int tauntKey = 0x14;
    // While transformed, four buttons more (his Uroboros attacks, slots 3..6): 1, 2, 3, 4 and LB with A, X, B, Y.
    std::vector<int> formKeys = {0x02, 0x03, 0x04, 0x05};
    std::vector<std::vector<std::string>> formPads = {{"LB", "A"}, {"LB", "X"}, {"LB", "B"}, {"LB", "Y"}};
    // Sniper rifles aim over the shoulder like any gun in a run; the scope is one button away while
    // aiming: this key (DirectInput scancode, default Z) or the right stick's click.
    bool sniperNormalAim = true;
    gameplay::Options gameplay;
    aim::Profiles aiming;
    // Split-screen menu text: 0 standard, 1 large, 2 extra large.
    int splitMenuTextSize = 1;
    // MOD SETTINGS > HUD and HUD SIZE (own_hud.h, the Custom UI workshop, 2026-12-20): the mod's own health ring, ammo and enemy
    // counter (0 ROGUE) or the game's (1 RE5), and the fight's own size (as MENU TEXT's; not set yet, MENU TEXT's value).
    int hudLook = 0;
    int hudSize = 1;
    // The everything-unlocked package: everything open, on a profile file of its own; the normal
    // progress is not read or written (rm::ProfileFileName, scripts/package_release.ps1 -Unlocked).
    bool everythingUnlocked = false;
    // The map editor (F8 in an arena, MAP EDITOR in the mod menu): adapter.json "map_editor".
    bool mapEditor = false;
    // M11b B7 (2026-11-29): online, the director may spawn every regular class of the online maps' rosters (not only the
    // Town Majini), and the routes take in the campaign areas whose enemies are other classes. On for every host since
    // 2026-12-09 (the user saw executioners, the chainsaw Majini and elites online in the test builds: "More enemy types
    // online by default"); adapter.json "online_more_enemies": false keeps the host's online runs to the Town Majini.
    bool onlineMoreEnemies = true;
    // M11b B8: real bosses at the online boss arenas, champion fights where a boss can't fight online yet (Settings::
    // onlineBosses, read live). On for every host since 2026-12-28 (desk next-things-for-online, b-public "next": the next
    // public version has them): adapter.json "online_bosses": false (or "online_more_enemies": false) leaves them out; a test
    // build's TEST BUILD row decides there.
    bool onlineBosses = true;
    // Test builds (the user's picks in the Online: What's Next workshop, 2026-12-09, T1 "beta"; test_checks.h): adapter.json
    // "test_build" (the closed-beta packages; developer_mode counts as one too). There ONLINE CO-OP's TEST BUILD row (kept in
    // the menu settings, ON by default) gives the host's online runs bosses and champion fights: onlineBosses above is then
    // adapter.json's own value (onlineBossesConfig, never changed) or that row's ON.
    bool testBuild = false;
    bool testBuildOnline = true;
    bool onlineBossesConfig = true;
    bool TestBuild() const { return testBuild || developerMode; }
    // MOD SETTINGS > SEND LOGS (T3 "auto", test builds): AUTO sends every online session's and every crash's logs by
    // themselves (after the first time's notice); OFF only when SEND LOGS NOW is pressed.
    bool sendLogsAuto = true;
    // MOD SETTINGS > TEST GUIDE (the Online: The Next Level workshop, T5 "ingame", test builds): the strip at the top of online
    // arenas that names the step to look at. ON by default; OFF hides it (YOUR ONLINE RUN after a run and ONLINE CO-OP > TESTS
    // stay).
    bool testGuide = true;
    // MOD SETTINGS > DISCORD LOBBIES (the Online: The Next Things workshop, 2026-12-19, F1 "post"; L1: "A player's first public
    // host asks before their name is posted"): "ask" (not answered yet: the next public online play asks), "name", "anon" or
    // "off" (lobby_post.h Consent). Every build: a public lobby counts on ONLINE CO-OP whatever this says.
    std::string discordLobbies = "ask";
    // The last online partner (better join, the Better join workshop 2026-12-24, quick pick "invite the last partner"): their
    // Steam id in decimal and their Steam name, kept at each online run's arena; the host's empty seat says INVITE <NAME> while
    // they are in RE5, and RB sends them a Steam invite with no overlay. "" none.
    std::string lastPartner;
    std::string lastPartnerName;
    // MOD SETTINGS > ONLINE LOGS (the same workshop's P1 "ask", public builds): "ask" (a public build's first online try of the
    // day asks HELP THE ONLINE WORK?), "always" (every online try's and session's logs go by themselves) or "off" (never
    // asked again) (online_ask.h Consent). Test builds have SEND LOGS instead.
    std::string onlineLogs = "ask";
    // M11b B6 (2026-11-30): elites and mini-bosses online, once the host's profile opens them (economy.json elites): on by
    // default; adapter.json "online_elites": false keeps them out of the host's online runs.
    bool onlineElites = true;
    // M11b B8, first step (2026-11-29): a boss arena's stage key (506 Wesker, 309 Jill, 103 Uroboros...): its boss loads with
    // every online stage on this machine (set it on both), the host's online test panel can spawn it, and both machines log
    // it every 2 s ("online boss probe:"). adapter.json "online_boss_probe"; -1 (off) by default. Developer use only.
    // 2026-12-06: with a probe the host's online run fights its boss where the bosses would be (arenas 4, 8, 12).
    // 2026-12-10: developer_mode no longer turns it on by itself (the 9 Dec tester logs): only the key or the F7 panel does.
    int onlineBossProbe = -1;
    // The host's check of its lobby partner (online_lobby_gate.h, 2026-12-10, the 9 Dec tester logs): its start waits for the
    // partner's Rogue hello and a partner without one is refused. adapter.json "online_lobby_check": false turns it off, the
    // way out if the hello is not heard between two PCs that both have the mod.
    bool onlineLobbyCheck = true;
    // The tester (characters.json tester_only: a Gatling and a rocket launcher that never run out, for
    // trying bosses and maps): listed only with adapter.json "test_character": true.
    bool testCharacter = false;
    // Project Bingo's first tests ("test_project_bingo"): the Zealots in arena 2, the Bella Sisters in 3, El Gigante at 4.
    bool testProjectBingo = false;
    // His Nightmare's test ("test_nightmare_gigante"; the Nightmare El Gigante workshop's quick path): El Gigante is the
    // Nightmare of the first boss arena (arena 4), two of them, whatever was beaten.
    bool testNightmareGigante = false;
    // Nightmare U-8's test ("test_nightmare_u8"; the Nightmare U-8 rework workshop's quick path, 2026-12-28): U-8 is the
    // Nightmare of the first boss arena (arena 4), whatever was beaten.
    bool testNightmareU8 = false;
    // Nemesis' quick test ("test_nemesis"; desk nemesis-as-a-boss): he is arena 4's boss (the first boss arena), whatever was
    // beaten, with his mod in the mods folder.
    bool testNemesis = false;
    // The info panel (the user, 2026-11-22: "a small top right panel with cool information with slick
    // icons and stuff from data that we don't see in the organic hud"): adapter.json "info_panel".
    bool infoPanel = true;
    int scopeKey = 0x2C;
    // The camera's keys while down online (desk drone-view, rm/key_binds.h DroneSwitch ... DroneFast): SWITCH CAMERA F, PING E,
    // DRONE UP Space, DRONE DOWN the left Ctrl, DRONE FASTER the left Shift; MOD SETTINGS > KEYS only (menu_settings.json).
    // The flight modes' three (desk drone-flight-modes-and-a-drone-you-can-s): DRONE MODE R, DRONE FLIP Q, DRONE HORN H.
    std::array<int, rm::keybinds::kDroneCount> droneKeys = {0x21, 0x12, 0x39, 0x1D, 0x2A, 0x13, 0x10, 0x23};
    // MOD SETTINGS > KEYS' DRONE FLIGHT (the mode the drone starts in: 0 LEVEL, 1 ANGLE, 2 ACRO; drone_flight.h) and DRONE PAD
    // (0 TRIGGER, 1 RADIO): menu_settings.json "drone_flight", "drone_pad".
    int droneFlight = 0;
    int dronePad = 0;
    // The elements' looks (2026-11-11): an effect list started on each enemy an element's proc
    // reaches, by proc kind ("burn", "ignite_around", "poison", "poison_cloud", "freeze", "shock",
    // "arc", "explode", "shatter"; "<kind>_evolved" for an evolved element's own), played only when
    // the list is in memory (engine::PlayEffect); "a|b": the first of them in memory. The defaults
    // are colour coded (the mod's own effects, rm/effects.h: the flamethrower's small flame orange
    // for fire, cyan for Cryo, green for Toxic; the stun rod's sparks for Shock), each with the
    // game's own list after it.
    std::map<std::string, std::string> elementEffects = {
        {"shock", "effect\\efl\\wp\\wp22\\wp2200|effect\\efl\\wp\\wp21\\wp21e3"},
        {"arc", "effect\\efl\\wp\\wp22\\wp2200|effect\\efl\\wp\\wp21\\wp21e3"},
        {"burn", "effect\\efl\\wp\\wp21\\wp21f3|effect\\efl\\wp\\wp21\\wp2103"},
        {"ignite_around", "effect\\efl\\wp\\wp21\\wp21f3|effect\\efl\\wp\\wp21\\wp2103"},
        {"freeze", "effect\\efl\\wp\\wp21\\wp21c3"},
        {"shatter", "effect\\efl\\wp\\wp21\\wp21c3"},
        {"poison", "effect\\efl\\wp\\wp21\\wp21d3"},
        {"poison_cloud", "effect\\efl\\wp\\wp21\\wp21d3"},
    };
    // Shock's arcs drawn as lightning between the enemies it jumps to, and from a Shock flamethrower
    // to the enemy in its flame (over the picture, where the game's camera shows them).
    bool elementArcs = true;
    // An element gun shows its element (gun_looks.h; the user's item 4, 2026-11-24): adapter.json
    // "gun_looks": {"pictures", "models": on/off; "picture_tint", "model_tint", "evolved_extra": how far
    // the colours move to the element's (0..1)}. Its effect on the gun in hand went the same day (the user:
    // "effects on weapons are too much, they obstruct visibility, just change the textures to a hue").
    bool gunPictures = true;
    bool gunModels = true;
    float gunPictureTint = 0.45f;
    float gunModelTint = 0.3f;
    float gunEvolvedExtra = 0.15f;
    // The enemies' element statuses (the user, 2026-11-24: "the element light on them is too much, just change
    // the hue to see they are still affected and that's it + the element light stays even if it doesn't do
    // anything on them anymore"): "enemy_tints" colours an enemy while it burns, freezes or is poisoned, and an
    // elite by its element (DriveEnemyTints); "element_lights" brings the old effects on them back.
    bool enemyTints = true;
    bool elementLights = false;
    // Each arena of a run plays another track: the Mercenaries theme and the battle tracks take turns
    // (music.h; 2026-11-22, the user: "cycle through the games battle themes").
    bool musicRotation = true;
    // MOD SETTINGS > MUSIC (rm/albums.h, the Rogue soundtracks, 2026-12-07): "mercenaries", "battle", "album:<id>" or
    // "everything"; empty (settings from before): musicRotation says (true the battle themes, false the theme).
    std::string music;
    // The MUSIC screen (rm/albums.h; the user's Music Menu answers, 2026-12-08): the tiles switched on (rm::music::kThemeTile,
    // kBattleTile, album ids). Until it is first changed there (musicOnSaved false) `music` above says, as tiles
    // (rm::music::SelectionFromSetting); `music` is still saved beside it for older builds.
    std::vector<std::string> musicOn;
    bool musicOnSaved = false;
    // The game tiles an update added that were switched on once beside a saved selection (rm::music::OfferNewTiles; the
    // Reunion Music answers, 2026-12-22: MERCENARIES REUNION "on, taking turns"), so one switched off stays off. A build from
    // before it rewrites menu_settings.json without it: a Reunion switched off comes on once more after such a build saved.
    std::vector<std::string> musicOffered;
    // The Enhanced Movement version the run's note told about (em_limits.h VersionId; the Enhanced Movement in runs workshop,
    // 2026-12-23: "one note at the first run with EM, and again after a new EM version"). "" never told.
    std::string emLimitsTold;
    // QOL Fixes the same (qol_limits.h): its version and the switches the note said were off ("26/10/31 0,5"). "" never told.
    std::string qolLimitsTold;
    // Voices (rm/voices.h; the Merchant and announcer workshop, 2026-12-20): the packs picked in the SHOP's VOICES tab
    // ("" the kind's starter) and MOD SETTINGS' VOICES rows, 0 (off) to 10.
    std::string voiceMerchant;
    std::string voiceAnnouncer;
    int voiceMerchantVolume = 7;
    int voiceAnnouncerVolume = 7;
    // MOD SETTINGS > SOUND (rm/sound_mix.h; the Sound and keys workshop, 2026-12-22): MASTER, MUSIC VOLUME, the game's other
    // four kinds, STYLE VOICE and CUES, 0 (off) to 10, each on top of RE5's OPTIONS.
    rm::soundmix::Levels sound;
    // MOD SETTINGS > KEYS (rm/key_binds.h): the keys changed there, by rm::keybinds::Bind (bit i), saved in menu_settings.json;
    // the rest stay adapter.json's (the workshop: "adapter.json's keys count until changed in the menu"). Their keys and
    // combos are the fields above (specialKey ... overlayKey), read through KeysOf / SetKeys.
    unsigned keysFromMenu = 0;
    unsigned padsFromMenu = 0;
    // MOD SETTINGS > TOP RIGHT TEXT (top_right_text.h): toprighttext::kAlways, kMenusOnly (the default) or kHidden.
    int topRightText = toprighttext::kDefault;
    // MOD SETTINGS > HIT SHAKE (the Uroboros Wesker Oomph workshop, 2026-12-10, "an off switch in MOD SETTINGS"): his Uroboros
    // form's big hits shake the camera and flash where they land; off, neither.
    bool hitShake = true;
    // MOD SETTINGS > HOURGLASS SIGNS (the Hourglass pointer workshop, 2026-12-18; hourglass_signs.h): hgsigns::kAfterFights
    // (the default), kAlways (the sign as it was before) or kOff.
    int hourglassSigns = hgsigns::kDefault;
    // MOD SETTINGS > GUNS GO TO (the user's answers on "Weapons where your hand is", 2026-12-20; gun_cells.h):
    // guncells::kAuto (the default), kController, kKeyboard or kOff.
    int gunsGoTo = guncells::kDefault;
    // The mod's own effects (rm/effects.h, effects_pack.h): <data>\\generated\\rmEffects.arc built from
    // the game's archives at start and loaded with a run's. Off: the game's own looks only.
    bool customEffects = true;
    // The flamethrower's stream by its own element (2026-11-11, the user: "flamethrower electric doesn't
    // do what I said, it still does flame"): the effect list it fires at its nozzle in place of its
    // flame ("shock", "cryo", "toxic", "explosive", "incendiary"; "<element>_evolved" for the evolved
    // one's own), only when in memory; "a|b": the first in memory. Without one, its flame. The
    // defaults: its own flame recoloured (the mod's own effects: violet for Shock, cyan for Cryo,
    // green for Toxic), Shock's falling back to the stun rod's sparks.
    // The recoloured stream's size (its effect's scale) and whether the flame's second list (wp2104's
    // copy: a light or a glow) comes with it (2026-11-11, the user: "can you make the particles way
    // lesser?").
    float flameStreamScale = 0.6f;
    bool flameStreamCompanion = false;
    // The flame's sound while an element's look is in its place (2026-11-24, the user: "and flamethrower sound is gone?").
    bool flameStreamSound = true;
    std::map<std::string, std::string> flameStreams = {
        {"shock", "effect\\efl\\wp\\wp21\\wp21e0|effect\\efl\\wp\\wp22\\wp2200"},
        {"cryo", "effect\\efl\\wp\\wp21\\wp21c0"},
        {"toxic", "effect\\efl\\wp\\wp21\\wp21d0"},
    };
    // The effect gallery (this, or Numpad * in an arena): every few seconds the next effect
    // list in memory plays on the nearest enemy, its name in the HUD line, to pick the elements' looks.
    bool effectGallery = false;
};

Paths ResolvePaths(void* module);
Settings LoadSettings(const Paths& paths, std::string* error);
/// The elements' looks picked in the effect gallery are kept in <data>\\element_looks.json
/// ({"element_effects": {kind: path}, "flame_streams": {element: path}}), read over adapter.json's
/// by LoadSettings. Saves `path` for those kinds (and for that element's flamethrower stream when
/// `streamElement` is not empty); false when the file could not be written.
bool SaveElementLook(const Paths& paths, const std::vector<std::string>& kinds, const std::string& streamElement,
                     const std::string& path);
/// Save player-facing mod menu settings (sniper aim, menu text, music, top right text) in <data>\menu_settings.json.
bool SaveMenuSettings(const Paths& paths, const Settings& settings);

/// The KEYS tab's keys as the settings have them (overlayKey's virtual key as its scan code, the combos' second button).
rm::keybinds::Keys KeysOf(const Settings& settings);
/// The KEYS tab's keys into the settings (the scan code back to RUN CARD's virtual key; each combo LB + its button).
void SetKeys(Settings& settings, const rm::keybinds::Keys& keys);
/// A key's virtual key for the window's messages (RUN CARD's): a scan code's, or the mouse button's; 0 for none.
int VirtualKeyOf(int code);
/// A virtual key's code as the KEYS tab keeps it (the inverse of VirtualKeyOf).
int CodeOfVirtualKey(int vk);

}  // namespace rmre5
