#pragma once

// The drone's sounds (desk drone-flight-modes-and-a-drone-you-can-s; the user's answer on the workshop "Drone flight modes",
// 2026-12-25, sound "both": "You hear it while you fly. Your partner hears it louder as it comes close, and silent beyond about
// 15 m", with their note "and a setting in audio to make it lower": SOUND's DRONE row). Made here, not played from files: four
// propellers' whine a little apart (a real quad's beat), its pitch and brightness following the throttle, the air they push;
// the horn's buzz; a crash's clatter. drone_audio.cpp plays it on a waveOut stream of its own; this part has no Windows in it
// (the tests hear it).
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace rmre5::dronesound {

inline constexpr int kRate = 22050;
inline constexpr int kMotors = 3;              // 0 this PC's drone, 1 the partner's, 2 SOUND's DRONE row's sample
inline constexpr float kIdleHz = 120.0f;       // the propellers' note at throttle 0 ...
inline constexpr float kFullHz = 450.0f;       // ... and at full
inline constexpr double kHornSeconds = 0.6;
inline constexpr double kCrashSeconds = 0.6;
inline constexpr double kBoomSeconds = 1.6;    // the blast's (desk drone-explodes-on-impact-every-30-s)

inline float MotorHz(float throttle) { return kIdleHz + (kFullHz - kIdleHz) * std::clamp(throttle, 0.0f, 1.0f); }

struct Synth {
    // Set before each Render: each motor's loudness (0 silent .. 1) and throttle (0..1), and the DRONE row's gain.
    std::array<float, kMotors> loud{}, throttle{};
    float gain = 1.0f;

    /// The horn's buzz from now, at `l` (0..1).
    void Horn(float l) {
        hornAt_ = clock_;
        hornLoud_ = std::clamp(l, 0.0f, 1.0f);
    }
    /// A crash's clatter from now.
    void Crash(float l) {
        crashAt_ = clock_;
        crashLoud_ = std::clamp(l, 0.0f, 1.0f);
    }
    /// The blast's boom from now: a deep thump and a roar that dies away.
    void Boom(float l) {
        boomAt_ = clock_;
        boomLoud_ = std::clamp(l, 0.0f, 1.0f);
    }
    /// Nothing heard now nor about to be: the stream may close.
    [[nodiscard]] bool Silent() const {
        for (int m = 0; m < kMotors; ++m) {
            if (loud[static_cast<std::size_t>(m)] > 0.0f || level_[static_cast<std::size_t>(m)] > 1.0e-4f) return false;
        }
        return clock_ - hornAt_ > kHornSeconds && clock_ - crashAt_ > kCrashSeconds && clock_ - boomAt_ > kBoomSeconds;
    }
    [[nodiscard]] double Clock() const { return clock_; }

    /// `n` samples (mono, 16 bit) on from where the last ended.
    void Render(std::int16_t* out, int n) {
        constexpr float kDetune[4] = {0.0f, 0.013f, -0.009f, 0.021f};
        const float levelStep = 1.0f - std::exp(-1.0f / (0.03f * kRate));  // loudness eases over about 30 ms (no clicks)
        const float pitchStep = 1.0f - std::exp(-1.0f / (0.06f * kRate));  // the note glides over about 60 ms
        const float g = std::isfinite(gain) ? std::clamp(gain, 0.0f, 2.0f) : 0.0f;
        for (int i = 0; i < n; ++i) {
            float s = 0.0f;
            for (std::size_t m = 0; m < static_cast<std::size_t>(kMotors); ++m) {
                const float want = std::isfinite(loud[m]) ? std::clamp(loud[m], 0.0f, 1.0f) : 0.0f;
                const float thr = std::isfinite(throttle[m]) ? std::clamp(throttle[m], 0.0f, 1.0f) : 0.0f;
                level_[m] += (want - level_[m]) * levelStep;
                if (want == 0.0f && level_[m] < 1.0e-4f) {
                    level_[m] = 0.0f;
                    pitch_[m] = 0.0f;
                    continue;
                }
                if (pitch_[m] <= 0.0f) pitch_[m] = MotorHz(thr);
                pitch_[m] += (MotorHz(thr) - pitch_[m]) * pitchStep;
                float saw = 0.0f;
                for (std::size_t p = 0; p < 4; ++p) {
                    float& ph = phase_[m][p];
                    ph += pitch_[m] * (1.0f + kDetune[p]) / static_cast<float>(kRate);
                    ph -= std::floor(ph);
                    saw += 2.0f * ph - 1.0f;
                }
                saw *= 0.25f;
                // Brighter with more throttle: a one-pole low pass that opens up.
                lp_[m] += (saw - lp_[m]) * (0.18f + 0.5f * thr);
                // The air the propellers push: noise, softened, louder with the throttle.
                wash_[m] += (Noise() - wash_[m]) * 0.12f;
                const float body = lp_[m] + wash_[m] * (0.25f + 0.6f * thr);
                s += level_[m] * (0.45f + 0.55f * thr) * body;
            }
            const double th = clock_ - hornAt_;
            if (th >= 0.0 && th < kHornSeconds && hornLoud_ > 0.0f) {
                // "BZZZT": two square notes a tritone apart, buzzing at 28 Hz, quick in and out.
                const float t = static_cast<float>(th);
                const float env = std::min(1.0f, t / 0.01f) * std::min(1.0f, static_cast<float>(kHornSeconds - th) / 0.06f);
                const float a = Square(t * 370.0f), b = Square(t * 523.0f), buzz = Square(t * 28.0f) > 0.0f ? 1.0f : 0.55f;
                s += hornLoud_ * env * buzz * 0.32f * (a + 0.8f * b);
            }
            const double tc = clock_ - crashAt_;
            if (tc >= 0.0 && tc < kCrashSeconds && crashLoud_ > 0.0f) {
                // A clatter: noise that dies away, rattling at first, over a low thump.
                const float t = static_cast<float>(tc);
                const float rattle = t < 0.3f && Square(t * 17.0f) < 0.0f ? 0.35f : 1.0f;
                crashLp_ += (Noise() - crashLp_) * 0.45f;
                s += crashLoud_ * (crashLp_ * std::exp(-t / 0.12f) * 0.9f * rattle +
                                   std::sin(2.0f * 3.14159265f * 65.0f * t) * std::exp(-t / 0.15f) * 0.6f);
            }
            const double tb = clock_ - boomAt_;
            if (tb >= 0.0 && tb < kBoomSeconds && boomLoud_ > 0.0f) {
                // A boom: a crack of bright noise, a roar of dark noise that dies over a second, a thump sliding down from 70 Hz.
                const float t = static_cast<float>(tb);
                const float crack = Noise();
                boomLp_ += (crack - boomLp_) * 0.06f;
                const float thump = std::sin(2.0f * 3.14159265f * (70.0f * t - 12.0f * t * t)) * std::exp(-t / 0.35f);
                const float fade = std::min(1.0f, static_cast<float>(kBoomSeconds - tb) / 0.2f);
                s += boomLoud_ * fade * (crack * std::exp(-t / 0.03f) * 0.9f + boomLp_ * std::exp(-t / 0.45f) * 2.6f + thump * 0.9f);
            }
            s *= 0.6f * g;
            s = std::clamp(s, -1.0f, 1.0f);
            out[i] = static_cast<std::int16_t>(std::lround(s * 32000.0f));
            clock_ += 1.0 / kRate;
        }
    }

private:
    static float Square(float cycles) { return cycles - std::floor(cycles) < 0.5f ? 1.0f : -1.0f; }
    float Noise() {
        noise_ = noise_ * 1664525u + 1013904223u;
        return static_cast<float>(static_cast<std::int32_t>(noise_)) / 2147483648.0f;
    }
    double clock_ = 0.0;
    double hornAt_ = -100.0, crashAt_ = -100.0, boomAt_ = -100.0;
    float hornLoud_ = 0.0f, crashLoud_ = 0.0f, boomLoud_ = 0.0f;
    std::array<float, kMotors> level_{}, pitch_{}, lp_{}, wash_{};
    std::array<std::array<float, 4>, kMotors> phase_{{{0.0f, 0.25f, 0.5f, 0.75f}, {0.1f, 0.35f, 0.6f, 0.85f}, {0.2f, 0.45f, 0.7f, 0.95f}}};
    float crashLp_ = 0.0f, boomLp_ = 0.0f;
    std::uint32_t noise_ = 0x2545F491u;
};

}  // namespace rmre5::dronesound
