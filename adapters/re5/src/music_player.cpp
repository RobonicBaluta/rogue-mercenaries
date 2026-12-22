#include "music_player.h"

#include <windows.h>

#include <audioclient.h>
#include <audiopolicy.h>
#include <mmdeviceapi.h>
#include <mmreg.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#include "file_redirect.h"
#include "log.h"
#include "rm/albums.h"
#include "rm/common.h"

#define STB_VORBIS_HEADER_ONLY
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"

namespace rmre5::musicplayer {
namespace {

// Its own audio session ({6E2B8E1C-...}): the game's own (the process's default) can then be turned down under it.
constexpr GUID kOwnSession = {0x6e2b8e1c, 0x3a5d, 0x4c8e, {0x9b, 0x21, 0x5f, 0x7a, 0x10, 0xc4, 0x2d, 0x93}};
constexpr float kDuck = 0.12f;          // the game's session while a track plays (its menu music, about -18 dB)
constexpr double kDuckRamp = 0.4;       // seconds down, and up again after
constexpr double kFadeIn = 0.15, kFadeOut = 0.6, kStopFade = 0.25;

struct Request {
    std::filesystem::path file;
    std::string id;
    PlayOptions o;
};

std::mutex g_mutex;
std::condition_variable g_wake;
std::optional<Request> g_request;
bool g_stop = false;
bool g_started = false;
std::string g_current;   // under g_mutex
std::string g_finished;  // under g_mutex
std::string g_failed;    // under g_mutex
std::atomic<double> g_position{0.0}, g_length{0.0};
std::atomic<double> g_stopFade{kStopFade};  // the fade of the next stop (Stop's)
std::filesystem::path g_marker;
std::mutex g_duckMutex;
bool g_ducked = false;
float g_gameVolume = 1.0f;  // the game's session volume before the duck
std::atomic<float> g_mix{1.0f};  // SetMix's: the SOUND tab, the dip under a voice, the game behind other windows
constexpr double kMixRamp = 0.08;  // seconds from 0 to 1 (or back) when the mix moves: no click

template <class T>
void Release(T*& p) {
    if (p != nullptr) p->Release();
    p = nullptr;
}

// The process's default audio session (the game's sounds): its volume, read or set.
bool GameVolume(float* get, const float* set) {
    IMMDeviceEnumerator* enumerator = nullptr;
    IMMDevice* device = nullptr;
    IAudioSessionManager* manager = nullptr;
    ISimpleAudioVolume* volume = nullptr;
    bool ok = SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                                         reinterpret_cast<void**>(&enumerator))) &&
              SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)) &&
              SUCCEEDED(device->Activate(__uuidof(IAudioSessionManager), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&manager))) &&
              SUCCEEDED(manager->GetSimpleAudioVolume(nullptr, FALSE, &volume));
    if (ok && get != nullptr) ok = SUCCEEDED(volume->GetMasterVolume(get));
    if (ok && set != nullptr) ok = SUCCEEDED(volume->SetMasterVolume(std::clamp(*set, 0.0f, 1.0f), nullptr));
    Release(volume);
    Release(manager);
    Release(device);
    Release(enumerator);
    return ok;
}

void WriteMarker(float volume) {
    if (g_marker.empty()) return;
    std::ofstream out(g_marker, std::ios::trunc);
    out << volume << "\nthe game's volume while a Rogue soundtrack played in the menus\n";
}

void RemoveMarker() {
    std::error_code ec;
    if (!g_marker.empty()) std::filesystem::remove(g_marker, ec);
}

// The game's session down to kDuck of its volume (`t` 0..1 of the way), the marker first.
void DuckTo(double t) {
    std::lock_guard lock(g_duckMutex);
    if (!g_ducked) {
        float v = 1.0f;
        if (!GameVolume(&v, nullptr)) return;
        g_gameVolume = v;
        WriteMarker(v);
        g_ducked = true;
        RM_LOGI("music player: the game's sound turned down under it (its volume %.2f)", v);
    }
    const float level = static_cast<float>(g_gameVolume * (1.0 - (1.0 - kDuck) * std::clamp(t, 0.0, 1.0)));
    GameVolume(nullptr, &level);
}

void Unduck(bool ramp) {
    std::lock_guard lock(g_duckMutex);
    if (!g_ducked) return;
    if (ramp) {
        for (int i = 1; i <= 20; ++i) {
            const float level = static_cast<float>(g_gameVolume * (kDuck + (1.0 - kDuck) * i / 20.0));
            GameVolume(nullptr, &level);
            Sleep(static_cast<DWORD>(kDuckRamp * 1000 / 20));
        }
    }
    const float v = g_gameVolume;
    GameVolume(nullptr, &v);
    g_ducked = false;
    RemoveMarker();
    RM_LOGI("music player: the game's sound back to %.2f", v);
}

// The device's shared format, as the player writes it.
struct Out {
    int channels = 0;
    int rate = 0;
    enum Kind { Float32, Int16, Int32 } kind = Float32;
};

bool Describe(const WAVEFORMATEX* f, Out& out) {
    out.channels = f->nChannels;
    out.rate = static_cast<int>(f->nSamplesPerSec);
    WORD tag = f->wFormatTag;
    if (tag == WAVE_FORMAT_EXTENSIBLE && f->cbSize >= 22) {
        const auto* x = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(f);
        // KSDATAFORMAT_SUBTYPE_PCM / _IEEE_FLOAT: {0000000N-0000-0010-8000-00AA00389B71}
        if (x->SubFormat.Data2 == 0 && x->SubFormat.Data3 == 0x10) tag = static_cast<WORD>(x->SubFormat.Data1);
    }
    if (tag == WAVE_FORMAT_IEEE_FLOAT && f->wBitsPerSample == 32) out.kind = Out::Float32;
    else if (tag == WAVE_FORMAT_PCM && f->wBitsPerSample == 16) out.kind = Out::Int16;
    else if (tag == WAVE_FORMAT_PCM && f->wBitsPerSample == 32) out.kind = Out::Int32;
    else return false;
    return out.channels >= 1 && out.rate >= 8000;
}

void Failed(const Request& r) {
    std::lock_guard lock(g_mutex);
    g_failed = r.id;
}

bool Pending() {
    std::lock_guard lock(g_mutex);
    return g_request.has_value() || g_stop;
}

// One track, to its end, its taste's end, a stop or the next request. True when it played to its end.
bool PlayOne(const Request& r) {
    std::vector<unsigned char> bytes;
    {
        // The mod's own open: never "a music stream the game opened" (that ended the menus and stopped their song 0.8 s
        // in, every time: menu-music, 2026-12-12). Redirects still apply (a taste of a track a mod replaces is the mod's).
        const fileredirect::ModOpens own;
        std::ifstream in(r.file, std::ios::binary);
        if (!in) {
            RM_LOGW("music player: no %s", rm::PathText(r.file).c_str());
            Failed(r);
            return false;
        }
        bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    int error = 0;
    stb_vorbis* v = stb_vorbis_open_memory(bytes.data(), static_cast<int>(bytes.size()), &error, nullptr);
    if (v == nullptr) {
        RM_LOGW("music player: %s is not Ogg Vorbis (stb_vorbis %d)", rm::PathText(r.file).c_str(), error);
        Failed(r);
        return false;
    }
    const stb_vorbis_info info = stb_vorbis_get_info(v);
    const double srcRate = info.sample_rate;
    const double total = stb_vorbis_stream_length_in_samples(v) / srcRate;
    g_length = total;
    if (r.o.from > 0.0 && r.o.from >= total - 2.0) {
        // Left at its very end: played out (a shop song goes on to the next one).
        RM_LOGI("music player: %s from %.1f s is at its end (%.1f s)", r.id.c_str(), r.o.from, total);
        stb_vorbis_close(v);
        return true;
    }
    // A loop (a game song's loop points): round it for all of `max`; at or past its end, from its start.
    const bool looping = r.o.max > 0.0 && r.o.loopEnd > r.o.loopStart + 1.0 && r.o.loopStart >= 0.0 && r.o.loopEnd <= total + 0.05;
    const double from = looping && r.o.from >= r.o.loopEnd ? r.o.loopStart : std::clamp(r.o.from, 0.0, std::max(0.0, total - 1.0));
    if (from > 0.0) stb_vorbis_seek(v, static_cast<unsigned>(from * srcRate));
    const double span = r.o.max > 0.0 ? (looping ? r.o.max : std::min(r.o.max, total - from)) : total - from;
    const std::size_t loopStartFrame = looping ? static_cast<std::size_t>(r.o.loopStart * srcRate) : 0;
    const std::size_t loopEndFrame = looping ? static_cast<std::size_t>(r.o.loopEnd * srcRate) : 0;
    std::size_t fileAt = static_cast<std::size_t>(from * srcRate);  // the file's frame the next decoded one is
    // Seconds into the file for `played` seconds of the play (round the loop).
    const auto inFile = [&](double played) {
        const double at = from + played;
        if (!looping || at < r.o.loopEnd) return at;
        return r.o.loopStart + std::fmod(at - r.o.loopStart, r.o.loopEnd - r.o.loopStart);
    };
    g_position = from;

    IMMDeviceEnumerator* enumerator = nullptr;
    IMMDevice* device = nullptr;
    IAudioClient* client = nullptr;
    IAudioRenderClient* render = nullptr;
    WAVEFORMATEX* mix = nullptr;
    Out out;
    UINT32 frames = 0;
    bool ready = SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                                            reinterpret_cast<void**>(&enumerator))) &&
                 SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)) &&
                 SUCCEEDED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client))) &&
                 SUCCEEDED(client->GetMixFormat(&mix)) && Describe(mix, out) &&
                 SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 2000000 /* 200 ms */, 0, mix, &kOwnSession)) &&
                 SUCCEEDED(client->GetBufferSize(&frames)) &&
                 SUCCEEDED(client->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(&render)));
    if (!ready) {
        RM_LOGW("music player: the speakers could not be opened (%s); %s not played", mix != nullptr ? "their format or session" : "no device",
                r.id.c_str());
        Failed(r);
    }
    bool ended = false;
    if (ready) {
        RM_LOGI("music player: %s from %.1f s (%.1f s of %.1f%s; %d Hz %d ch out)", r.id.c_str(), from, span, total,
                looping ? (", round its loop " + std::to_string(static_cast<int>(r.o.loopStart)) + "-" + std::to_string(static_cast<int>(r.o.loopEnd)) + " s").c_str() : "",
                out.rate, out.channels);
        // The source, decoded ahead in stereo floats; `t` the next output frame's place in it (Catmull-Rom between frames).
        std::vector<float> src;
        std::size_t srcBase = 0;  // the first kept frame's index
        bool srcEnd = false;
        double t = 0.0;
        const double step = srcRate / out.rate;
        const double outLimit = span * out.rate;
        double outDone = 0.0;
        double fadeAt = -1.0;  // output frame where a stop's fade began
        double stopFade = kStopFade;
        float gameVolume = 1.0f;
        if (r.o.duckGame) {
            DuckTo(0.0);  // reads the game's volume: the track plays at it
            gameVolume = g_gameVolume;
        } else {
            Unduck(true);  // a taste's duck before it, if any
            if (!GameVolume(&gameVolume, nullptr)) gameVolume = 1.0f;
        }
        const float gain = std::clamp(gameVolume, 0.05f, 1.0f) * std::clamp(r.o.gain, 0.0f, 1.0f);
        const double fadeIn = std::max(0.01, r.o.fadeIn);
        float songMix = std::clamp(g_mix.load(), 0.0f, 1.0f);
        const float mixStep = static_cast<float>(1.0 / (kMixRamp * out.rate));
        const auto frame = [&](std::size_t i, int c) -> float {
            if (i < srcBase) i = srcBase;
            const std::size_t k = i - srcBase;
            return k * 2 + c < src.size() ? src[k * 2 + c] : 0.0f;
        };
        std::vector<float> chunk(4096 * 2);
        client->Start();
        const DWORD began = GetTickCount();
        bool stopping = false;
        while (true) {
            if (!stopping && Pending()) {
                stopping = true;
                fadeAt = outDone;
                stopFade = std::max(0.05, g_stopFade.load());
            }
            const double sinceStart = (GetTickCount() - began) / 1000.0;
            if (r.o.duckGame) DuckTo(sinceStart / kDuckRamp);
            UINT32 padding = 0;
            if (FAILED(client->GetCurrentPadding(&padding))) break;
            const UINT32 room = frames - padding;
            if (room < frames / 8) {
                Sleep(8);
                continue;
            }
            BYTE* data = nullptr;
            if (FAILED(render->GetBuffer(room, &data))) break;
            bool done = false;
            const float mixTo = std::clamp(g_mix.load(), 0.0f, 1.0f);
            for (UINT32 n = 0; n < room; ++n) {
                songMix += std::clamp(mixTo - songMix, -mixStep, mixStep);
                // Decode ahead to cover t's neighbours.
                const std::size_t need = static_cast<std::size_t>(t) + 3;
                while (!srcEnd && srcBase + src.size() / 2 < need) {
                    if (looping && fileAt >= loopEndFrame) {
                        // The loop's end: on from its start, no break between.
                        stb_vorbis_seek(v, static_cast<unsigned>(loopStartFrame));
                        fileAt = loopStartFrame;
                    }
                    const int got = stb_vorbis_get_samples_float_interleaved(v, 2, chunk.data(), static_cast<int>(chunk.size()));
                    if (got <= 0) {
                        if (looping && fileAt > loopStartFrame) {
                            fileAt = loopEndFrame;  // the file ended before its loop's end: round again
                            continue;
                        }
                        srcEnd = true;
                        break;
                    }
                    std::size_t take = static_cast<std::size_t>(got);
                    if (looping && fileAt + take > loopEndFrame) take = loopEndFrame - fileAt;
                    src.insert(src.end(), chunk.begin(), chunk.begin() + static_cast<std::ptrdiff_t>(take * 2));
                    fileAt += take;
                }
                const std::size_t i = static_cast<std::size_t>(t);
                const bool past = srcEnd && i >= srcBase + src.size() / 2;
                // The fade-in's silent first frame is not the end (rm::music::PlayEnvelope).
                const rm::music::Envelope level = rm::music::PlayEnvelope(outDone / out.rate, fadeIn, r.o.max > 0.0 ? span : 0.0, kFadeOut,
                                                                          stopping ? fadeAt / out.rate : -1.0, stopFade);
                float env = level.level;
                if (past || outDone >= outLimit || level.done) {
                    done = true;
                    env = 0.0f;
                }
                const float f = static_cast<float>(t - static_cast<double>(i));
                float lr[2];
                for (int c = 0; c < 2; ++c) {
                    const float p0 = frame(i == 0 ? 0 : i - 1, c), p1 = frame(i, c), p2 = frame(i + 1, c), p3 = frame(i + 2, c);
                    const float s = p1 + 0.5f * f * (p2 - p0 + f * (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3 + f * (3.0f * (p1 - p2) + p3 - p0)));
                    lr[c] = std::clamp(s * env * gain * songMix, -1.0f, 1.0f);
                }
                for (int c = 0; c < out.channels; ++c) {
                    const float s = out.channels == 1 ? 0.5f * (lr[0] + lr[1]) : c < 2 ? lr[c] : 0.0f;
                    const std::size_t at = static_cast<std::size_t>(n) * out.channels + c;
                    if (out.kind == Out::Float32) reinterpret_cast<float*>(data)[at] = s;
                    else if (out.kind == Out::Int16) reinterpret_cast<std::int16_t*>(data)[at] = static_cast<std::int16_t>(s * 32767.0f);
                    else reinterpret_cast<std::int32_t*>(data)[at] = static_cast<std::int32_t>(s * 2147483000.0f);
                }
                if (!done) {
                    t += step;
                    outDone += 1.0;
                }
            }
            render->ReleaseBuffer(room, 0);
            g_position = inFile(t / srcRate);
            // Drop what is behind.
            const std::size_t keep = static_cast<std::size_t>(t) > 4 ? static_cast<std::size_t>(t) - 4 : 0;
            if (keep > srcBase + 16384) {
                src.erase(src.begin(), src.begin() + static_cast<std::ptrdiff_t>((keep - srcBase) * 2));
                srcBase = keep;
            }
            if (done) {
                ended = !stopping;
                break;
            }
        }
        // Let the last of it out of the buffer.
        for (int i = 0; i < 40; ++i) {
            UINT32 padding = 0;
            if (FAILED(client->GetCurrentPadding(&padding)) || padding == 0) break;
            Sleep(10);
        }
        client->Stop();
        RM_LOGI("music player: %s %s at %.1f s", r.id.c_str(), ended ? "played out" : "stopped", g_position.load());
    }
    Release(render);
    Release(client);
    if (mix != nullptr) CoTaskMemFree(mix);
    Release(device);
    Release(enumerator);
    stb_vorbis_close(v);
    return ended;
}

void Worker() {
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    while (true) {
        Request r;
        {
            std::unique_lock lock(g_mutex);
            g_wake.wait(lock, [] { return g_request.has_value() || g_stop; });
            g_stop = false;
            if (!g_request) {
                g_current.clear();
                continue;
            }
            r = std::move(*g_request);
            g_request.reset();
            g_current = r.id;
            g_position = r.o.from;  // Position is this track's from here on (Playing)
        }
        const bool ended = PlayOne(r);
        bool next = false;
        {
            std::lock_guard lock(g_mutex);
            if (ended) g_finished = r.id;
            next = g_request.has_value();
            if (!next) g_current.clear();
        }
        if (!next) Unduck(true);
    }
}

}  // namespace

void Configure(const std::filesystem::path& dataDir) {
    g_marker = dataDir / L"music_duck.flag";
    std::error_code ec;
    if (!std::filesystem::exists(g_marker, ec)) return;
    float volume = 1.0f;
    {
        std::ifstream in(g_marker);
        if (!(in >> volume) || volume < 0.0f || volume > 1.0f) volume = 1.0f;
    }
    RM_LOGI("music player: the game closed while a track played; its volume goes back to %.2f", volume);
    // As the developer mute's undo: the session appears some seconds into the launch.
    std::thread([volume] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        for (int attempt = 0; attempt < 30; ++attempt) {
            float v = volume;
            GameVolume(nullptr, &v);
            Sleep(1000);
        }
        std::lock_guard lock(g_duckMutex);
        if (!g_ducked) RemoveMarker();
        CoUninitialize();
    }).detach();
}

void Play(const std::filesystem::path& file, const std::string& id, double fromSeconds, double maxSeconds) {
    PlayOptions o;
    o.from = fromSeconds;
    o.max = maxSeconds;
    Play(file, id, o);
}

void Play(const std::filesystem::path& file, const std::string& id, const PlayOptions& o) {
    std::lock_guard lock(g_mutex);
    g_request = Request{file, id, o};
    g_stopFade = kStopFade;  // what plays now gives way quickly
    g_finished.clear();
    if (!g_started) {
        g_started = true;
        std::thread(Worker).detach();
    }
    g_wake.notify_all();
}

void Stop(double fadeSeconds) {
    std::lock_guard lock(g_mutex);
    g_request.reset();
    if (g_current.empty()) return;
    g_stopFade = fadeSeconds;
    g_stop = true;
    g_wake.notify_all();
}

std::string Current() {
    std::lock_guard lock(g_mutex);
    return g_request ? g_request->id : g_current;
}

std::string Playing() {
    std::lock_guard lock(g_mutex);
    return g_current;
}

double Position() { return g_position.load(); }
double Length() { return g_length.load(); }

std::string TakeFinished() {
    std::lock_guard lock(g_mutex);
    std::string f = std::move(g_finished);
    g_finished.clear();
    return f;
}

std::string TakeFailed() {
    std::lock_guard lock(g_mutex);
    std::string f = std::move(g_failed);
    g_failed.clear();
    return f;
}

namespace {
std::mutex g_lineMutex;
ShopLine g_line;
}  // namespace

void SetShopLine(ShopLine line) {
    std::lock_guard lock(g_lineMutex);
    g_line = std::move(line);
}

ShopLine CurrentShopLine() {
    std::lock_guard lock(g_lineMutex);
    return g_line;
}

void SetMix(float mix) { g_mix = std::clamp(mix, 0.0f, 1.0f); }

void Shutdown() {
    {
        std::lock_guard lock(g_mutex);
        g_request.reset();
        g_stop = true;
        g_wake.notify_all();
    }
    const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    Unduck(false);
    if (SUCCEEDED(init)) CoUninitialize();
}

}  // namespace rmre5::musicplayer
