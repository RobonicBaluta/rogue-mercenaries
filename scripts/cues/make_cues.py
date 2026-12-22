"""The mod's four cue sounds and two SOUND-tab samples, synthesized (no recording, nobody's sound but ours).

MOD SETTINGS' SOUND tab (desk add-options-for-sound-in-game-in-the-rog, the user's workshop answers, 2026-12-22: four cues,
"your skill is ready, the arena's last enemy, a Bonus Time hourglass shows up, a curse lands on you", kept in a sounds\\cues
folder the player can swap; and a sample on each volume step). The game reads <game>\\RogueMercenaries\\sounds\\cues\\<id>.ogg
or .wav (voice_out.cpp CueClip); this writes the .wav files (16-bit PCM, mono, 22050 Hz, peaks at -1 dBFS):

    skill_ready.wav      a bright rising two-note chime
    last_enemy.wav       a low knock and a falling tone
    hourglass.wav        three quick rising sparkles
    curse.wav            a dark, detuned low swell
    sample_effects.wav   EFFECTS' sample: a shot (a noise burst and a thump)
    sample_ambience.wav  AMBIENCE's sample: a gust of wind

Usage: python scripts/cues/make_cues.py [OUT_DIR]   (default build\\cues; scripts\\package_release.ps1 copies it)
"""

import math
import os
import random
import struct
import sys
import wave

RATE = 22050
PEAK = 10 ** (-1 / 20)  # -1 dBFS


def env(t, attack, length, curve=4.0):
    """0 at the start, 1 after `attack` seconds, falling to 0 at `length` (an exponential-ish tail)."""
    if t < 0 or t >= length:
        return 0.0
    if t < attack:
        return t / attack
    x = (t - attack) / max(1e-6, length - attack)
    return (1.0 - x) ** curve


def bell(t, freq, length, attack=0.004):
    """A bell-like note: the tone, two softer partials, its own tail."""
    e = env(t, attack, length, 3.0)
    return e * (math.sin(2 * math.pi * freq * t) + 0.35 * math.sin(2 * math.pi * freq * 2.01 * t) +
                0.15 * math.sin(2 * math.pi * freq * 3.02 * t))


def render(seconds, fn):
    return [fn(i / RATE) for i in range(int(seconds * RATE))]


def normalize(samples):
    top = max(1e-9, max(abs(s) for s in samples))
    return [s / top * PEAK for s in samples]


def lowpass(samples, cutoff):
    """One-pole low-pass at `cutoff` Hz (a float or a function of the sample's index)."""
    out, y = [], 0.0
    for i, s in enumerate(samples):
        c = cutoff(i) if callable(cutoff) else cutoff
        a = 1.0 - math.exp(-2 * math.pi * c / RATE)
        y += a * (s - y)
        out.append(y)
    return out


def skill_ready():
    return render(0.42, lambda t: bell(t, 880.0, 0.22) + bell(t - 0.09, 1318.5, 0.33))


def last_enemy():
    def f(t):
        knock = env(t, 0.002, 0.12, 6.0) * math.sin(2 * math.pi * (95 - 40 * t) * t)
        tone = 0.6 * bell(t - 0.06, 659.3 - 220.0 * min(1.0, max(0.0, t - 0.06) / 0.3), 0.36)
        return 1.4 * knock + tone
    return render(0.45, f)


def hourglass():
    return render(0.5, lambda t: 0.8 * bell(t, 1046.5, 0.18) + 0.8 * bell(t - 0.07, 1318.5, 0.18) + bell(t - 0.14, 1568.0, 0.34))


def curse(rng):
    def f(t):
        swell = env(t, 0.18, 0.62, 2.0)
        tone = math.sin(2 * math.pi * 110.0 * t) + math.sin(2 * math.pi * 116.5 * t) + 0.5 * math.sin(2 * math.pi * 164.8 * t)
        return swell * (tone + 0.25 * (rng.random() * 2 - 1))
    return lowpass(render(0.65, f), 900.0)


def sample_effects(rng):
    noise = render(0.4, lambda t: env(t, 0.001, 0.25, 5.0) * (rng.random() * 2 - 1))
    noise = lowpass(noise, lambda i: 6000.0 * math.exp(-i / (RATE * 0.05)) + 300.0)
    thump = render(0.4, lambda t: env(t, 0.001, 0.18, 4.0) * math.sin(2 * math.pi * (70 - 50 * t) * t))
    return [n + 0.9 * h for n, h in zip(noise, thump)]


def sample_ambience(rng):
    length = 1.6
    raw = render(length, lambda t: rng.random() * 2 - 1)
    gust = lambda i: 250.0 + 500.0 * math.sin(math.pi * i / (length * RATE)) ** 2
    wind = lowpass(lowpass(raw, gust), gust)
    return [s * math.sin(math.pi * i / len(wind)) ** 1.5 for i, s in enumerate(wind)]


def write(path, samples):
    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b"".join(struct.pack("<h", int(max(-1.0, min(1.0, s)) * 32767)) for s in normalize(samples)))


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join("build", "cues")
    os.makedirs(out, exist_ok=True)
    rng = random.Random(5)  # the same sounds each time
    made = {
        "skill_ready": skill_ready(),
        "last_enemy": last_enemy(),
        "hourglass": hourglass(),
        "curse": curse(rng),
        "sample_effects": sample_effects(rng),
        "sample_ambience": sample_ambience(rng),
    }
    for name, samples in made.items():
        path = os.path.join(out, name + ".wav")
        write(path, samples)
        print(f"{path}: {len(samples) / RATE:.2f} s")


if __name__ == "__main__":
    main()
