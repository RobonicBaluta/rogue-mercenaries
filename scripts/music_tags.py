"""A song file's tags and embedded cover, and an album cover's picture and colour (Rogue Desk's Albums page and
scripts/music_pack.py).

The user's answers (2026-12-08, the Albums on the Desk workshop): a song's name comes from its tags when it has a title,
otherwise from its file name; "The cover: taken from the songs' embedded art, or one you drop", and the album's colour
comes from the cover (the page changes it). The tags are read with mutagen (pip install mutagen); without it a song is
named by its file and brings no cover. Pillow makes the game's cover and picks the colour.

    read_tags(path)     -> {"title", "album", "artist", "seconds"} ("" and 0.0 where the file says nothing)
    embedded_art(path)  -> (image bytes, ".jpg" or ".png") or None
    make_cover(src, dst)   the game's cover: the middle square of the picture, 512 px, PNG
    cover_colour(path)  -> "#RRGGBB", the picture's strongest colour, bright enough for the game's tiles
"""
import base64
import colorsys
from pathlib import Path

COVER_SIZE = 512
DEFAULT_COLOUR = "#C9A227"


def _text(value):
    if isinstance(value, (list, tuple)):
        value = value[0] if value else ""
    text = getattr(value, "text", value)  # an ID3 frame
    if isinstance(text, (list, tuple)):
        text = text[0] if text else ""
    return " ".join(str(text or "").split())


def _open(path):
    try:
        import mutagen  # noqa: PLC0415 - optional: without it, names come from the files
    except ImportError:
        return None
    try:
        return mutagen.File(str(path))
    except Exception:  # noqa: BLE001 - a broken or unknown file has no tags, it is not an error here
        return None


def read_tags(path):
    out = {"title": "", "album": "", "artist": "", "seconds": 0.0}
    f = _open(path)
    if f is None:
        return out
    out["seconds"] = float(getattr(getattr(f, "info", None), "length", 0.0) or 0.0)
    tags = f.tags
    if not tags:
        return out
    kind = type(tags).__name__
    if kind in ("ID3", "_WaveID3", "_IFFID3", "EasyID3"):  # .mp3, .wav, .aif
        keys = {"title": ["TIT2"], "album": ["TALB"], "artist": ["TPE2", "TPE1"]}
    elif kind == "MP4Tags":  # .m4a
        keys = {"title": ["\xa9nam"], "album": ["\xa9alb"], "artist": ["aART", "\xa9ART"]}
    else:  # Vorbis comments: .flac, .ogg
        keys = {"title": ["title", "TITLE"], "album": ["album", "ALBUM"], "artist": ["albumartist", "ALBUMARTIST", "artist", "ARTIST"]}
    for field, names in keys.items():
        for name in names:
            try:
                value = tags.get(name)
            except Exception:  # noqa: BLE001
                value = None
            if value:
                text = _text(value)
                if text:
                    out[field] = text[:120]
                    break
    return out


def _image_kind(data):
    if data[:3] == b"\xff\xd8\xff":
        return ".jpg"
    if data[:8] == b"\x89PNG\r\n\x1a\n":
        return ".png"
    return None


def embedded_art(path):
    """The song's own cover (its front cover first), or None."""
    f = _open(path)
    if f is None:
        return None
    found = []  # (picture type, bytes): 3 is the front cover
    tags = f.tags
    try:
        if tags is not None and hasattr(tags, "getall"):  # ID3
            found += [(getattr(p, "type", 0), bytes(p.data)) for p in tags.getall("APIC")]
        if tags is not None and type(tags).__name__ == "MP4Tags":
            found += [(3, bytes(c)) for c in tags.get("covr", [])]
        for p in getattr(f, "pictures", None) or []:  # FLAC
            found.append((p.type, bytes(p.data)))
        if tags is not None and not hasattr(tags, "getall") and type(tags).__name__ != "MP4Tags":
            from mutagen.flac import Picture  # noqa: PLC0415 - Ogg's pictures are FLAC picture blocks
            for b64 in tags.get("metadata_block_picture", []) or tags.get("METADATA_BLOCK_PICTURE", []) or []:
                p = Picture(base64.b64decode(b64))
                found.append((p.type, bytes(p.data)))
    except Exception:  # noqa: BLE001 - a broken picture: no cover from this song
        return None
    found.sort(key=lambda tp: 0 if tp[0] == 3 else 1)
    for _, data in found:
        kind = _image_kind(data)
        if kind and len(data) > 64:
            return data, kind
    return None


def image_kind(path):
    """".jpg" or ".png" when the file is one of those pictures, else None."""
    try:
        with open(path, "rb") as fh:
            return _image_kind(fh.read(16))
    except OSError:
        return None


def make_cover(src, dst):
    """The picture as the game's cover: square (the middle of it), 512 px, PNG. Returns the picture's size."""
    from PIL import Image  # noqa: PLC0415
    with Image.open(src) as im:
        im = im.convert("RGB")
        side = min(im.size)
        left, top = (im.width - side) // 2, (im.height - side) // 2
        Path(dst).parent.mkdir(parents=True, exist_ok=True)
        im.crop((left, top, left + side, top + side)).resize((COVER_SIZE, COVER_SIZE), Image.LANCZOS).save(dst)
        return im.width, im.height


def cover_colour(path):
    """The cover's strongest colour (much of it and vivid), lifted so the game's tile and text read on dark menus; a
    grey cover gives a grey."""
    try:
        from PIL import Image  # noqa: PLC0415
        with Image.open(path) as im:
            im = im.convert("RGB")
            im.thumbnail((96, 96))
            q = im.quantize(colors=10, method=Image.Quantize.MEDIANCUT)
            palette, counts = q.getpalette(), q.getcolors()
    except Exception:  # noqa: BLE001 - not a picture Pillow reads: the default colour
        return DEFAULT_COLOUR
    total = sum(c for c, _ in counts) or 1
    best = None
    for count, index in counts:
        r, g, b = palette[index * 3:index * 3 + 3]
        h, s, v = colorsys.rgb_to_hsv(r / 255, g / 255, b / 255)
        if v < 0.22:
            continue  # black backgrounds say nothing about the album
        score = (count / total) ** 0.6 * (0.15 + s) * (0.4 + v)
        if best is None or score > best[0]:
            best = (score, h, s, v)
    if best is None:
        return DEFAULT_COLOUR
    _, h, s, v = best
    if s > 0.12:
        s = min(max(s, 0.45), 0.85)
    v = min(max(v, 0.62), 0.92)
    r, g, b = colorsys.hsv_to_rgb(h, s, v)
    return "#%02X%02X%02X" % (round(r * 255), round(g * 255), round(b * 255))
