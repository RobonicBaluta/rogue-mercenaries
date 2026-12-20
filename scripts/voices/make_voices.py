"""The voice packs' sound files from configs/voices.json (desk merchant-x-announcer-voice; the user's workshop answers,
2026-12-20, https://claude.ai/artifact/W4UzXGamYxhWEEw7bmBQkZ: original voices for the Merchant and the announcer).

Each line is spoken by Kokoro (an open-source text-to-speech model, offline on this PC: hexgrad/Kokoro-82M, Apache 2.0;
its own voices, no actor's voice copied), then given its pack's sound (fx): room, pa (a Tricell PA in a hall), radio
(BSAA's radio), arena (a big hall) or none. Out: <out>/<pack>/<moment>/<take>.wav, 16-bit PCM mono 22.05 kHz, peaking at
-1 dBFS, and <take>.ogg beside it (Ogg Vorbis, what the packages ship), as the game reads them
(RogueMercenaries\\sounds\\voices: the .ogg first, else the .wav); a numbered moment's file is its number (arena\\05.wav,
arena\\endless.wav, combo\\25.wav, rank\\S.wav, rank\\S_plus.wav). <out>/index.json says what each file says and how it
was made; a file whose line and voice did not change is kept as it is.

Runs with the Kokoro environment (E:\\Tools\\kokoro-venv: torch 2.6 CPU, kokoro 0.9.4, soundfile, scipy; HF_HOME on E:):

    E:\\Tools\\kokoro-venv\\Scripts\\python scripts\\voices\\make_voices.py [--out build\\voices] [--pack ID ...] [--force]
    ... make_voices.py --say "Arena five." --voice am_onyx [--speed 1 --pitch 0 --fx pa] --to file.wav   one line
    ... make_voices.py --options "Arena five." --voices am_onyx,bm_george --to dir                         one line, each voice
    ... make_voices.py --options "Arena five." --specs specs.json --to dir    one line, each made voice ({name: voice})

A voice may be a mix of Kokoro's voices ("mix": {"bm_george": 60, "am_onyx": 40}: their style vectors weighted, a voice
that is none of them and nobody's; "voice" is the heaviest, whose accent the words are read in). Rogue Desk's Voices view
runs the last three to make a line's options and the voice maker's variations, and keeps the one picked.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import sys
from pathlib import Path

import numpy as np

REPO = Path(__file__).resolve().parents[2]
RATE_TTS = 24000
RATE_OUT = 22050
PEAK = 0.89  # -1 dBFS
VOICES = ["af_heart", "af_bella", "af_nicole", "af_sarah", "af_sky", "am_adam", "am_echo", "am_eric", "am_fenrir", "am_liam",
          "am_michael", "am_onyx", "am_puck", "bf_alice", "bf_emma", "bf_isabella", "bf_lily", "bm_daniel", "bm_fable",
          "bm_george", "bm_lewis"]
FX = ["none", "room", "pa", "radio", "arena", "machine"]
ONES = ["zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "eleven", "twelve", "thirteen",
        "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen"]
TENS = ["", "", "twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety"]


def words(n: int) -> str:
    """A number as the voice says it (up to 999)."""
    if n < 20:
        return ONES[n]
    if n < 100:
        return TENS[n // 10] + ("" if n % 10 == 0 else "-" + ONES[n % 10])
    rest = n % 100
    return ONES[n // 100] + " hundred" + ("" if rest == 0 else " and " + words(rest))


def say_numbers(text: str) -> str:
    """Digits in a line as words (the model reads "25" unevenly)."""
    return re.sub(r"\d+", lambda m: words(int(m.group())), text)


# ----------------------------------------------------------------------------------------------------------- the lines

def pack_lines(pack: dict, arena_max: int, marks: list[int]) -> list[tuple[str, str, str]]:
    """(moment, file stem, text) for every file a pack has."""
    out: list[tuple[str, str, str]] = []
    for moment, lines in (pack.get("lines") or {}).items():
        if moment == "arena" and isinstance(lines, dict):
            each = lines.get("each", "Arena {n}.")
            for n in range(1, arena_max + 1):
                out.append((moment, f"{n:02d}", each.replace("{n}", words(n))))
            if lines.get("endless"):
                out.append((moment, "endless", lines["endless"]))
        elif moment == "combo" and isinstance(lines, dict):
            each = lines.get("each", "Combo: {n}.")
            for m in marks:
                out.append((moment, str(m), each.replace("{n}", words(m))))
        elif moment == "rank" and isinstance(lines, dict):
            for key in ("S", "S_plus"):
                if lines.get(key):
                    out.append((moment, key, lines[key]))
        elif isinstance(lines, list):
            for i, text in enumerate(lines, 1):
                out.append((moment, str(i), text))
    return out


# ------------------------------------------------------------------------------------------------------------ the sound

_pipelines: dict = {}


def pipeline(lang: str):
    """Kokoro's pipeline for American ("a") or British ("b") English, one model shared."""
    if lang not in _pipelines:
        os.environ.setdefault("HF_HOME", r"E:\Tools\hf-home")
        import warnings
        warnings.filterwarnings("ignore")
        import torch
        torch.set_num_threads(max(1, min(4, os.cpu_count() or 1)))
        from kokoro import KPipeline
        model = next(iter(_pipelines.values())).model if _pipelines else True
        _pipelines[lang] = KPipeline(lang_code=lang, repo_id="hexgrad/Kokoro-82M", model=model)
    return _pipelines[lang]


def resample(x: np.ndarray, src: int, dst: int) -> np.ndarray:
    from scipy.signal import resample_poly
    from math import gcd
    g = gcd(src, dst)
    return resample_poly(x, dst // g, src // g).astype(np.float32)


def clean_mix(mix) -> dict[str, float]:
    """A voice's mix as {Kokoro voice: weight}, known voices only, at most 3, positive weights; {} for none."""
    if not isinstance(mix, dict):
        return {}
    out = {v: float(w) for v, w in mix.items() if v in VOICES and isinstance(w, (int, float)) and w > 0}
    return dict(sorted(out.items(), key=lambda kv: -kv[1])[:3])


def style(p, voice: str, mix: dict[str, float]):
    """The voice Kokoro speaks in: its name, or the mix's style vectors weighted into one (a torch tensor)."""
    if len(mix) < 2:
        return voice
    total = sum(mix.values())
    return sum(p.load_single_voice(v) * (w / total) for v, w in mix.items())


def speak(text: str, voice: str, speed: float, pitch: float, mix: dict[str, float] | None = None) -> np.ndarray:
    """The line at RATE_TTS. A pitch in semitones shifts by resampling: the model speaks faster (or slower) by the same
    factor first, so the line keeps its speed."""
    f = 2.0 ** (pitch / 12.0)
    p = pipeline("b" if voice.startswith("b") else "a")
    parts = [r.audio.numpy() for r in p(say_numbers(text), voice=style(p, voice, clean_mix(mix)), speed=max(0.5, min(2.0, speed / f)))]
    x = np.concatenate(parts).astype(np.float32) if parts else np.zeros(RATE_TTS // 4, np.float32)
    if abs(pitch) > 0.01:
        # Played f times faster: the pitch up f, the length 1/f (an FFT resample: any ratio, no long filter).
        from scipy.signal import resample as fft_resample
        x = fft_resample(x, max(1, int(round(len(x) / f)))).astype(np.float32)
    return x


def biquad(x: np.ndarray, kind: str, freq: float, rate: int, q: float = 0.707) -> np.ndarray:
    from scipy.signal import lfilter
    w = 2 * np.pi * freq / rate
    a = np.sin(w) / (2 * q)
    c = np.cos(w)
    if kind == "hp":
        b = [(1 + c) / 2, -(1 + c), (1 + c) / 2]
    else:  # lp
        b = [(1 - c) / 2, 1 - c, (1 - c) / 2]
    den = [1 + a, -2 * c, 1 - a]
    return lfilter(np.array(b) / den[0], np.array(den) / den[0], x).astype(np.float32)


def reverb(x: np.ndarray, rate: int, seconds: float, mix: float, seed: int = 5) -> np.ndarray:
    """A plain hall: decaying noise as the room's response (a seeded one, so a line sounds the same each time)."""
    from scipy.signal import fftconvolve
    rng = np.random.default_rng(seed)
    n = int(rate * seconds)
    t = np.arange(n) / rate
    ir = rng.standard_normal(n).astype(np.float32) * np.exp(-6.9 * t / seconds).astype(np.float32)
    ir[: int(rate * 0.012)] = 0.0  # its first reflection 12 ms in
    ir = biquad(ir, "lp", 5000, rate)
    ir /= np.sqrt(np.sum(ir ** 2)) + 1e-9
    wet = np.zeros(len(x) + n, np.float32)
    conv = fftconvolve(x, ir).astype(np.float32)[: len(x) + n]
    wet[: len(conv)] = conv
    dry = np.concatenate([x, np.zeros(n, np.float32)])
    return dry * (1 - mix) + wet * mix


def compress(x: np.ndarray, amount: float) -> np.ndarray:
    """A gentle loudness lift: tanh drive, back to its peak."""
    peak = float(np.max(np.abs(x))) or 1.0
    y = np.tanh(x / peak * amount) / np.tanh(amount)
    return (y * peak).astype(np.float32)


def apply_fx(x: np.ndarray, fx: str, rate: int) -> np.ndarray:
    if fx == "room":
        x = biquad(x, "hp", 90, rate)
        x = compress(x, 1.4)
        return reverb(x, rate, 0.35, 0.10)
    if fx == "pa":
        # A facility's loudspeaker in a concrete hall: the speaker's band, its edge, two slap-backs and a long tail.
        x = biquad(biquad(x, "hp", 320, rate), "lp", 4200, rate)
        x = compress(x, 2.2)
        y = x.copy()
        for delay, gain in ((0.085, 0.28), (0.17, 0.14)):
            d = int(rate * delay)
            y = np.concatenate([y, np.zeros(d, np.float32)])
            y[d:d + len(x)] += x * gain
        return reverb(y, rate, 1.4, 0.22)
    if fx == "radio":
        # BSAA's radio: a narrow band, driven, a hiss under it and a click at each end.
        x = biquad(biquad(x, "hp", 450, rate), "lp", 3000, rate)
        x = compress(x, 3.0)
        rng = np.random.default_rng(9)
        click = biquad(rng.standard_normal(int(rate * 0.035)).astype(np.float32), "hp", 1500, rate) * 0.25
        pad = np.zeros(int(rate * 0.03), np.float32)
        y = np.concatenate([click, pad, x, pad, click])
        hiss = biquad(rng.standard_normal(len(y)).astype(np.float32), "hp", 2000, rate) * 0.012
        return y + hiss
    if fx == "arena":
        x = biquad(x, "hp", 80, rate)
        x = compress(x, 2.5)
        return reverb(x, rate, 1.8, 0.26)
    if fx == "machine":
        # A facility's synthetic voice: a faint ring (the voice times a 60 Hz tone, a third of it), a narrower band, a
        # second copy 9 ms behind (a metallic edge) and a short bright room.
        t = np.arange(len(x), dtype=np.float32) / rate
        x = x * 0.7 + x * np.sin(2 * np.pi * 60.0 * t).astype(np.float32) * 0.3
        x = biquad(biquad(x, "hp", 160, rate), "lp", 6500, rate)
        d = int(rate * 0.009)
        y = np.concatenate([x, np.zeros(d, np.float32)])
        y[d:] += x * 0.35
        y = compress(y, 2.0)
        return reverb(y, rate, 0.5, 0.12)
    return x


def finish(x: np.ndarray, rate_in: int) -> np.ndarray:
    """Trimmed to the voice (40 ms before it, 60 ms after), peaking at -1 dBFS, at RATE_OUT."""
    x = resample(x, rate_in, RATE_OUT) if rate_in != RATE_OUT else x
    level = np.abs(x)
    loud = np.where(level > 0.02 * (level.max() or 1.0))[0]
    if len(loud):
        a = max(0, loud[0] - int(RATE_OUT * 0.04))
        b = min(len(x), loud[-1] + int(RATE_OUT * 0.06))
        x = x[a:b]
    peak = float(np.max(np.abs(x))) or 1.0
    x = x * (PEAK / peak)
    fade = min(len(x) // 4, int(RATE_OUT * 0.008))
    if fade > 0:
        x[:fade] *= np.linspace(0, 1, fade, dtype=np.float32)
        x[-fade:] *= np.linspace(1, 0, fade, dtype=np.float32)
    return x.astype(np.float32)


def render(text: str, voice: dict) -> np.ndarray:
    v = voice.get("voice", "am_onyx")
    if v not in VOICES:
        raise SystemExit(f"unknown voice {v!r} (one of {', '.join(VOICES)})")
    x = speak(text, v, float(voice.get("speed", 1.0)), float(voice.get("pitch", 0.0)), voice.get("mix"))
    x = apply_fx(x, voice.get("fx", "none"), RATE_TTS)
    return finish(x, RATE_TTS)


def write(path: Path, x: np.ndarray) -> None:
    import soundfile as sf
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(".tmp.wav")
    sf.write(str(tmp), x, RATE_OUT, subtype="PCM_16")
    os.replace(tmp, path)
    write_ogg(path, x)


def write_ogg(wav: Path, x: np.ndarray | None = None) -> None:
    """The take as Ogg Vorbis beside its WAV (<take>.ogg): what the packages ship, a tenth of the size; the game reads
    either (the .ogg first)."""
    import soundfile as sf
    if x is None:
        x, _ = sf.read(str(wav), dtype="float32")
    tmp = wav.with_suffix(".tmp.ogg")
    sf.write(str(tmp), x, RATE_OUT, format="OGG", subtype="VORBIS")
    os.replace(tmp, wav.with_suffix(".ogg"))


def recipe(text: str, voice: dict) -> str:
    keep = {k: voice.get(k) for k in ("model", "voice", "speed", "pitch", "fx")}
    if clean_mix(voice.get("mix")):
        keep["mix"] = clean_mix(voice.get("mix"))  # a voice without one keeps its old recipe (its files are kept)
    return hashlib.sha1(json.dumps([text, keep, RATE_OUT, 2], sort_keys=True).encode()).hexdigest()[:16]


# ------------------------------------------------------------------------------------------------------------- the run

def save_index(path: Path, index: dict) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(".tmp")
    tmp.write_text(json.dumps(index, indent=1, ensure_ascii=False), encoding="utf-8")
    os.replace(tmp, path)


def make_packs(cfg: dict, out: Path, only: list[str], force: bool) -> int:
    index_path = out / "index.json"
    try:
        index = json.loads(index_path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        index = {}
    arena_max = int(cfg.get("arena_max", 40))
    marks = [int(m) for m in cfg.get("combo_marks", [10, 25, 50, 100])]
    made = kept = 0
    for pack in cfg.get("packs", []):
        pid = pack["id"]
        if only and pid not in only:
            continue
        voice = pack.get("voice") or {}
        if voice.get("model", "kokoro") != "kokoro":
            print(f"{pid}: its voice comes from files of its own ({voice.get('model')}), not made here", flush=True)
            continue
        entry = index.setdefault(pid, {})
        wanted = set()
        for moment, stem, text in pack_lines(pack, arena_max, marks):
            key = f"{moment}/{stem}"
            wanted.add(key)
            path = out / pid / moment / f"{stem}.wav"
            r = recipe(text, voice)
            if not force and path.exists() and entry.get(key, {}).get("recipe") == r:
                if not path.with_suffix(".ogg").exists():
                    write_ogg(path)  # a take made before the packages' .ogg
                kept += 1
                continue
            write(path, render(text, voice))
            entry[key] = {"text": text, "recipe": r}
            made += 1
            print(f"{pid}/{key}: {text}", flush=True)
            save_index(index_path, index)  # kept file by file: a run cut short goes on from here
        # Files of lines no longer listed go.
        for key in [k for k in entry if k not in wanted]:
            (out / pid / f"{key}.wav").unlink(missing_ok=True)
            (out / pid / f"{key}.ogg").unlink(missing_ok=True)
            del entry[key]
        save_index(index_path, index)
    print(f"voices: {made} made, {kept} kept, in {out}", flush=True)
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--config", default=str(REPO / "configs" / "voices.json"))
    ap.add_argument("--out", default=str(REPO / "build" / "voices"))
    ap.add_argument("--pack", action="append", default=[])
    ap.add_argument("--force", action="store_true")
    ap.add_argument("--say")
    ap.add_argument("--options")
    ap.add_argument("--voice", default="am_onyx")
    ap.add_argument("--voices", default="")
    ap.add_argument("--speed", type=float, default=1.0)
    ap.add_argument("--pitch", type=float, default=0.0)
    ap.add_argument("--fx", default="none", choices=FX)
    ap.add_argument("--specs", help="with --options: a JSON file {name: voice}, each made as <to>/<name>.wav")
    ap.add_argument("--to")
    a = ap.parse_args()
    if a.say is not None:
        write(Path(a.to), render(a.say, {"voice": a.voice, "speed": a.speed, "pitch": a.pitch, "fx": a.fx}))
        print(f"made {a.to}", flush=True)
        return 0
    if a.options is not None and a.specs:
        to = Path(a.to)
        for name, spec in json.loads(Path(a.specs).read_text(encoding="utf-8")).items():
            write(to / f"{name}.wav", render(a.options, spec))
            print(f"made {name}", flush=True)
        return 0
    if a.options is not None:
        to = Path(a.to)
        for v in [s for s in a.voices.split(",") if s] or VOICES:
            write(to / f"{v}.wav", render(a.options, {"voice": v, "speed": a.speed, "pitch": a.pitch, "fx": a.fx}))
            print(f"made {v}", flush=True)
        return 0
    cfg = json.loads(Path(a.config).read_text(encoding="utf-8"))
    return make_packs(cfg, Path(a.out), a.pack, a.force)


if __name__ == "__main__":
    sys.exit(main())
