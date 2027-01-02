#include "voice_out.h"

#include <windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <optional>
#include <random>
#include <set>
#include <thread>
#include <vector>

#include "log.h"

#define STB_VORBIS_HEADER_ONLY
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"

namespace rmre5::voiceout {
namespace {

using rm::voices::Kind;
using rm::voices::Moment;

double Seconds() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct Clip {
    std::vector<std::int16_t> pcm;  // interleaved
    int rate = 0, channels = 0;
    stylecall::Clip timing;
};

// A 16-bit PCM WAV's samples and format; false for anything else.
bool ParseWav(const std::vector<char>& bytes, Clip& clip) {
    if (bytes.size() < 44 || std::memcmp(bytes.data(), "RIFF", 4) != 0 || std::memcmp(bytes.data() + 8, "WAVE", 4) != 0) return false;
    std::uint16_t format = 0, channels = 0, bits = 0;
    std::uint32_t rate = 0;
    std::size_t at = 12;
    while (at + 8 <= bytes.size()) {
        std::uint32_t size = 0;
        std::memcpy(&size, bytes.data() + at + 4, 4);
        const char* id = bytes.data() + at;
        const std::size_t body = at + 8;
        const std::size_t left = bytes.size() - body;  // no body + size: it wraps on 32 bits
        const bool data = std::memcmp(id, "data", 4) == 0;
        if (!data && size > left) return false;
        if (std::memcmp(id, "fmt ", 4) == 0 && size >= 16) {
            std::memcpy(&format, bytes.data() + body, 2);
            std::memcpy(&channels, bytes.data() + body + 2, 2);
            std::memcpy(&rate, bytes.data() + body + 4, 4);
            std::memcpy(&bits, bytes.data() + body + 14, 2);
        } else if (data) {
            if (format != 1 || bits != 16 || channels == 0 || channels > 2 || rate < 8000) return false;
            // A writer that never went back to fill in the size (0xFFFFFFFF, or too big): what the file holds.
            clip.pcm.resize(std::min<std::size_t>(size, left) / 2 / channels * channels);
            std::memcpy(clip.pcm.data(), bytes.data() + body, clip.pcm.size() * 2);
            clip.rate = static_cast<int>(rate);
            clip.channels = channels;
            clip.timing = stylecall::ClipOf(clip.pcm.data(), clip.pcm.size() / channels, clip.rate, clip.channels);
            return !clip.pcm.empty();
        }
        at = body + size + (size & 1);
    }
    return false;
}

// An Ogg Vorbis file's samples (what the packages ship: a tenth of the WAV's size); false for anything else.
bool ParseOgg(const std::vector<char>& bytes, Clip& clip) {
    int channels = 0, rate = 0;
    short* out = nullptr;
    const int frames = stb_vorbis_decode_memory(reinterpret_cast<const unsigned char*>(bytes.data()), static_cast<int>(bytes.size()),
                                                &channels, &rate, &out);
    if (frames <= 0 || out == nullptr || channels < 1 || channels > 2 || rate < 8000) {
        std::free(out);
        return false;
    }
    clip.pcm.assign(out, out + static_cast<std::size_t>(frames) * static_cast<std::size_t>(channels));
    std::free(out);
    clip.rate = rate;
    clip.channels = channels;
    clip.timing = stylecall::ClipOf(clip.pcm.data(), clip.pcm.size() / static_cast<std::size_t>(channels), clip.rate, clip.channels);
    return true;
}

struct Command {
    Moment m = Moment::Greet;
    int number = 0;
    bool plus = false, after = false;
    long long visit = -1;
    double at = 0.0;
    std::string preview;  // a pack's closer look
    int previewVolume = -1;  // its loudness (-1: the kind's, at least the default)
    int cue = -1;            // a cue (rm::soundmix::Cue) on the cues' stream, not a voice's line
    std::string sample;      // or a SOUND row's sample: a file under the mod's folder ("sounds/cues/sample_effects")
    double sampleGain = 0.0;
    double hookGain = 0.0;
    double rocketGain = 0.0;
};

struct Line {
    const Clip* clip = nullptr;
    double gain = 1.0;
    std::string words;  // the announcer's stamp
};

// One voice's stream.
struct Channel {
    HWAVEOUT out = nullptr;
    int rate = 0, channels = 0;
    WAVEHDR header{};
    bool prepared = false;
    std::vector<std::int16_t> buffer;
    std::optional<Line> next;
};

// Shared with the game's threads, under g_mutex (held only to queue or copy, never while a file loads or a
// device opens): the queue, the setup.
std::mutex g_mutex;
std::condition_variable g_wake;
std::deque<Command> g_queue;
bool g_started = false;
Setup g_setup;
// Set once in Init, before the worker starts; read-only after.
std::filesystem::path g_sounds;
rm::voices::Catalog g_catalog;
// The worker thread's own: no lock.
rm::voices::Caller g_caller;
std::map<std::string, std::optional<Clip>> g_clips;           // "pack/moment/stem": loaded, or nullopt when unusable
std::map<std::string, std::vector<std::string>> g_takes;      // "pack/moment": its take stems, in order
std::set<std::string> g_missing;                              // logged once
Channel g_channels[5];  // Merchant, announcer, cues, Hook, rocket launch
// MOD SETTINGS' SOUND tab (SetMix): MASTER's share on every line, the cues' gain, the game in front; and whether the Merchant
// or the announcer is speaking (the worker's, for the music's dip).
std::atomic<double> g_master{1.0}, g_cueGain{0.0};
std::atomic<bool> g_front{true}, g_speaking{false};
std::filesystem::path g_cues;
std::filesystem::path g_modDir;
std::map<std::string, std::optional<Clip>> g_soundClips;  // the worker's, by path: loaded, or nullopt when missing or unusable
// The announcer's line on the HUD: its words, when it started, its timing. Its own lock: the HUD reads it each
// frame and never waits on a file or a device.
std::mutex g_stampMutex;
struct StampState {
    std::string words;
    double at = -100.0;
    stylecall::Clip timing;
} g_stamp;

std::string Key(const std::string& pack, Moment m) { return pack + "/" + std::string(rm::voices::MomentId(m)); }

// A moment's take stems ("1", "2"...), from its folder, in their numbers' order: the ones voices.json lists and has on (a
// take taken out in a later version may still be in the folder). Worker thread.
const std::vector<std::string>& TakesOf(const rm::voices::Pack& pack, Moment m) {
    const std::string key = Key(pack.id, m);
    auto it = g_takes.find(key);
    if (it != g_takes.end()) return it->second;
    std::vector<std::pair<int, std::string>> found;
    std::error_code ec;
    const std::filesystem::path dir = g_sounds / pack.id / std::string(rm::voices::MomentId(m));
    for (const auto& e : std::filesystem::directory_iterator(dir, ec)) {
        if (!e.is_regular_file(ec) || (e.path().extension() != L".ogg" && e.path().extension() != L".wav")) continue;
        const std::wstring wide = e.path().stem().wstring();
        if (wide.empty() || wide.size() > 6 || !std::all_of(wide.begin(), wide.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; })) continue;
        std::string stem;  // digits only
        for (const wchar_t c : wide) stem += static_cast<char>(c);
        if (!pack.Heard(m, stem)) continue;
        found.emplace_back(std::atoi(stem.c_str()), stem);
    }
    std::sort(found.begin(), found.end());
    found.erase(std::unique(found.begin(), found.end()), found.end());  // a take as .ogg and .wav: once
    std::vector<std::string> stems;
    for (auto& [n, s] : found) stems.push_back(std::move(s));
    return g_takes.emplace(key, std::move(stems)).first->second;
}

const Clip* ClipOf(const std::string& pack, Moment m, const std::string& stem) {
    const std::string key = Key(pack, m) + "/" + stem;
    auto it = g_clips.find(key);
    if (it == g_clips.end()) {
        std::optional<Clip> loaded;
        // The take as .ogg (the packages'), else as .wav (a pack made at home, make_voices.py's own).
        const std::filesystem::path base = g_sounds / pack / std::string(rm::voices::MomentId(m));
        try {
            for (const wchar_t* ext : {L".ogg", L".wav"}) {
                std::ifstream in(base / (std::filesystem::path(stem).wstring() + ext), std::ios::binary);
                if (!in) continue;
                std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                Clip c;
                const bool ogg = ext[1] == L'o';
                if (ogg ? ParseOgg(bytes, c) : ParseWav(bytes, c)) loaded = std::move(c);
                else RM_LOGW("voices: %s is not %s; it plays nothing", key.c_str(), ogg ? "an Ogg Vorbis file" : "a 16-bit PCM WAV");
                break;
            }
        } catch (const std::exception& e) {
            loaded.reset();
            RM_LOGW("voices: %s did not load (%s); it plays nothing", key.c_str(), e.what());
        }
        it = g_clips.emplace(key, std::move(loaded)).first;
    }
    return it->second ? &*it->second : nullptr;
}

void Close(Channel& ch) {
    if (ch.out == nullptr) return;
    waveOutReset(ch.out);
    if (ch.prepared) waveOutUnprepareHeader(ch.out, &ch.header, sizeof(ch.header));
    ch.prepared = false;
    waveOutClose(ch.out);
    ch.out = nullptr;
}

bool Busy(const Channel& ch) { return ch.prepared && (ch.header.dwFlags & WHDR_DONE) == 0; }

// A clip under the mod's folder (`stem` + .ogg, else .wav), loaded once: a cue's (sounds\cues\<id>) or a SOUND row's
// sample. Worker thread.
const Clip* SoundClip(const std::filesystem::path& stem, const std::string& id) {
    const std::string key = stem.string();
    auto it = g_soundClips.find(key);
    if (it != g_soundClips.end()) return it->second ? &*it->second : nullptr;
    std::optional<Clip> loaded;
    try {
        for (const wchar_t* ext : {L".ogg", L".wav"}) {
            std::ifstream in(stem.wstring() + ext, std::ios::binary);
            if (!in) continue;
            std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            Clip c;
            const bool ogg = ext[1] == L'o';
            if (ogg ? ParseOgg(bytes, c) : ParseWav(bytes, c)) loaded = std::move(c);
            else RM_LOGW("cues: %s is not %s; it plays nothing", id.c_str(), ogg ? "an Ogg Vorbis file" : "a 16-bit PCM WAV");
            break;
        }
    } catch (const std::exception& e) {
        loaded.reset();
        RM_LOGW("cues: %s did not load (%s); it plays nothing", id.c_str(), e.what());
    }
    if (!loaded) RM_LOGW("cues: no sound for %s (%ls)", id.c_str(), stem.c_str());
    it = g_soundClips.emplace(key, std::move(loaded)).first;
    return it->second ? &*it->second : nullptr;
}
const Clip* CueClip(int cue) {
    const std::string id(rm::soundmix::CueId(static_cast<rm::soundmix::Cue>(cue)));
    return SoundClip(g_cues / std::filesystem::path(id), id);
}

// Plays `line` on `ch` now, cutting what it plays. Worker thread.
void Start(Channel& ch, const Line& line, bool announcer) {
    const Clip& c = *line.clip;
    if (ch.out != nullptr) {
        waveOutReset(ch.out);
        if (ch.prepared) waveOutUnprepareHeader(ch.out, &ch.header, sizeof(ch.header));
        ch.prepared = false;
    }
    if (ch.out != nullptr && (ch.rate != c.rate || ch.channels != c.channels)) Close(ch);
    if (ch.out == nullptr) {
        WAVEFORMATEX f{};
        f.wFormatTag = WAVE_FORMAT_PCM;
        f.nChannels = static_cast<WORD>(c.channels);
        f.nSamplesPerSec = static_cast<DWORD>(c.rate);
        f.wBitsPerSample = 16;
        f.nBlockAlign = static_cast<WORD>(c.channels * 2);
        f.nAvgBytesPerSec = f.nSamplesPerSec * f.nBlockAlign;
        if (waveOutOpen(&ch.out, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
            ch.out = nullptr;
            RM_LOGW("voices: no sound output for the %s", &ch == &g_channels[4] ? "rocket launch" : &ch == &g_channels[3] ? "Hook" :
                    &ch == &g_channels[2] ? "cues" : announcer ? "announcer" : "Merchant");
            return;
        }
        ch.rate = c.rate;
        ch.channels = c.channels;
    }
    ch.buffer.resize(c.pcm.size());
    for (std::size_t i = 0; i < c.pcm.size(); ++i) {
        const double v = c.pcm[i] * line.gain;
        ch.buffer[i] = static_cast<std::int16_t>(std::clamp(v, -32767.0, 32767.0));
    }
    ch.header = WAVEHDR{};
    ch.header.lpData = reinterpret_cast<LPSTR>(ch.buffer.data());
    ch.header.dwBufferLength = static_cast<DWORD>(ch.buffer.size() * 2);
    if (waveOutPrepareHeader(ch.out, &ch.header, sizeof(ch.header)) != MMSYSERR_NOERROR) return;
    ch.prepared = true;
    if (waveOutWrite(ch.out, &ch.header, sizeof(ch.header)) != MMSYSERR_NOERROR) {
        waveOutUnprepareHeader(ch.out, &ch.header, sizeof(ch.header));
        ch.prepared = false;
        return;
    }
    if (announcer) {
        std::lock_guard lock(g_stampMutex);
        g_stamp = {line.words, Seconds(), c.timing};
    }
}

// One command: who says it, whether it speaks, which take. Worker thread, with the setup as it was queued.
void Handle(const Command& cmd, const Setup& setup, std::mt19937& rng) {
    if (!g_front.load()) return;  // queued as the game went behind other windows: not said
    if (cmd.rocketGain > 0) {
        // Short ignition crack followed by a descending, noisy jet. Kept off
        // the cue and voice streams, and generated once on this worker.
        static const Clip launch = [] {
            Clip c;
            c.rate = 44100;
            c.channels = 1;
            c.pcm.resize(19404);
            std::mt19937 noise(0x524d4e31);
            double low = 0, mid = 0;
            for (std::size_t i = 0; i < c.pcm.size(); ++i) {
                const double t = static_cast<double>(i) / c.rate;
                const double white = 2.0 * noise() / noise.max() - 1.0;
                low += 0.075 * (white-low);
                mid += 0.4 * (white-mid);
                const double crack = (white + std::sin(6.2831853 * (175-750*t)*t)) * std::exp(-45*t);
                const double jet = (2.6*low + 0.55*mid + 0.09*std::sin(6.2831853*(970-820*t)*t)) * std::exp(-6*t);
                const double env = std::min({1.0,t*1300,(0.44-t)*25});
                c.pcm[i] = static_cast<std::int16_t>(env*27000*std::tanh(0.65*crack+jet));
            }
            return c;
        }();
        if (Seconds()-cmd.at < 0.2) Start(g_channels[4], Line{&launch,cmd.rocketGain,{}},false);
        return;
    }
    if (cmd.hookGain > 0) {
        // A 140 ms, 115 to 55 Hz drop with a short knock at the front. Make the PCM once, off the game thread.
        static const Clip thump = [] {
            Clip c;
            c.rate = 44100;
            c.channels = 1;
            c.pcm.resize(6174);
            for (std::size_t i = 0; i < c.pcm.size(); ++i) {
                const double t = static_cast<double>(i) / c.rate;
                const double env = std::min({1.0, t * 850, (0.14 - t) * 150});
                const double bass = std::sin(6.2831853 * (115 - 214 * t) * t) * std::exp(-27 * t);
                const double knock = std::sin(6.2831853 * 310 * t) * std::exp(-120 * t);
                c.pcm[i] = static_cast<std::int16_t>(env * (19500 * bass + 5700 * knock));
            }
            return c;
        }();
        if (Seconds() - cmd.at < 0.2) Start(g_channels[3], Line{&thump, cmd.hookGain, {}}, false);
        return;
    }
    if (!cmd.sample.empty()) {
        const Clip* clip = SoundClip(g_modDir / std::filesystem::path(cmd.sample), cmd.sample);
        if (clip != nullptr && cmd.sampleGain > 0.0) Start(g_channels[2], Line{clip, cmd.sampleGain, {}}, false);
        return;
    }
    if (cmd.cue >= 0) {
        const Clip* clip = CueClip(cmd.cue);
        const double gain = g_cueGain.load();
        if (clip == nullptr || gain <= 0.0) return;
        Start(g_channels[2], Line{clip, gain, {}}, false);
        return;
    }
    const bool preview = !cmd.preview.empty();
    const rm::voices::Pack* pack = nullptr;
    Moment m = cmd.m;
    const int number = cmd.number;
    if (preview) {
        pack = g_catalog.Find(cmd.preview);
        if (pack == nullptr) return;
        const std::optional<Moment> sample = rm::voices::SampleMoment(*pack);
        if (!sample) return;
        m = *sample;
    } else {
        pack = g_catalog.Find(rm::voices::KindOf(m) == Kind::Merchant ? setup.merchant : setup.announcer);
        if (pack == nullptr) return;
        // Turned off (or never given a line): silent, before it takes the Merchant's one greeting or starts his gap.
        if (pack->Silent(m)) {
            if (g_missing.insert(Key(pack->id, m)).second) RM_LOGI("voices: %s is silent (voices.json)", Key(pack->id, m).c_str());
            return;
        }
    }
    const Kind kind = pack->kind;
    const int volume = kind == Kind::Merchant ? setup.merchantVolume : setup.announcerVolume;
    if (!preview) {
        if (!rm::voices::Speaks(m, setup.styleRun, volume)) return;
        if (kind == Kind::Merchant) {
            if (m == Moment::Greet) {
                if (!g_caller.Greet(cmd.visit, cmd.at)) return;
            } else {
                // His goodbye always comes (it cuts a buy's line); the rest keep 1.5 s apart.
                if (m != Moment::Leave && !g_caller.MerchantReady(cmd.at)) return;
                g_caller.MerchantSpoke(cmd.at);
            }
        }
    }
    std::string stem;
    if (!rm::voices::Numbered(m)) {
        const std::vector<std::string>& takes = TakesOf(*pack, m);
        const int pick = g_caller.Pick(m, static_cast<int>(takes.size()), rng());
        if (pick >= 0) stem = takes[static_cast<std::size_t>(pick)];
    } else if (preview) {
        for (const std::string& take : rm::voices::NumberedTakes(g_catalog, m)) {  // its first: arena 1
            if (!pack->Heard(m, take)) continue;
            stem = take;
            break;
        }
    } else {
        stem = m == Moment::Arena ? rm::voices::ArenaTake(number, g_catalog.arena_max)
             : m == Moment::Combo ? std::to_string(number)
                                  : rm::voices::RankTake('S', cmd.plus);
    }
    const std::string what = Key(pack->id, m) + (stem.empty() ? std::string() : "/" + stem);
    if (!stem.empty() && !pack->Heard(m, stem)) {
        if (g_missing.insert(what).second) RM_LOGI("voices: %s is silent (voices.json)", what.c_str());
        return;
    }
    const Clip* clip = stem.empty() ? nullptr : ClipOf(pack->id, m, stem);
    if (clip == nullptr) {
        if (g_missing.insert(what).second) RM_LOGW("voices: no sound for %s (in %ls)", what.c_str(), g_sounds.c_str());
        return;
    }
    const int heard = !preview ? volume : cmd.previewVolume >= 0 ? cmd.previewVolume : std::max(volume, rm::voices::kVolumeDefault);
    Line line{clip, rm::voices::VolumeGain(heard) * g_master.load(),
              kind == Kind::Announcer && !preview ? rm::voices::StampWords(m, number, cmd.plus) : std::string()};
    Channel& ch = g_channels[kind == Kind::Merchant ? 0 : 1];
    if (cmd.after && Busy(ch)) {
        ch.next = std::move(line);
        RM_LOGI("voices: %s after the line playing", what.c_str());
        return;
    }
    ch.next.reset();
    Start(ch, line, kind == Kind::Announcer);
    RM_LOGI("voices: %s%s", what.c_str(), preview ? " (a closer look)" : "");
}

void Worker() {
    std::mt19937 rng(static_cast<std::uint32_t>(GetTickCount64()));
    for (;;) {
        std::deque<Command> work;
        Setup setup;
        {
            std::unique_lock lock(g_mutex);
            g_wake.wait_for(lock, std::chrono::milliseconds(20), [] { return !g_queue.empty(); });
            work.swap(g_queue);
            if (!work.empty()) setup = g_setup;
        }
        // Files, decoding and the sound device outside the lock: the game's Say never waits on them. Nothing
        // thrown leaves the thread (that would end the game).
        for (const Command& cmd : work) {
            try {
                Handle(cmd, setup, rng);
            } catch (const std::exception& e) {
                RM_LOGW("voices: a line failed: %s", e.what());
            } catch (...) {
                RM_LOGW("voices: a line failed");
            }
        }
        // Behind other windows the lines playing pause, and go on where they were once the game is back (the workshop's
        // quick pick: "the mod's sounds quiet when alt-tabbed").
        static bool paused = false;
        const bool front = g_front.load();
        if (front == paused) {
            paused = !front;
            for (Channel& ch : g_channels) {
                if (ch.out == nullptr) continue;
                if (paused) waveOutPause(ch.out);
                else waveOutRestart(ch.out);
            }
        }
        // A line waiting for the one before it starts once that ends.
        try {
            for (std::size_t k = 0; k < std::size(g_channels); ++k) {
                Channel& ch = g_channels[k];
                if (ch.prepared && (ch.header.dwFlags & WHDR_DONE) != 0) {
                    waveOutUnprepareHeader(ch.out, &ch.header, sizeof(ch.header));
                    ch.prepared = false;
                }
                if (!ch.prepared && ch.next && !paused) {
                    const Line line = std::move(*ch.next);
                    ch.next.reset();
                    Start(ch, line, k == 1);
                }
            }
        } catch (const std::exception& e) {
            RM_LOGW("voices: a waiting line failed: %s", e.what());
        } catch (...) {
            RM_LOGW("voices: a waiting line failed");
        }
        g_speaking = !paused && (Busy(g_channels[0]) || Busy(g_channels[1]));
    }
}

}  // namespace

void Init(const std::filesystem::path& modDir) {
    std::lock_guard lock(g_mutex);
    if (g_started) return;
    g_started = true;
    g_sounds = modDir / L"sounds" / L"voices";
    g_cues = modDir / L"sounds" / L"cues";
    g_modDir = modDir;
    std::ifstream in(modDir / L"configs" / L"voices.json");
    if (in) {
        try {
            std::string error;
            g_catalog = rm::voices::ParseCatalog(nlohmann::json::parse(in), &error);
            if (!error.empty()) RM_LOGW("voices: configs\\voices.json: %s", error.c_str());
        } catch (const std::exception& e) {
            RM_LOGW("voices: configs\\voices.json is not readable: %s", e.what());
        }
    } else {
        RM_LOGW("voices: no configs\\voices.json: no Merchant or announcer");
    }
    std::string off;
    for (const std::string& id : g_catalog.off) off += (off.empty() ? ", turned off: " : ", ") + id;
    RM_LOGI("voices: %zu packs%s, sounds in %ls", g_catalog.packs.size(), off.c_str(), g_sounds.c_str());
    std::thread(Worker).detach();
}

const rm::voices::Catalog& Packs() { return g_catalog; }  // set once in Init, before any caller reads it

void Configure(const Setup& s) {
    std::lock_guard lock(g_mutex);
    if (s.merchant != g_setup.merchant || s.announcer != g_setup.announcer) {
        RM_LOGI("voices: the Merchant %s, the announcer %s", s.merchant.empty() ? "none" : s.merchant.c_str(),
                s.announcer.empty() ? "none" : s.announcer.c_str());
    }
    g_setup = s;
}

bool Say(rm::voices::Moment m, int number, bool plus, bool after, long long visit) {
    {
        std::lock_guard lock(g_mutex);
        if (!g_started || !g_front.load()) return false;
        const int volume = rm::voices::KindOf(m) == Kind::Merchant ? g_setup.merchantVolume : g_setup.announcerVolume;
        if (!rm::voices::Speaks(m, g_setup.styleRun, volume)) return false;
        g_queue.push_back(Command{m, number, plus, after, visit, Seconds(), {}});
    }
    g_wake.notify_one();
    return true;
}

void Preview(const std::string& pack, int volume) {
    {
        std::lock_guard lock(g_mutex);
        if (!g_started) return;
        Command c;
        c.preview = pack;
        c.previewVolume = volume;
        c.at = Seconds();
        g_queue.push_back(std::move(c));
    }
    g_wake.notify_one();
}

void SetMix(double master, double cueGain, bool front) {
    g_master = std::clamp(master, 0.0, 1.0);
    g_cueGain = std::max(0.0, cueGain);
    g_front = front;
}

bool Speaking() { return g_speaking.load(); }

void PlayCue(rm::soundmix::Cue cue) {
    {
        std::lock_guard lock(g_mutex);
        if (!g_started || !g_front.load() || g_cueGain.load() <= 0.0) return;
        Command c;
        c.cue = static_cast<int>(cue);
        c.at = Seconds();
        g_queue.push_back(std::move(c));
    }
    g_wake.notify_one();
}

void PlaySample(const std::string& file, double gain) {
    {
        std::lock_guard lock(g_mutex);
        if (!g_started || !g_front.load() || gain <= 0.0) return;
        Command c;
        c.sample = file;
        c.sampleGain = gain;
        c.at = Seconds();
        g_queue.push_back(std::move(c));
    }
    g_wake.notify_one();
}

void HookThump(double gain) {
    {
        std::lock_guard lock(g_mutex);
        if (!g_started || !g_front.load() || gain <= 0.0) return;
        Command c;
        c.hookGain = gain;
        c.at = Seconds();
        g_queue.push_back(std::move(c));
    }
    g_wake.notify_one();
}

void RocketLaunch(double gain) {
    {
        std::lock_guard lock(g_mutex);
        if (!g_started || !g_front.load() || gain <= 0.0) return;
        Command c;
        c.rocketGain = gain;
        c.at = Seconds();
        g_queue.push_back(std::move(c));
    }
    g_wake.notify_one();
}

Stamp StampNow() {
    Stamp out;
    std::lock_guard lock(g_stampMutex);
    if (g_stamp.words.empty()) return out;
    stylecall::State s;
    s.calling = 0;
    s.at = g_stamp.at;
    out.reveal = stylecall::RevealAt(s, g_stamp.timing, Seconds());
    out.active = out.reveal.active && out.reveal.landed;
    out.words = g_stamp.words;
    return out;
}

}  // namespace rmre5::voiceout
