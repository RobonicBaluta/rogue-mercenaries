"""Make the Rogue soundtracks' game streams from the composer's masters (configs/music.json).

The user's soundtracks (2026-12-07, desk item need-to-add-custom-soundtracks): each album track is converted to what the
game's own music is, a plain Ogg Vorbis file at 48 kHz, stereo (the game names them .sngw), with its loop points in
LoopStart / LoopEnd comments in samples (as the game's files have them; the mod also writes them into the game's stream
list in memory), and evened to the game's battle themes' loudness: their median is about -19 LUFS (BS.1770, measured on
b_bgm001-011 and s_bgm020, 2026-12-07), the masters are about -6.6 LUFS, so no track is louder than the game's.

    python scripts/music_pack.py                 core/music/ -> configs/music.json, then every album -> build/music/<album id>/
    python scripts/music_pack.py --no-sync       convert configs/music.json as it is
    python scripts/music_pack.py --check         read the outputs back (rate, channels, length, loop points)
    python scripts/music_pack.py --public-only   only the albums cleared for public releases (album "public": true)
    python scripts/music_pack.py --one ALBUM SONG   one song of configs/music.json, as it is, printing "progress 0.42"
                                                 lines (Rogue Desk converts each song this way as it arrives)

The masters (core/music/) are the composer's and are not in the public repo; the converted files ship only in packages
(closed betas, or public ones once the album is marked public). They can be .mp3, .wav, .flac, .ogg, .aif(f) (libsndfile)
or .m4a, AAC or Apple Lossless (2026-12-08, the user's Resident Evil albums: Windows' own decoder, scripts/mf_decode.py).

The album folders say what each song is for (the user, 2026-12-07: "how can I select what song is supposed to be menu or
shop or boss we also want for the future posibility to add character songs"); scripts/music_places.py lists the folders
(arena/ or battle/, boss/, menu/, shop/, character/<Name>/). Rogue Desk's Albums page sets a song's places by hand (the
user's Music Overlaps answer, 2026-12-07: "A page on Rogue Desk"): such a song ("plays_from": "desk") keeps them here.

A song's first title is its tags' title, else its file name, and an album's its folder's; a song in two folders plays in
both. The sync keeps what configs/music.json says beyond that (composer, price, colour, public, the names given on Rogue
Desk's Albums page, loop points, the desk's places, the songs' order and the cover the desk set) and adds a new album with
no author yet (the desk sets it), 150 Credits, closed betas only. core/music/.removed/ (what the desk took out) is no album.
"""
import argparse
import json
import math
import os
import shutil
import struct
import sys
from pathlib import Path

import numpy as np
import soundfile as sf
from scipy.signal import lfilter, resample_poly

sys.path.insert(0, str(Path(__file__).resolve().parent))
from music_places import MASTERS, ROOT, album_folders, album_in_order, scan_album, slug  # noqa: E402  (the folders' places, shared with Rogue Desk)
import mf_decode  # noqa: E402  (.m4a masters, through Windows' own decoder)
import music_tags  # noqa: E402  (songs' titles, covers)

CONFIG = ROOT / "configs" / "music.json"
OUT = ROOT / "build" / "music"
TARGET_LUFS = -19.0   # the game's battle themes' median
PEAK_CEILING = 0.89   # -1 dBFS: never louder than that after the gain
RATE = 48000
QUALITY = 0.5         # libsndfile's compression level (Vorbis q5, about 160 kbps: the game's tracks are 160-180)


# ---- loudness (ITU-R BS.1770 / EBU R128 integrated, two gates) ---------------------------------------------------------

def _kweight(fs):
    g, q, fc = 4.0, 1 / math.sqrt(2), 1500.0
    a = 10 ** (g / 40)
    w0 = 2 * math.pi * fc / fs
    alpha = math.sin(w0) / (2 * q)
    cw, sa = math.cos(w0), 2 * math.sqrt(a) * alpha
    b = [a * ((a + 1) + (a - 1) * cw + sa), -2 * a * ((a - 1) + (a + 1) * cw), a * ((a + 1) + (a - 1) * cw - sa)]
    d = [(a + 1) - (a - 1) * cw + sa, 2 * ((a - 1) - (a + 1) * cw), (a + 1) - (a - 1) * cw - sa]
    shelf = (np.array(b) / d[0], np.array(d) / d[0])
    fc, q = 38.0, 0.5
    w0 = 2 * math.pi * fc / fs
    alpha = math.sin(w0) / (2 * q)
    cw = math.cos(w0)
    b = np.array([(1 + cw) / 2, -(1 + cw), (1 + cw) / 2])
    d = np.array([1 + alpha, -2 * cw, 1 - alpha])
    return shelf, (b / d[0], d / d[0])


def loudness(x, fs):
    shelf, hp = _kweight(fs)
    y = lfilter(*hp, lfilter(*shelf, x, axis=0), axis=0)
    n, step = int(0.4 * fs), int(0.1 * fs)
    z = np.array([np.mean(y[s:s + n] ** 2, axis=0).sum() for s in range(0, max(1, len(y) - n), step)])
    lk = lambda v: -0.691 + 10 * np.log10(v + 1e-12)
    z = z[lk(z) > -70]
    if len(z) == 0:
        return -70.0
    rel = lk(z.mean()) - 10
    z = z[lk(z) > rel]
    return float(lk(z.mean()))


# ---- Ogg pages and the comment header ------------------------------------------------------------------------------------

def _crc_table():
    t = []
    for i in range(256):
        r = i << 24
        for _ in range(8):
            r = ((r << 1) ^ 0x04C11DB7) if r & 0x80000000 else (r << 1)
        t.append(r & 0xFFFFFFFF)
    return t


_CRC = _crc_table()


def ogg_crc(data):
    c = 0
    for byte in data:
        c = ((c << 8) & 0xFFFFFFFF) ^ _CRC[((c >> 24) & 0xFF) ^ byte]
    return c


def read_pages(b):
    pages, at = [], 0
    while at < len(b):
        if b[at:at + 4] != b"OggS":
            raise ValueError(f"no Ogg page at {at}")
        flags = b[at + 5]
        granule, serial, seq = struct.unpack_from("<qII", b, at + 6)
        n = b[at + 26]
        lacing = list(b[at + 27:at + 27 + n])
        body = b[at + 27 + n:at + 27 + n + sum(lacing)]
        pages.append({"flags": flags, "granule": granule, "serial": serial, "seq": seq, "lacing": lacing, "body": body})
        at += 27 + n + sum(lacing)
    return pages


def write_page(p):
    head = struct.pack("<4sBBqIII", b"OggS", 0, p["flags"], p["granule"], p["serial"], p["seq"], 0) + bytes([len(p["lacing"])]) + bytes(p["lacing"])
    raw = bytearray(head + p["body"])
    struct.pack_into("<I", raw, 22, ogg_crc(raw))
    return bytes(raw)


def paginate(packets, serial, seq, granule=0):
    """Header packets on pages of their own (the last one ends its page, so the audio starts on a fresh one)."""
    lacing, body, pages, continued = [], b"", [], False
    for pkt in packets:
        segs = [255] * (len(pkt) // 255) + [len(pkt) % 255]
        pos = 0
        for s in segs:
            if len(lacing) == 255:
                pages.append({"flags": 1 if continued else 0, "granule": -1, "serial": serial, "seq": seq, "lacing": lacing, "body": body})
                seq += 1
                continued = lacing[-1] == 255
                lacing, body = [], b""
            lacing.append(s)
            body += pkt[pos:pos + s]
            pos += s
    pages.append({"flags": 1 if continued else 0, "granule": granule, "serial": serial, "seq": seq, "lacing": lacing, "body": body})
    return pages, seq + 1


def packets_of(pages, count):
    """The first `count` packets and the index of the page after the one the last ends on."""
    out, cur = [], b""
    for i, p in enumerate(pages):
        pos = 0
        for s in p["lacing"]:
            cur += p["body"][pos:pos + s]
            pos += s
            if s < 255:
                out.append(cur)
                cur = b""
                if len(out) == count:
                    if pos != len(p["body"]):
                        raise ValueError("audio data shares the setup header's page")
                    return out, i + 1
    raise ValueError("the headers are not all there")


def set_comments(data, comments):
    """The Ogg Vorbis file `data` with its comment header holding `comments` (key=value), the vendor kept."""
    pages = read_pages(data)
    (ident, comment, setup), first_audio = packets_of(pages, 3)
    if comment[:7] != b"\x03vorbis":
        raise ValueError("no comment header")
    vlen = struct.unpack_from("<I", comment, 7)[0]
    vendor = comment[11:11 + vlen]
    entries = [f"{k}={v}".encode("utf-8") for k, v in comments]
    new = b"\x03vorbis" + struct.pack("<I", len(vendor)) + vendor + struct.pack("<I", len(entries))
    for e in entries:
        new += struct.pack("<I", len(e)) + e
    new += b"\x01"  # the framing bit
    serial = pages[0]["serial"]
    head_pages, seq = paginate([new, setup], serial, 1)
    out = [write_page(pages[0])] + [write_page(p) for p in head_pages]
    for p in pages[first_audio:]:
        q = dict(p)
        q["seq"] = seq
        seq += 1
        out.append(write_page(q))
    return b"".join(out)


def probe(path):
    """(rate, channels, samples, {comments}) of an Ogg Vorbis file, read back as the mod reads it."""
    b = Path(path).read_bytes()
    pages = read_pages(b)
    pk, _ = packets_of(pages, 3)
    ident, comment = pk[0], pk[1]
    channels = ident[11]
    rate = struct.unpack_from("<I", ident, 12)[0]
    vlen = struct.unpack_from("<I", comment, 7)[0]
    at = 11 + vlen
    n = struct.unpack_from("<I", comment, at)[0]
    at += 4
    tags = {}
    for _ in range(n):
        ln = struct.unpack_from("<I", comment, at)[0]
        k, _, v = comment[at + 4:at + 4 + ln].decode("utf-8", "replace").partition("=")
        tags[k.upper()] = v
        at += 4 + ln
    samples = next(p["granule"] for p in reversed(pages) if p["granule"] != -1)
    return rate, channels, samples, tags


# ---- the album folders -> configs/music.json ------------------------------------------------------------------------

def sync(cfg):
    """configs/music.json's albums made from core/music/'s folders, keeping what the file says beyond the folders."""
    if not MASTERS.is_dir():
        print(f"no {MASTERS}: configs/music.json as it is")
        return cfg
    old = list(cfg.get("albums", []))
    albums = []
    for folder in album_folders():
        cover, songs = scan_album(folder, warn=lambda text: print(text, file=sys.stderr))
        if not songs:
            print(f"{folder.name}: no songs yet, left out")
            continue
        aid = slug(folder.name)
        album = next((a for a in old if a.get("folder") == folder.name), None) or next((a for a in old if a.get("id") == aid), None)
        if album is None:
            # No author yet: Rogue Desk's Albums page sets it (2026-12-08: the albums are not all Chelas's now).
            album = {"id": aid, "composer": "", "color": "#C9A227", "price": 150, "public": False}
            print(f"{folder.name}: a new album, id {aid} (set its author on Rogue Desk's Albums page)")
        album = dict(album)
        if album.get("title") in (None, "", album.get("folder")):
            album["title"] = folder.name  # the folder's name, until the desk names it otherwise
        album["folder"] = folder.name
        kept = album.get("cover_source")
        if kept and (ROOT / kept).is_file():
            album["cover"] = "cover.png"  # the cover Rogue Desk set (from a song, or dropped on it)
        elif cover is not None:
            album["cover"] = "cover.png"
            album["cover_source"] = cover.relative_to(ROOT).as_posix()
        else:
            album.pop("cover_source", None)
            album.pop("cover", None)
        before = {t["id"]: t for t in album.get("tracks", [])}
        # The songs in configs/music.json's order (Rogue Desk's, the game lists them so), new ones after them.
        order = {sid: i for i, sid in enumerate(before)}
        songs = dict(sorted(songs.items(), key=lambda kv: order.get(kv[0], len(order))))
        tracks = []
        for sid, (title, source, places) in songs.items():
            if sid not in before:
                title = music_tags.read_tags(ROOT / source)["title"] or title
            t = dict(before.get(sid, {"id": sid, "title": title}))
            t["source"] = source
            t.pop("file", None)  # "<id>.sngw"
            if t.get("plays_from") == "desk":
                pass  # set on Rogue Desk's Albums page: kept
            elif places:
                t["plays"] = sorted(places)
            else:
                t.pop("plays", None)
            tracks.append(t)
        for gone in before.keys() - songs.keys():
            print(f"  {gone}: no longer in {folder.name}/, left out")
        album["tracks"] = tracks
        albums.append(album_in_order(album))
    for a in old:
        if not any(b["id"] == a.get("id") for b in albums):
            print(f"{a.get('id')}: its folder is gone from core/music/; left out of configs/music.json")
    out = dict(cfg)
    out["albums"] = albums
    CONFIG.write_text(json.dumps(out, indent=2, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")
    print(f"configs/music.json: {len(albums)} album(s), {sum(len(a['tracks']) for a in albums)} song(s)")
    return out


def make_cover(src, dst):
    """The album folder's picture as the menu's cover: square (the middle of it), 512 px, PNG."""
    w, h = music_tags.make_cover(src, dst)
    print(f"  {dst.name}: {src.name} {w}x{h} -> {music_tags.COVER_SIZE}x{music_tags.COVER_SIZE}")


# ---- the albums ------------------------------------------------------------------------------------------------------

def read_master(src):
    """The master's samples (samples x channels) and rate: .m4a through Windows' decoder (mf_decode.py), the rest libsndfile."""
    if src.suffix.lower() in mf_decode.SUFFIXES:
        return mf_decode.read(src)
    return sf.read(str(src), dtype="float64", always_2d=True)


def convert(src, dst, track, album, progress=None):
    """One master -> the game's stream. progress(fraction) is called as it goes (Rogue Desk shows it on the song)."""
    tell = progress or (lambda _f: None)
    tell(0.0)
    x, fs = read_master(src)
    tell(0.15)
    if x.shape[1] == 1:
        x = np.repeat(x, 2, axis=1)
    elif x.shape[1] > 2:
        x = x[:, :2]
    if fs != RATE:
        g = math.gcd(RATE, fs)
        x = resample_poly(x, RATE // g, fs // g, axis=0)
    tell(0.3)
    before = loudness(x, RATE)
    tell(0.4)
    gain = 10 ** ((TARGET_LUFS - before) / 20)
    peak = float(np.abs(x).max()) * gain
    if peak > PEAK_CEILING:
        gain *= PEAK_CEILING / peak
    x = np.clip(x * gain, -1.0, 1.0).astype(np.float32)
    after = loudness(x.astype(np.float64), RATE)
    tell(0.5)
    samples = len(x)
    ls, le = track.get("loop_start"), track.get("loop_end")
    if isinstance(ls, (int, float)) and isinstance(le, (int, float)) and 0 <= ls < le:
        loop = (round(ls * RATE), min(round(le * RATE), samples))
    else:
        loop = (0, samples)
    tmp = dst.with_suffix(".tmp.ogg")
    # In blocks: libsndfile's Vorbis encoder overflows its stack on minutes of audio in one write.
    with sf.SoundFile(str(tmp), "w", RATE, 2, format="OGG", subtype="VORBIS", compression_level=QUALITY) as f:
        for at in range(0, len(x), 1 << 15):
            f.write(x[at:at + (1 << 15)])
            if (at >> 15) % 16 == 0:
                tell(0.5 + 0.48 * at / max(1, len(x)))
    data = set_comments(tmp.read_bytes(), [
        ("TITLE", track.get("title", track["id"])), ("ARTIST", album.get("composer", "")), ("ALBUM", album.get("title", album["id"])),
        ("LoopStart", loop[0]), ("LoopEnd", loop[1]),
    ])
    part = dst.with_suffix(".part")
    part.write_bytes(data)
    os.replace(part, dst)  # whole or not at all: the desk and Put it in my game read it as it lands
    tmp.unlink()
    tell(1.0)
    print(f"  {dst.name}: {before:.1f} -> {after:.1f} LUFS ({20 * math.log10(gain):+.1f} dB), {samples / RATE:.1f} s, loop {loop[0] / RATE:.2f}-{loop[1] / RATE:.2f} s, "
          f"{len(data) / 1e6:.2f} MB")


def convert_one(album_id, track_id, out):
    """One song, as Rogue Desk asks for it when the song arrives: configs/music.json as it is (no sync), progress lines on
    stdout ("progress 0.42"), the reason on stderr when it cannot."""
    cfg = json.loads(CONFIG.read_text(encoding="utf-8"))
    album = next((a for a in cfg.get("albums", []) if a.get("id") == album_id), None)
    track = next((t for t in (album or {}).get("tracks", []) if t.get("id") == track_id), None)
    if track is None:
        print(f"no song {album_id}/{track_id} in configs/music.json", file=sys.stderr)
        return 3
    src = ROOT / track.get("source", "")
    if not track.get("source") or not src.is_file():
        print(f"its file is not on this PC ({track.get('source') or 'no source'})", file=sys.stderr)
        return 4
    folder = out / album_id
    folder.mkdir(parents=True, exist_ok=True)
    last = [-1]

    def progress(f):
        step = int(f * 100)
        if step != last[0]:
            last[0] = step
            print(f"progress {f:.2f}", flush=True)

    try:
        convert(src, folder / track.get("file", track_id + ".sngw"), track, album, progress)
    except (OSError, RuntimeError, ValueError, MemoryError, sf.LibsndfileError) as e:
        print(f"could not convert {src.name}: {e}", file=sys.stderr)
        return 1
    return 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--public-only", action="store_true")
    ap.add_argument("--no-sync", action="store_true")
    ap.add_argument("--one", nargs=2, metavar=("ALBUM", "SONG"))
    ap.add_argument("--out", default=str(OUT))
    args = ap.parse_args()
    out = Path(args.out)
    if args.one:
        return convert_one(args.one[0], args.one[1], out)
    cfg = json.loads(CONFIG.read_text(encoding="utf-8"))
    if not args.check and not args.no_sync:
        cfg = sync(cfg)
    bad = 0
    for album in cfg["albums"]:
        if args.public_only and not album.get("public"):
            print(f"{album['id']}: closed betas only (not public yet), skipped")
            continue
        folder = out / album["id"]
        folder.mkdir(parents=True, exist_ok=True)
        print(album["id"])
        if not args.check:
            wanted = {t.get("file", t["id"] + ".sngw") for t in album["tracks"]}
            for stale in folder.glob("*.sngw"):
                if stale.name not in wanted:
                    stale.unlink()
                    print(f"  {stale.name}: no longer in the album, removed")
        for track in album["tracks"]:
            dst = folder / track.get("file", track["id"] + ".sngw")
            if args.check:
                rate, ch, n, tags = probe(dst)
                ok = rate == RATE and ch == 2 and 0 <= int(tags.get("LOOPSTART", -1)) < int(tags.get("LOOPEND", -1)) <= n
                bad += 0 if ok else 1
                print(f"  {dst.name}: {rate} Hz {ch} ch {n / RATE:.1f} s loop {tags.get('LOOPSTART')}-{tags.get('LOOPEND')} {'ok' if ok else 'BAD'}")
                continue
            src = ROOT / track["source"]
            if not src.exists():
                print(f"  {track['id']}: no master at {src}", file=sys.stderr)
                bad += 1
                continue
            try:
                convert(src, dst, track, album)
            except (OSError, RuntimeError, sf.LibsndfileError) as e:  # one unreadable master: the others still convert
                print(f"  {track['id']}: could not convert {src.name}: {e}", file=sys.stderr)
                bad += 1
        cover = album.get("cover")
        if cover and not args.check:
            # The album folder's picture, else one kept in configs/music/<album>/.
            made = ROOT / album["cover_source"] if album.get("cover_source") else None
            src = ROOT / "configs" / "music" / album["id"] / cover
            if made is not None and made.exists():
                make_cover(made, folder / cover)
            elif src.exists():
                shutil.copyfile(src, folder / cover)
            else:
                print(f"  no cover at {made or src}", file=sys.stderr)
                bad += 1
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
