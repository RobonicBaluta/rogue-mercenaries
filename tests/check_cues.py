"""scripts/cues: the mod's cue sounds cut from the player's own Resident Evil 5 (desk cue-sound, 2026-12-23).

Without the game: re5_sound.py's bank reader on a bank built here (two waves, their numbers and bytes; a wrong magic,
version, header, size or a file cut short refused), its ADPCM decoder on bytes worked out by hand (the high nibble first,
the step index held to 0..88, a made-up wave that saturates both ways decoding as vgmstream's), make_cues.py's cut and
levelling, its refusals (a wave whose bytes differ, one past the bank's end, a stereo one, a bank missing), and its sounds
named the same as the game's code asks for them (sound_mix.cpp CueId, sound_keys.inc's samples, mod.cpp's boss Wesker's). With the game on this PC:
each picked wave matches its reference PCM, and make_cues.py writes the nine files the game reads.

    python -I tests/check_cues.py          prints each check; exit 0 when all pass
"""
import atexit
import hashlib
import math
import os
import re
import shutil
import struct
import sys
import tempfile
import wave
from pathlib import Path

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..")
sys.path.insert(0, os.path.join(ROOT, "scripts", "cues"))
import make_cues as M  # noqa: E402
import re5_sound as R  # noqa: E402

FAILS = []


def check(ok, what):
    print(("ok   " if ok else "FAIL ") + what, flush=True)
    if not ok:
        FAILS.append(what)


def refused(make, what):
    try:
        make()
    except ValueError:
        check(True, what)
        return
    except Exception as e:  # noqa: BLE001  anything but ValueError is the reader breaking, not refusing
        check(False, f"{what} (raised {type(e).__name__}: {e})")
        return
    check(False, f"{what} (read without a word)")


def stops(make, what):
    """make_cues.py stops with a message (SystemExit with text), never a traceback or a sound."""
    try:
        make()
    except SystemExit as e:
        check(isinstance(e.code, str) and e.code != "", f"{what} ({e.code})")
        return
    except Exception as e:  # noqa: BLE001
        check(False, f"{what} (raised {type(e).__name__}: {e})")
        return
    check(False, f"{what} (made a sound)")


# ---- a bank: "SPAC", version, count, the audio's start at +0x1C, 0x400-byte FWSE headers from +0x20, then the audio.
def fwse(n_bytes, channels=1, samples=None, rate=48000, loop=(-1, -1), hsize=0x400, size=None):
    h = b"FWSE" + struct.pack("<IIIIIIIii", 2, (hsize + n_bytes) if size is None else size, hsize, channels,
                              2 * n_bytes if samples is None else samples, rate, 16, *loop)
    return h + bytes(0x400 - len(h))


def spac(headers, audio, version=4, magic=b"SPAC"):
    top = magic + struct.pack("<II", version, len(headers)) + bytes(0x1C - 12) + struct.pack("<I", 0x20 + 0x400 * len(headers))
    return top + b"".join(headers) + audio


TMP = tempfile.mkdtemp(prefix="rm_cues_")
atexit.register(shutil.rmtree, TMP, True)  # a check that throws leaves nothing behind either


def bank_file(name, data):
    p = os.path.join(TMP, name)
    with open(p, "wb") as f:
        f.write(data)
    return p


A, B = bytes(range(16)), bytes([0xF0, 0x08, 0x77])
waves = R.read_bank(bank_file("good.spc", spac([fwse(len(A)), fwse(len(B), rate=44100, loop=(1, 5))], A + B)))
check(len(waves) == 2, "a bank of two waves reads as two")
check(waves[0].data == A and waves[1].data == B, "each wave's bytes follow the headers in order (size counts the header)")
check(waves[0].samples == 32 and waves[0].rate == 48000 and waves[0].channels == 1, "the first wave's numbers")
check(waves[1].rate == 44100 and waves[1].loop == (1, 5) and waves[1].index == 1, "the second wave's rate and loop")
check(R.read_bank(bank_file("empty.spc", spac([], b""))) == [], "a bank with no waves reads as none")

refused(lambda: R.read_bank(bank_file("magic.spc", spac([fwse(4)], bytes(4), magic=b"SPAK"))), "a file that isn't SPAC")
refused(lambda: R.read_bank(bank_file("short.spc", b"SPAC" + bytes(8))), "a file shorter than a bank's top")
refused(lambda: R.read_bank(bank_file("v3.spc", spac([fwse(4)], bytes(4), version=3))), "a bank of another version")
refused(lambda: R.read_bank(bank_file("nofwse.spc", spac([b"XXXX" + bytes(0x3FC)], bytes(4)))), "a wave without FWSE")
refused(lambda: R.read_bank(bank_file("hsize.spc", spac([fwse(4, hsize=0x200)], bytes(4)))), "a header size not 0x400")
refused(lambda: R.read_bank(bank_file("small.spc", spac([fwse(4, size=0x100)], bytes(4)))), "a size under its header's")
refused(lambda: R.read_bank(bank_file("past.spc", spac([fwse(64)], bytes(10)))), "a wave running past the end")
refused(lambda: R.read_bank(bank_file("count.spc", spac([fwse(4)], bytes(4))[:0x20])), "headers missing for the count")

# ---- the decoder. F0 08: nibbles 15, 0, 0, 8 (the high one first). From 0 with step index 0:
#   15: 0 + 7*15 = 105 -> 6, index 8;   0: 105 + 16*-15 = -135 -> -9, index 16;
#    0: -135 + 34*-15 = -645 -> -41, index 24;   8: -645 + 73*1 = -572 -> -36, index 23.
check(R.decode(bytes([0xF0, 0x08]), 4) == [6, -9, -41, -36], "F0 08 decodes to 6 -9 -41 -36 (the high nibble first)")
check(R.decode(bytes([0xF0, 0x08]), 3) == [6, -9, -41], "fewer samples than nibbles: the last nibble is left")
# 7 7 15: the index would go to -1 and is held at 0 (-7 -> -1, -14 -> -1, -14 + 105 = 91 -> 5).
check(R.decode(bytes([0x77, 0xF0]), 3) == [-1, -1, 5], "the step index is held at 0")


def lcg(n, seed=12345):
    """Bytes that look random, the same on every Python."""
    out, v = bytearray(), seed
    for _ in range(n):
        v = (v * 1103515245 + 12345) & 0x7FFFFFFF
        out.append((v >> 16) & 0xFF)
    return bytes(out)


# 200 15s, 40 7s, 200 0s, 40 7s, then 800 nibbles of noise. vgmstream r2023 on it as a .fwse ("vgmstream-cli -i"):
# the 16-bit PCM's SHA-1 below. Its history runs free (only what is heard is held to 16 bits), so the 7s after a run of 15s
# still sound at the top: a history held to 20 bits would come down at once (918 of its 1280 samples differ).
SAT = bytes([0xFF]) * 100 + bytes([0x77]) * 20 + bytes(100) + bytes([0x77]) * 20 + lcg(400)
sat = R.decode(SAT, 2 * len(SAT))
check(hashlib.sha1(struct.pack(f"<{len(sat)}h", *sat)).hexdigest()[:16] == "d3ec31c2e57a4679",
      "a wave that saturates both ways decodes as vgmstream's")
check(sat[199] == 32767 and all(v == 32767 for v in sat[200:240]), "15s saturate at 32767; the history runs past it")
check(sat[439] == -32768 and all(v == -32768 for v in sat[440:480]), "0s saturate at -32768; the history runs past it")
check(R.decode(b"", 0) == [], "no samples from no bytes")
refused(lambda: R.decode(bytes(2), 5), "more samples than two a byte")

# ---- make_cues.py's cut and levelling. The cut on a steady half-scale signal, so a missing fade shows.
RATE = 1000
x = M.cut([16384] * 3000, RATE, 1.0, 2.5, 0.2, 0.1)
check(len(x) == 1500, "a cut from 1.0 to 2.5 s is 1.5 s long")
check(x[0] == 0.0 and abs(x[100] - 0.5 * 100 / 199) < 1e-12, "a cut starts in a fade-in from 0 over 0.2 s")
check(x[-1] == 0.0 and abs(x[-50] - 0.5 * (1 - 50 / 99)) < 1e-12 and x[-100] == 0.5, "it ends in a fade-out to 0 over 0.1 s")
check(x[200:1400] == [0.5] * 1200, "between the fades a cut is the sound untouched")
whole = M.cut([16384] * 3000, RATE, 0.0, None, 0.0, 0.0)
check(whole == [0.5] * 3000, "no end and no fades: the whole sound untouched")
tone = [round(3276.8 * math.sin(2 * math.pi * 50 * i / RATE)) for i in range(3000)]  # 0.1 full scale
y = M.level(M.cut(tone, RATE, 1.0, 2.5, 0.2, 0.1))
top = max(abs(v) for v in y)
floor = top * 10 ** (M.FLOOR_DB / 20)
rms = math.sqrt(sum(v * v for v in y if abs(v) > floor) / sum(1 for v in y if abs(v) > floor))
check(abs(20 * math.log10(rms) - M.RMS_DB) < 0.01, "the loud part's RMS levelled to -18 dBFS")
spike = M.level([0.01] * 999 + [0.5])  # the small part counts (above -50 dB), so RMS would push the peak past -1
check(abs(20 * math.log10(max(abs(v) for v in spike)) - M.PEAK_DB) < 0.01, "a peak is held at -1 dBFS")
check(M.level([0.0] * 10) == [0.0] * 10, "silence stays silence")

# ---- the sounds are the ones the game's code reads.
with open(os.path.join(ROOT, "core", "common", "sound_mix.cpp"), encoding="utf-8") as f:
    cpp = f.read()
cue_fn = cpp[cpp.index("std::string_view CueId(Cue c)"):]
cues = set(re.findall(r'case Cue::\w+: return "(\w+)";', cue_fn[:cue_fn.index("\n}")]))
with open(os.path.join(ROOT, "adapters", "re5", "src", "sound_keys.inc"), encoding="utf-8") as f:
    samples = set(re.findall(r'"sounds/cues/(\w+)"', f.read()))
# The boss Wesker's on Midnight Wesker's moves (mod.cpp kWeskerDodgeSound and the others, desk wesker-and-uroboros-wesker).
with open(os.path.join(ROOT, "adapters", "re5", "src", "mod.cpp"), encoding="utf-8") as f:
    boss = set(re.findall(r'"sounds/cues/(\w+)"', f.read()))
check(len(cues) == 4 and len(samples) == 2 and len(boss) == 3,
      f"the code asks for 4 cues, 2 samples and 3 of the boss Wesker's ({sorted(cues | samples | boss)})")
check(set(M.CUTS) == cues | samples | boss, "make_cues.py makes exactly the sounds the code asks for")

# ---- make_cues.py refuses a game whose banks differ (a bank given to make() as read; one missing is read from TMP).
FAKE, GOOD = "fake/bank.spc", bytes([0x12, 0x34] * 50)
banks = {FAKE: [R.Wave(0, 1, 200, 48000, (-1, -1), GOOD), R.Wave(1, 2, 200, 48000, (-1, -1), GOOD)]}
TESTS = {"t_mono": (FAKE, 0, M.wave_sha(GOOD)), "t_sha": (FAKE, 0, "0123456789abcdef"), "t_past": (FAKE, 2, M.wave_sha(GOOD)),
         "t_stereo": (FAKE, 1, M.wave_sha(GOOD)), "t_missing": ("no/such.spc", 0, M.wave_sha(GOOD))}
for k, (bank, idx, sha) in TESTS.items():
    M.CUTS[k] = (bank, idx, sha, 0.0, None, 0.0, 0.0, "a test")
try:
    got, rate = M.make("t_mono", Path(TMP), banks)
    check(len(got) == 200 and rate == 48000 and max(abs(v) for v in got) <= 10 ** (M.PEAK_DB / 20) + 1e-9,
          "a wave whose bytes are the ones named is made, levelled")
    stops(lambda: M.make("t_sha", Path(TMP), banks), "a wave whose bytes differ (SHA-1) is refused")
    stops(lambda: M.make("t_past", Path(TMP), banks), "a wave number past the bank's end is refused")
    stops(lambda: M.make("t_stereo", Path(TMP), banks), "a stereo wave is refused")
    stops(lambda: M.make("t_missing", Path(TMP), banks), "a bank that isn't there stops with a message")
    stops(lambda: M.find_game(TMP), "--game on a folder that isn't RE5's stops with a message")
finally:
    for k in TESTS:
        del M.CUTS[k]

# ---- with the game on this PC: check the picked waves and the files the game reads.
VGMSTREAM = {  # id -> SHA-1 (first 16 hex) of vgmstream r2023's 16-bit PCM of the whole wave ("vgmstream-cli -i")
    "last_enemy": "cbd351f17d7b20db", "hourglass": "da43af310ccee389",
    "curse": "b61cd70304ee6714", "sample_effects": "3d521b2982d06ef1", "sample_ambience": "291a29e28777d6e8",
}
# Whole-wave PCM from re5_sound.decode when these sounds were picked. Candidate 2 matched core 32 in the user's MP3.
OWN_DECODE = {
    "skill_ready": "b52a7bb4ad1ddd7b",
    "wesker_dodge": "f97ea20a4e97e135", "wesker_shift": "4d9077dfb482a65e", "wesker_kick": "4fa74dbd2c88faca",
}
try:
    game = M.find_game(None)
except SystemExit:
    game = None
if game is None:
    print("--   Resident Evil 5 not found: the game's own waves are not checked", flush=True)
else:
    nat = game / "nativePC_MT"
    banks = {}
    for cid, (bank, idx, *_rest) in M.CUTS.items():
        if bank not in banks:
            banks[bank] = R.read_bank(nat / bank)
        w = banks[bank][idx]
        pcm = struct.pack(f"<{w.samples}h", *R.decode(w.data, w.samples))
        if cid in VGMSTREAM:
            check(hashlib.sha1(pcm).hexdigest()[:16] == VGMSTREAM[cid], f"{cid}: {bank} sound {idx} decodes as vgmstream's")
        else:
            check(hashlib.sha1(pcm).hexdigest()[:16] == OWN_DECODE[cid], f"{cid}: {bank} sound {idx} decodes as it did when picked")
    out = os.path.join(TMP, "cues")
    argv = sys.argv
    sys.argv = ["make_cues.py", out, "--game", str(game)]
    try:
        made = M.main() == 0
    finally:
        sys.argv = argv
    check(made, "make_cues.py runs on this PC's game")
    for cid in M.CUTS:
        p = os.path.join(out, cid + ".wav")
        if not os.path.isfile(p):
            check(False, f"{cid}.wav written")
            continue
        if cid == "skill_ready":
            # The supplied WAV is core 32 with the current cut and level. Check the finished cue as well as the bank.
            check(hashlib.sha256(Path(p).read_bytes()).hexdigest() == "d317625b7b50c73bc60f2fe518c23cffebd65910c9087cfeb79a07be6df23353",
                  "skill_ready.wav matches the user's file (desk change-sounds)")
        with wave.open(p) as f:
            fmt = (f.getnchannels(), f.getsampwidth(), f.getframerate())
            n = f.getnframes()
            pcm = struct.unpack(f"<{n}h", f.readframes(n))
        peak = max(abs(v) for v in pcm) / 32768
        check(fmt == (1, 2, 48000) and 0.1 <= n / 48000 <= 2.0, f"{cid}.wav: 16-bit mono 48 kHz, {n / 48000:.2f} s")
        check(peak <= 10 ** (M.PEAK_DB / 20) + 1e-4 and peak > 0.05, f"{cid}.wav: peak {20 * math.log10(peak):.1f} dBFS")

print(f"{len(FAILS)} failed" if FAILS else "all passed")
sys.exit(1 if FAILS else 0)
