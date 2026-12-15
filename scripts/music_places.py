"""Where each Rogue soundtrack song plays: the album folders' places and Rogue Desk's (configs/music.json).

The places (the user, 2026-12-07, Music Overlaps: "I need a way to select which song is for what. menu, shop, battle, boss,
character (and for which)"):

    core/music/<Album title>/            a song here fills the places no song is set for; an image: its cover
    core/music/<Album title>/arena/      (or battle/, normal/) the arenas: BATTLE
    core/music/<Album title>/boss/       every boss arena
    core/music/<Album title>/menu/       the menus: one menu song from a run's end to the next run
    core/music/<Album title>/shop/       the shops: the run's SHOP and its ORGANIZE, the Merchant, the Rogue menu's SHOP
    core/music/<Album title>/character/<Name>/   a character's songs: they join the arenas' turns in that character's runs

The folders give a song its first places; Rogue Desk's Albums page sets them song by song (the user's answer: "A page on
Rogue Desk"), and a song set there keeps the desk's places ("plays_from": "desk") until "Back to its folder's places".
The folder's name is the album's first name and a file's name the song's; the page renames both, and sets the album's
author (the user, 2026-12-08: "make that I can choose the album and the author on the app instead of changing manually").
In configs/music.json a song's "plays" lists "arena", "boss", "menu", "shop", "character:<id>" (configs/characters.json
ids) and "map:<id>" (configs/maps.json ids: the song plays on that map in place of the arenas' turns; the desk's only); none: it fills the menus, the battles and the bosses where no song of its album is set for them (rm::music::TracksFor);
["nowhere"]: in no place of a run (the jukebox still lists it).

Light on purpose (no audio libraries): scripts/music_pack.py and tools/bugdesk/bugdesk.py both import it.

Rogue Desk makes albums and adds songs itself (the user, 2026-12-08: "be able to create albums from the desk and add songs
from there too"): it writes core/music/<Album>/ and configs/music.json as the folders would, and keeps what it took out in
core/music/.removed/ (a folder starting with a dot is never an album). RM_MUSIC_ROOT puts all of it under another folder
(the desk's albums test).
"""
import json
import os
from pathlib import Path

ROOT = Path(os.environ.get("RM_MUSIC_ROOT") or Path(__file__).resolve().parent.parent)
MASTERS = ROOT / "core" / "music"
REMOVED = MASTERS / ".removed"
CHARACTERS = ROOT / "configs" / "characters.json"
MAPS = ROOT / "configs" / "maps.json"
AUDIO = {".mp3", ".wav", ".flac", ".ogg", ".aif", ".aiff", ".m4a"}  # .m4a: Windows decodes it (scripts/mf_decode.py)
IMAGES = {".jpg", ".jpeg", ".png"}
ROLES = {"arena": "arena", "arenas": "arena", "battle": "arena", "battles": "arena", "normal": "arena", "boss": "boss",
         "bosses": "boss", "menu": "menu", "menus": "menu", "shop": "shop", "shops": "shop"}
PLACES = ("menu", "shop", "arena", "boss")  # the desk's order: MENU, SHOP, BATTLE, BOSS
NOWHERE = "nowhere"
# An album's keys in configs/music.json's order (scripts/music_pack.py's sync and Rogue Desk's Albums page both write it).
ALBUM_KEYS = ("id", "title", "composer", "folder", "cover", "cover_source", "color", "price", "public", "tracks")


def album_in_order(album):
    """The album with its keys in the file's order, any others after them."""
    return {k: album[k] for k in ALBUM_KEYS if k in album} | {k: v for k, v in album.items() if k not in ALBUM_KEYS}


def slug(text):
    """An id from a name: "Goin' Rogue" -> "goin-rogue", "Breaking in" -> "breaking-in"."""
    out, dash = [], False
    for ch in text.lower().replace("'", "").replace("’", ""):
        if ch.isascii() and ch.isalnum():
            out.append(ch)
            dash = False
        elif not dash and out:
            out.append("-")
            dash = True
    return "".join(out).strip("-")


def song_title(stem):
    """A file name as a title: each word's first letter up ("Breaking in" -> "Breaking In")."""
    return " ".join(w[:1].upper() + w[1:] for w in stem.split())


def album_folders():
    """core/music/'s album folders, by name (core/music/.removed/ and other dot folders are not albums)."""
    if not MASTERS.is_dir():
        return []
    return sorted((d for d in MASTERS.iterdir() if d.is_dir() and not d.name.startswith(".")), key=lambda d: d.name.lower())


_WINDOWS_BAD = set('<>:"/\\|?*')
_WINDOWS_NAMES = {"con", "prn", "aux", "nul", *(f"com{i}" for i in range(1, 10)), *(f"lpt{i}" for i in range(1, 10))}


def safe_name(text, most=80):
    """A name Windows takes for a file or a folder: no path characters, no control characters, no dot or space at its
    ends, no device name ("CON"); empty when nothing usable is left."""
    out = "".join(" " if (ch in _WINDOWS_BAD or not ch.isprintable()) else ch for ch in str(text or ""))
    out = " ".join(out.split())[:most].strip(" .")
    return "" if out.lower().split(".")[0] in _WINDOWS_NAMES else out


def characters():
    """The characters a song can be for: [(id, name)] from configs/characters.json (the developer's Tester left out)."""
    try:
        data = json.loads(CHARACTERS.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return []
    out = []
    for c in data.get("characters", []):
        cid, name = c.get("id"), c.get("name") or c.get("id")
        if cid and cid != "tester":
            out.append((cid, name))
    return out


def maps():
    """The maps a song can be set to ("map:<id>": it plays there in place of the arenas' turns): [(id, name)] of
    configs/maps.json's maps that runs use, its own order."""
    try:
        data = json.loads(MAPS.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return []
    return [(m["id"], m.get("name") or m["id"]) for m in data.get("maps", []) if m.get("id") and m.get("rotation", True)]


def character_id(folder_name, known=None):
    """A character/<Name>/ folder's character id: the id itself, the full name, or one word of it ("Wesker" -> wesker)."""
    known = characters() if known is None else known
    want = slug(folder_name)
    for cid, name in known:
        if want in (cid, slug(name)):
            return cid
    for cid, name in known:
        if want in slug(name).split("-"):
            return cid
    return want


def place_of(parts, known=None):
    """The place a song's folders give it ("boss", "character:wesker"), from the parts of its path inside the album
    folder (["boss", "x.mp3"]) or inside a folder or a .zip dropped on Rogue Desk; None: no place."""
    dirs = [p for p in parts[:-1] if p]
    for i, d in enumerate(dirs):
        if d.lower() in ROLES:
            return ROLES[d.lower()]
        if d.lower() in ("character", "characters") and i + 1 < len(dirs):
            return "character:" + character_id(dirs[i + 1], known)
    return None


def scan_album(folder, warn=None):
    """The album folder's cover and songs: (cover path or None, {id: (title, source, set of places)})."""
    songs, cover = {}, None
    known = characters()

    def note(text):
        if warn is not None:
            warn(text)

    def add(f, place):
        sid = slug(f.stem)
        if not sid:
            note(f"  {f}: no usable name, skipped")
            return
        title, source, places = songs.get(sid, (song_title(f.stem), f.relative_to(ROOT).as_posix(), set()))
        if place:
            places.add(place)
        songs[sid] = (title, source, places)

    for f in sorted(folder.iterdir(), key=lambda p: p.name.lower()):
        if f.is_file() and f.suffix.lower() in AUDIO:
            add(f, None)
        elif f.is_file() and f.suffix.lower() in IMAGES and cover is None:
            cover = f
        elif f.is_dir() and f.name.lower() in ROLES:
            for g in sorted(f.rglob("*"), key=lambda p: p.as_posix().lower()):
                if g.is_file() and g.suffix.lower() in AUDIO:
                    add(g, ROLES[f.name.lower()])
        elif f.is_dir() and f.name.lower() in ("character", "characters"):
            for who in sorted(f.iterdir(), key=lambda p: p.name.lower()):
                if who.is_dir():
                    cid = character_id(who.name, known)
                    if cid not in {k for k, _ in known}:
                        note(f"  character/{who.name}/: no such character in configs/characters.json (its songs are for \"{cid}\")")
                    for g in sorted(who.rglob("*"), key=lambda p: p.as_posix().lower()):
                        if g.is_file() and g.suffix.lower() in AUDIO:
                            add(g, "character:" + cid)
        elif f.is_dir() and not f.name.startswith("."):
            note(f"  {f.name}/: not a place (arena or battle, boss, menu, shop, character/<Name>); its songs are left out")
    return cover, songs


def by_former_ids(album, songs):
    """scan_album's songs with a file still named as a renamed song was (Rogue Desk keeps its former ids in "was")
    under the song's id now; a file under the new name wins."""
    ids = {t.get("id") for t in album.get("tracks", [])}
    was = {w: t["id"] for t in album.get("tracks", []) for w in t.get("was", []) if w != t.get("id") and w not in ids}
    out = {sid: v for sid, v in songs.items() if sid not in was}
    for sid, v in songs.items():
        if sid in was:
            out.setdefault(was[sid], v)
    return out


def folder_places(album):
    """{song id: sorted places} of a configs/music.json album from its folder in core/music/ (empty when it is gone)."""
    folder = MASTERS / album.get("folder", album.get("title", ""))
    if not album.get("folder") or not folder.is_dir():
        return {}
    _, songs = scan_album(folder)
    return {sid: sorted(places) for sid, (_, _, places) in by_former_ids(album, songs).items()}
