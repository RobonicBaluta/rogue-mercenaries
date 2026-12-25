#include "drone_audio.h"

#include <windows.h>
#include <mmsystem.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <exception>
#include <thread>
#include <vector>

#include "drone_sound.h"
#include "log.h"

namespace rmre5::droneaudio {
namespace {

namespace ds = rmre5::dronesound;

constexpr int kBuffers = 4;
constexpr int kBufferSamples = 512;          // 23 ms each: about a tenth of a second queued
constexpr unsigned long long kStaleMs = 250; // a motor not told for this long goes quiet
constexpr unsigned long long kCloseMs = 1500;
constexpr unsigned long long kSampleMs = 1500;

// Set by the game's thread, read by the worker.
struct MotorShared {
    std::atomic<float> loud{0.0f}, throttle{0.0f};
    std::atomic<unsigned long long> at{0};
};
std::array<MotorShared, 2> g_motors;
std::atomic<float> g_gain{0.0f};
std::atomic<bool> g_front{true};
std::atomic<int> g_horns{0}, g_crashes{0}, g_booms{0};
std::atomic<float> g_hornLoud{0.0f}, g_crashLoud{0.0f}, g_boomLoud{0.0f};
std::atomic<unsigned long long> g_sampleFrom{0};
std::atomic<bool> g_started{false};

struct Stream {
    HWAVEOUT out = nullptr;
    std::array<WAVEHDR, kBuffers> headers{};
    std::array<std::vector<std::int16_t>, kBuffers> buffers;
    std::array<bool, kBuffers> queued{};
};

void Close(Stream& s) {
    if (s.out == nullptr) return;
    waveOutReset(s.out);
    for (WAVEHDR& h : s.headers) {
        if (h.dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(s.out, &h, sizeof(h));
    }
    waveOutClose(s.out);
    s = Stream{};
}

bool Open(Stream& s) {
    WAVEFORMATEX f{};
    f.wFormatTag = WAVE_FORMAT_PCM;
    f.nChannels = 1;
    f.nSamplesPerSec = ds::kRate;
    f.wBitsPerSample = 16;
    f.nBlockAlign = 2;
    f.nAvgBytesPerSec = f.nSamplesPerSec * f.nBlockAlign;
    if (waveOutOpen(&s.out, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
        s.out = nullptr;
        return false;
    }
    for (int i = 0; i < kBuffers; ++i) {
        s.buffers[static_cast<std::size_t>(i)].assign(kBufferSamples, 0);
        WAVEHDR& h = s.headers[static_cast<std::size_t>(i)];
        h = WAVEHDR{};
        h.lpData = reinterpret_cast<LPSTR>(s.buffers[static_cast<std::size_t>(i)].data());
        h.dwBufferLength = kBufferSamples * 2;
        if (waveOutPrepareHeader(s.out, &h, sizeof(h)) != MMSYSERR_NOERROR) {
            Close(s);
            return false;
        }
    }
    return true;
}

void Worker() {
    Stream stream;
    ds::Synth synth;
    int horns = 0, crashes = 0, booms = 0;  // from 0: the horn, crash or boom that started this thread plays too (it runs for good)
    unsigned long long quietSince = 0;
    bool toldNoDevice = false;
    for (;;) {
        try {
            const unsigned long long now = GetTickCount64();
            const bool front = g_front.load();
            for (std::size_t m = 0; m < g_motors.size(); ++m) {
                const unsigned long long at = g_motors[m].at.load();  // stored after `now` was read: fresh too
                const bool fresh = at >= now || now - at <= kStaleMs;
                synth.loud[m] = fresh && front ? g_motors[m].loud.load() : 0.0f;
                synth.throttle[m] = g_motors[m].throttle.load();
            }
            // The row's sample: the whine up to full and back down over a second and a half.
            const unsigned long long sampleFrom = g_sampleFrom.load();
            const double st = sampleFrom ? static_cast<double>(now > sampleFrom ? now - sampleFrom : 0) / kSampleMs : 2.0;
            synth.loud[2] = st < 1.0 && front ? 1.0f : 0.0f;
            synth.throttle[2] = static_cast<float>(st < 1.0 ? 0.15 + 0.85 * std::sin(3.14159265 * st) : 0.0);
            synth.gain = front ? g_gain.load() : 0.0f;
            if (const int h = g_horns.load(); h != horns) {
                horns = h;
                if (front) synth.Horn(g_hornLoud.load());
            }
            if (const int c = g_crashes.load(); c != crashes) {
                crashes = c;
                if (front) synth.Crash(g_crashLoud.load());
            }
            if (const int b = g_booms.load(); b != booms) {
                booms = b;
                if (front) synth.Boom(g_boomLoud.load());
            }
            const bool silent = synth.Silent() || synth.gain <= 0.0f;
            if (stream.out == nullptr) {
                if (silent) {
                    Sleep(15);
                    continue;
                }
                if (!Open(stream)) {
                    if (!toldNoDevice) RM_LOGW("drone flight: no sound output for the drone");
                    toldNoDevice = true;
                    Sleep(500);
                    continue;
                }
                quietSince = 0;
            }
            for (int i = 0; i < kBuffers; ++i) {
                WAVEHDR& h = stream.headers[static_cast<std::size_t>(i)];
                bool& queued = stream.queued[static_cast<std::size_t>(i)];
                if (queued && (h.dwFlags & WHDR_DONE) == 0) continue;
                synth.Render(stream.buffers[static_cast<std::size_t>(i)].data(), kBufferSamples);
                queued = waveOutWrite(stream.out, &h, sizeof(h)) == MMSYSERR_NOERROR;
            }
            if (silent) {
                if (quietSince == 0) quietSince = now;
                if (now - quietSince > kCloseMs) Close(stream);
            } else {
                quietSince = 0;
            }
            Sleep(5);
        } catch (const std::exception& e) {
            RM_LOGW("drone flight: the drone's sound failed: %s", e.what());
            Close(stream);
            Sleep(1000);
        } catch (...) {
            RM_LOGW("drone flight: the drone's sound failed");
            Close(stream);
            Sleep(1000);
        }
    }
}

void EnsureStarted() {
    bool expected = false;
    if (!g_started.compare_exchange_strong(expected, true)) return;
    try {
        std::thread(Worker).detach();
        RM_LOGI("drone flight: the drone's sound started");
    } catch (...) {
        RM_LOGW("drone flight: the drone's sound could not start");
    }
}

}  // namespace

void SetMix(double gain, bool front) {
    g_gain = static_cast<float>(std::isfinite(gain) ? std::clamp(gain, 0.0, 2.0) : 0.0);
    g_front = front;
}

void Motor(int which, float loud, float throttle) {
    if (which < 0 || which >= static_cast<int>(g_motors.size())) return;
    MotorShared& m = g_motors[static_cast<std::size_t>(which)];
    m.loud = std::isfinite(loud) ? std::clamp(loud, 0.0f, 1.0f) : 0.0f;
    m.throttle = std::isfinite(throttle) ? std::clamp(throttle, 0.0f, 1.0f) : 0.0f;
    m.at = GetTickCount64();
    if (m.loud.load() > 0.0f) EnsureStarted();
}

void Horn(float loud) {
    if (!(loud > 0.0f)) return;
    g_hornLoud = std::min(loud, 1.0f);
    ++g_horns;
    EnsureStarted();
}

void Crash(float loud) {
    if (!(loud > 0.0f)) return;
    g_crashLoud = std::min(loud, 1.0f);
    ++g_crashes;
    EnsureStarted();
}

void Boom(float loud) {
    if (!(loud > 0.0f)) return;
    g_boomLoud = std::min(loud, 1.0f);
    ++g_booms;
    EnsureStarted();
}

void Sample() {
    g_sampleFrom = GetTickCount64();
    EnsureStarted();
}

}  // namespace rmre5::droneaudio
