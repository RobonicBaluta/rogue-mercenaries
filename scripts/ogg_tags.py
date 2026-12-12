"""The Ogg Vorbis comment header of the game's song streams (.sngw): read it, and write it again with the audio untouched.

scripts/music_pack.py writes each converted song's TITLE, ARTIST, ALBUM and its LoopStart / LoopEnd (in samples) here.
Rogue Desk rewrites the names when a song or an album is renamed (desk item re2-album, the user, 2026-12-12: "I uploaded
with the ytube and then changed the name but in game it is still the ytube thing, change the file names to match the album
ones"), so a renamed song's file says its new name without being converted again.

Light on purpose (struct only, no audio libraries): scripts/music_pack.py and tools/bugdesk/bugdesk.py both import it.

    read_comments(data)             -> [(key, value)] in the file's order
    set_comments(data, comments)    -> the file with its comment header holding `comments`, the vendor and audio kept
    probe(path)                     -> (rate, channels, samples, {KEY: value})
    retag(path, names)              -> True when the file's TITLE / ARTIST / ALBUM changed to `names` ({"TITLE": ...})
"""
import os
import struct
from pathlib import Path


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


def _comment_entries(comment):
    if comment[:7] != b"\x03vorbis":
        raise ValueError("no comment header")
    vlen = struct.unpack_from("<I", comment, 7)[0]
    at = 11 + vlen
    n = struct.unpack_from("<I", comment, at)[0]
    at += 4
    out = []
    for _ in range(n):
        ln = struct.unpack_from("<I", comment, at)[0]
        k, _, v = comment[at + 4:at + 4 + ln].decode("utf-8", "replace").partition("=")
        out.append((k, v))
        at += 4 + ln
    return out


def read_comments(data):
    """The comment header's (key, value) pairs, in the file's order."""
    (_, comment, _), _ = packets_of(read_pages(data), 3)  # the setup header often shares the comment's page
    return _comment_entries(comment)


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
    tags = {k.upper(): v for k, v in _comment_entries(comment)}
    samples = next(p["granule"] for p in reversed(pages) if p["granule"] != -1)
    return rate, channels, samples, tags


def retag(path, names):
    """The stream at `path` with its comments named as `names` says ({"TITLE": ..., "ARTIST": ..., "ALBUM": ...}), every
    other comment (LoopStart, LoopEnd) kept; written whole or not at all. False when it already says so."""
    path = Path(path)
    data = path.read_bytes()
    old = read_comments(data)
    want = {k.upper(): str(v) for k, v in names.items()}
    left, new = dict(want), []
    for k, v in old:
        if k.upper() not in want:
            new.append((k, v))
        elif k.upper() in left:
            new.append((k, left.pop(k.upper())))  # in its place; a second copy of the same name is dropped
    new += list(left.items())
    if new == old:
        return False
    part = path.with_name(path.name + ".part")
    part.write_bytes(set_comments(data, new))
    os.replace(part, path)
    return True
