#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "native_menu.h"
#include "split_pick.h"
#include "ui_prompts.h"

// In-match host for the Rogue menus. Each couch seat has an independent stack, cursor and
// viewport. Local runs pause the world during intermission; online sessions keep it running.
namespace rmre5::matchui {

bool Install();
bool Available();
void SetModel(nativemenu::Model* model);
/// The game's own pause menu is showing (uIdPause00 out of its closed state).
bool PauseMenuOpen();
/// The RUN card's ROGUE: RUN row on the game's pause screen (the user's pick in the Smaller Improvements workshop,
/// 2026-12-09, S1 "On the game's pause screen"; research/pause-menu-row.md): on while a local run's arena is on (the mod
/// sets it each tick). Chosen, the pause closes as RESUME closes it and TakePauseRunRow answers the player's seat once
/// (-1: not chosen).
void SetPauseRunRow(bool on);
int TakePauseRunRow();

enum class Presentation {
    PauseWorld,  // local and single-player runs: freeze the arena under the screen
    LiveWorld,   // online intermission: show the screen while the game keeps ticking
};

/// Opens the screen stack at `first` with the requested world behavior; no-op when already open. `seat` 0 or 1: a screen
/// of that player's own (the tester's in the fight): in a split screen only their half shows it, and Back on its first
/// screen closes it.
void Open(nativemenu::ScreenId first, Presentation presentation = Presentation::PauseWorld, int seat = -1);
/// Closes every screen and resumes the world.
void Close();
bool IsOpen();
/// RE5 just drew the ground item's picture for this sPlayer slot (before any pickup input).
bool PickupPromptVisible(int slot);
/// Atomically install an exclusive model and open a screen if no screen is up.
/// Restores the previous model whenever the owned screen closes. The owner must
/// outlive the screen. False leaves the existing model/screen untouched.
bool OpenOwned(nativemenu::Model* owner, nativemenu::ScreenId first, Presentation presentation);
/// Close only if this model owns the screen, restoring the previous model.
bool CloseOwned(nativemenu::Model* owner);
bool IsOwnedBy(const nativemenu::Model* owner);
int OwnedCursor(const nativemenu::Model* owner);
/// Ask the next in-match frame to rebuild the active screen from its model.
/// Safe to call from the coordinator without acquiring the match UI lock.
void RequestRefresh();

/// The fight's HUD texts in the game's font, laid out like the Mercenaries HUD: the arena on
/// the left (where the score was), a label under the counter in the clock's place, supplies
/// on the right (where the combo was) and a notice line above. Empty texts are not drawn.
struct Hud {
    std::string notice;
    std::string left;
    std::string center;
    std::string right;
    // M10: two players on the game's split screen. The game's text routine draws in the top
    // view only; the overlay draws the texts on the bottom half (mod.cpp DrawSplitHud).
    bool split = false;
};
void SetHud(const Hud& hud);

/// M10: the players' pads, as the game numbers them (its XInput user; -1 the keyboard, -2 not
/// known). Player 2's own screens need theirs. `keyboardSeat`: the player the keyboard and mouse belong to (0 or 1; -1 not
/// known: the game's own keyboard switch, player 1 when they have no pad).
void SetPlayerPads(int one, int two, int keyboardSeat = -1);
/// User's saved Rogue menu text size: 0 standard, 1 large, 2 extra large.
void SetSplitTextSize(int size);
int MenuTextSize();
/// `triggers`: a screen whose LB and RB change its tab pages with LT and RT (the Achievements that fit workshop, 2026-12-13:
/// its pages had no button on a pad).
unsigned DetailButtons(int pad, bool keyboard, bool triggers = false);
void ObserveMenuInput(int pad, bool keyboard, bool pointerUsed, bool confirm, bool back);
/// Screens drawn outside a native menu (the Rogue lobby, 2026-11-29): the buttons RE5's own menus read this frame (its
/// menu input query, the primary pad's and the keyboard's repeat) and its list step on them (up/down, repeat, wrap).
struct MenuButtons {
    std::uint32_t trigger = 0, repeat = 0;
};
MenuButtons PrimaryMenuButtons();
int StepList(const MenuButtons& buttons, int cursor, int count);
/// The portrait tiles' cursor (CHARACTERS, SKINS): left, right, up and down by the game's menu directions, the columns those
/// of MENU TEXT `textSize`.
int StepPortraits(const MenuButtons& buttons, int cursor, int count, int textSize);
/// The MUSIC screen's covers: the D-pad four ways (music_layout.h).
int StepMusic(const MenuButtons& buttons, int cursor, int count);
/// The main menu's SHOP shelf: the D-pad four ways over its squares and the strip above them (shop_layout.h).
int StepShop(const MenuButtons& buttons, int cursor, const nativemenu::ShopShelf& shelf, int textSize);
/// The run's shop's shelves (run_shop_layout.h): the D-pad over the squares and onto the bar of buttons under them; `items` the
/// screen's.
int StepRunShop(const MenuButtons& buttons, int cursor, const nativemenu::RunShop& shop, int items);
/// ACHIEVEMENTS' tiles (achievements_layout.h): four ways inside the cursor's tab.
int StepAchievements(const MenuButtons& buttons, int cursor, const nativemenu::Screen& screen, int textSize);
/// ONLINE CO-OP's doors (doors_layout.h): the D-pad along a line of doors and between them.
int StepDoors(const MenuButtons& buttons, int cursor, const nativemenu::Screen& screen, int textSize);
/// The model the MUSIC screen and an album's songs are built and decided by, whichever model owns the other screens (the
/// online screens' own included), and that the View button asks to open MUSIC (mod.cpp's).
void SetMusicModel(nativemenu::Model* model);
/// A player's screen here shows `id` now.
bool Showing(nativemenu::ScreenId id);
/// The leaderboards' name keyboard (boardlayout::StepKeys): the first `keys` items its keys, `columns` to a row, the rest
/// its actions under them; the cursor moved four ways by the game's menu directions.
int StepNameKeys(const MenuButtons& buttons, int cursor, int keys, int count, int columns);
/// Left (-1) or right (+1) by the game's menu directions this frame (pressed or repeating); 0 neither.
int MenuLeftRight(const MenuButtons& buttons);
std::string MenuControlHint(int pad, bool select, const std::string& backAction);

/// The newest of the mod's messages (its toasts: "Sold for ₦1,200", "Banked 30 Rogue credits."), for the strip above a
/// Rogue screen's buttons (the user's pick in the Smaller Improvements workshop, 2026-12-09, U1: "a strip above the
/// buttons", 4 s). `age` seconds since it came; empty text: none now.
struct MenuMessage {
    std::string text;
    float age = 0.0f;
};
using MenuMessageSource = MenuMessage (*)();
void SetMenuMessageSource(MenuMessageSource source);
MenuMessage CurrentMenuMessage();
/// How long the strip shows a message.
inline constexpr float kMenuMessageSeconds = 4.0f;

/// Logical coordinates use the game's centred 1280x720 canvas. Split halves have 360 units of
/// height, with y measured from each half's top.
struct ViewRow {
    std::string label;
    std::uint32_t argb = 0;  // 0xAARRGGBB
    bool selected = false;
    bool locked = false;
    bool cell = false;  // a grid cell (a box), not a listed row
    int index = 0;      // the screen's item
    std::string key;
    std::string icon;
    std::string detail;
    int stage = -1;  // a stage's picture on the row (nativemenu::Item::stage)
    std::int64_t price = -1;  // nativemenu::Item's price, category, button and level
    std::string category;
    std::string button;
    std::string level;
    std::uint32_t gameItem = 0;  // nativemenu::Item's: the item's own picture in place of the icon
    std::string namedGun;        // nativemenu::Item's: a named gun's own picture before gameItem's
    int portrait = -1;           // nativemenu::Item's portrait and badge (a portrait screen's tile)
    std::string badge;
    std::string ascension;       // nativemenu::Item's: a portrait tile's Ascension badge ("A3")
    std::uint32_t tint = 0;      // nativemenu::Item's: a SHOP tile's icon colour, a portrait tile's picture (0xAARRGGBB; 0 white)
    int metal = 0;               // nativemenu::Item's: an ACHIEVEMENTS row's metal (1 bronze .. 4 platinum), cast when earned
    bool cast = false;
    std::vector<int> pips;       // nativemenu::Item's: CAREER's tiers, each its metal, negative while not earned
    bool stepper = false;        // nativemenu::Item's: left and right change the row's value
    std::string value;           // nativemenu::Item's: the value between the arrows ("◀ LARGE ▶")
    bool valueAtStart = false;
    bool valueAtEnd = false;
    float hold = 0.0f;           // nativemenu::Item's: seconds A is held to choose it (hold_press.h)
    bool clickChooses = false;   // nativemenu::Item's: the mouse's click chooses it without the hold (SELL)
    float held = 0.0f;           // how full its bar is now (0..1)
    std::string tileNumber, tileCaption, tileSection;  // nativemenu::Item's: a STATISTICS tile
    healthbar::Change health;    // nativemenu::Item's: what it does to the player's health (none: no bar)
    std::string help;            // nativemenu::Item's, for a screen whose items each show theirs (ONLINE CO-OP's doors)
};
struct View {
    std::shared_ptr<const aim::Options> aimPreview;
    std::string header;
    std::string motion;  // nativemenu::Screen's: the screen's name for the entrance motion (empty: the header)
    std::string help;  // wrapped by the renderer for the selected text size
    std::vector<ViewRow> rows;  // the visible rows (a grid's cells first)
    int grid = 0;               // the screen's first `grid` items are cells, three to a row
    nativemenu::Panel panel = nativemenu::Panel::Menu;
    bool compact = false;
    int textSize = 0;
    int totalItems = 0;
    int firstListed = 0;  // absolute item index of the first visible non-cell row
    std::string owner;
    int portrait = -1;
    bool portraitSlot = false;
    int stage = -1;  // the cursor row's stage picture, above the help
    int pad = -2;            // -2 uses the primary controller; -1 is keyboard only
    bool keyboard = true;
    std::string backAction;
    std::int64_t money = -1;  // nativemenu::Screen's money, cell columns and run map
    float health = -1.0f;     // nativemenu::Screen's: the player's health beside the money (-1 none)
    int healthMax = 0;
    bool healthOnRevive = false;
    bool credits = false;     // nativemenu::Screen::credits: the money and prices are Credits
    int gridColumns = 3;
    nativemenu::RunMap map;
    nativemenu::Lobby lobby;  // the Rogue lobby's cards and banner (no cards: not the lobby)
    bool loading = false;     // the loading card (nativemenu::Screen::loading)
    nativemenu::VoteDraw draw;  // its route vote draw (nativemenu::Screen::draw)
    std::vector<nativemenu::Screen::LoadingPlayer> loadingPlayers;  // its two players' banners (nativemenu::Screen's)
    std::vector<std::string> categories;  // the shop's tabs in order (from its items); empty: no tabs
    bool oneTab = false;          // nativemenu::Screen::oneTab: only the cursor's tab shows, its items [listFrom, listTo)
    int listFrom = 0, listTo = 0;
    bool portraits = false;  // nativemenu::Screen's portrait tiles: every item a row, firstListed the first row shown
    std::vector<nativemenu::MoveLine> moves;  // the cursor tile's moves (a SKINS tile's), under the tiles
    std::shared_ptr<const nativemenu::SplitPick> splitPick;  // nativemenu::Screen's: both players' CHARACTERS (none: not it)
    splitpick::State splitState;                             // its two cursors (native_menu.cpp)
    nativemenu::Roulette roulette;  // a style stage's boxes (nativemenu::Screen::roulette): its band over the list
    nativemenu::StageClear stageClear;  // the stage's end (nativemenu::Screen::stageClear), played over the panel
    nativemenu::RunEnd runEnd;          // the run's end (nativemenu::Screen::runEnd), played over the panel
    nativemenu::StopScene stopScene;    // a "?" stop's screen (nativemenu::Screen::stopScene)
    nativemenu::StopReveal stopReveal;  // a stop choice's reveal (nativemenu::Screen::stopReveal), over the panel
    nativemenu::RandomDraw randomDraw;  // RANDOM's reveal (nativemenu::Screen::randomDraw), the panel's whole body
    nativemenu::RefineReveal refineReveal;  // a refine's reveal (nativemenu::Screen::refineReveal), over the panel
    std::vector<nativemenu::StatSection> sections;  // the cursor item's upgrade or refine lines (nativemenu::Item::sections)
    std::vector<healthbar::MaxRow> healthRows;      // the cursor item's health (nativemenu::Item::healthRows)
    bool takeAll = false;  // nativemenu::Screen::takeAll: every row the player's
    // The refined LEADERBOARDS' screens (nativemenu::Screen's; none: not one) and the cursor's item.
    std::shared_ptr<const nativemenu::BoardTable> board;
    std::shared_ptr<const std::vector<nativemenu::BoardRun>> boardRuns;
    std::shared_ptr<const nativemenu::NameKeys> nameKeys;
    std::shared_ptr<const nativemenu::BoardsWelcome> welcome;
    std::shared_ptr<const nativemenu::MusicShelf> music;  // the MUSIC screen's covers (none: not it)
    std::shared_ptr<const nativemenu::Browse> browse;     // Browse Hosts (none: not it)
    std::shared_ptr<const nativemenu::SeasonShop> season;        // the SHOP's SEASON and WARDROBE tabs (none: no season)
    std::shared_ptr<const nativemenu::ShopShelf> shop;           // the main menu's SHOP as a shelf (none: not it)
    std::shared_ptr<const nativemenu::RunShop> runShop;          // the run's shop between arenas as shelves (none: not it)
    std::shared_ptr<const nativemenu::SteamLinkCard> steamLink;  // MOD SETTINGS' STEAM LINK (none: not it)
    // ACHIEVEMENTS' tiles and cards, by item (nativemenu::Screen's; none: not it): every item a row, firstListed the first
    // row of the cursor's tab shown (achievements_layout.h).
    std::shared_ptr<const std::vector<nativemenu::AchievementCard>> achievements;
    std::shared_ptr<const nativemenu::PerkPicker> perks;  // PERKS' cards, by item (nativemenu::Screen's; none: not it)
    // The pad's View button (the keyboard's M) opens MUSIC from this screen: its prompt in the footer (the user's Music Menu
    // answer, 2026-12-08: "the View button ... in every Rogue menu's footer").
    bool musicButton = false;
    bool confirm = false;  // nativemenu::Screen::confirm: a confirm card, rows 0 (go on) and 1 (keep)
    bool stats = false;    // nativemenu::Screen::stats: STATISTICS' sections of tiles (every row)
    bool doors = false;    // nativemenu::Screen::doors: ONLINE CO-OP's doors (every row, each with its help; doors_layout.h)
    std::string chooseWord, xWord, yWord;  // nativemenu::Screen's: the footer's words for A, X and Y (empty: the usual)
    int cursor = 0;
    bool confirmIsB = false;               // the game's confirm is the B button (its own setting): the glyphs swap
    prompts::Input input = prompts::Input::Pad;  // what the player uses now: the prompts are its buttons or keys
    std::string confirmKey = "Enter", backKey = "Esc";  // the keyboard's confirm and back keys, as last pressed
};
/// The view's prompts follow the device its player uses now (its pad's hints: the last device pressed or moved).
void ApplyControlHints(View& view);
/// Once a frame for a screen's player: a pad button or a menu key pressed makes that device the prompts' (the mouse's
/// moves are seen by ObserveMenuInput).
void ObserveDevice(int pad, bool keyboard);
/// The keyboard's keys for the pad's shortcuts, held now (R as X 0x4000, F as Y 0x8000, Q as LB 0x0100, E as RB 0x0200),
/// with the game's window in front; 0 otherwise.
unsigned KeyboardShortcutBits();
/// A row of buttons (the Rogue lobby's bar): left or up one, right or down one, by the game's menu directions.
int StepBar(const MenuButtons& buttons, int at, int count);
/// Reads the latest published Rogue menu for this seat.
bool SplitView(int seat, View& out);
/// Split screen's vote on one map: both players' screens are the vote (one may wait, having voted) and one of them has
/// the run's map; the overlay draws them together on the whole screen (DrawSplitRoute).
bool SharedRouteViews(View& first, View& second, bool& haveFirst, bool& haveSecond);

/// Developer (the UI lab): texts drawn with the game's text routine while no screen is open, each
/// a borrowed message slot (3..7, 9) drawn at its place, scale and 0xAARRGGBB colour; one slot's
/// text may be drawn several times. Empty: none.
struct LabText {
    int slot = 3;
    std::string text;
    int x = 640, y = 360;
    float scale = 0.5f;
    std::uint32_t argb = 0xFFFFFFFFu;
};
void SetLabTexts(std::vector<LabText> texts);

/// Developer: the world-pause request bit the pause menu uses.
void SetWorldPause(bool paused);
/// While a screen is up: the pause again if something cleared it (coming back to the game window).
/// True when it had to be asked again.
bool HoldWorldPause(const char* why);

}  // namespace rmre5::matchui
