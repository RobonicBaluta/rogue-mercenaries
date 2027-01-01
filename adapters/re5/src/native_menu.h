#pragma once

// Native "ROGUE MERCENARIES" row and mod menu inside RE5's Play menu; see
// native_menu.cpp. The screens' content comes from a Model that mod.cpp
// implements on top of the run controller.

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "health_bar.h"
#include "aim_options.h"

// A name as the Season Shop dresses it (name_look.h): the boards, the lobby, Browse Hosts and the run's end carry one.
namespace rmre5::namelook {
struct Look;
}

namespace rmre5::nativemenu {

// The route vote's draw on an online loading card (2026-11-30, the user's pick C "Slant Split" on the canvas "Split Vote
// Animation"): each seat's voted map and its name, this player's seat; a new id plays once (0: no draw). The card's own
// stage is the winner. The same map twice: both voted for it.
struct VoteDraw {
    std::array<int, 2> stages{-1, -1};
    std::array<std::string, 2> names;
    int local = 0;
    std::uint32_t id = 0;
    bool shared = false;  // split screen: both players on one screen, so its words name P1's or P2's pick, not "yours"
};

enum class ScreenId {
    Main = 0, Characters, Perks, Credits, Skins, PerkList,
    MatchResults, MatchRewards, MatchShop, MatchRoute, MatchRunOver, MatchOrganize,
    RunResults, RunLength, MatchElement, WhichPlayer, MapEditor,
    MatchWait,  // M10: a player waits for the other (split-screen screens of their own)
    MatchTestElement,  // the tester's special (element_pick): the gun in hand's element
    MatchTester,       // the tester's special: its gun, its level, its element (2026-11-22)
    MatchTestWeapon,   // ...the gun it holds
    MatchTestLevel,    // ...that gun's level
    ModSetup,          // a mod skin or character without its mod: its page, the mods folder, check again (2026-11-23)
    ModSettings,
    OnlineCoop,  // Rogue-owned Steam lobby front end
    OnlineSearch,
    OnlinePrivate,
    OnlineStatus, OnlineHostArena,
    OnlineRunLength,  // M11b B1: the length of the online runs this player hosts (2026-11-29)
    OnlineLobby,  // both players connected: character, perks and READY before RE5 starts the arena (2026-11-29)
    Daily,  // DAILY RUN (rm/daily.h, 2026-11-30): the day's character, outfit and length, today's score, the best, the days before
    Style,  // STYLE RUN (rm/style.h, 2026-12-01): how it plays, the best style run, PLAY
    // The old CREDITS screen split (the user, 2026-12-02; meta_menus.h): STATISTICS, the records and the last run; the SHOP,
    // everything Credits buy. CREDITS (above) is now the people whose work is in the mod.
    Statistics,
    CreditShop,
    // The online leaderboards (board_menus.h, 2026-12-02): every board a tab; the name on them, a character at a time.
    Leaderboards,
    LeaderboardName,
    RunDetails,  // the run's end's EVERY ARENA (Y): the run's rows, arena by arena (2026-12-02)
    MatchStop,   // a "?" stop's scene and its three choices (rm/stops.h, 2026-12-02)
    // The refined LEADERBOARDS (board_menus.h, 2026-12-03): a run opened from the board; the first time's card.
    LeaderboardRun,
    LeaderboardWelcome,
    Jukebox,  // an album's songs (the MUSIC screen's Y), any one start to end (the Rogue soundtracks, 2026-12-07)
    // LEADERBOARDS' X (the user's pick on the Ascension Workshop, 2026-12-07: "a grid of faces"): ALL and each character.
    LeaderboardCharacter,
    // MUSIC (the user's Music Menu answers, 2026-12-08): the album covers, each on or off; opened by the pad's View button
    // (the keyboard's M) from any Rogue screen and by MOD SETTINGS' MUSIC row.
    Music,
    // A card that asks before what can't be undone (the user's pick in the Smaller Improvements workshop, 2026-12-09, U5):
    // a new run over the saved one, today's DAILY, abandoning the saved online run. Screen::confirm.
    Confirm,
    // The RUN card (the user's pick in the Smaller Improvements workshop, 2026-12-09, S1): in an arena, from the pause
    // screen or F7: MOVE ME, END THIS ARENA, SAVE AND LEAVE, ABANDON RUN (held), MAKE A BUG REPORT, the run's guns.
    RunCard,
    // Test builds (the user's picks in the Online: What's Next workshop, 2026-12-09): the first time's card above the Rogue menu
    // (T3: what is sent and where it is switched off), and ONLINE CO-OP's TESTS (T4: this version's checks, each marked).
    TestBuildNotice,
    OnlineTests,
    // The Season Shop's Steam link (the user's answers on the Season Shop and VIP workshop, 2026-12-10): MOD SETTINGS' STEAM
    // LINK opens it: the link's QR code and address, A opens it in the browser, the screen waits for Steam's answer.
    SteamLink,
    // ACHIEVEMENTS (the user's answers on the Achievements workshop, 2026-12-10, achievements_menus.h): its own row under
    // STATISTICS, the SHOP's tiles a tab each; A pins one to the profile card.
    Achievements,
    // "A new version is out" (the user's answer on the "A mod launcher" workshop, 2026-12-17): a card above the Rogue menu,
    // once per version (update_notice.inc). Screen::confirm.
    UpdateNotice,
    // One question after an online try (the Online: The Next Things workshop, 2026-12-19, online_ask.h; opened by OpenAbove):
    // WHAT HAPPENED? in test builds after a try with no arena (I1), HELP THE ONLINE WORK? in public builds (P1).
    OnlineTryAsk,
    OnlineLogsAsk,
    // A test build's questions after an online run (the Questions out of the shop workshop, 2026-12-20, run_questions.h; opened
    // by OpenAbove): YOUR ONLINE RUN, ALL OF IT WORKED first.
    OnlineRunAsk,
    // RANDOM's reveal (the Random Character and Skin workshop, 2026-12-22, "reel"): START RUN with RANDOM as the pick draws who
    // plays and shows it here (Screen::randomDraw); A, or the screen by itself once the reel rests (Screen::goAt), starts the run.
    RandomDraw,
    // The Sound and keys workshop (2026-12-22, sound_keys.inc): the RUN card's SOUND (MOD SETTINGS' SOUND rows in the fight),
    // and a KEYS row's controller combo (X: LB with RB, R3, L3, A, B, X or Y).
    SoundSettings,
    PadPick,
    // Better join (the Better join workshop, 2026-12-24, steam_invite.inc): a friend's Steam invite, Steam's JOIN GAME or Steam's
    // start of RE5 for a lobby, above the main screen or ONLINE CO-OP (OpenAbove): who, their lobby, A JOIN, B NOT NOW.
    InviteCard,
    // A Credits crate opened (the Credits Shop and Crate workshop, 2026-12-27, crates_drive.inc): its reel (a lane a crate), what it
    // gave, OPEN ANOTHER, OPEN FIVE, BACK.
    CrateOpen,
    // The WARDROBE, out of the SHOP (the Wardrobe out of the shop workshop, 2026-12-29, wardrobe_menus.h): its own main menu row
    // under PERKS, a locker (ShopShelf::locker) of NAME CARD, GUNS, TAUNTS, VOICES & MUSIC and OUTFITS.
    Wardrobe,
    Aiming
};

// A style stage's boxes (rm/style.h; the user, 2026-12-01: "the better the rank less worst boxes are in the roulette and on
// S+ you get 2 or 3 best loot boxes"): the roulette's slots (each a box of a tier: its colour and name), the slot each spin
// stops on, or none at S+ where the boxes come without a spin; the boxes won; a new id plays once (0: none).
struct Roulette {
    std::vector<std::uint32_t> slots;  // 0xAARRGGBB, each slot's tier colour
    std::vector<std::string> names;    // each slot's tier ("RARE")
    std::vector<int> stops;            // the slot each spin stopped on (empty: S+, no spin)
    std::vector<std::uint32_t> won;    // the boxes won: each one's colour ...
    std::vector<std::string> wonNames; // ... and tier
    std::string rank;                  // the stage's rank ("A", "S+"; empty: none)
    std::uint32_t id = 0;
    // B, the reel of loot (the user's pick on the Loot Box Workshop, 2026-12-01: "closest to a Counter-Strike case"):
    // the cards that go by, slowing onto the boxes' best reward at `reelStop`; none: the crate reel.
    struct Card {
        std::uint32_t argb = 0;      // its rarity's colour
        std::uint32_t gameItem = 0;  // a gun's or an item's own picture
        std::string namedGun;        // a named gun's own picture before its base gun's (gunlooks::MenuPictureOfNamed)
        std::string icon;            // else this icon (a perk's)
        std::string label, sub;      // its name, and the line under it (its rarity, an item's count)
        bool naira = false;          // Naira: the sign for a picture
        bool named = false;          // a named gun: a star
    };
    std::vector<Card> reel;
    int reelStop = -1;
    // A Credits crate's opening (crate_menus.h Wheel): the crate's tile in the rank's place, and OPEN 5's other lanes under the
    // first, each landing a beat after the one above.
    std::string crate;               // its name ("" a style stage's boxes)
    std::uint32_t crateArgb = 0;
    struct CrateArt {
        std::string closed, opened;
        const std::string& Icon(bool landed) const { return landed ? opened : closed; }
    };
    CrateArt crateArt;               // empty for the original drawn box
    std::vector<std::vector<Card>> moreReels;
    std::vector<int> moreStops;
    int Lanes() const { return reel.empty() ? 1 : 1 + static_cast<int>(moreReels.size()); }
};

// The stage's end (the user's Stage Clear Screen page, 2026-12-01, https://claude.ai/artifact/LBCfXD2vgD4eQ5KLxMCd9x:
// "Build it as shown", and "also add the points and rank bar on normal runs"): what the player did, the points adding up,
// and the bar filling through the rank's marks to the rank; a STYLE RUN stage opens on TIME UP and adds its points up by
// the style letter. A new id plays it from the start (0: none: the screen's plain list).
struct StageClear {
    std::uint32_t id = 0;
    bool timeUp = false;  // a STYLE RUN stage: the TIME UP banner first
    // WHAT YOU DID: a line's label, the line under it, and its value: `number` counting up (after `prefix`, "+"; as Naira
    // with `naira`), else `value` as it is (a time), else a style letter's chip (0 D .. 4 S).
    struct Line {
        std::string label, sub, value, prefix;
        std::int64_t number = -1;
        int letter = -1;
        bool naira = false;
    };
    std::vector<Line> did;
    // POINTS: a style stage's kills and points at each letter (D..S) and its mult ...
    bool byLetter = false;
    std::array<int, 5> letterKills{};
    std::array<std::int64_t, 5> letterPoints{};
    std::array<float, 5> letterMult{};
    // ... or an arena's parts: the kills' points, then the clear's bonuses (0: missed).
    struct Part {
        std::string label;
        std::int64_t points = 0;
    };
    std::vector<Part> parts;
    std::int64_t points = 0;  // the total
    // RANK: the par, the points each of C, B, A, S and S+ needs (no par: no bar), the marks the points passed, the rank
    // given ("A", "S+"; empty: none) and its colour (0xAARRGGBB), and the line under the bar.
    std::int64_t par = 0;
    std::array<std::int64_t, 5> marks{};
    int passed = 0;
    std::string rank;
    std::uint32_t rankArgb = 0;
    std::string note;
};

// Where a finished run landed on its board (the Leaderboards Refined canvas's AfterRun, 2026-12-03): its place and how many,
// chips (up from, a new best, top percent), the places around it and the gap to the next one up. Empty title: none.
struct BoardLanding {
    std::string title;  // "SENT TO THE DAILY BOARD"
    std::string place;  // "12TH"
    std::string of;     // "of 341 today"
    std::vector<std::string> chips;
    struct Near {
        std::string place, name, score;
        bool mine = false;
        bool operator==(const Near&) const = default;
    };
    std::vector<Near> nearby;
    std::string line;     // "2,600 points to 11th."
    std::string pending;  // instead, while it is on its way: "Sending the run..."
    bool operator==(const BoardLanding&) const = default;
};

// The run's end (the user's Run End Refined canvas, 2026-12-02, https://claude.ai/artifact/AoagZvpHkiz1S77oKLvgSo: "add the
// run complete"): the run's rank on the bar of its arenas' pars, WHAT YOU DID, EVERY ARENA's letters, the CREDITS it banked,
// a new best and the boards' place, what it opened. Played over the panel in four beats (the canvas's "How it plays out");
// a new id plays it from the start (0: none: the screen's plain list).
struct RunEnd {
    std::uint32_t id = 0;
    // RANK: its heading, the points and the par (no par: no bar), the points each mark needs, the marks passed, the rank
    // ("S+"; empty: none) and its colour, the lines beside the points and under the bar.
    std::string rankHead;
    std::int64_t points = 0, par = 0;
    std::array<std::int64_t, 5> marks{};
    int passed = 0;
    std::string rank;
    std::uint32_t rankArgb = 0;
    std::string pointsSub, parLine, note, note2;
    // WHAT YOU DID: a tile's label and value: `number` counting up (as Naira with `naira`), else `value` as it is; a smaller
    // word after it ("ARENA 8", "N64,000 SPENT").
    struct Tile {
        std::string label, value, after;
        std::int64_t number = -1;
        bool naira = false;
    };
    std::vector<Tile> tiles;
    // EVERY ARENA: each arena's label ("BOSS 4"), name, letter (empty: none) and its colour, its points; the one the run ended
    // in, and those not reached.
    struct Arena {
        std::string label, name, letter, points;
        std::uint32_t argb = 0;
        std::int64_t score = 0;
        bool boss = false, fell = false, later = false;
    };
    std::vector<Arena> arenas;
    // CREDITS: the sum's terms (`op` "+" or "x" before each after the first), its total and the line after it.
    struct Term {
        std::string op, value, label;
    };
    std::vector<Term> credits;
    std::string creditsTotal, creditsNote;
    // Chips: under the rank (a new best, the daily, the boards' place) and what the run opened (icons\<icon>.png).
    struct Chip {
        std::string title, sub, icon;
        std::uint32_t argb = 0;  // its frame's and title's colour (0: the panel's)
    };
    std::vector<Chip> badges, unlocks;
    std::string ending, endingIcon;  // how it ended, at the foot
    BoardLanding landing;            // where it landed on its board, in place of the boards' chip (empty: the chip)
    // The player's name as the Season Shop dresses it (flex-runend) and what the run paid ("+84,200 BOUNTY"; "" none).
    std::string name;
    std::shared_ptr<const namelook::Look> look;
    std::string bounty;
    // The SHOP's pinned goal (the Season Shop Rework's "set a goal"): its line ("GOAL: GOLD M92F  3,400,000 / 8,000,000") and
    // the share saved, 0..1 ("" none).
    std::string goal;
    float goalShare = 0.0f;
    // The SHOP's Credits goal (the Shop Rework's quick pick, 2026-12-12: "X pins a Credits item as your goal ... its bar
    // filling after each run"): "GOAL: LIGHTNING HAWK  320 OF 500 CREDITS" ("" none).
    std::string creditGoal;
    float creditGoalShare = 0.0f;
};

// A SKINS tile's move (the Wesker rework canvas, 2026-11-30: "his moves under the build"): its icon, name, what it does,
// and its buttons: the pad's (a combo, "LB" "RB") and the keyboard's key.
struct MoveLine {
    std::string icon;
    std::string name;
    std::string text;
    std::vector<std::string> pad;
    std::string key;
    std::string levels;  // what Lv 2 and Lv 3 give it ("" none: the Skills Upgrade workshop, 2026-12-27, "The SKINS screen shows each")
    bool operator==(const MoveLine&) const = default;
};

// The shop's upgrade and refine lines (the user's Shop Upgrade workshop, 2026-12-07: "weapon upgrades should tell you what
// statistics upgadre you get so basically now -> after"): a row is its label, now, an arrow and after (green); a secret row
// reads "? ? ?" with `after` as its hint (a refine's new bonus before it is bought). Once the item is bought its rows show
// `after` alone; the overlay ticks them over as it is bought.
struct StatRow {
    std::string label, now, after;
    std::uint32_t nowArgb = 0, afterArgb = 0;  // 0xAARRGGBB; 0: the panel's
    bool secret = false;
    bool operator==(const StatRow&) const = default;
};
// A titled group of rows, or a line of text, in the description (in place of the item's help, which the game's own menu
// still shows).
struct StatSection {
    std::string title;
    std::vector<StatRow> rows;
    std::string text;
    bool operator==(const StatSection&) const = default;
};

// A refine's reveal (the workshop's "Card", 2026-12-07): over the screen after a refine is bought or picked, a card rises with
// the gun, its rarity chip turns, its bonuses tick to their new numbers and what it gained lands with a pop. A press skips to
// the end, the next closes it (and shows the next card: a style stage's boxes can refine two guns).
struct RefineCard {
    std::string gun;  // "H&K P8"
    std::uint32_t gameItem = 0;
    std::string namedGun;
    std::string from, to;  // "RARE", "EPIC"
    std::uint32_t fromArgb = 0, toArgb = 0;
    std::vector<StatRow> grow;   // its bonuses, now -> after
    std::vector<StatRow> gains;  // label "NEW BONUS" or "NEW EFFECT", `now` what it is
    std::string element;         // its element's evolution ("" none)
    std::string next;            // the press's word at the end: "Choose its element", "Continue"
    bool operator==(const RefineCard&) const = default;
};
struct RefineReveal {
    std::uint32_t id = 0;  // 0: none; a new one plays
    std::vector<RefineCard> cards;
    bool operator==(const RefineReveal&) const = default;
};

struct Item {
    std::string label;
    std::string help;   // full description shown when focused
    bool locked = false;
    std::uint32_t color = 0;  // 0xAARRGGBB rarity colour (0 = the game's own)
    std::string icon;   // icons\<icon>.png drawn left of the label by the overlay (empty = none)
    int portrait = -1;  // costume slot whose bust the overlay shows while the cursor is here
    std::string key;     // stable selection identity across purchases, refreshes and submenu visits
    std::string detail;  // short value shown alongside the panel row, such as its price
    int stage = -1;      // a Mercenaries stage (0..7): its picture on the row and, with the cursor here, above the help
    // The UI rework to the user's picks (2026-11-29, the canvas "Your picks, refined"):
    std::int64_t price = -1;  // the shop's price: the panel shows what is left after it (-1 none)
    std::string category;     // the shop's tab ("AMMO", "HEALING", "GUNS", "UPGRADES"); LB/RB jump between them
    std::string button;       // "X" or "Y": that face button chooses this item from anywhere on the screen
    std::string level;        // an upgrade's levels, "LV 2 > 3"
    // The game's item this row is (0x0201...): the menus draw its own picture from the game's item sheet in place of
    // `icon` (2026-11-29, the user: "the icons in inventory have to be the game ones"); 0: the icon.
    std::uint32_t gameItem = 0;
    // A named gun's id: its own picture (gunlooks::MenuPictureOfNamed, while its mod is found) before gameItem's (the user,
    // 2026-12-01: "the mod guns need to have their own icons").
    std::string namedGun;
    std::string badge;  // a portrait tile's tag ("MOD"; Screen::portraits)
    std::vector<MoveLine> moves;  // a portrait tile's moves, listed under the tiles while the cursor is on it
    std::vector<StatSection> sections;  // an upgrade's or a refine's lines, drawn in place of `help` (StatSection)
    // Left and right change this row's value (Model::Press "LEFT" / "RIGHT"; RUN LENGTH's ASCENSION, the user's pick "left
    // and right change it"); A still decides it.
    bool stepper = false;
    // A stepper's value, drawn between two arrows at the row's right end ("◀ LARGE ▶"; the user's pick in the Smaller
    // Improvements workshop, 2026-12-09, value_rows.h); `valueAtStart` / `valueAtEnd` dim the arrow that goes nowhere.
    std::string value;
    bool valueAtStart = false;
    bool valueAtEnd = false;
    // Seconds A is held to choose this row, its bar filling meanwhile; a tap does nothing (hold_press.h: SELL). 0: A
    // chooses it as it is pressed.
    float hold = 0.0f;
    // With `hold`: the mouse's click chooses it at once, no hold (SELL; hold_press.h OnPress). The user, 2026-12-23: "When
    // selling on mouse and keyboard you can't sell using mouse anymore".
    bool clickChooses = false;
    // A STATISTICS tile (Screen::stats; the user's quick pick in the Smaller Improvements workshop, 2026-12-09: "each in a
    // section with big numbers"): its number large, its words under it, the section it sits in.
    std::string tileNumber, tileCaption, tileSection;
    // What it does to the player's health (health_bar.h; the QoL Ideas workshop, 2026-12-14): the run's shop's heal, a "?"
    // stop's choice. Shown as a bar in its panel (and along a shop square's foot); none: no bar.
    healthbar::Change health;
    // What a skin or a perk makes of your most health, a line each (healthbar::MaxRow), under its help.
    std::vector<healthbar::MaxRow> healthRows;
    // A portrait tile's Ascension badge ("A3": the highest level the character won; empty none), top left on the tile.
    std::string ascension;
    // A SHOP-like tile's icon drawn in this colour (0xAARRGGBB; 0 white): ACHIEVEMENTS' metals, dark until earned
    // (achievements_menus.h). Its `badge` ("NEW", "PINNED") then sits in the tile's top left corner.
    std::uint32_t tint = 0;
    // An ACHIEVEMENTS row's metal, its rarity (desk card achievements-2, the user 2026-12-11: "they all have the same
    // color ... it doesn't clearly show it by rarity"): 1 bronze, 2 silver, 3 gold, 4 platinum, 0 none. `cast` (earned):
    // the row in its metal (intermission_panel.cpp MetalSlab, Medal): its strip, shade and frame, the icon on a medal, its
    // words in it, platinum's shine; not earned, a dim strip and words, the icon dark. `pips`: CAREER's five tiers (a
    // character's five masteries) after its tier words, each its metal, negative while not earned. The row's `badge`
    // ("NEW", "PINNED") sits before its count.
    int metal = 0;
    bool cast = false;
    std::vector<int> pips;
};

// NEXT ROUTE's run map (Route C): every arena of the run by layer, the road taken, the choices now.
// A "?" stop's screen and a stop choice's reveal (2026-12-02, the user: "refine the "?" with some nice animations"): the
// stop's id (a new one plays the screen's entrance: the big "?" popping and flipping over the map's picture) and each
// choice's chance (an odds bar under the cursor's); the reveal, over the next screen: a gamble's needle settling on its
// side, LUCKY or NO LUCK, then what came of it.
struct StopScene {
    std::uint32_t id = 0;  // 0: not a stop's screen
    std::vector<float> chances;  // by item: its chance (1: sure)
};
// RANDOM's reveal (ScreenId::RandomDraw; the Random Character and Skin workshop, 2026-12-22, "reel": "a reel of faces
// slowing onto the pick, then the outfit and its build, about 2 s, A skips"): one lane a player RANDOM drew for (split screen:
// both), each its faces rolling by and resting on the drawn one, then its name, outfit and build landing.
struct RandomDraw {
    struct Lane {
        std::string who;          // "PLAYER 2" in split screen ("" alone)
        std::vector<int> faces;   // the portraits the reel rolls past, the drawn character's last
        int portrait = -1;        // the drawn outfit's bust (the reel rests on it)
        std::string name;         // "CHRIS REDFIELD"
        std::string outfit;       // "SAFARI" ("" one outfit)
        std::string build;        // the outfit's build: "MINE LAYER" ("" none)
        std::string line;         // the build's (else the style trait's) line
    };
    std::uint32_t id = 0;  // 0: none; a new id plays the reel again
    std::vector<Lane> lanes;
};
inline constexpr float kRandomReelSeconds = 2.4f;  // the reel, then the name and outfit land (RandomDraw)

struct StopReveal {
    std::uint32_t id = 0;  // 0: none
    std::string label;     // the choice
    std::string text;      // what came of it
    float chance = 1.0f;
    bool won = true;
};

struct MapNode {
    enum class State : std::uint8_t { Done, Here, Choice, Later, Skipped };
    std::string name;
    int stage = -1;   // its picture (stage_pictures.h)
    int tier = 0;     // 1..3
    bool boss = false;
    State state = State::Later;
    std::string rating;     // a played arena's rating letter
    int item = -1;          // a choice: the screen's item it is
    std::vector<int> next;  // the next layer's nodes it leads to
    bool stop = false;      // a "?" stop (rm/stops.h): the map shows "?"
    bool fresh = false;     // a map pack's map this player has not won on yet (RunController::MapIsNew): its NEW tag
    std::string look;       // the look it is fought in, as its tag says ("NIGHT"); empty: its map as it is
    bool nightmare = false; // a boss arena's Nightmare (rm/nightmare.h): its NIGHTMARE tag, the boss named under it
    // What the arena holds besides its map, as its tag says ("LOS ILUMINADOS", Project Bingo's cult): a tag on the picture,
    // never the node's name (the map keeps that; MrPatriot's report of 2026-12-19). Empty: none.
    std::string event;
};
// A boss arena's options as posters (the Boss Alternative workshop's look "posters", 2026-12-17: "Two big posters side by
// side, the run above; the full run map one button away"): the simple boss and the Nightmare, each with what it does, what it
// pays and where it leads.
struct BossPoster {
    int item = -1;                   // the screen's item it is
    std::string title;               // "NIGHTMARE JILL", "U-8"
    std::string place;               // its arena ("Prison")
    std::vector<std::string> chips;  // a Nightmare's mutators by name ("Swift"), or "OWN TWIST"
    std::string does;                // what makes it a Nightmare (empty: the boss as it is)
    std::string pays, leads;         // "Naira x1.50, a reward Epic or better, ...", "The way to Wesker, 1 of 2"
    int stage = -1;                  // its arena's picture
    bool nightmare = false;
};
struct RunMap {
    std::vector<std::vector<MapNode>> layers;
    int votes[4] = {-1, -1, -1, -1};  // the item each seat voted for (-1 until accepted)
    int voters = 2;
    bool TiedLeader(int item) const {
        if (voters < 3 || voters > 4 || item < 0) return false;
        int mine = 0;
        for (int i = 0; i < voters; ++i) mine += votes[i] == item;
        if (!mine) return false;
        bool tied = false;
        for (int i = 0; i < voters; ++i) {
            if (votes[i] < 0 || votes[i] == item) continue;
            int other = 0;
            for (int j = 0; j < voters; ++j) other += votes[j] == votes[i];
            if (other > mine) return false;
            if (other == mine) tied = true;
        }
        return tied;
    }
    std::string note;  // a line under the map ("Bosses at arenas 4 and 8")
    // A stop's loan on the map's top line, in rust before the note (Irving's Loan, the workshop's "On the run map" tag):
    // "IRVING WANTS ₦15K IN 3 ARENAS", then "IRVINGS MEN BREAK INTO THE NEXT 2 ARENAS". Empty: none.
    std::string debt;
    // A boss arena's choice: its posters under a smaller map (none: the map and its details as always). `full`: Y showed the
    // whole map instead.
    std::vector<BossPoster> posters;
    bool full = false;
    [[nodiscard]] bool ShowsPosters() const { return !posters.empty() && !full; }
};

// The MUSIC screen (the user, 2026-12-08: "it has to be the album covers and a selector of what albums are gonna be playing";
// their Music Menu workshop, https://claude.ai/artifact/PKK5EAGo6WD3sPDjKc29Wr: "A grid of covers"): the covers four across,
// one that's on in full colour framed green with ON, one that's off grey, one not owned dark with LOCKED and its price; at the
// right the cursor's album large with its songs and where each plays. A switches, X tastes, Y lists its songs. By item.
struct MusicShelf {
    enum class State : std::uint8_t { On, Off, Locked };
    struct Song {
        std::string title;
        std::vector<std::string> places;  // "MENU", "SHOP", "BATTLE", "BOSS", a character's name; none: where none is set
        bool playing = false;             // its taste plays now
    };
    struct Tile {
        std::string id;          // rm::music::kThemeTile, kBattleTile, kReunionTile or an album's id
        std::string title, by;   // "GOIN' ROGUE", "Chelas"
        std::string cover;       // icons' name of its cover (empty: none, drawn)
        std::uint32_t argb = 0;  // its colour when it has no cover
        bool game = false;       // the game's own music: its picture from the game's art by its id, else drawn
        State state = State::Off;
        std::string price;       // not owned: "150 CREDITS"
        bool afford = true;
        bool last = false;       // the only one on: it can't go off
        bool tasting = false;    // its taste plays now
        std::vector<Song> songs;
        std::string line;        // under its songs: what A does here
    };
    std::vector<Tile> tiles;
    std::string count;  // "3 OF 4 ON"
};

// The Rogue lobby (Lobby B, the canvas "Your picks, refined", 2026-11-29): the arena over the two players' cards; the
// screen's items that carry a button are its action bar (A CHARACTER, X PERKS, Y READY, B LEAVE).
struct LobbyPerk {
    std::string name, icon, rarity;
    std::uint32_t color = 0;  // 0xAARRGGBB, the rarity's
};
// Better join (the Better join workshop, 2026-12-24, the pick "seat"): the host's empty seat's shoulder buttons, drawn on the
// card and pressed with LB and RB from anywhere in the lobby (not cursor stops, as the bar's X, Y and RB).
struct SeatAction {
    std::string button;  // "LB", "RB"
    std::string label;   // "POST ON DISCORD", "INVITE A STEAM FRIEND", "INVITE GRINDIN"
    std::string detail;  // "A card with JOIN in #online-search", "POSTED 0:42 AGO   AGAIN IN 1:18"
    bool dim = false;    // not now (LB's wait)
};
struct LobbyCard {
    std::string who;        // "YOU   HOST", "PARTNER"
    std::string state;      // "READY", "CHOOSING", "NOT HERE YET"
    bool ready = false;
    bool mine = false;
    std::string character;  // "Chris Redfield"; empty: not known yet
    std::string skin;
    int portrait = -1;      // a costume slot's bust
    std::vector<LobbyPerk> perks;
    std::string footnote;
    // Browse Hosts and the Lobby, Refined (the user's answers, 2026-12-10): the face-off (L2), the player's Steam name as the
    // big title under the portrait (L1, "the name is the title"), the ping between the two (q-ping, the other's card; -1 none),
    // MODEL MISSING (L3 "fallback": the portrait is what this PC shows, `missing` says whose mod it lacks; only the player
    // who lacks the files is told, L4) and the empty seat (q-seat: a silhouette, the time waited, how the lobby is listed).
    std::string name;
    int ping = -1;
    std::string missing;    // "HUNK (RE2 Remake) needs its mod on this PC"
    std::string seenAs;     // "Shown as Chris (S.T.A.R.S.)"
    bool empty = false;     // nobody in this seat yet
    std::string waited;     // "WAITING 2:14"
    std::string listing;    // "LISTED WORLDWIDE", "INVITE ONLY"
    std::shared_ptr<const namelook::Look> look;  // the Season Shop's look on the name (none: plain)
    std::string record;     // the Online view's q-record: "HIGHEST ASC 7   RUNS 31   BEST ARENA 12" (the partner's; empty none)
    std::string bingo;      // Project Bingo online (the user's "chips", 2026-12-25): "V3 READY", or what is missing (empty: none)
    std::vector<SeatAction> actions;  // the host's empty seat: LB POST ON DISCORD, RB INVITE (better join)
};
// One choice in a strip tile's list (Moving in the lobby's "A drop-down of its choices", 2026-12-24): what it says, the line
// under the strip while it is highlighted, and what the model sets when it is taken ("STRIP:<tile key>:SET:<pick>").
struct LobbyChoice {
    std::string value;   // "PUBLIC ASSEMBLY", "SHORT", "3", "UNRANKED", "ARENA 8   NIGHTMARE JILL"
    std::string detail;  // beside it, dim: "8 ARENAS", "+30% CREDITS"
    std::string help;    // the line under the strip
    std::string pick;    // the model's: a stage, a length id, a level, "ranked" or "unranked", START AT's ordinal
    bool now = false;    // the tile's value now
    int stage = -1;      // ARENA's: the picture its tile shows while it is highlighted
};
// A prompt on the line under the strip: a button ("LR", "UD", "A", "B", "VIEW") and its word (drawn as the player's pad, keys
// or mouse; lobby_nav.h HintPrompts).
struct LobbyHint {
    std::string button;
    std::string label;
};
// The Online view (the user's picks "strip" and "heat", 2026-12-24, https://claude.ai/artifact/Qvk9ryiebWrmuRoYzDcVds): the run's
// settings as tiles under the lobby's title, the host's to change (Moving in the lobby: A opens a tile's list), the guest's to read.
struct LobbyTile {
    std::string key;     // "lobby/run/ascension"
    std::string label;   // "ASCENSION"
    std::string value;   // "3"
    std::string sub;     // "+30% CREDITS"
    std::string tag;     // "THE HOST'S", "CHANGED 2 » 3", "ABOVE YOUR HIGHEST (2)"
    std::string help;    // the line under the strip while the cursor is on it
    bool flash = false;  // the tag is a change the host just made (drawn hot)
    bool warn = false;   // the tag warns (ABOVE YOUR HIGHEST)
    bool atStart = false, atEnd = false;  // its value's arrows (an editable tile's, the mouse's) stop here
    int stage = -1;      // ARENA's picture behind it
    std::vector<LobbyChoice> choices;  // its list (an editable tile's; none: A changes nothing)
    int nowChoice = 0;                 // the list's choice that is its value now (the list opens on it)
};
// The lobby's countdown on the whole screen (the Countdown workshop, answered 2026-12-25: "C · The whole screen"; its decisions
// are lobby_countdown.h's): the lobby darkens and the count fills the middle, over everything else, while `shown`.
struct LobbyCount {
    bool shown = false;
    bool go = false;       // GO: drawn green
    bool stopped = false;  // COUNT STOPPED: drawn in the warning red
    std::string top;       // over the number: "STARTING IN", "BOTH READY", "STARTING THE ARENA"
    std::string big;       // "5" (the count's face), "GO", "LOADING", "WAITING", "COUNT STOPPED"
    std::string line;      // under it: the start's wait, "GRINDIN UNREADIED"
    float age = 10.0f;     // seconds since `big` appeared (its pop)
    float left = -1.0f;    // the bar: the share of the count still to run (0..1; < 0 no bar)
    bool hint = false;     // Y UNREADY TO STOP under it
};
struct Lobby {
    std::string title;               // "FIRST ARENA   PUBLIC ASSEMBLY"
    int stage = -1;                  // the arena's picture
    std::vector<std::string> chips;  // "PRIVATE LOBBY", "2 OF 2 PLAYERS"
    std::vector<LobbyCard> cards;    // none: not the lobby
    std::string note;                // beside the action bar
    std::vector<LobbyTile> strip;    // the run's tiles (none: the chips say the run)
    int stripCursor = -1;            // the tile under the cursor (-1: the action bar has it)
    bool stripEditable = false;      // the host's to change now
    std::string stripLine;           // the line under the strip (the cursor's help: its driver writes it each frame)
    int dropTile = -1;               // the tile whose list is open (-1: none)
    int dropCursor = -1;             // the open list's highlighted choice
    int dropFirst = -1;              // its first row shown (lobbylayout::DropFirst)
    std::vector<LobbyHint> hints;    // the line's prompts, at its right
    LobbyCount count;                // the countdown over the whole lobby (lobby_countdown.h)
};

// Browse Hosts as the workshop drew it (the user's answers, 2026-12-10, https://claude.ai/artifact/YEEgK7j9SRGRuGwFMLBrdk):
// the hosts' list with the cursor's host previewed beside it (B1 "list"), best connection first (B4), other versions greyed
// (B5); the search, an empty list (q-empty) and the joining card (q-joining, q-quick) on the same screen. Drawn by the
// overlay from these: one host per item, in the order shown.
struct BrowseHost {
    std::string name;             // the host's Steam name (its row's text)
    std::string character, skin;  // "HUNK", "RE2 Remake"
    int portrait = -1;
    int stage = -1;
    std::string arena;            // the arena's name
    std::string run;              // "SHORT   4 ARENAS", "ENDLESS" (empty: not said)
    int ascension = 0;
    bool unranked = false;        // the host's runs are UNRANKED (2026-12-24): its chip, before anyone joins
    std::string bingo;            // "BINGO V3": the host runs Project Bingo online (2026-12-25, desk project-bingo-online)
    int savedArena = 0;           // the saved run's arena it goes on at (0: a new run)
    int ping = -1;
    std::string blocked;          // greyed: "VERSION 0.3.7d   CAN'T JOIN" (empty: it can be joined)
    std::string missing;          // MODEL MISSING's line (empty: none)
    std::string seenAs;           // "You'll see Chris (S.T.A.R.S.)"
    std::vector<LobbyPerk> perks; // the host's perks (the preview's, B2 "f-perks")
    std::shared_ptr<const namelook::Look> look;  // the host's Season Shop look (none: plain)
    std::string seats;
};
struct Browse {
    std::vector<BrowseHost> hosts;  // none: the status below
    std::string status, statusLine; // "SEARCHING STEAM WORLDWIDE", "NO HOSTS RIGHT NOW" and its line
    bool searching = false;         // a turning ring with the status
    // The joining card: hosts[0] big, with the steps CONNECTING, CHECKING ROGUE, LOBBY (`step` lit; -1 not the card).
    int step = -1;
    std::string countdown;          // Quick Join's "JOINING IN 2"
};

// The refined LEADERBOARDS (the user's Leaderboards Refined canvas, 2026-12-02, https://claude.ai/artifact/CxsW5tjQMhMTo6h5wRGF8J,
// and "start now"): drawn by the overlay from these (board_menus.h builds them), in place of the panel's list.
// The board: the tabs (LB RB), the period (Y), Enhanced Movement (LT) and character (X) chips, the cursor's tab's table, the
// cursor's run previewed
// and the player's own place. Its rows go with the screen's items, one each (a tab's rows share its item category).
struct BoardTable {
    struct Tab {
        std::string title;              // "DAILY"
        std::string count;              // "341 PLAYERS TODAY"
        std::vector<std::string> info;  // the strip under the tabs: "2 DEC 2026", "Sheva Alomar (BSAA)", "Short, 4 arenas"
        std::string note;               // at its right: "Resets in 8h 54m"
        std::string status;             // "LOADING", "NO ANSWER": over an empty table ("" none)
        // The player's own place on it (empty title: none): "YOU, 12TH", "top 4 percent", "58,630 points, 2,600 behind 11th."
        std::string youTitle, youSub, youLine;
        bool lengths = false;  // RT's length chips show on it (ONLINE, SPLIT SCREEN; the Online leaderboards workshop, 2026-12-24)
    };
    std::vector<Tab> tabs;
    // The two-player boards' lengths (RT): "ALL LENGTHS", "SHORT", ..., "ENDLESS" (none: no chips), the one shown.
    std::vector<std::string> lengths;
    int length = 0;
    std::vector<std::string> periods;  // "TODAY", "THIS WEEK", "ALL TIME"
    int period = 0;
    // Enhanced Movement's sides (LT; 2026-12-24, the Enhanced Movement in runs workshop: "BOARDS gets a WITH EM / WITHOUT EM
    // filter, and each side ranks on its own"): "ALL", "WITHOUT EM", "WITH EM" (none: no chips).
    std::vector<std::string> emSides;
    int emSide = 0;
    std::string character;  // "ALL CHARACTERS", "SHEVA"
    struct Stat {
        std::string label, value;
    };
    struct Bar {
        std::string label;  // its map
        std::int64_t score = 0;
        bool boss = false;
    };
    struct Row {
        int tab = 0;
        bool entry = true;  // false: the tab's one placeholder row (loading, no runs, no answer)
        std::string place, name, score, arenas, time, kills, hits;
        std::string asc;  // its Ascension level ("7"; "-" none)
        bool verified = false, mine = false, gapBefore = false;  // gapBefore: places skipped above it
        bool em = false;  // played with Enhanced Movement: tagged EM on ALL's rows
        int rank = 0;  // its place (1..3 drawn gold)
        std::vector<int> teamPortraits;
        int partnerPortrait = -1;  // an online pair's guest's bust beside the host's (2026-12-21, L1 "pair"; -1 none)
        std::shared_ptr<const namelook::Look> look;  // the player's Season Shop look (none: plain)
        // The run under the cursor, previewed: its player, a line, a few numbers and every arena's points.
        std::string title, sub;
        std::vector<Stat> stats;
        std::vector<Bar> bars;
    };
    std::vector<Row> rows;  // by item
    bool canJump = false;   // R3 jumps to the player's own row
};

// A run opened from the board (A): its player, place and board, the character and outfit, the perks and totals, and every
// arena beside the player's own best on that board. One per item (the board's runs in order; LB RB or up down go through them).
struct BoardRun {
    std::string name, place, board;  // "BSAA_GHOST", "1ST OF 341", "DAILY, 2 DEC 2026"
    bool verified = false, mine = false;
    std::string character, outfit;  // "SHEVA ALOMAR", "BSAA outfit"
    int portrait = -1;
    // An online pair's guest (2026-12-21, L1 "pair"): their bust, character and outfit beside the host's (-1, "": none).
    std::string partnerCharacter, partnerOutfit;
    int partnerPortrait = -1;
    struct Perk {
        std::string slot, name, icon;
        std::uint32_t argb = 0;
    };
    std::vector<Perk> perks;
    std::vector<BoardTable::Stat> totals;
    struct Arena {
        std::string n, map, points, you, time, kills, hits, diff;
        bool boss = false, cleared = true, ahead = false;  // ahead: this run beats the player's best here
        float bar = 0.0f, youBar = 0.0f;                    // 0..1 of the widest arena
    };
    std::vector<Arena> arenas;
    bool hasBest = false;     // the player's own best is on the board (and this run is not it)
    std::string summary;      // "23,780 points behind, most of it in the Village (5,900)."
    std::string best;         // "Your best: 58,630, 12th"
    std::string report;       // the report's state ("" none): "Press Y again to report this run", "Reported"
    std::string counter;      // "3 OF 11"
    // The player's look (the Season Shop's flex-profile: their LIFETIME BOUNTY and seasons played go in totals).
    std::shared_ptr<const namelook::Look> look;
};

// The name on the boards: a keyboard the D-pad moves on (the first `keys` items are its keys, `columns` to a row; the
// rest its actions under them), the name as typed, and how it will show.
struct NameKeys {
    std::string name;
    std::string count;  // "14 / 24"
    std::string rule;
    bool valid = false;
    int keys = 0, columns = 10;
    bool lower = false;
    std::string steam;  // the Steam name offered ("" none)
    std::string place, score;  // ON THE BOARD: the player's place and points ("" none)
    struct Control {
        std::string key, what;
    };
    std::vector<Control> controls;
};

// The first time (FirstRun): what is sent and the name offered, its three choices the screen's items.
struct BoardsWelcome {
    std::string name;  // the name offered
    std::string from;  // "YOUR STEAM NAME", "A NAME MADE FOR YOU"
    std::vector<std::string> lines;
};

// Split screen's CHARACTERS with both players picking at once (the user's U7 pick, 2026-12-09, split_pick.h): the screen's
// items are the character tiles; each player's pick and their skins (as SKINS' items, each its portrait and title line).
struct SplitPick {
    struct Player {
        int character = -1;          // the tile of the character picked (-1 none)
        std::string name;            // "Leon S. Kennedy, Jacket."
        int portrait = -1;
        std::vector<Item> skins;     // the picked character's skins (SKINS' tiles)
        int wearing = -1;            // the skin worn (-1 none)
    };
    std::array<Player, 2> players;
    std::vector<std::string> help;  // each tile's help (its full name, then its line), for the card of a cursor on it
    int firstPlayer = 0;  // whose PLAYER row opened it (the cursor the menu's input drives without a second pad)
};

// The SHOP's SEASON and WARDROBE tabs (the user's answers on the Season Shop and VIP workshop, 2026-12-10): the BOUNTY
// wallet in place of the Credits while the cursor is on them, each item's price in BOUNTY, and the player's name wearing the
// cursor's item over its help (qp-tryon; Y: the board row and the HUD name wearing it, larger).
struct SeasonShop {
    std::string name;                                            // the player's name on the boards
    std::int64_t bounty = -1;                                    // the wallet's balance (-1 not known yet)
    std::string line;                                            // "WINTER SEASON (TEST) - 61 DAYS LEFT"
    std::vector<std::shared_ptr<const namelook::Look>> looks;    // by item: the name wearing it (none: not a look)
    std::vector<std::int64_t> prices;                            // by item: its BOUNTY price (-1: none)
    std::vector<bool> gifts;                                     // by item: X gives it (a set can't be given)
    bool tryOn = false;                                          // Y: the larger try-on
    bool linked = false;                                         // the wallet's Steam link: the try-on's board row says STEAM
    std::string give;                                            // X's word on a SEASON tile ("Give to Kijuju Kid"; "" none)
    // The Season Shop Rework (2026-12-11): by item, the tile's rarity colour (0xRRGGBB, 0 none: its border), the goal's
    // share saved (0..1; -1 not the goal: the bar under the tile) and whether X pins it as the goal.
    std::vector<std::uint32_t> rarity;
    std::vector<float> goals;
    std::vector<bool> pins;
};

// The main menu's SHOP as a shelf (the user's Shop Rework answers, 2026-12-12, https://claude.ai/artifact/RPmTYhFtrwWwStV427UU3G:
// "Tabs looks a way better way to get them, see them and equip them ... little squares and tabs that show data"): five tabs
// (GUNS, PERKS, MUSIC, SEASON, WARDROBE) with how many of each the player owns, the tab's filters (LT and RT), its squares four
// across with a line of data each, the cursor's item large at the right, and across the top the strip of what the player has
// on. The screen's first `strip.size()` items are the strip's slots; the items after them are the squares, in order.
struct ShopShelf {
    struct Tab {
        std::string name;          // "PERKS"
        int owned = 0, total = 0;  // "23/59" (total 0: no count)
        bool fresh = false;        // something in it is NEW
        int held = -1;             // the WARDROBE's: how many looks it holds, "14" (-1 none; total's count first)
    };
    struct Filter {
        std::string name;   // "STYLE", a character's "CHRIS"
        int portrait = -1;  // a character's face on the chip (-1: its name)
    };
    // A number in the panel: "DAMAGE", "150", its bar (0..1; -1 none).
    struct Fact {
        std::string label, value;
        float bar = -1.0f;
    };
    struct Square {
        std::string line;                                // its data line: "HANDGUN", "STYLE", "12 SONGS", "PLATE"
        std::array<float, 3> bars{-1.0f, -1.0f, -1.0f};  // a gun's damage, rounds and fire rate (0..1; -1 none)
        int face = -1;                                   // a perk's character's face in its corner (-1 none)
        std::string chip;                                // "EQUIPPED", "NEW", "OWNED" ("" none)
        bool dim = false;                                // another character's perk
        bool afford = true;                              // its price can be paid now (else dim, the price red)
        std::string price;                               // "500 CREDITS", "1,500,000 BOUNTY" ("" none: owned, or a contract)
        std::string section;                             // a header above it, starting a new row ("" none)
        int sectionFace = -1;                            // the header's face
        std::uint32_t rarity = 0;                        // its border (0xRRGGBB; 0 none)
        float goal = -1.0f;                              // the pinned goal's share saved (0..1; -1 not the goal)
        std::string who;                                 // the panel's line under its name: "Chris Redfield's STYLE perk"
        std::vector<Fact> facts;                         // the panel's numbers (a gun's at stock)
        std::vector<Fact> top;                           // Y's closer look: the numbers at its top level (a gun's)
        std::vector<std::string> songs;                  // an album's songs (Y's closer look)
        std::string action;                              // A's word here ("Buy", "Equip", "Take off"; "" A does nothing)
        bool pin = false;                                // X pins it as the goal (a Credits item for sale)
        std::string x;                                   // X's own word here ("Open 5", "Scrap"; "" pin's or none)
        std::string y;                                   // the WARDROBE's Y word here ("Hear it"; "" none)
        std::string listTitle;                           // the closer look's list's title ("" SONGS): a crate's WHAT'S INSIDE
        std::vector<std::string> wheel;                  // the taunts' set as the fight's wheel on the side panel (UP, RIGHT, DOWN,
        int wheelLit = -1;                               // LEFT; empty none), the slot lit
        bool listBeside = false;                         // the closer look's list beside its picture, in place of its facts (a crate:
                                                         // its odds' bars are on the side panel)
    };
    struct Slot {
        std::string kind;  // "STYLE", "SUPPLY", "SUPPORT", "SKIN", "PLATE"
        std::string name;  // what is in it ("NONE")
        std::string icon;
        bool empty = true;
        std::string banner;  // a banner's picture behind it (look_pictures.h; "" none): the PLATE slot with a banner worn
        int fresh = 0;             // the WARDROBE's: its looks still NEW ("2 NEW")
        std::uint32_t swatch = 0;  // ... a name colour's own (0xRRGGBB; 0 none)
        std::string x;             // ... X's word on it ("Empty", "Save here"; "" none)
    };
    std::vector<Tab> tabs;
    int tab = 0;
    std::vector<Filter> filters;  // none: the tab has none
    int filter = 0;
    std::vector<Slot> strip;      // the screen's first items
    int portrait = -1;            // the strip's face: who the player plays
    std::string who;              // "CHRIS REDFIELD"
    std::vector<Square> squares;  // by item after the strip
    bool inspect = false;         // Y's closer look of the cursor's square, over the panel
    std::string empty;            // the words of a tab or filter with nothing in it
    // The WARDROBE's locker (the Wardrobe out of the shop workshop, 2026-12-29, "locker"): the strip is the tab's slots down the
    // left, what fits the open one beside them (three across), the cursor's on the right; no filters.
    bool locker = false;
    int open = -1;                // the strip's slot whose looks the squares are
    std::string back;             // B's word on a square ("Back to the slots"; "" Back)
};

// The run's shop between arenas as shelves (the user's Refine shop answers, 2026-12-25,
// https://claude.ai/artifact/MfGeA7arCKLo9W8FPx9JLj; run_shop.h, run_shop_layout.h): no tabs, three labelled shelves five
// across (UPGRADES, GUNS, SUPPLIES); across the top the guns the player carries, their skill and their reroll tokens; under the
// shelves a bar of flat buttons (RESTOCK, ORGANIZE, GIVE online, LEAVE SHOP). The screen's first `squares.size()` items are
// the offers' squares in shelf order; the items after them are the bar's buttons.
struct RunShop {
    // A gun the player carries, in the strip.
    struct Gun {
        std::string key;            // what an offer names it by (Square::gun): solo its instance id, online its item
        std::string name;           // "SIG 556"
        std::uint32_t gameItem = 0;  // its picture
        std::string namedGun;
        std::uint32_t rarity = 0;   // its edge's colour (0xRRGGBB; 0 Common: none)
        int level = 0;              // "LV 2" (0: not known)
        int rounds = -1;            // the rounds held for it, in it and in the grid (-1: not known)
        bool low = false;           // under one magazine: its rounds in red
        bool stored = false;        // in storage, not in the grid
    };
    struct Square {
        int shelf = 0;              // its shelf (RunShop::shelves)
        std::string kind;           // its top line: "UPGRADE", "REFINE · EPIC", "GUN · EPIC", "AMMO", "HEALING", "TOKEN"
        std::string name;           // its name ("SIG 556"; "" the item's label)
        std::string note;           // at the top line's right: "SHORT ₦2,100", "YOU HAVE 1 OF 2" ("" none)
        bool noteShort = false;     // ...in red (what is short)
        std::uint32_t rarity = 0;   // the stripe down its left edge (0xRRGGBB; 0 none)
        std::string change;         // in green at its foot: "LV 2 > 3", "RARE > EPIC" ("" none)
        std::string price;          // its chip: "₦4,500" ("" bought)
        bool afford = true;         // else dimmed, the price red
        bool bought = false;        // BOUGHT stamped across it, dimmed, in its place
        bool low = false;           // ammo for a gun carried under one magazine: LOW in its corner
        std::vector<std::string> guns;  // the strip's guns it is for (Gun::key): an upgrade's, ammo's every gun that takes it
        std::string gunChange;      // what it does to them, lit in the strip: "LV 2 > 3", "+12 RDS"
    };
    std::vector<std::string> shelves;  // the shelves' names by index: "UPGRADES", "GUNS", "SUPPLIES"
    std::vector<Gun> guns;
    std::string skill;                 // the skill's name ("" none), and its level: "LV 1"
    std::string skillLevel;
    std::string skillIcon;
    // Several moves with levels (the Skills Upgrade workshop, 2026-12-27: Battle Suit Jill's four): `skill` is the build's name,
    // `skillLevel` the levels they have of all ("5 OF 12"), and a skill offer under the cursor names its move in the strip.
    bool skillSeveral = false;
    int tokens = -1, tokenMax = 0;     // reroll tokens held and the most (-1: not shown)
    std::vector<Square> squares;       // by item, in order
    int leave = -1;                    // the bar's button that leaves (its item: squares.size() + leave), drawn green with B
};

// PERKS (the user's answers on the Easier perk picking workshop, 2026-12-13, https://claude.ai/artifact/RJw6yKg6kReHuAURcRSrYR;
// perk_picker.h): the character played's three slots and the skin's build, or one slot's perks, as cards down the left, each
// its badge, its name, what it does in a line and a tag at its right (WEARING, a price, "4 TO CHOOSE"); the cursor's at the
// right with its full text (the item's help), what it would replace and its price. By item.
struct PerkPicker {
    struct Card {
        std::string kind;          // the slots' screen: the slot over the name ("STYLE", "SKIN"); "" on a slot's list
        std::string line;          // what it does, in a line
        std::string tag;           // at its right: "WEARING", "120 CREDITS", "4 TO CHOOSE" ("" none)
        std::string fresh;         // its chip: "NEW", "2 NEW" ("" none)
        std::string who;           // the panel's line under its name: "Chris's own STYLE perk"
        std::string instead;       // the panel's "IN PLACE OF IRON GRIP" ("" none)
        std::string action;        // A's word ("Choose", "Wear", "Take off", "Buy and wear", "Skins"; "" A does nothing)
        std::int64_t price = -1;   // not owned yet: its Credits (the panel's Price and You keep / Short by; -1 none)
        bool worn = false;         // a slot's list: the one worn, lit olive
        bool empty = false;        // an empty slot: EMPTY in rust
        bool dim = false;          // not owned yet
        bool afford = true;        // its price can be paid now
    };
    std::string who;               // "CHRIS REDFIELD"
    std::string line;              // under it: "YOUR THREE PERKS AND YOUR SKIN'S BUILD", "STYLE: 4 TO CHOOSE"
    int portrait = -1;             // their face
    std::vector<Card> cards;       // by item
};

// ACHIEVEMENTS as tiles and a card (the user's answers on the Achievements that fit workshop, 2026-12-13,
// https://claude.ai/artifact/4U4p4AMHJPQt65AgzTQmqG: "tiles" four across like the SHOP's squares, and at the right "a card
// with the tiers"): the cursor's tab as squares, each its medal (a bust on CHARACTERS and UNLOCKS), name, diamonds, bar and
// count; the cursor's achievement as a card: its medal and name with its tier and the next, the goal and a bar, then its
// tiers as a ladder (CAREER), a character's five as a checklist (CHARACTERS, an event's missions) or what it gives, a line
// each; a foot line with when it was earned, how many players have it and whether it is pinned. By item.
struct AchievementCard {
    // A line under the card's heading: a CAREER tier, a mastery or a mission (a checklist), a look it gives.
    struct Line {
        std::string mark;      // a tier's numeral "III"; a look's kind "TITLE"
        std::string name;      // a tier's goal "5,000"; a mastery's or mission's name; a look's name "EXTERMINATOR"
        std::string sub;       // a mastery's or mission's goal: "Kill 500 enemies."
        std::string credits;   // a tier's "+500 CR"; a mission's "+600,000 BOUNTY"
        std::string gives;     // a tier's looks "TITLE EXTERMINATOR"; a mastery's "PLATE CHRIS'S COLOURS"
        std::string count;     // "212 / 500", "DONE"
        std::string icon;      // a mastery's or mission's medal
        int metal = 0;         // 1 bronze .. 4 platinum (0 none)
        bool done = false;
        bool next = false;     // the next tier to earn: lit
        float bar = -1.0f;     // its progress 0..1 (-1 none)
    };
    enum class Kind : std::uint8_t { Gives, Tiers, Checklist };
    // An icon's tint (Item::tint) not earned yet, and an UNLOCKS tile's once open.
    static constexpr std::uint32_t kDark = 0xFF5B4A3Cu;
    static constexpr std::uint32_t kOpen = 0xFFA6D46Fu;
    Kind kind = Kind::Gives;
    std::string name;          // "Majini Hunter", "Chris Redfield", "???"
    // Under the name: `tier` ("TIER II OF V", "1 OF 5", "GOLD") and `next` ("NEXT: III, SILVER", "ALL FIVE: CHRIS MASTER",
    // "16 DAYS LEFT"), each in a metal's colour (1..4), the dust (tier) or the gold (next) at 0, the green at -1.
    std::string tier, next;
    int tierMetal = 0, nextMetal = 0;
    std::string goal;          // "Kill 5,000 enemies." (a secret's hint while it is not earned)
    std::string note;          // under the goal, small: "The boards' server checks it.", "Counted each time."
    float bar = -1.0f;         // the progress (0..1; -1 none)
    std::string count;         // "1,234 / 5,000"
    std::string head;          // the lines' heading: "TIERS", "MASTERY", "MISSIONS", "GIVES"
    std::vector<Line> lines;
    std::string after;         // under them: "The skull badge takes each tier's metal.", "ALL FIVE: THE TITLE CHRIS MASTER"
    std::string foot;          // "EARNED 10 DEC · 31% OF PLAYERS HAVE IT · PINNED"
    // The square: under its name either `tileLine` (a secret's hint, a feat's metal: in `tileLineMetal`'s colour, muted at
    // 0) or the diamonds, a bar and the count.
    std::string tileLine;
    int tileLineMetal = 0;
    float tileBar = -1.0f;
    std::string tileCount;     // "1,234 / 5,000", "DONE", "1 OF 5"
    bool tileDone = false;     // the count in green
    bool tileDim = false;      // its bust dimmed: an outfit or character still locked
    // The footer's words for A and Y on it ("" none: A or Y does nothing here).
    std::string pin, wear;
};

// MOD SETTINGS' STEAM LINK (ScreenId::SteamLink): the link's address and its QR code, what is happening.
struct SteamLinkCard {
    std::string url;               // "" while it is asked for
    std::string code;              // "7K2QD9XA"
    std::vector<bool> qr;          // the QR code's modules, row by row
    int qrSize = 0;
    std::string state;             // "WAITING FOR STEAM", "LINKED", "THE CODE RAN OUT"
    std::string line;              // what to do
    bool linked = false;
};

enum class Panel { Menu, Results, Reward, Shop, Inventory, Route, Waiting, Count };

struct Screen {
    std::shared_ptr<const aim::Options> aimPreview;
    std::string header;  // small line above the list
    std::vector<Item> items;
    std::string empty_help;  // help line when there are no items
    int portrait = -1;       // bust shown when the cursor row has none (-1 = none)
    int grid = 0;            // the first `grid` items are cells, three per row
    Panel panel = Panel::Menu;
    std::string owner;       // player or character using this screen
    int stage = -1;          // stage picture shown when the cursor row has none (-1 = none)
    std::int64_t money = -1;  // the player's Naira, after the header (-1 none)
    float health = -1.0f;     // the player's health beside it, a share of the most (the QoL Ideas workshop; -1 none)
    int healthMax = 0;        // ... and the most, in points (0: not known)
    bool healthOnRevive = false;  // the online shop's projection for a fallen player
    bool credits = false;     // `money` and the prices are the profile's Credits (the menu's SHOP), not Naira
    int gridColumns = 3;      // the cells' columns (the shop's tiles: 4)
    RunMap map;               // NEXT ROUTE's run map (no layers: none)
    Lobby lobby;              // the Rogue lobby's cards (no cards: none)
    bool loading = false;     // a loading card: `stage`'s picture across the panel, the header, the help and a tip
    VoteDraw draw;            // a loading card's route vote draw (none: id 0)
    // An online loading card's two players under the map, each name in its look (qp-loading, the Achievement Looks
    // workshop: "the online loading card shows both players' banners"); empty: none.
    struct LoadingPlayer {
        std::string name;
        std::shared_ptr<const namelook::Look> look;  // none: plain
        int portrait = -1;
        std::string status;
    };
    std::vector<LoadingPlayer> loadingPlayers;
    std::string motion;       // names the screen for the menus' entrance motion when its header carries live values
                              // (credits, a picked item); empty: the header names it
    // CHARACTERS and SKINS (the user's design, 2026-11-30, the canvas "Character Select Rework"): the items are portrait
    // tiles across the panel, each its portrait (Item::portrait) with its label under it, as big as MENU TEXT says; the
    // cursor's help in a strip under them (its first line a title) and its detail as a tag.
    bool portraits = false;
    // ONLINE CO-OP as doors (the Online view, the user's pick "doors", 2026-12-24): a saved run's banner (its items keyed
    // online:continue and online:abandon), three big doors and the small ones (doors_layout.h places them by key).
    bool doors = false;
    std::string focus;        // the key of the item the cursor starts on when the screen opens (empty: the first)
    Roulette roulette;        // a style stage's boxes: the roulette over the loot's list (id 0: none)
    StageClear stageClear;    // the stage's end, played over the panel (id 0: none)
    RunEnd runEnd;            // the run's end, played over the panel (id 0: none)
    StopScene stopScene;      // a "?" stop's screen (id 0: not one)
    StopReveal stopReveal;    // a stop choice's reveal, over the screen that follows it (id 0: none)
    RefineReveal refineReveal;  // a refine's reveal, over the screen after it was bought or picked (id 0: none)
    RandomDraw randomDraw;      // RANDOM's reveal (ScreenId::RandomDraw; id 0: none)
    // A press of A by itself at this GetTickCount64 time (0: never; RANDOM's reveal goes on once its reel rests), once.
    std::uint64_t goAt = 0;
    // Every item is the player's (a style stage's boxes; the user, 2026-12-01: "make it so you understand you get
    // everything"): no row stands out as a choice, A takes them all.
    bool takeAll = false;
    // The refined LEADERBOARDS' screens (none: not one), shared so a frame's copy costs nothing.
    std::shared_ptr<const BoardTable> board;
    std::shared_ptr<const std::vector<BoardRun>> boardRuns;  // by item
    std::shared_ptr<const NameKeys> nameKeys;
    std::shared_ptr<const BoardsWelcome> welcome;
    std::shared_ptr<const SplitPick> splitPick;  // split screen's CHARACTERS, both players at once (none: not it)
    std::shared_ptr<const MusicShelf> music;  // the MUSIC screen's covers (none: not it)
    std::shared_ptr<const Browse> browse;     // Browse Hosts' list, its search and its joining card (none: not it)
    std::shared_ptr<const SeasonShop> season;        // the SHOP's SEASON and WARDROBE tabs (none: no season)
    std::shared_ptr<const ShopShelf> shop;           // the main menu's SHOP as a shelf (none: not it)
    std::shared_ptr<const RunShop> runShop;          // the run's shop between arenas as shelves (none: not it)
    std::shared_ptr<const SteamLinkCard> steamLink;  // MOD SETTINGS' STEAM LINK (none: not it)
    std::shared_ptr<const std::vector<AchievementCard>> achievements;  // ACHIEVEMENTS' tiles and cards, by item (none: not it)
    std::shared_ptr<const PerkPicker> perks;  // PERKS' slots or a slot's perks as cards, by item (none: not it)
    // The menu opens with this screen above this one (the leaderboards' first time, 2026-12-03); -1 none. Main's only.
    int openAbove = -1;
    // A confirm card (ScreenId::Confirm): `header` the question, items[0] going on (its label A's word, its help what is
    // lost), items[1] keeping things as they are (B's word); drawn as a card with the two side by side.
    bool confirm = false;
    // STATISTICS: its items drawn as tiles (Item::tileNumber...), grouped in their sections, the cursor's help under them.
    bool stats = false;
    // Its items are in tabs (Item::category, each tab's items together) and only the cursor's tab shows: up and down go round it,
    // LB and RB open the next one, a click on a tab's name opens it (MOD SETTINGS, settings_tabs.h).
    bool oneTab = false;
    // A KEYS row waits for its new key (MOD SETTINGS, sound_keys.inc): the menu's own keys don't move the cursor, change the tab
    // or choose; B, Esc or the mouse's right button ask the model (Model::Press "CANCEL-CAPTURE"), which keeps the old key.
    bool keyCapture = false;
    // The footer's words for A, X and Y on a screen whose buttons do their own thing (TESTS: "Worked", "Didn't", "Not tried";
    // Model::Press takes X and Y); empty: the usual ones.
    std::string chooseWord, xWord, yWord;
    std::string backWord;  // B's word on such a screen (YOUR ONLINE RUN: "Skip"); empty: "Back"
    // B asks the model first (Model::Press "BACK"; the WARDROBE's: from a look back to its slot); Stay: the usual back.
    bool backPress = false;
    // The cursor resting on an item (0.4 s) tells the model once a visit (Model::Press "REST"; the WARDROBE's NEW goes once seen,
    // the open slot follows the cursor); Refresh rebuilds it without a sound.
    bool restPress = false;
};

enum class Outcome {
    Stay,      // nothing happened
    Refresh,   // the screen content changed (rebuild it)
    Push,      // open `next`
    Back,      // close this screen
    StartRun,  // leave the mod menu into the game's Mercenaries flow
    StartNativeMercenaries,  // same native handoff, without marking a mod run as started
    Denied,    // play the game's error sound
    Close,     // close every screen of this host
    // Close this screen and the ones above `next`, `next` too; this screen alone when `next` is not open (a skin picked
    // closes SKINS and CHARACTERS: the user, 2026-11-30, "when you select it should bring you back to the main menu").
    BackPast,
    // Close the screens above `next` (it stays, rebuilt); when `next` is not open, this screen gives way to it (the run map's
    // B back to the shop, 2026-12-22: the shop under it, or a resumed run's map alone).
    BackTo,
};

struct Decision {
    Outcome outcome = Outcome::Stay;
    ScreenId next = ScreenId::Main;
    std::string focus;  // Refresh: the cursor moves to the item with this key (empty: it stays)
};

// Implemented by mod.cpp. Both calls arrive on the game's menu thread.
struct Model {
    virtual ~Model() = default;
    virtual Screen Build(ScreenId id) = 0;
    virtual Decision Decide(ScreenId id, int index) = 0;
    // A screen's own button (the refined LEADERBOARDS, 2026-12-03): "X", "Y" when no item carries it, "R3", "START",
    // "LT"; `index` the cursor's item. The cursor stays (Decision::focus moves it).
    virtual Decision Press(ScreenId id, const std::string& button, int index) { (void)id; (void)button; (void)index; return {}; }
    // M10: split-screen screens of each player's own (match_ui). How many players have them (1:
    // one screen for both, in turns); the screen `seat` belongs on now, given the first one of its
    // stack; and Build and Decide for that player.
    virtual int SplitSeats() { return 1; }
    virtual ScreenId SeatScreen(int seat, ScreenId current) { (void)seat; return current; }
    virtual Screen BuildFor(ScreenId id, int seat) { (void)seat; return Build(id); }
    virtual Decision DecideFor(ScreenId id, int index, int seat) { (void)seat; return Decide(id, index); }
};
void SetModel(Model* model);

// Queues the Play menu hooks; call before MH_ApplyQueued.
bool Install();
// Game thread: restores the borrowed messages when the menu has closed.
void OnGameTick();
// True while the Play menu is on screen and waiting for input (not while it
// fades out after a choice).
bool MenuAtInput();
bool IsShowing(ScreenId id);
/// Ask the next Play-menu frame to rebuild its current Rogue screen from the model.
void RequestRefresh();
/// Queue the game's Mercenaries flow handoff from the next Play-menu frame.
void RequestStartNativeMercenaries();
/// Developer: log every distinct label/help draw call of other screens (message id, position,
/// scale) to learn a screen's layout before hosting mod screens in it.
void EnableDrawProbe();
/// Developer tests: the game believes it owns no Extra Content, and/or its Mercenaries row is closed.
void SetDevSimulation(bool noExtraContent, bool mercenariesLocked);

// Shared with the in-match host (match_ui): the borrowed message slots, the game's text
// draw, menu input and list navigation. Slots 0..7 are rows, 8 the help, 9 the header.
constexpr int kHelpSlot = 8;
constexpr int kHeaderSlot = 9;
bool TextsReady();
/// The game's font is not Latin (Japanese, Chinese, Russian): no Rogue row on the Play menu, no borrowed texts.
bool TextsFailed();
/// While held, the borrowed messages stay applied outside the Play menu (in-match screens).
void HoldTexts(bool hold);
void SetSlotText(int slot, const std::string& text);
/// `self` is the screen object the text is drawn for (the routine reads its layout context).
void DrawSlot(std::uintptr_t self, int slot, int x, int y, float scale, std::uint32_t argb);
std::uint32_t InputBits();
std::uint32_t PadBits(std::size_t offset);
int Navigate(std::uintptr_t self, int cursor, int count);
/// Move: the cursor-move tick (silent when its signature is missing).
enum class SoundKind { Decide, Cancel, Deny, Move };
void Sound(SoundKind kind, std::uintptr_t self);
std::string WrapText(const std::string& text, std::size_t width);
/// A label's width in canvas units is scale x (kGlyphUnit x its glyph widths + kGlyphSpacing per
/// glyph): fitted to the perk lists at 1920x1080 (cursor rows exact, the others about 4 % wide).
constexpr float kGlyphUnit = 0.1907f;
constexpr float kGlyphSpacing = 5.64f;
/// Half the drawn width of a slot's first line at `scale` (canvas units); labels are centred on x.
float SlotHalfWidth(int slot, float scale);
/// A visible mod-menu row with an icon. Its unscaled label metrics give the
/// icon a fixed position even when the game's cursor enlarges the label.
struct RowIcon {
    std::string icon;
    int stage = -1;  // a stage's picture instead of the icon
    int x = 0, y = 0;
    int textWidth = 0;
    int glyphs = 0;
    std::uint32_t argb = 0;
};
/// Empty unless the mod menu is up and waiting for input (no icons over its fades).
std::vector<RowIcon> VisibleRowIcons();
/// The costume slot whose bust goes with the cursor row (its own, else the screen's); -1 when
/// there is none or the mod menu is not up and waiting for input.
int CursorPortrait();
/// The stage (0..7) whose picture goes with the cursor row (its own, else the screen's); -1 as CursorPortrait.
int CursorStage();
/// The game's Organize/Buy screen labels its two grids with mes_system 2366 and 2367 ("Chris",
/// "Sheva"); these texts stand in for them until RestoreItemBoxLabels. False (labels kept) when
/// the messages are not loaded or are not those names.
bool SetItemBoxLabels(const std::string& first, const std::string& second);
void RestoreItemBoxLabels();
/// The pause screen's page-4 row (END CO-OP PLAY, mes_system 1842 and its help 1843: research/pause-menu-row.md) reads
/// `label` and `help` until RestorePauseRunLabels: the RUN card's ROGUE: RUN row. False (nothing lent) when the messages are
/// not loaded, the font is not Latin, or the pause's label table does not name 1842 for page 4.
bool SetPauseRunLabels(const std::string& label, const std::string& help);
void RestorePauseRunLabels();
/// Developer: the layout element `name` of the uId screen `screen` (its layer: screen +0x18), 0 when
/// none; for the UI lab's layout tests.
std::uintptr_t LayoutElementOf(std::uintptr_t screen, const char* name);
/// Developer: the layout element `name` on layout layer `layer` (0..0x5B), 0 when none.
std::uintptr_t LayoutElementOnLayer(int layer, const char* name);
/// Developer: logs every loaded message (any language, any file) whose text is `text`.
void LogMessagesWith(const std::string& text);
/// Developer: mes_system message `id` shows `text` (empty: the game's again).
void SetMessageText(int id, const std::string& text);
/// Game item `item`'s name in the loaded item messages (mes_item) shows `text` (empty: the game's again): a
/// charm's name over the treasure it stands for. False when no loaded message was changed.
bool SetItemName(std::uint32_t item, const std::string& text);
void RestoreItemNames();
/// Game item `item`'s own name in the loaded item messages (mes_item, the game's language first; letters, digits, space
/// and , . - ( ) ?, a glyph the mod does not know as '+' between two letters, else left out). Empty when none is loaded.
std::string GameItemName(std::uint32_t item);
/// The next time the Play menu waits for input, the mod menu opens by itself on `screen`
/// (above its main screen), as if ROGUE MERCENARIES had been chosen: a finished run's results.
void OpenOnPlayMenu(ScreenId screen);
/// A card opened above the Rogue menu by itself (online_ask.h's questions after an online try): at the next menu frame where
/// the top screen is Main or ONLINE CO-OP, whenever that is (the menu open now, or the next time it opens). One at a time;
/// CancelOpenAbove takes it back if it has not opened yet. It takes no button for its first kOpenedAloneMs: a press meant for
/// the screen below, or for the game, never answers it.
inline constexpr std::uint64_t kOpenedAloneMs = 1000;
void OpenAbove(ScreenId card);
void CancelOpenAbove(ScreenId card);
/// Developer mode (M10 F0): at the next Play menu waiting for input, the game's own decide on its
/// Mercenaries row, with no run (the game's Mercenaries menu, played as the game plays it).
void DecideMercenariesOnPlayMenu();
void CancelOpenOnPlayMenu();
/// OpenOnPlayMenu only while nothing else waits to open (a run's results, ONLINE CO-OP after an online run): true when
/// `screen` was put there by this call. CancelOpenOnPlayMenuOf takes back `screen` alone (another screen put there since stays).
bool OpenOnPlayMenuIfFree(ScreenId screen);
void CancelOpenOnPlayMenuOf(ScreenId screen);
// True once (then cleared) after the player chose START RUN.
bool TakeChosen();
bool Chosen();

}  // namespace rmre5::nativemenu
