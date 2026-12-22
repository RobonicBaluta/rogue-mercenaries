#include "style_voice.h"

#include <windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <array>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

#include "log.h"

namespace rmre5::stylevoice {
namespace {

// The five letters (sounds\style), then his Uroboros form's two lines (sounds\uroboros).
constexpr int kLetters = 5, kClips = 7;
constexpr const wchar_t* kFiles[kClips] = {L"D.wav", L"C.wav", L"B.wav", L"A.wav", L"S.wav", L"transform.wav", L"end.wav"};
constexpr double kVolume = 0.85;  // the clips peak at -1 dBFS; a little under the game's voices (SetMix's until it is set)

struct Loaded {
    std::vector<char> bytes;  // the whole RIFF image, as PlaySound wants it (kept for as long as it may play)
    std::vector<std::int16_t> source;  // its samples as the file has them: `bytes`' are these times `gain`
    std::size_t dataAt = 0;            // where the samples are in `bytes`
    double gain = 1.0;
    stylecall::Clip clip;
    bool ok = false;
};

std::mutex g_mutex;
std::condition_variable g_wake;
std::array<Loaded, kClips> g_clips;
int g_pending = -1;  // the letter to play next, -1 none
bool g_started = false;
// MOD SETTINGS' SOUND tab (SetMix): the letters' gain (STYLE VOICE), the Uroboros lines' (CHARACTER VOICES), the game in front.
double g_letterGain = kVolume, g_lineGain = kVolume;
bool g_front = true;

// A 16-bit PCM WAV's samples (where they are, and a copy as they are) and timing; false for anything else.
bool Parse(std::vector<char>& bytes, stylecall::Clip& clip, std::vector<std::int16_t>& source, std::size_t& dataAt) {
    if (bytes.size() < 44 || std::memcmp(bytes.data(), "RIFF", 4) != 0 || std::memcmp(bytes.data() + 8, "WAVE", 4) != 0) return false;
    std::uint16_t format = 0, channels = 0, bits = 0;
    std::uint32_t rate = 0;
    std::size_t at = 12;
    while (at + 8 <= bytes.size()) {
        std::uint32_t size = 0;
        std::memcpy(&size, bytes.data() + at + 4, 4);
        const char* id = bytes.data() + at;
        const std::size_t body = at + 8;
        if (body + size > bytes.size()) return false;
        if (std::memcmp(id, "fmt ", 4) == 0 && size >= 16) {
            std::memcpy(&format, bytes.data() + body, 2);
            std::memcpy(&channels, bytes.data() + body + 2, 2);
            std::memcpy(&rate, bytes.data() + body + 4, 4);
            std::memcpy(&bits, bytes.data() + body + 14, 2);
        } else if (std::memcmp(id, "data", 4) == 0) {
            if (format != 1 || bits != 16 || channels == 0 || rate == 0) return false;
            auto* pcm = reinterpret_cast<std::int16_t*>(bytes.data() + body);
            const std::size_t samples = size / 2;
            source.assign(pcm, pcm + samples);
            dataAt = body;
            clip = stylecall::ClipOf(pcm, samples / channels, static_cast<int>(rate), channels);
            return true;
        }
        at = body + size + (size & 1);
    }
    return false;
}

void Worker(std::filesystem::path sounds) {
    const std::filesystem::path folder = sounds / L"style";
    int found = 0, lines = 0;
    for (int i = 0; i < kClips; ++i) {
        std::ifstream in((i < kLetters ? folder : sounds / L"uroboros") / kFiles[i], std::ios::binary);
        if (!in) continue;
        std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        stylecall::Clip clip;
        std::vector<std::int16_t> source;
        std::size_t dataAt = 0;
        if (!Parse(bytes, clip, source, dataAt)) {
            RM_LOGW("style calls: %ls is not a 16-bit PCM WAV; its letter plays no sound", kFiles[i]);
            continue;
        }
        std::lock_guard lock(g_mutex);
        g_clips[static_cast<std::size_t>(i)] = {std::move(bytes), std::move(source), dataAt, 1.0, clip, true};
        ++(i < kLetters ? found : lines);
    }
    RM_LOGI("style calls: %d of 5 sounds in %ls; Uroboros: %d of 2 lines", found, folder.c_str(), lines);
    for (;;) {
        int letter = -1;
        double gain = kVolume;
        {
            std::unique_lock lock(g_mutex);
            g_wake.wait(lock, [] { return g_pending >= 0; });
            letter = std::exchange(g_pending, -1);
            gain = letter < kLetters ? g_letterGain : g_lineGain;
            if (!g_front || gain <= 0.0) continue;  // behind other windows, or turned off: nothing
        }
        Loaded& c = g_clips[static_cast<std::size_t>(letter)];  // its bytes are this thread's once loaded
        if (!c.ok) continue;
        if (c.gain != gain) {
            // At its loudness now: what plays stops first (it may be this clip's bytes), then the samples are scaled anew.
            PlaySoundW(nullptr, nullptr, 0);
            auto* pcm = reinterpret_cast<std::int16_t*>(c.bytes.data() + c.dataAt);
            for (std::size_t i = 0; i < c.source.size(); ++i) {
                pcm[i] = static_cast<std::int16_t>(std::clamp(c.source[i] * gain, -32767.0, 32767.0));
            }
            c.gain = gain;
        }
        // A new sound stops the one playing (PlaySound without SND_NOSTOP): the newest call cuts the last mid-word.
        PlaySoundW(reinterpret_cast<LPCWSTR>(c.bytes.data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
    }
}

}  // namespace

void EnsureLoaded(const std::filesystem::path& modDir) {
    std::lock_guard lock(g_mutex);
    if (g_started) return;
    g_started = true;
    std::thread(Worker, modDir / L"sounds").detach();
}

void Call(int letter) {
    if (letter < 0 || letter >= kClips) return;
    {
        std::lock_guard lock(g_mutex);
        g_pending = letter;
    }
    g_wake.notify_one();
}

bool UroborosLine(bool ending) {
    const int clip = ending ? kLetters + 1 : kLetters;
    {
        std::lock_guard lock(g_mutex);
        if (!g_clips[static_cast<std::size_t>(clip)].ok) return false;
    }
    Call(clip);
    return true;
}

void SetMix(double letterGain, double lineGain, bool front) {
    bool stop = false;
    {
        std::lock_guard lock(g_mutex);
        stop = g_front && !front;
        g_letterGain = std::max(0.0, letterGain);
        g_lineGain = std::max(0.0, lineGain);
        g_front = front;
    }
    if (stop) PlaySoundW(nullptr, nullptr, 0);  // behind other windows: the call playing stops
}

stylecall::Clip ClipFor(int letter) {
    std::lock_guard lock(g_mutex);
    if (letter < 0 || letter > 4 || !g_clips[static_cast<std::size_t>(letter)].ok) return {};
    return g_clips[static_cast<std::size_t>(letter)].clip;
}

}  // namespace rmre5::stylevoice
