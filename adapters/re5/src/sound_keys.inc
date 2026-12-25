// MOD SETTINGS' SOUND and KEYS tabs (rm/sound_mix.h, rm/key_binds.h; desk add-options-for-sound-in-game-in-the-rog, the
// user's answers on the workshop, 2026-12-22, https://claude.ai/artifact/5KtvUaeGT1MtWtcUx1tLd7). Included in mod.cpp after
// the voices' rows (VoiceVolumeValues): the mix each tick, the SOUND rows and their samples, the keys' names and rows.

// ---- SOUND ----

// DriveGameMusic's: the game's music under a shop or a menu song (0 out .. 1 back), times the SOUND tab's (DriveSoundMix).
float g_shopFade = 1.0f;

// A SOUND row of the tab's own (MERCHANT VOICE and ANNOUNCER are the voices' rows, MUSIC opens the MUSIC screen).
struct SoundRowInfo {
    const char* key;
    const char* name;
    const char* help;
    const char* icon;
    int rm::soundmix::Levels::*level;
    int kind;            // the game's kind it scales (engine::SoundKind), -1 the mod's own
    const char* sample;  // its sample under the mod's folder ("" none: the menu's own click, a song, a call)
};

const std::vector<SoundRowInfo>& SoundRowInfos() {
    namespace st = settingstabs;
    using L = rm::soundmix::Levels;
    static const std::vector<SoundRowInfo> rows = {
        {st::kMaster, "MASTER", "Every sound the game and the mod make, together:\non top of each row below.", "radio", &L::master, -1, ""},
        {st::kMusicVolume, "MUSIC VOLUME", "The game's music and the mod's songs (arenas, menus,\nshops), on top of RE5's music volume in OPTIONS.",
         "radio", &L::music, static_cast<int>(engine::SoundKind::Music), ""},
        {st::kEffects, "EFFECTS", "Shots, hits, steps and explosions, on top of\nRE5's sound effects volume in OPTIONS.", "explosion",
         &L::effects, static_cast<int>(engine::SoundKind::Effects), "sounds/cues/sample_effects"},
        {st::kVoices, "CHARACTER VOICES", "What the characters say: shouts, calls, the partner,\non top of RE5's sound effects volume.",
         "person", &L::voices, static_cast<int>(engine::SoundKind::Voices), "sounds/style/S"},
        {st::kAmbience, "AMBIENCE", "Wind, fire, crowds and the places' own sounds, on\ntop of RE5's sound effects volume.", "tornado",
         &L::ambience, static_cast<int>(engine::SoundKind::Ambience), "sounds/cues/sample_ambience"},
        {st::kMenuSounds, "MENU SOUNDS", "The menus' clicks and moves, on top of RE5's\nsound effects volume.", "badge", &L::menu,
         static_cast<int>(engine::SoundKind::Menu), ""},
        {st::kStyleVoice, "STYLE VOICE", "Wesker's calls in Style Run, D to S.", "shades", &L::style, -1, ""},
        {st::kCues, "CUES", "Short sounds: your skill is ready, the arena's last\nenemy, an hourglass shows up, a curse lands.", "bolt",
         &L::cues, -1, ""},
        // The drone's (desk drone-flight-modes-and-a-drone-you-can-s; the user's note: "and a setting in audio to make it lower").
        {st::kDroneSound, "DRONE", "Online, while you're down: your drone's whine and horn;\nyour partner's drone when it flies near you.", "radio",
         &L::drone, -1, ""},
    };
    return rows;
}

const SoundRowInfo* SoundRowOf(std::string_view key) {
    for (const SoundRowInfo& r : SoundRowInfos()) {
        if (key == r.key) return &r;
    }
    return nullptr;
}

// One of the game's kinds without its code (another version of the game): the row stays as OPTIONS has it.
bool SoundRowLocked(const SoundRowInfo& r) {
    if (r.kind < 0) return false;
    return r.kind == static_cast<int>(engine::SoundKind::Music) ? false : !engine::Caps().soundKinds;
}

nativemenu::Item SoundLevelRow(const SoundRowInfo& r) {
    const bool locked = SoundRowLocked(r);
    nativemenu::Item item{r.name, r.help, locked, 0, r.icon};
    item.key = r.key;
    const std::vector<std::string> values = VoiceVolumeValues();
    item.value = values[static_cast<std::size_t>(rm::soundmix::Clamp(g->settings.sound.*(r.level)))];
    item.stepper = !locked;
    item.valueAtStart = item.valueAtEnd = locked;
    if (locked) item.help += "\nThis copy of RE5 is not the known one: it stays as OPTIONS has it.";
    else item.help += "\n" + valuerows::Choices(values);
    return item;
}

// MERCHANT VOICE and ANNOUNCER as rows (MOD SETTINGS has its own; the RUN card's SOUND these).
nativemenu::Item VoiceLevelRow(bool merchant) {
    const std::vector<std::string> values = VoiceVolumeValues();
    const int now = std::clamp(merchant ? g->settings.voiceMerchantVolume : g->settings.voiceAnnouncerVolume, 0, rm::voices::kVolumeMax);
    nativemenu::Item item{merchant ? "MERCHANT VOICE" : "ANNOUNCER", VoiceRowHelp(merchant ? rm::voices::Kind::Merchant : rm::voices::Kind::Announcer),
                          false, 0, merchant ? "person" : "radio"};
    item.key = merchant ? settingstabs::kMerchant : settingstabs::kAnnouncer;
    item.value = values[static_cast<std::size_t>(now)];
    item.stepper = true;
    item.help += "\n" + valuerows::Choices(values);
    return item;
}

// The RUN card's SOUND (the workshop's quick pick "the SOUND rows on the RUN card too"): the same rows as MOD SETTINGS' SOUND
// tab, without MUSIC (its screen is the menus') and RESET SOUND.
nativemenu::Screen SoundSettingsScreen() {
    nativemenu::Screen screen;
    screen.header = "SOUND";
    screen.motion = "sound";
    for (const SoundRowInfo& r : SoundRowInfos()) {
        screen.items.push_back(SoundLevelRow(r));
        if (r.level == &rm::soundmix::Levels::voices) {
            screen.items.push_back(VoiceLevelRow(true));
            screen.items.push_back(VoiceLevelRow(false));
        }
    }
    screen.items.push_back(nativemenu::Item{"BACK", "Back to the RUN card.", false, 0, ""});
    return screen;
}

// The RUN card's SOUND row (offline and online: each PC's own sound).
nativemenu::Item SoundCardRow() {
    nativemenu::Item item{"SOUND", "The SOUND rows of MOD SETTINGS: the game's music, effects,\nvoices and ambience, the mod's voices and cues.",
                          false, 0, "radio"};
    item.key = "sound";
    return item;
}

// The RUN card's SOUND row `index`'s key ("" for BACK or none): the screen built on the heap, in a frame of its own (the menu
// model's Decide and Press run on the game's thread, whose stack is short: scripts/stack_frames.py).
__declspec(noinline) std::string SoundSettingsKey(int index) {
    const std::unique_ptr<nativemenu::Screen> sound(new nativemenu::Screen(SoundSettingsScreen()));
    return index >= 0 && index < static_cast<int>(sound->items.size()) ? sound->items[static_cast<std::size_t>(index)].key : std::string();
}

// The mix each tick (and at once after a step): the game's five kinds, the mod's songs, voices, Style calls and cues; the
// music's dip under the Merchant and the announcer; the mod's sounds quiet while the game is behind other windows.
struct SoundMixState {
    float dip = 1.0f;
    double lastTick = -1.0;
    std::array<float, 5> written{-1.0f, -1.0f, -1.0f, -1.0f, -1.0f};
    double checkedAt = -100.0;
    bool front = true;
    bool told = false;
};
SoundMixState g_soundMix;

bool GameInFront() {
    void* window = overlay::WindowHandle();
    return window == nullptr || GetForegroundWindow() == static_cast<HWND>(window);
}

void DriveSoundMix(double now, bool force = false) {
    SoundMixState& m = g_soundMix;
    const double dt = m.lastTick < 0.0 ? 0.0 : std::clamp(now - m.lastTick, 0.0, 0.25);
    m.lastTick = now;
    const bool front = GameInFront();
    if (front != m.front) {
        m.front = front;
        RM_LOGI("sound: the game is %s: the mod's songs, voices and calls %s", front ? "in front again" : "behind other windows",
                front ? "come back" : "go quiet");
    }
    m.dip = rm::soundmix::StepDip(m.dip, voiceout::Speaking(), dt);
    const rm::soundmix::Levels& l = g->settings.sound;
    const std::array<float, 5> scales = {
        rm::soundmix::GameScale(l.effects, l.master),                // SoundKind::Effects
        rm::soundmix::GameMusicScale(l, g_shopFade, m.dip),          // Music
        rm::soundmix::GameScale(l.ambience, l.master),               // Ambience
        rm::soundmix::GameScale(l.voices, l.master),                 // Voices
        rm::soundmix::GameScale(l.menu, l.master),                   // Menu
    };
    // Each kind written when it moves (sSound's level with it, heard at once); every two seconds again, in case the game
    // made its sound manager anew (its scales 1.0 again).
    const bool recheck = force || now - m.checkedAt >= 2.0;
    if (recheck) m.checkedAt = now;
    for (std::size_t k = 0; k < scales.size(); ++k) {
        const bool moved = scales[k] != m.written[k];
        if (!moved && !recheck) continue;
        if (engine::SetSoundScale(static_cast<engine::SoundKind>(k), scales[k], moved || force)) m.written[k] = scales[k];
    }
    if (!m.told) {
        m.told = true;
        RM_LOGI("sound: master %d, music %d, effects %d, voices %d, ambience %d, menus %d, style %d, cues %d, drone %d (the game's kinds: %s)",
                l.master, l.music, l.effects, l.voices, l.ambience, l.menu, l.style, l.cues, l.drone,
                engine::Caps().soundKinds ? "known" : "not this copy's");
    }
    musicplayer::SetMix(rm::soundmix::SongMix(l, m.dip, front));
    voiceout::SetMix(rm::soundmix::Share(l.master), rm::soundmix::CueGain(l), front);
    stylevoice::SetMix(rm::soundmix::StyleGain(l), 0.85 * rm::soundmix::GameScale(l.voices, l.master), front);
    droneaudio::SetMix(rm::soundmix::DroneGain(l), front);
}

// A SOUND row's sample after a step (the workshop's quick pick "a sample on each step"): EFFECTS a shot, CHARACTER VOICES
// Wesker's call, AMBIENCE a gust, each at what that kind gets now (RE5's effects volume times the row times MASTER); STYLE
// VOICE his S; CUES the skill's cue. MASTER and MENU SOUNDS: the menu's own click after the step; MUSIC VOLUME: the song on.
void SoundSample(const SoundRowInfo& r) {
    const rm::soundmix::Levels& l = g->settings.sound;
    if (r.level == &rm::soundmix::Levels::style) {
        stylevoice::EnsureLoaded(g->paths.modDir);
        stylevoice::Call(4);
        return;
    }
    if (r.level == &rm::soundmix::Levels::cues) {
        voiceout::PlayCue(rm::soundmix::Cue::SkillReady);
        return;
    }
    if (r.level == &rm::soundmix::Levels::drone) {
        droneaudio::Sample();  // the whine up and down
        return;
    }
    if (*r.sample == '\0') return;
    const int option = engine::OptionsEffectsVolume();
    const double gain = 0.85 * (option >= 0 ? option / 100.0 : 1.0) * rm::soundmix::GameScale(l.*(r.level), l.master);
    voiceout::PlaySample(r.sample, gain);
}

// RESET SOUND: every SOUND row as the mod came (MERCHANT VOICE and ANNOUNCER too).
void ResetSound() {
    g->settings.sound = rm::soundmix::Levels{};
    g->settings.voiceMerchantVolume = rm::voices::kVolumeDefault;
    g->settings.voiceAnnouncerVolume = rm::voices::kVolumeDefault;
    RM_LOGI("sound: every SOUND row back to how it came (MOD SETTINGS)");
    DriveSoundMix(Now(), true);
}

// The cues (the workshop's s-cues answer "four"), each at most once in a while: the same moment seen on two ticks is one.
void PlayCueOnce(rm::soundmix::Cue cue, double now) {
    static std::array<double, rm::soundmix::kCueCount> last{-100.0, -100.0, -100.0, -100.0};
    double& at = last[static_cast<std::size_t>(cue)];
    if (now - at < 1.0) return;
    at = now;
    voiceout::PlayCue(cue);
    RM_LOGI("cues: %s", std::string(rm::soundmix::CueId(cue)).c_str());
}

// ---- KEYS ----

// A key's name as this keyboard's layout names it (the workshop: "keys named by the keyboard's layout"): the key the mod
// calls Q shows as A on a French keyboard. The mouse's three by their own names.
std::string KeyName(int code) {
    if (code == rm::keybinds::kMouseMiddle) return "WHEEL CLICK";
    if (code == rm::keybinds::kMouse4) return "MOUSE 4";
    if (code == rm::keybinds::kMouse5) return "MOUSE 5";
    if (code <= 0 || code > 0xFF) return "NONE";
    wchar_t name[64] = {};
    const LONG lparam = static_cast<LONG>(((code & 0x7F) << 16) | ((code & 0x80) ? (1 << 24) : 0));
    std::string out;
    if (GetKeyNameTextW(lparam, name, 64) > 0) {
        char utf8[192] = {};
        WideCharToMultiByte(CP_UTF8, 0, name, -1, utf8, sizeof(utf8), nullptr, nullptr);
        out = utf8;
    }
    if (out.empty()) {
        char hex[16];
        std::snprintf(hex, sizeof(hex), "KEY %02X", code);
        out = hex;
    }
    return Upper(out);
}

// A combo as the rows show it: "LB + RB", "LB + R3"; the fixed ones as the game has them.
std::string PadName(rm::keybinds::Bind b, const std::string& button) {
    using rm::keybinds::Bind;
    if (b == Bind::Taunt) return "L3 + R3";
    if (b == Bind::Scope) return "R3";
    if (b == Bind::RunCard) return "START";
    if (b == Bind::DroneSwitch) return "Y";  // the camera's while down online (drone_view_drive.inc)
    if (b == Bind::DronePing) return "A";
    if (b == Bind::DroneUp) return "RT";
    if (b == Bind::DroneDown) return "LT";
    if (b == Bind::DroneFast) return "LB";
    if (b == Bind::DroneMode) return "D-PAD";  // the flight modes' (drone_flight_drive.inc)
    if (b == Bind::DroneFlip) return "B";
    if (b == Bind::DroneHorn) return "X";
    if (button.empty()) return "ITS OWN";  // adapter.json's own combo (not LB + one)
    return "LB + " + (button == "RS" ? std::string("R3") : button == "LS" ? std::string("L3") : button);
}

// The RUN card's key as the corner and the toasts name it ("F7"; a mouse button's name).
std::string RunCardKeyName() { return KeyName(CodeOfVirtualKey(g->settings.overlayKey)); }

// The keyboard's key for a bind now, the combo too: "Q", "LB + RB".
std::string BindKeyName(rm::keybinds::Bind b) { return KeyName(KeysOf(g->settings).key[static_cast<std::size_t>(b)]); }
std::string BindPadName(rm::keybinds::Bind b) {
    return PadName(b, KeysOf(g->settings).pad[static_cast<std::size_t>(b)]);
}

// The game's keyboard keys the KEYS tab checks against (the workshop's k-game "yours"): the player's own as RE5 keeps them,
// else RE5's defaults (and the tab says so). `own` false: the defaults.
struct GameKeyList {
    std::vector<rm::keybinds::GameKey> keys;
    bool own = false;
};
// RE5's 40 keyboard actions, by slot (re5_layout.h addr::kFnSaveKeySlotGet), as its OPTIONS names them.
std::string GameActionName(int slot) {
    static const char* const kNames[40] = {
        "MOVE FORWARD", "MOVE BACK", "TURN LEFT", "TURN RIGHT", "RUN", "QUICK TURN", "QUICK TURN", "CAMERA UP", "CAMERA DOWN",
        "CAMERA LEFT", "CAMERA RIGHT", "LOCATE PARTNER", "READY WEAPON", "READY KNIFE", "ATTACK", "ACTION", "PARTNER ACTION",
        "RELOAD", "RELOAD", "ZOOM IN", "ZOOM OUT", "MAP", "ITEM MENU", "", "", "", "", "", "", "", "", "", "PREVIOUS WEAPON",
        "NEXT WEAPON", "", "", "", "", "TAUNT", "QUICK SLASH"};
    if (slot >= 23 && slot <= 31) return "EQUIPMENT SLOT " + std::to_string(slot - 22);
    if (slot >= 34 && slot <= 37) return "GESTURE " + std::to_string(slot - 33);
    return slot >= 0 && slot < 40 ? kNames[slot] : "KEY";
}

// The equipment slots 1..9 are the bag's cells (the Uroboros form's attacks take 1..4 on purpose: SHARED).
bool GameSlotIsBag(int slot) { return slot >= 23 && slot <= 31; }
// MOVE FORWARD, MOVE BACK, TURN LEFT, TURN RIGHT: the down camera's drone flies with them (drone_view_drive.inc).
bool GameSlotIsMove(int slot) { return slot >= 0 && slot <= 3; }

GameKeyList GameKeysNow() {
    // Read again at most twice a second (the tab draws each frame; OPTIONS can change the keys between two visits).
    static GameKeyList cached;
    static double at = -100.0;
    static int toldOwn = -1;
    const double now = Now();
    if (now - at < 0.5 && at >= 0.0) return cached;
    at = now;
    GameKeyList out;
    std::array<std::vector<int>, 40> slots;
    if (engine::ReadGameKeys(slots)) {
        out.own = true;
        for (int s = 0; s < 40; ++s) {
            for (const int code : slots[static_cast<std::size_t>(s)]) out.keys.push_back({code, GameActionName(s), GameSlotIsBag(s), GameSlotIsMove(s)});
        }
    } else {
        // RE5's defaults (0x00CEDE60), as scan codes and the mouse's two.
        static const std::pair<int, int> kDefaults[] = {
            {0, 0x11}, {1, 0x1F}, {2, 0x1E}, {3, 0x20}, {4, 0x2A}, {6, 0x2E}, {11, 0x10}, {12, 0x101}, {13, 0x39}, {14, 0x100},
            {15, 0x21}, {16, 0x2F}, {18, 0x13}, {21, 0x32}, {22, 0x12}, {23, 0x02}, {24, 0x03}, {25, 0x04}, {26, 0x05},
            {27, 0x06}, {28, 0x07}, {29, 0x08}, {30, 0x09}, {31, 0x0A}, {34, 0xC8}, {35, 0xD0}, {36, 0xCB}, {37, 0xCD},
            {38, 0x2D}, {39, 0x14}};
        for (const auto& [s, code] : kDefaults) out.keys.push_back({code, GameActionName(s), GameSlotIsBag(s), GameSlotIsMove(s)});
    }
    if (toldOwn != static_cast<int>(out.own)) {
        toldOwn = static_cast<int>(out.own);
        RM_LOGI("keys: the KEYS tab checks against %s (%zu keys)", out.own ? "the player's own RE5 keys" : "RE5's default keys (the save's not read)",
                out.keys.size());
    }
    cached = out;
    return cached;
}

// The KEYS tab's capture: A on a row, then the new key (or a mouse button) within the tab; B or Esc keeps the old one.
struct KeyCapture {
    bool on = false;
    rm::keybinds::Bind bind = rm::keybinds::Bind::Skill;
    int form = 0;              // FORM ATTACK's rows are one each; kept for the help line
    double since = 0.0;
    double polled = 0.0;            // the menu's last look (Model::Press "CAPTURE"): a capture no screen polls is dropped
    std::array<bool, 0x108> was{};  // held as it began: not a press
    std::string said;               // a key that can't be picked: why, on the row
    // A key one of the game's has: asked first (KEEP IT or PICK ANOTHER).
    int asking = 0;
    std::string askAction;
};
KeyCapture g_keyCapture;

// A row's line of what was done last: "SWAPPED WITH SECOND SPECIAL", kept until the tab is left.
std::map<std::string, std::string> g_keyNotes;

bool KeyHeld(int code) { return RawKeyDown(code); }

void ArmKeyCapture(rm::keybinds::Bind b, double now) {
    g_keyCapture = {};
    g_keyCapture.on = true;
    g_keyCapture.bind = b;
    g_keyCapture.since = now;
    g_keyCapture.polled = now;
    for (int code = 1; code < 0x108; ++code) g_keyCapture.was[static_cast<std::size_t>(code)] = KeyHeld(code);
    RM_LOGI("keys: %s waits for a new key (it is %s)", std::string(rm::keybinds::Name(b)).c_str(), BindKeyName(b).c_str());
}

void SaveKeys(const rm::keybinds::Keys& keys) {
    SetKeys(g->settings, keys);
    overlay::SetToggleKey(g->settings.overlayKey);  // RUN CARD's key to the window's messages at once
    if (!SaveMenuSettings(g->paths, g->settings)) {
        RM_LOGW("menu settings: could not save %s", rm::PathText(g->paths.dataDir / L"menu_settings.json").c_str());
    }
}

// `code` for the capture's bind, as decided: the mod's own swap, the row and the swapped ones marked.
void TakeKey(int code) {
    using namespace rm::keybinds;
    const Bind b = g_keyCapture.bind;
    Keys keys = KeysOf(g->settings);
    const std::vector<Bind> swapped = AssignKey(keys, b, code);
    g->settings.keysFromMenu |= 1u << static_cast<unsigned>(b);
    for (const Bind s : swapped) g->settings.keysFromMenu |= 1u << static_cast<unsigned>(s);
    SaveKeys(keys);
    g_keyNotes.clear();
    std::string line;
    for (const Bind s : swapped) {
        g_keyNotes[std::string(Id(s))] = "TOOK " + KeyName(keys.key[static_cast<std::size_t>(s)]);
        line += (line.empty() ? "; " : ", ") + std::string(Name(s)) + " took " + KeyName(keys.key[static_cast<std::size_t>(s)]);
    }
    RM_LOGI("keys: %s is %s (code 0x%02X)%s (MOD SETTINGS)", std::string(Name(b)).c_str(), KeyName(code).c_str(), code, line.c_str());
    g_keyCapture = {};
}

// What the capture did this frame: still waiting, a key taken or refused (the rows again), RE5's own key asked about first
// (the confirm card), or the old key kept.
enum class CaptureStep { Waiting, Changed, Ask, Cancelled };

// Each menu frame while the capture waits (Model::Press "CAPTURE"): the first key or mouse button pressed since it began.
CaptureStep DriveKeyCapture(double now) {
    if (!g_keyCapture.on || g_keyCapture.asking != 0) return CaptureStep::Waiting;
    if (now - g_keyCapture.since < 0.15) return CaptureStep::Waiting;
    for (int code = 1; code < 0x108; ++code) {
        if (code > 0xFF && code < rm::keybinds::kMouseMiddle) continue;  // the mouse's left and right: the menu's own
        const bool down = KeyHeld(code);
        bool& was = g_keyCapture.was[static_cast<std::size_t>(code)];
        if (!down || was) {
            was = down;
            continue;
        }
        was = true;
        if (code == 0x01) return CaptureStep::Waiting;  // Esc: the menu's B keeps the old key
        if (!rm::keybinds::Pickable(code)) {
            g_keyCapture.said = std::string(rm::keybinds::Refused(code)) + " CAN'T BE PICKED";
            RM_LOGI("keys: %s refused for %s", KeyName(code).c_str(), std::string(rm::keybinds::Name(g_keyCapture.bind)).c_str());
            return CaptureStep::Changed;
        }
        if (code == KeysOf(g->settings).key[static_cast<std::size_t>(g_keyCapture.bind)]) {
            RM_LOGI("keys: %s keeps %s (pressed again)", std::string(rm::keybinds::Name(g_keyCapture.bind)).c_str(), KeyName(code).c_str());
            g_keyCapture = {};
            return CaptureStep::Changed;
        }
        const GameKeyList game = GameKeysNow();
        const rm::keybinds::Check c = rm::keybinds::CheckKey(KeysOf(g->settings), g_keyCapture.bind, code, game.keys);
        if (c.kind == rm::keybinds::Clash::Game) {
            g_keyCapture.asking = code;
            g_keyCapture.askAction = c.action;
            RM_LOGI("keys: %s is RE5's %s: asked first", KeyName(code).c_str(), c.action.c_str());
            return CaptureStep::Ask;
        }
        TakeKey(code);
        return CaptureStep::Changed;
    }
    return CaptureStep::Waiting;
}

// The menu's frame while a KEYS row waits: B, Esc or the right button (`cancel`) keep the old key, unless a keyboard key
// other than Esc is down (the game's cancel on a key the player picks: Backspace); then the key is the capture's.
CaptureStep KeyCaptureFrame(bool cancel, double now) {
    if (!g_keyCapture.on) return CaptureStep::Changed;  // ended elsewhere: the rows again, the freeze off
    g_keyCapture.polled = now;
    if (cancel && g_keyCapture.asking == 0) {
        bool keyboard = false;
        for (int code = 2; code <= 0xFF && !keyboard; ++code) keyboard = rm::keybinds::Pickable(code) && KeyHeld(code);
        if (!keyboard) {
            RM_LOGI("keys: %s keeps %s (B)", std::string(rm::keybinds::Name(g_keyCapture.bind)).c_str(),
                    BindKeyName(g_keyCapture.bind).c_str());
            g_keyCapture = {};
            return CaptureStep::Cancelled;
        }
    }
    return DriveKeyCapture(now);
}

// The confirm card's answer on RE5's key: KEEP IT takes it (both happen on it), PICK ANOTHER waits again, B keeps the old key.
void AnswerKeyClash(int answer, double now) {
    const int code = g_keyCapture.asking;
    if (!g_keyCapture.on || code == 0) {
        g_keyCapture = {};
        return;
    }
    if (answer == 0) {
        RM_LOGI("keys: %s kept on RE5's %s too (KEEP IT)", KeyName(code).c_str(), g_keyCapture.askAction.c_str());
        TakeKey(code);
    } else if (answer == 1) {
        RM_LOGI("keys: %s not taken: another key (PICK ANOTHER)", KeyName(code).c_str());
        ArmKeyCapture(g_keyCapture.bind, now);
    } else {
        RM_LOGI("keys: %s not taken: %s stays (B)", KeyName(code).c_str(), BindKeyName(g_keyCapture.bind).c_str());
        g_keyCapture = {};
    }
}

// The KEYS tab's DRONE FLIGHT and DRONE PAD (desk drone-flight-modes-and-a-drone-you-can-s; drone_flight.h): the mode the drone
// starts in and the controller's layout in ANGLE and ACRO, above the drone's keys. In a frame of its own (MOD SETTINGS' build is
// near the game thread's stack budget, scripts/stack_frames.py).
__declspec(noinline) void AddDroneRows(nativemenu::Screen& screen) {
    namespace df = rmre5::dronefly;
    const int flight = std::clamp(g->settings.droneFlight, 0, df::kFlights - 1);
    const int layout = std::clamp(g->settings.dronePad, 0, df::kLayouts - 1);
    static const char* const kFlightHelp[] = {
        "LEVEL flies level, as a camera: as the drone always did.",
        "ANGLE: tilt to fly, it levels itself; throttle 0 holds its height.",
        "ACRO: full FPV, flips and rolls; throttle 0 falls, a third hovers.",
    };
    static const char* const kPadHelp[] = {
        "TRIGGER: RT the throttle, the left stick tilts, the right turns.",
        "RADIO (Mode 2): left stick up the throttle, its sides turn.",
    };
    const std::vector<std::string> flights = {"LEVEL", "ANGLE", "ACRO"}, layouts = {"TRIGGER", "RADIO"};
    nativemenu::Item mode{"DRONE FLIGHT", "Online, while you're down: the drone's mode as it starts (D-pad, R).\n" + std::string(kFlightHelp[flight]),
                          false, 0, "crosshair"};
    mode.key = settingstabs::kDroneFlight;
    mode.value = flights[static_cast<std::size_t>(flight)];
    mode.stepper = true;
    if (flight > 0) mode.help += "\nA crash or a flight into enemies blows up, once every 30 s.";
    mode.help += "\n" + valuerows::Choices(flights);
    screen.items.push_back(std::move(mode));
    nativemenu::Item pad{"DRONE PAD", "The controller in ANGLE and ACRO (LEVEL flies as it did).\n" + std::string(kPadHelp[layout]), false, 0, "key"};
    pad.key = settingstabs::kDronePad;
    pad.value = layouts[static_cast<std::size_t>(layout)];
    pad.stepper = true;
    pad.help += "\n" + valuerows::Choices(layouts);
    screen.items.push_back(std::move(pad));
}

// The KEYS tab's rows: each key and combo, SHARED where the form's attack takes a bag key, "!" where a game key is kept.
void AddKeyRows(nativemenu::Screen& screen) {
    using namespace rm::keybinds;
    if (g_keyCapture.on && g_keyCapture.asking == 0 && Now() - g_keyCapture.polled > 1.0) {
        RM_LOGI("keys: %s's wait for a key ended (the menu left it)", std::string(Name(g_keyCapture.bind)).c_str());
        g_keyCapture = {};
    }
    screen.keyCapture = g_keyCapture.on && g_keyCapture.asking == 0;
    const Keys keys = KeysOf(g->settings);
    const GameKeyList game = GameKeysNow();
    const std::vector<Bind> clashes = GameClashes(keys, game.keys);
    const std::string checked = game.own ? "Checked against your RE5 keys and the mod's." : "Checked against RE5's default keys (yours couldn't be read).";
    for (int i = 0; i < kBindCount; ++i) {
        const Bind b = static_cast<Bind>(i);
        const std::string id(Id(b));
        const int code = keys.key[static_cast<std::size_t>(i)];
        const Keys defaults = Defaults();
        std::string what;
        switch (b) {
            case Bind::Skill: what = "Your character's skill, or a skin's special."; break;
            case Bind::Second: what = "The second special (Wesker's burst, Battle Suit Jill's Sweep)."; break;
            case Bind::Third: what = "The third (Midnight Wesker's Uroboros, Jill's Slide)."; break;
            case Bind::Fourth: what = "The fourth (Battle Suit Jill's Stream)."; break;
            case Bind::Taunt: what = "The game's taunt (a controller's L3 + R3 is the game's own)."; break;
            case Bind::Scope: what = "The scope while aiming a sniper rifle (SNIPER AIM: SHOULDER)."; break;
            case Bind::RunCard: what = "The RUN card in an arena, the Rogue menu at the game's menus."; break;
            case Bind::DroneSwitch: what = "Online, while you're down: behind your partner or the drone."; break;
            case Bind::DronePing: what = "Online, while you're down: marks what's in the middle (a left click too)."; break;
            case Bind::DroneUp: what = "Online, while you're down: the drone climbs (ANGLE, ACRO: the throttle)."; break;
            case Bind::DroneDown: what = "Online, while you're down: the drone sinks (ACRO: it brakes)."; break;
            case Bind::DroneFast: what = "Online, while you're down: the drone flies faster while held (LEVEL)."; break;
            case Bind::DroneMode: what = "Online, while you're down: the drone's next mode, LEVEL, ANGLE, ACRO."; break;
            case Bind::DroneFlip: what = "Online, while you're down: in ACRO, a flip the way it leans."; break;
            case Bind::DroneHorn: what = "Online, while you're down: the drone's horn on your partner's PC."; break;
            default: what = "The Uroboros form's attack " + std::to_string(i - static_cast<int>(Bind::Form1) + 1) + " (the bag's cell otherwise)."; break;
        }
        nativemenu::Item item{std::string(Name(b)), "", false, 0, "key"};
        item.key = std::string(settingstabs::kKeyPrefix) + id;
        const bool capturing = g_keyCapture.on && g_keyCapture.bind == b;
        const std::string pad = PadName(b, keys.pad[static_cast<std::size_t>(i)]);
        item.detail = capturing ? std::string("PRESS A KEY...") : KeyName(code) + "    " + pad;
        const bool kept = std::find(clashes.begin(), clashes.end(), b) != clashes.end();
        std::string clashLine;
        for (const GameKey& gk : game.keys) {
            if (gk.code != code || (IsDrone(b) && !gk.move)) continue;  // only its move keys do something while you're down (the drone)
            if (gk.bag && IsForm(b)) item.badge = "SHARED";
            else clashLine = "RE5's " + gk.action + " has " + KeyName(code) + " too.";
        }
        if (kept) item.badge = "!";
        if (const auto note = g_keyNotes.find(id); note != g_keyNotes.end() && !capturing) item.badge = note->second;
        if (capturing) {
            item.help = g_keyCapture.said.empty() ? "Press the new key, or a mouse button (4, 5 or the wheel).\nB or Esc keeps " + KeyName(code) + "."
                                                  : g_keyCapture.said + ": press another.\nB or Esc keeps " + KeyName(code) + ".";
        } else {
            item.help = what + "\nA: a new key" + (PadFixed(b) ? std::string() : "   X: the controller's combo") + ".   Comes as " +
                        KeyName(defaults.key[static_cast<std::size_t>(i)]) + (PadFixed(b) ? std::string() : ", " + PadName(b, defaults.pad[static_cast<std::size_t>(i)])) +
                        ".\n" + (!clashLine.empty() ? clashLine
                                  : IsDrone(b) ? std::string("RE5's keys do nothing while you're down, save its four move keys (the drone flies with them).")
                                               : checked);
        }
        screen.items.push_back(std::move(item));
    }
    nativemenu::Item reset{"RESET KEYS", "Every key and combo back to how the mod came:\nQ X C V, 1 to 4, T, Z, F7, F, E, Space, Ctrl, Shift, R, Q, H; LB + RB, R3, L3, B and A X B Y.\nIt asks first.",
                           false, 0, "key"};
    reset.key = settingstabs::kResetKeys;
    screen.items.push_back(std::move(reset));
}

// The "!" on MOD SETTINGS while a game key is kept (the workshop's quick pick "a ! while keys clash").
bool KeysClash() {
    const rm::keybinds::Keys keys = KeysOf(g->settings);
    if (rm::keybinds::ModClash(keys).has_value()) return true;
    // Only a key the player picked and kept on a game's (the mod's own defaults on RE5's Q, X, C, V and T are on the tab).
    for (const rm::keybinds::Bind b : rm::keybinds::GameClashes(keys, GameKeysNow().keys)) {
        if (g->settings.keysFromMenu & (1u << static_cast<unsigned>(b))) return true;
    }
    return false;
}

// The bind a KEYS row is for ("key/skill").
std::optional<rm::keybinds::Bind> BindOfRow(std::string_view key) {
    if (key.rfind(settingstabs::kKeyPrefix, 0) != 0) return std::nullopt;
    return rm::keybinds::FromId(key.substr(settingstabs::kKeyPrefix.size()));
}

// RESET KEYS: every key and combo as the mod came; adapter.json's lines no longer count (the menu's now).
void ResetKeys() {
    g->settings.keysFromMenu = g->settings.padsFromMenu = (1u << rm::keybinds::kBindCount) - 1u;
    SaveKeys(rm::keybinds::Defaults());
    g_keyNotes.clear();
    RM_LOGI("keys: every key and combo back to how the mod came (MOD SETTINGS)");
}

// X on a KEYS row: the combo picker's rows (LB with RB, R3, L3, A, B, X or Y), the one taken by another row named.
std::optional<rm::keybinds::Bind> g_padPick;

nativemenu::Screen PadPickScreen() {
    using namespace rm::keybinds;
    nativemenu::Screen screen;
    const Bind b = g_padPick.value_or(Bind::Skill);
    screen.header = std::string(Name(b)) + "   COMBO";
    screen.motion = "pad pick";
    const Keys keys = KeysOf(g->settings);
    const std::string& now = keys.pad[static_cast<std::size_t>(b)];
    for (const std::string_view button : kPadButtons) {
        nativemenu::Item item{PadName(b, std::string(button)), "", false, 0, "key"};
        item.key = "pad/" + std::string(button);
        std::string other;
        for (int i = 0; i < kBindCount; ++i) {
            const Bind o = static_cast<Bind>(i);
            if (o == b || PadFixed(o) || !SameMoment(o, b) || keys.pad[static_cast<std::size_t>(i)] != button) continue;
            other = std::string(Name(o));
        }
        if (button == now) {
            item.detail = "NOW";
            item.help = "The combo " + std::string(Name(b)) + " has now.";
        } else if (!other.empty()) {
            item.detail = other;
            item.help = "Hold LB and press " + item.label.substr(5) + ".\n" + other + " has it now: it takes " + PadName(b, now) + " instead.";
        } else {
            item.help = "Hold LB and press " + item.label.substr(5) + ".";
        }
        screen.items.push_back(std::move(item));
    }
    if (const auto at = std::find(kPadButtons.begin(), kPadButtons.end(), now); at != kPadButtons.end())
        screen.focus = "pad/" + std::string(*at);
    return screen;
}

// A on the picker's row `index`: the combo, the one that had it swapped. False: no such row.
bool TakePad(int index) {
    using namespace rm::keybinds;
    if (!g_padPick || index < 0 || index >= static_cast<int>(kPadButtons.size())) return false;
    const Bind b = *g_padPick;
    Keys keys = KeysOf(g->settings);
    const std::string_view button = kPadButtons[static_cast<std::size_t>(index)];
    const std::vector<Bind> swapped = AssignPad(keys, b, button);
    g->settings.padsFromMenu |= 1u << static_cast<unsigned>(b);
    for (const Bind s : swapped) g->settings.padsFromMenu |= 1u << static_cast<unsigned>(s);
    SaveKeys(keys);
    g_keyNotes.clear();
    std::string line;
    for (const Bind s : swapped) {
        g_keyNotes[std::string(Id(s))] = "TOOK " + PadName(s, keys.pad[static_cast<std::size_t>(s)]);
        line += (line.empty() ? "; " : ", ") + std::string(Name(s)) + " took " + PadName(s, keys.pad[static_cast<std::size_t>(s)]);
    }
    RM_LOGI("keys: %s's combo is %s%s (MOD SETTINGS)", std::string(Name(b)).c_str(), PadName(b, std::string(button)).c_str(), line.c_str());
    return true;
}

// The RUN card's key on a mouse button (the KEYS tab's wheel click, mouse 4 or 5): the window's key messages carry keyboard
// keys only, so the tick looks at the button.
void DriveMouseToggle() {
    static bool was = false;
    const int code = CodeOfVirtualKey(g->settings.overlayKey);
    const bool down = code > 0xFF && RawKeyDown(code);
    if (down && !was && !g_keyCapture.on) overlay::PressToggle();
    was = down;
}
