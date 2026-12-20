"""The RE4 Merchant's recordings (configs/voices.json "re4_merchant") from the player's own Resident Evil 4 (2005, the
Steam Ultimate HD Edition, app 254700): his shop lines out of BIO4\\snd into the masters folder, core/voices/re4_merchant,
then made into the pack's files as any recording is, by make_voices.py (desk merchant-x-announcer-voice; the user,
2026-12-20: "we need to get the RE4 merchant audio, we do ship it, there's no issue with us using that voice").

The banks (.xwb) are XACT3 wave banks (version 46) of plain 16-bit PCM; their name tables are stripped, so the lines were
found by an offline speech recognizer (faster-whisper base.en, 2026-12-20) and are named here by their bank, their index and
the SHA-1 of their samples: a game whose bank differs is refused, never guessed. bio4evt.xwb has his shop's lines;
em18.xwb is his own bank, where he says "Welcome!" in his full voice (the user, 20 Dec: "there should be a welcome from RE4
merchant that is not over the radio": bio4evt's, entry 30, has nothing under 300 Hz, a radio filter of RE4's own). The
gun-specific lines (an elephant, a three-round burst...) are left out: the mod's shop sells other guns. Which take each is
heard for is configs/voices.json's "recordings", changed on Rogue Desk's Voices view like any recording.

    E:\\Tools\\kokoro-venv\\Scripts\\python scripts\\voices\\re4_merchant.py [--re4 "<RE4 folder>"] [--out build\\voices] [--masters core\\voices]
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
import sys
import wave
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import make_voices  # noqa: E402  (make_packs: the recordings made into the pack's files)

PACK = "re4_merchant"
# bank -> [(index, SHA-1 of its samples (first 16 hex), what he says)]; each becomes <masters>/re4_merchant/<bank>-<index>.wav.
LINES = {
    "em18": [(4, "d888215633c361c6", "Come back any time."), (6, "14374d23e5e1dbfe", "Welcome!")],
    "bio4evt": [(5, "5d78d487921f5e09", "Thank you!"), (6, "967ca0cc09af3a83", "Ahhh, I'll buy it at a high price."),
                (7, "4b124793b33a6b23", "Got some rare things on sale, stranger!"), (8, "f587d10e08d187e1", "Is that all, stranger?"),
                (9, "9eb00ed37dfac894", "Not enough cash, stranger."),
                (10, "5475e542533e2ea1", "Got a selection of good things on sale, stranger."),
                (11, "e26f8e21383f8a82", "What're ya sellin'?"), (12, "7214611186ebed9f", "What're ya buyin'?"),
                (14, "47f21d7f444a6098", "Stranger, stranger, now that's a weapon!")],
}
STEAM = [Path(r"G:\SteamLibrary"), Path(r"D:\Steam"), Path(r"C:\Program Files (x86)\Steam"), Path(r"D:\SteamLibrary"),
         Path(r"E:\SteamLibrary")]


def bank_entries(path: Path) -> list[dict]:
    """An XACT3 wave bank's entries: format and samples (PCM only)."""
    b = path.read_bytes()
    if b[:4] != b"WBND":
        raise SystemExit(f"{path} is not an XACT wave bank")
    segs = [struct.unpack_from("<II", b, 12 + 8 * i) for i in range(5)]
    off = segs[0][0]
    _, count = struct.unpack_from("<II", b, off)
    entry_size, = struct.unpack_from("<I", b, off + 72)
    out = []
    for i in range(count):
        _, fmt, po, pl = struct.unpack_from("<IIII", b, segs[1][0] + i * entry_size)
        out.append({"tag": fmt & 3, "channels": (fmt >> 2) & 7, "rate": (fmt >> 5) & 0x3FFFF, "bits16": fmt >> 31,
                    "pcm": b[segs[4][0] + po: segs[4][0] + po + pl]})
    return out


def find_re4(given: str | None) -> Path:
    if given:
        return Path(given)
    for lib in STEAM:
        p = lib / "steamapps" / "common" / "Resident Evil 4"
        if (p / "BIO4" / "snd" / "bio4evt.xwb").is_file():
            return p
    raise SystemExit("Resident Evil 4 (2005) is not found in the usual Steam folders: give it with --re4")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--re4", help="the game's folder (the one holding BIO4)")
    ap.add_argument("--config", default=str(make_voices.REPO / "configs" / "voices.json"))
    ap.add_argument("--out", default=str(make_voices.REPO / "build" / "voices"))
    ap.add_argument("--masters", default=str(make_voices.MASTERS))
    a = ap.parse_args()
    snd = find_re4(a.re4) / "BIO4" / "snd"
    clips = []
    for bank, lines in LINES.items():  # every clip is the one expected before any file is written
        entries = bank_entries(snd / f"{bank}.xwb")
        for i, want, text in lines:
            e = entries[i] if i < len(entries) else None
            if e is None or e["tag"] != 0 or not e["bits16"] or hashlib.sha1(e["pcm"]).hexdigest()[:16] != want:
                raise SystemExit(f"{bank}.xwb entry {i} is not the Merchant's \"{text}\" (another version of the game?): nothing made")
            clips.append((f"{bank}-{i:03d}.wav", text, e))
    to = Path(a.masters) / PACK
    to.mkdir(parents=True, exist_ok=True)
    for name, text, e in clips:
        with wave.open(str(to / name), "wb") as w:
            w.setnchannels(e["channels"])
            w.setsampwidth(2)
            w.setframerate(e["rate"])
            w.writeframes(e["pcm"])
        print(f"{PACK}/{name}: {text}", flush=True)
    cfg = json.loads(Path(a.config).read_text(encoding="utf-8"))
    return make_voices.make_packs(cfg, Path(a.out), [PACK], False, Path(a.masters))


if __name__ == "__main__":
    sys.exit(main())
