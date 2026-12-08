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
In configs/music.json a song's "plays" lists "arena", "boss", "menu", "shop" and "character:<id>" (configs/characters.json
ids); none: it fills the menus, the battles and the bosses where no song of its album is set for them (rm::music::TracksFor);
["nowhere"]: in no place of a run (the jukebox still lists it).

Light on purpose (no audio libraries): scripts/music_pack.py and tools/bugdesk/bugdesk.py both import it.
"""
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MASTERS = ROOT / "core" / "music"
CHARACTERS = ROOT / "configs" / "characters.json"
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
        elif f.is_dir():
            note(f"  {f.name}/: not a place (arena or battle, boss, menu, shop, character/<Name>); its songs are left out")
    return cover, songs


def folder_places(album):
    """{song id: sorted places} of a configs/music.json album from its folder in core/music/ (empty when it is gone)."""
    folder = MASTERS / album.get("folder", album.get("title", ""))
    if not album.get("folder") or not folder.is_dir():
        return {}
    _, songs = scan_album(folder)
    return {sid: sorted(places) for sid, (_, _, places) in songs.items()}
