"""The mod's four cue sounds, the SOUND tab's two samples and the boss Wesker's three, cut from the player's own Resident Evil 5.

MOD SETTINGS' SOUND tab (desk add-options-for-sound-in-game-in-the-rog, 2026-12-22) gave the mod four cues, "your skill is
ready, the arena's last enemy, a Bonus Time hourglass shows up, a curse lands on you", and a sample on each EFFECTS and
AMBIENCE step, kept in a sounds\\cues folder the player can swap. They were synthesized until the user asked (desk
cue-sound, 2026-12-23): "Change the cue sounds to a sounds from the game." The Cue sounds workshop picks included
a drum hit, a glass chink, an Uroboros roar and the game's own shot and stage loop for the two samples. On 2026-12-30
the user chose Candidate 2 (core 32) to replace the rising notes (core 38) for skill ready.
The game reads <game>\\RogueMercenaries\\sounds\\cues\\<id>.ogg or .wav (voice_out.cpp CueClip, SoundClip); this
writes the .wav files: 16-bit PCM, mono, 48 kHz, the four levelled alike (the loud part's RMS at -18 dBFS, the peak at most
-1 dBFS), as the workshop played them.

The game's banks hold no names, so each sound is named by its bank, its number and the SHA-1 of its ADPCM bytes: a game
whose bank differs is refused, never guessed (re5_sound.py reads them).

Usage: python scripts/cues/make_cues.py [OUT_DIR] [--game "<RE5 folder>"]
       (default build\\cues; scripts\\package_release.ps1 writes straight into the package's sounds\\cues)
"""
from __future__ import annotations

import argparse
import hashlib
import math
import re
import struct
import sys
import wave
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import re5_sound  # noqa: E402

# id -> (bank under nativePC_MT, wave number, SHA-1 of its ADPCM bytes (first 16 hex), start s, end s or None, fade-in s,
#        fade-out s at a cut, what it is)
CUTS = {
    "skill_ready": ("sound/se/core/se_core00.spc", 32, "8c7b2eaaf9cbca07", 0.0, None, 0.0, 0.0,
                    "a low tone (Candidate 2, the core bank's sound 32)"),
    "last_enemy": ("sound/se/ef/se_ef0020.spc", 5, "4425984b33d28a3d", 0.0, None, 0.0, 0.0,
                   "a drum hit (the Bridge Deck's effects bank, sound 5)"),
    "hourglass": ("sound/se/core/se_core00.spc", 13, "b527e2564b26952e", 0.0, None, 0.0, 0.0,
                  "a glass chink (the core bank's sound 13)"),
    "curse": ("sound/se/em/se_em40.spc", 27, "552c15d62c7e493b", 0.0, None, 0.0, 0.0,
              "an Uroboros roar (Uroboros' bank, sound 27)"),
    "sample_effects": ("sound/se/wp/se_wp02.spc", 1, "90c454b049f1a726", 0.0, None, 0.0, 0.0,
                       "EFFECTS' sample: an M92F shot (its bank, sound 1)"),
    "sample_ambience": ("stage/s400/se/se_s400.spc", 2, "a1163c63d32e86e4", 3.0, 4.6, 0.25, 0.12,
                        "AMBIENCE's sample: 1.6 s of the Public Assembly's background loop (its bank, sound 2)"),
    # The boss Wesker's own, on Midnight Wesker's moves (desk wesker-and-uroboros-wesker, 2026-12-28, the quick pick "the boss's
    # sounds"; mod.cpp kWeskerDodgeSound and the others). Tied to his motions by the game's own data (em80.lmt's events ->
    # se_em80.mse -> se_em80.srq's wave): 153 is the whoosh his dodge 0x15 plays, 70 the voice his kicks 0xC8..0xCA play; his
    # shift's motions play no whoosh, so 157, a pass-by whoosh his dodge 0x19 plays.
    "wesker_dodge": ("sound/se/em/se_em80.spc", 153, "cd3f18be564490a1", 0.0, None, 0.0, 0.0,
                     "the boss Wesker's dodge whoosh (his bank, sound 153)"),
    "wesker_shift": ("sound/se/em/se_em80.spc", 157, "e6d18c6173e732cf", 0.0, None, 0.0, 0.0,
                     "a pass-by whoosh for his shift (his bank, sound 157)"),
    "wesker_kick": ("sound/se/em/se_em80.spc", 70, "19a42a0fa0b33797", 0.0, None, 0.0, 0.0,
                    "the boss Wesker's voice on his kicks (his bank, sound 70)"),
}
RMS_DB, PEAK_DB, FLOOR_DB = -18.0, -1.0, -50.0
STEAM = [Path(r"G:\SteamLibrary"), Path(r"D:\Steam"), Path(r"C:\Program Files (x86)\Steam"), Path(r"D:\SteamLibrary"),
         Path(r"E:\SteamLibrary"), Path.home() / ".steam" / "steam"]


def wave_sha(data: bytes) -> str:
    return hashlib.sha1(data).hexdigest()[:16]


def steam_libraries() -> list[Path]:
    """Steam's own folder (the registry) and every library its libraryfolders.vdf lists, then the usual places."""
    roots: list[Path] = []
    try:
        import winreg  # noqa: PLC0415 - Windows only
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Software\Valve\Steam") as k:
            roots.append(Path(winreg.QueryValueEx(k, "SteamPath")[0]))
    except (ImportError, OSError):
        pass
    for steam in roots + STEAM:
        vdf = steam / "steamapps" / "libraryfolders.vdf"
        try:
            text = vdf.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        roots += [Path(m.group(1).replace("\\\\", "\\")) for m in re.finditer(r'"path"\s+"([^"]+)"', text)]
    return roots + STEAM


def find_game(given: str | None) -> Path:
    marker = Path("nativePC_MT") / "sound" / "se" / "core" / "se_core00.spc"
    if given:
        if not (Path(given) / marker).is_file():
            raise SystemExit(f"{given} is not Resident Evil 5's folder (no {marker} in it)")
        return Path(given)
    for lib in steam_libraries():
        p = lib / "steamapps" / "common" / "Resident Evil 5"
        if (p / marker).is_file():
            return p
    raise SystemExit("Resident Evil 5 is not found in Steam's libraries: give its folder with --game")


def level(x: list[float]) -> list[float]:
    """The loud part's RMS (samples above FLOOR_DB under the peak) to RMS_DB, the peak no higher than PEAK_DB."""
    top = max((abs(v) for v in x), default=0.0)
    if top <= 0:
        return list(x)
    floor = top * 10 ** (FLOOR_DB / 20)
    loud = [v for v in x if abs(v) > floor]
    rms = math.sqrt(sum(v * v for v in loud) / len(loud))
    g = min(10 ** (RMS_DB / 20) / rms, 10 ** (PEAK_DB / 20) / top)
    return [v * g for v in x]


def cut(samples: list[int], rate: int, start: float, end: float | None, fade_in: float, fade_out: float) -> list[float]:
    """Samples start..end (None: the end) as floats, a fade-in over fade_in s and, at a cut, a fade-out over fade_out s."""
    x = [s / 32768.0 for s in samples[int(start * rate):(int(end * rate) if end is not None else len(samples))]]
    if end is not None and fade_out > 0:
        f = min(len(x), max(1, int(fade_out * rate)))
        for i in range(f):  # 1 down to 0 over the last f samples
            x[len(x) - f + i] *= 1 - i / (f - 1) if f > 1 else 0.0
    if fade_in > 0:
        f = min(len(x), int(fade_in * rate))
        for i in range(f):
            x[i] *= i / (f - 1) if f > 1 else 1.0
    return x


def make(cid: str, nativepc: Path, banks: dict) -> tuple[list[float], int]:
    bank, index, sha, start, end, fin, fout, _ = CUTS[cid]
    if bank not in banks:
        try:
            banks[bank] = re5_sound.read_bank(nativepc / bank)
        except (OSError, ValueError) as e:
            raise SystemExit(f"{bank} could not be read: {e}") from e
    waves = banks[bank]
    if index >= len(waves):
        raise SystemExit(f"{bank} has {len(waves)} sounds, not {index + 1}: not the game these cues were picked from")
    w = waves[index]
    got = wave_sha(w.data)
    if got != sha:
        raise SystemExit(f"{bank} sound {index} is not the one picked for {cid} (SHA-1 {got}, expected {sha})")
    if w.channels != 1:
        raise SystemExit(f"{bank} sound {index} has {w.channels} channels, not 1")
    return level(cut(re5_sound.decode(w.data, w.samples), w.rate, start, end, fin, fout)), w.rate


def write_wav(path: Path, x: list[float], rate: int) -> None:
    with wave.open(str(path), "wb") as f:
        f.setnchannels(1)
        f.setsampwidth(2)
        f.setframerate(rate)
        f.writeframes(b"".join(struct.pack("<h", max(-32768, min(32767, round(v * 32767)))) for v in x))


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("out", nargs="?", default=str(Path("build") / "cues"))
    ap.add_argument("--game", help="the game's folder (the one holding nativePC_MT)")
    a = ap.parse_args()
    nativepc = find_game(a.game) / "nativePC_MT"
    banks: dict = {}
    made = {cid: make(cid, nativepc, banks) for cid in CUTS}  # every sound is the one expected before any file is written
    out = Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    for cid, (x, rate) in made.items():
        write_wav(out / f"{cid}.wav", x, rate)
        print(f"{out / (cid + '.wav')}: {len(x) / rate:.2f} s, {CUTS[cid][7]}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
