"""The RE4 Merchant's voice pack (configs/voices.json "re4_merchant") from the player's own Resident Evil 4 (2005, the
Steam Ultimate HD Edition, app 254700): his shop lines out of BIO4\\snd\\bio4evt.xwb into <out>/re4_merchant/<moment>/<take>.wav
and .ogg, as make_voices.py writes the made packs (desk merchant-x-announcer-voice; the user, 2026-12-20: "we need to get the
RE4 merchant audio, we do ship it, there's no issue with us using that voice").

bio4evt.xwb is an XACT3 wave bank (version 46) of plain 16-bit PCM; its name table is stripped, so the lines were found by
an offline speech recognizer (faster-whisper base.en, 2026-12-20) and are named here by their bank index and the SHA-1 of
their samples: a game whose bank differs is refused, never guessed. Each line is mixed to mono, trimmed, brought to -1 dBFS
and resampled to the packs' 22.05 kHz (make_voices.finish). The gun-specific lines (an elephant, a three-round burst...) are
left out: the mod's shop sells other guns.

    E:\\Tools\\kokoro-venv\\Scripts\\python scripts\\voices\\re4_merchant.py [--re4 "<RE4 folder>"] [--out build\\voices]
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import make_voices  # noqa: E402  (finish, write, save_index)

PACK = "re4_merchant"
# moment -> [(bank index, SHA-1 of its samples (first 16 hex), what he says)], in take order.
LINES = {
    "greet": [(30, "5113002fb46badb9", "Welcome!"), (12, "7214611186ebed9f", "What're ya buyin'?"),
              (7, "4b124793b33a6b23", "Got some rare things on sale, stranger!"),
              (10, "5475e542533e2ea1", "Got a selection of good things on sale, stranger.")],
    "buy": [(5, "5d78d487921f5e09", "Thank you!")],
    "sell": [(6, "967ca0cc09af3a83", "Ahhh, I'll buy it at a high price."), (11, "e26f8e21383f8a82", "What're ya sellin'?")],
    "refine": [(14, "47f21d7f444a6098", "Stranger, stranger, now that's a weapon!")],
    "broke": [(9, "9eb00ed37dfac894", "Not enough cash, stranger.")],
    "leave": [(8, "f587d10e08d187e1", "Is that all, stranger?")],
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
    ap.add_argument("--out", default=str(make_voices.REPO / "build" / "voices"))
    a = ap.parse_args()
    bank = find_re4(a.re4) / "BIO4" / "snd" / "bio4evt.xwb"
    entries = bank_entries(bank)
    out = Path(a.out)
    index_path = out / "index.json"
    try:
        index = json.loads(index_path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        index = {}
    entry = index[PACK] = {}
    for moment, takes in LINES.items():
        for n, (i, want, text) in enumerate(takes, 1):
            e = entries[i] if i < len(entries) else None
            if e is None or e["tag"] != 0 or not e["bits16"] or hashlib.sha1(e["pcm"]).hexdigest()[:16] != want:
                raise SystemExit(f"{bank} entry {i} is not the Merchant's \"{text}\" (another version of the game?): nothing made")
            x = np.frombuffer(e["pcm"], dtype="<i2").astype(np.float32) / 32768.0
            if e["channels"] > 1:
                x = x.reshape(-1, e["channels"]).mean(axis=1)
            make_voices.write(out / PACK / moment / f"{n}.wav", make_voices.finish(x, e["rate"]))
            entry[f"{moment}/{n}"] = {"text": text, "recipe": f"re4:{want}"}
            print(f"{PACK}/{moment}/{n}: {text}", flush=True)
    make_voices.save_index(index_path, index)
    print(f"voices: {PACK}, {len(entry)} lines from {bank}", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
