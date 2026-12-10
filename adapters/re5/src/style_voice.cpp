#include "style_voice.h"

#include <windows.h>
#include <mmsystem.h>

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
constexpr double kVolume = 0.85;  // the clips peak at -1 dBFS; a little under the game's voices

struct Loaded {
    std::vector<char> bytes;  // the whole RIFF image, as PlaySound wants it (kept for as long as it may play)
    stylecall::Clip clip;
    bool ok = false;
};

std::mutex g_mutex;
std::condition_variable g_wake;
std::array<Loaded, kClips> g_clips;
int g_pending = -1;  // the letter to play next, -1 none
bool g_started = false;

// A 16-bit PCM WAV's samples (scaled by kVolume in place) and timing; false for anything else.
bool Parse(std::vector<char>& bytes, stylecall::Clip& clip) {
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
            for (std::size_t i = 0; i < samples; ++i) pcm[i] = static_cast<std::int16_t>(pcm[i] * kVolume);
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
        if (!Parse(bytes, clip)) {
            RM_LOGW("style calls: %ls is not a 16-bit PCM WAV; its letter plays no sound", kFiles[i]);
            continue;
        }
        std::lock_guard lock(g_mutex);
        g_clips[static_cast<std::size_t>(i)] = {std::move(bytes), clip, true};
        ++(i < kLetters ? found : lines);
    }
    RM_LOGI("style calls: %d of 5 sounds in %ls; Uroboros: %d of 2 lines", found, folder.c_str(), lines);
    for (;;) {
        int letter = -1;
        {
            std::unique_lock lock(g_mutex);
            g_wake.wait(lock, [] { return g_pending >= 0; });
            letter = std::exchange(g_pending, -1);
        }
        const Loaded& c = g_clips[static_cast<std::size_t>(letter)];
        // A new sound stops the one playing (PlaySound without SND_NOSTOP): the newest call cuts the last mid-word.
        if (c.ok) PlaySoundW(reinterpret_cast<LPCWSTR>(c.bytes.data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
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

stylecall::Clip ClipFor(int letter) {
    std::lock_guard lock(g_mutex);
    if (letter < 0 || letter > 4 || !g_clips[static_cast<std::size_t>(letter)].ok) return {};
    return g_clips[static_cast<std::size_t>(letter)].clip;
}

}  // namespace rmre5::stylevoice
