"""Rogue Desk's albums, end to end, on a desk of their own (the Albums on the Desk build, 2026-12-08).

A second desk runs in this process on a free port with RM_MUSIC_ROOT in a temporary folder (configs/music.json and
characters.json copied there, core/music/ and build/music/ empty, a pretend game folder), and the test talks to it over
HTTP as the page does: + New album, songs uploaded (tags, embedded covers, a place to play, a .zip with boss/ in it),
each converted by scripts/music_pack.py --one, the order, the album's form, a dropped cover, Remove and Put back, Empty,
the packer's sync keeping the desk's order and cover, Put it in my game. The real desk, its chats and the repo's music
are not touched.

    python tools/bugdesk/test_albums.py          prints each check; exit 0 when all pass
"""
from __future__ import annotations

import io
import json
import os
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.parse
import urllib.request
import zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
TMP = Path(tempfile.mkdtemp(prefix="rm-albums-test-"))
os.environ["RM_MUSIC_ROOT"] = str(TMP)  # before bugdesk and music_places are imported
(TMP / "configs").mkdir()
# 0.3.6e's music.json (Goin' Rogue's three songs), not the live one nor HEAD's: albums made on the real desk change both
# (2026-12-08: Goin' Rogue's new songs and three Resident Evil albums, committed for 0.3.6f, made two checks fail)
COMMITTED_MUSIC = subprocess.run(["git", "-C", str(REPO), "show", "46d1756:configs/music.json"], capture_output=True, check=True).stdout
(TMP / "configs" / "music.json").write_bytes(COMMITTED_MUSIC)
shutil.copyfile(REPO / "configs" / "characters.json", TMP / "configs" / "characters.json")
shutil.copyfile(REPO / "configs" / "maps.json", TMP / "configs" / "maps.json")

sys.path.insert(0, str(HERE))
sys.path.insert(0, str(REPO / "scripts"))
import numpy as np  # noqa: E402
import soundfile as sf  # noqa: E402
from mutagen.flac import FLAC, Picture  # noqa: E402
from mutagen.id3 import APIC, ID3, TALB, TIT2, TPE1  # noqa: E402
from PIL import Image  # noqa: E402

import music_places  # noqa: E402, F401 - this checkout's own, before bugdesk takes the main one's (a worktree's test)
import bugdesk  # noqa: E402

FAILS: list[str] = []


def check(ok: bool, what: str) -> None:
    print(("ok   " if ok else "FAIL ") + what, flush=True)
    if not ok:
        FAILS.append(what)


# ---- test files
def tone(seconds: float, hz: float, rate: int = 44100) -> np.ndarray:
    t = np.arange(int(seconds * rate)) / rate
    x = 0.3 * np.sin(2 * np.pi * hz * t)
    return np.stack([x, x * 0.8], axis=1)


def picture(colour, kind="PNG", size=300) -> bytes:
    b = io.BytesIO()
    Image.new("RGB", (size, size), colour).save(b, kind)
    return b.getvalue()


SRC = TMP / "from-the-other-pc"
SRC.mkdir()
flac = SRC / "01 Serenity.flac"
sf.write(str(flac), tone(5, 440), 44100)
f = FLAC(str(flac))
f["title"], f["album"], f["albumartist"] = "Serenity", "Resident Evil 4", "Capcom Sound Team"
pic = Picture()
pic.type, pic.mime, pic.data = 3, "image/png", picture((200, 40, 30))
f.add_picture(pic)
f.save()
mp3 = SRC / "mercenaries.mp3"
sf.write(str(mp3), tone(4, 330), 44100, format="MP3")
tags = ID3()
tags.add(TIT2(encoding=3, text="Mercenaries"))
tags.add(TALB(encoding=3, text="Resident Evil 4"))
tags.add(TPE1(encoding=3, text="Capcom"))
tags.add(APIC(encoding=3, mime="image/jpeg", type=3, desc="", data=picture((20, 60, 200), "JPEG")))
tags.save(str(mp3))
wav = SRC / "the merchant's theme.wav"
sf.write(str(wav), tone(3, 523), 48000)
other = SRC / "01 Serenity (other).flac"  # same name once uploaded as "01 Serenity.flac", other sound
sf.write(str(other), tone(2, 600), 44100)
ogg = io.BytesIO()
sf.write(ogg, tone(3, 220), 44100, format="OGG", subtype="VORBIS")
zbytes = io.BytesIO()
with zipfile.ZipFile(zbytes, "w") as z:
    z.writestr("Pack/boss/Bitores Mendez 3.ogg", ogg.getvalue())
    z.writestr("Pack/cover.png", picture((10, 150, 60)))
    z.writestr("Pack/readme.txt", "hello")
pack = SRC / "Pack.zip"
pack.write_bytes(zbytes.getvalue())

GAME = TMP / "game"
(GAME / "RogueMercenaries" / "configs").mkdir(parents=True)
bugdesk.find_game = lambda: GAME
# The real check first: on a Spanish Windows tasklist says "INFORMACIÓN..." in code page 850, and reading it as text
# left None, so Put it in my game failed with "'NoneType' object has no attribute 'lower'" (2026-12-08)
try:
    real = bugdesk.game_running()
    check(isinstance(real, bool), f"the real is-the-game-open check answers ({real})")
except Exception as e:  # noqa: BLE001
    check(False, f"the real is-the-game-open check answers ({type(e).__name__}: {e})")
bugdesk.game_running = lambda: False
bugdesk.CHATS_DIR = TMP / "chats"

with socket.socket() as s:
    s.bind(("127.0.0.1", 0))
    PORT = s.getsockname()[1]
threading.Thread(target=bugdesk.serve, args=(None, PORT, False), daemon=True).start()
BASE = f"http://127.0.0.1:{PORT}"
for _ in range(100):
    try:
        urllib.request.urlopen(BASE + "/api/albums", timeout=2)
        break
    except (urllib.error.URLError, OSError):
        time.sleep(0.1)


def call(path: str, body=None, raw: bytes | None = None, headers=None) -> tuple[int, dict]:
    data = raw if raw is not None else (json.dumps(body).encode() if body is not None else None)
    h = {"X-Bugdesk": "1", "Content-Type": "application/octet-stream" if raw is not None else "application/json", **(headers or {})}
    req = urllib.request.Request(BASE + path, data=data, headers=h if data is not None else {}, method="POST" if data is not None else "GET")
    try:
        with urllib.request.urlopen(req, timeout=120) as r:
            return r.status, json.loads(r.read())
    except urllib.error.HTTPError as e:
        return e.code, json.loads(e.read() or b"{}")


def upload(album: str, path: Path, **q) -> tuple[int, dict]:
    qs = urllib.parse.urlencode({"album": album, "name": q.pop("name", path.name), **q})
    return call(f"/api/albums/upload?{qs}", raw=path.read_bytes())


def album(view: dict, aid: str) -> dict:
    return next((a for a in view["albums"] if a["id"] == aid), {})


def track(view: dict, aid: str, tid: str) -> dict:
    return next((t for t in album(view, aid).get("tracks", []) if t["id"] == tid), {})


def music() -> dict:
    return json.loads((TMP / "configs" / "music.json").read_text(encoding="utf-8"))


def wait_converted(timeout=180) -> dict:
    end = time.time() + timeout
    while time.time() < end:
        _, v = call("/api/albums")
        if not v["converting"]:
            return v
        time.sleep(0.5)
    return v


try:
    # The album from the other PC: listed, its songs not on this PC.
    code, v = call("/api/albums")
    check(code == 200 and album(v, "goin-rogue").get("title") == "Goin' Rogue", "the albums read from the test's music.json")
    check(not track(v, "goin-rogue", "breaking-in").get("audio"), "Goin' Rogue's songs are not on this test PC")
    code, v = call("/api/albums/to-game", {})
    check(code == 400 and "Not on this PC" in v.get("error", ""), f"Put it in my game says which songs are missing ({v.get('error')})")

    # + New album with no name: named by the first song's tags.
    code, v = call("/api/albums/new", {})
    check(code == 200 and v["album"] == "new-album" and album(v, "new-album").get("unnamed"), "+ New album with no name: New album, unnamed")
    check((TMP / "core" / "music" / "New album").is_dir(), "its folder in core/music/")
    code, v = upload("new-album", flac)
    check(code == 200 and v.get("album") == "resident-evil-4", f"the first song's tags name it: {v.get('album')} {v.get('error', '')}")
    a = album(v, "resident-evil-4")
    check(a.get("title") == "Resident Evil 4" and a.get("composer") == "Capcom Sound Team" and not a.get("unnamed"), "its name and author from the tags")
    check((TMP / "core" / "music" / "Resident Evil 4" / "01 Serenity.flac").is_file() and not (TMP / "core" / "music" / "New album").exists(),
          "its folder renamed, the song in it")
    check(a.get("cover") and a.get("cover_from") == "song" and a.get("color") != "#C9A227", f"the cover from the song's art, its colour {a.get('color')}")
    check((TMP / "build" / "music" / "resident-evil-4" / "cover.png").is_file(), "the game's cover.png made")
    t = track(v, "resident-evil-4", "01-serenity")
    check(t.get("title") == "Serenity" and t.get("places") == [], "the song named by its tags, playing everywhere (no place)")
    first_colour = a.get("color")

    # Dropped on places.
    code, v = upload("resident-evil-4", mp3, place="shop")
    t = track(v, "resident-evil-4", "mercenaries")
    check(code == 200 and t.get("title") == "Mercenaries" and t.get("places") == ["shop"] and t.get("desk"), f"dropped on SHOP: plays in the shops ({t.get('places')})")
    check(album(v, "resident-evil-4").get("color") == first_colour, "a second song's art does not replace the cover")
    code, v = upload("resident-evil-4", wav, place="character:wesker")
    t = track(v, "resident-evil-4", "the-merchants-theme")
    check(code == 200 and t.get("places") == ["character:wesker"] and t.get("title") == "The Merchant's Theme",
          f"dropped on a character, named by its file ({t.get('title')}, {t.get('places')})")
    code, v = call("/api/albums/places", {"album": "resident-evil-4", "track": "the-merchants-theme", "places": ["map:merc_stage_7", "character:wesker"]})
    t = track(v, "resident-evil-4", "the-merchants-theme")
    check(code == 200 and t.get("places") == ["character:wesker", "map:merc_stage_7"], f"set to one map too ({t.get('places')})")
    check(any(m["id"] == "merc_stage_7" and m["name"] == "Prison" for m in v.get("maps", [])), "the maps a song can be set to are listed")
    code, v = call("/api/albums/places", {"album": "resident-evil-4", "track": "the-merchants-theme", "places": ["map:nowhere"]})
    check(code != 200, "a map that is not there is refused")
    code, v = call("/api/albums/places", {"album": "resident-evil-4", "track": "the-merchants-theme", "places": ["character:wesker"]})
    code, v = upload("resident-evil-4", pack)
    t = track(v, "resident-evil-4", "bitores-mendez-3")
    check(code == 200 and t.get("places") == ["boss"], f"a .zip: its boss/ song plays in the bosses ({t.get('places')})")
    check(any("readme.txt" in s for s in v.get("skipped", [])), f"the .zip's other files are listed as turned away ({v.get('skipped')})")
    check(album(v, "resident-evil-4").get("cover_from") == "song", "the .zip's picture does not replace a cover the album has")
    code, v = call("/api/albums/upload?" + urllib.parse.urlencode({"album": "resident-evil-4", "name": "notes.txt"}), raw=b"hello")
    check(code == 400 and "not a song" in v.get("error", ""), f"a .txt is turned away ({v.get('error')})")
    code, v = upload("resident-evil-4", flac)
    check(code == 200 and any("already in the album" in s for s in v.get("skipped", [])), "the same song again: not added twice")
    code, v = upload("resident-evil-4", other, name="01 Serenity.flac")
    check(code == 200 and v.get("track") == "01-serenity-2", f"another song with the same file name: a name of its own ({v.get('track')})")

    # Each converts as it arrives.
    v = wait_converted()
    a = album(v, "resident-evil-4")
    ids = [t["id"] for t in a["tracks"]]
    check(ids == ["01-serenity", "mercenaries", "the-merchants-theme", "bitores-mendez-3", "01-serenity-2"], f"the songs in the order they came ({ids})")
    check(all(t["built"] and not t["convert"] for t in a["tracks"]), f"every song converted: {[(t['id'], t['built'], t['convert']) for t in a['tracks']]}")
    import music_pack  # noqa: E402
    rate, ch, n, tg = music_pack.probe(TMP / "build" / "music" / "resident-evil-4" / "mercenaries.sngw")
    check(rate == 48000 and ch == 2 and 3.5 * 48000 < n < 4.5 * 48000 and tg.get("TITLE") == "Mercenaries", f"the game's version: 48 kHz stereo Ogg, 4 s, its title ({rate} {ch} {n} {tg.get('TITLE')})")
    check(all(t["seconds"] > 0 for t in a["tracks"]), "each song's length known")

    # ▶ plays the game's version, in ranges.
    req = urllib.request.Request(BASE + "/api/albums/song?album=resident-evil-4&track=mercenaries", headers={"Range": "bytes=0-99"})
    with urllib.request.urlopen(req) as r:
        body = r.read()
        check(r.status == 206 and len(body) == 100 and body[:4] == b"OggS" and r.headers["Content-Type"] == "audio/ogg", "▶ gets the converted song, a range at a time")

    # The order, the album's form, a dropped cover.
    code, v = call("/api/albums/order", {"album": "resident-evil-4", "order": list(reversed(ids))})
    check(code == 200 and [t["id"] for t in music()["albums"][-1]["tracks"]] == list(reversed(ids)), "dragged into a new order: music.json has it")
    code, v = call("/api/albums/order", {"album": "resident-evil-4", "order": ids[:2]})
    check(code == 400, "an order missing songs is refused")
    code, v = call("/api/albums/album", {"album": "resident-evil-4", "price": 300, "color": "#123abc", "public": True, "title": "RE4", "composer": "Capcom"})
    m = next(x for x in music()["albums"] if x["id"] == "resident-evil-4")
    check(code == 200 and m["price"] == 300 and m["color"] == "#123ABC" and m["public"] is True and m["title"] == "RE4", "the album's form: price, colour, public, name")
    code, v = call("/api/albums/album", {"album": "resident-evil-4", "price": -5})
    check(code == 400, "a price below 0 is refused")
    cov = SRC / "my cover.jpg"
    cov.write_bytes(picture((240, 200, 20), "JPEG", 640))
    before = (TMP / "build" / "music" / "resident-evil-4" / "cover.png").read_bytes()
    code, v = upload("resident-evil-4", cov, **{"as": "cover"})
    a = album(v, "resident-evil-4")
    check(code == 200 and a["cover_from"] == "drop" and a["color"] != "#123ABC", f"a dropped picture is the cover, and gives the colour ({a.get('color')})")
    check((TMP / "build" / "music" / "resident-evil-4" / "cover.png").read_bytes() != before, "the game's cover.png made again")

    # Remove and Put back.
    folder = TMP / "core" / "music" / "Resident Evil 4"
    code, v = call("/api/albums/remove", {"album": "resident-evil-4", "track": "mercenaries"})
    check(code == 200 and not track(v, "resident-evil-4", "mercenaries") and not (folder / "mercenaries.mp3").exists(), "Remove song: out of the album, its file moved")
    check(len(v["removed"]) == 1 and v["removed"][0]["title"] == "Mercenaries", "Removed lists it")
    # The packer's sync (at packaging): Removed is no album, the desk's order and cover are kept.
    cfg = music_pack.sync(json.loads((TMP / "configs" / "music.json").read_text(encoding="utf-8")))
    names = [x["id"] for x in cfg["albums"]]
    check(names == ["resident-evil-4"], f"sync: .removed and .incoming are no albums, Goin' Rogue (no folder here) left out ({names})")
    synced = cfg["albums"][0]
    check([t["id"] for t in synced["tracks"]] == [i for i in reversed(ids) if i != "mercenaries"], f"sync keeps the desk's order ({[t['id'] for t in synced['tracks']]})")
    check(synced.get("cover_source", "").endswith("cover.jpg") and synced["tracks"][-1]["title"] == "Serenity", "sync keeps the desk's cover and names")
    (TMP / "configs" / "music.tmp").write_bytes(COMMITTED_MUSIC)  # Goin' Rogue back, as the desk had it
    goin = next(x for x in json.loads((TMP / "configs" / "music.tmp").read_text(encoding="utf-8"))["albums"] if x["id"] == "goin-rogue")
    cfg["albums"].insert(0, goin)
    (TMP / "configs" / "music.json").write_text(json.dumps(cfg, indent=2, ensure_ascii=False), encoding="utf-8")
    code, v = call("/api/albums/put-back", {"id": v["removed"][0]["id"]})
    t = track(v, "resident-evil-4", "mercenaries")
    check(code == 200 and t.get("places") == ["shop"] and (folder / "mercenaries.mp3").is_file() and t.get("built"), "Put back: the song, its places, its file and its game version")
    check([x["id"] for x in album(v, "resident-evil-4")["tracks"]].index("mercenaries") == list(reversed(ids)).index("mercenaries"), "Put back: where it was in the order")
    code, v = call("/api/albums/remove", {"album": "resident-evil-4"})
    check(code == 200 and not album(v, "resident-evil-4") and not folder.exists() and v["removed"][0]["kind"] == "album", "Remove album: out, its folder moved")
    code, v2 = call("/api/albums/new", {"title": "Resident Evil 4"})
    check(code == 200 and v2["album"] == "resident-evil-4-2" and (TMP / "core" / "music" / "Resident Evil 4 (2)").is_dir(),
          f"a new album does not take a removed one's id or folder ({v2.get('album')})")
    call("/api/albums/remove", {"album": "resident-evil-4-2"})
    code, v = call("/api/albums/put-back", {"id": next(e["id"] for e in v["removed"] if e["kind"] == "album")})
    check(code == 200 and len(album(v, "resident-evil-4").get("tracks", [])) == 5 and folder.is_dir(), "Put back the album: its songs and folder")
    code, v = call("/api/albums/empty-removed", {})
    check(code == 200 and not v["removed"] and not (TMP / "core" / "music" / ".removed").exists(), "Empty Removed")

    # A song's files are named as the song (desk item re2-album, 2026-12-12: "I uploaded with the ytube and then changed the
    # name but in game it is still the ytube thing, change the file names to match the album ones").
    built = TMP / "build" / "music" / "resident-evil-4"
    _, _, _, tg = music_pack.probe(built / "mercenaries.sngw")
    check(tg.get("ALBUM") == "RE4" and tg.get("ARTIST") == "Capcom" and tg.get("TITLE") == "Mercenaries",
          f"the album's form renames inside its converted songs too ({tg.get('ALBUM')}, {tg.get('ARTIST')})")
    _, _, n_before, tg_before = music_pack.probe(built / "the-merchants-theme.sngw")
    order_before = [t["id"] for t in album(v, "resident-evil-4")["tracks"]]
    code, v = call("/api/albums/song-title", {"album": "resident-evil-4", "track": "the-merchants-theme", "title": "Merchant Theme"})
    t = track(v, "resident-evil-4", "merchant-theme")
    check(code == 200 and v.get("track") == "merchant-theme" and t.get("title") == "Merchant Theme", f"renamed: its id follows the name ({v.get('track')} {v.get('error', '')})")
    check((folder / "Merchant Theme.wav").is_file() and not (folder / "the merchant's theme.wav").exists(), "its file in the album folder renamed")
    check((built / "merchant-theme.sngw").is_file() and not (built / "the-merchants-theme.sngw").exists(), "the game's file renamed, not converted again")
    _, _, n_after, tg = music_pack.probe(built / "merchant-theme.sngw")
    check(tg.get("TITLE") == "Merchant Theme" and n_after == n_before and tg.get("LOOPSTART") == tg_before.get("LOOPSTART") and tg.get("LOOPEND") == tg_before.get("LOOPEND"),
          f"its new name inside the game's file, the sound and loop points as they were ({tg.get('TITLE')}, {tg.get('LOOPEND')})")
    check(t.get("places") == ["character:wesker"] and t.get("built") and not t.get("convert") and not v["converting"], f"its places kept, ready, nothing converting ({t.get('places')})")
    check([x["id"] for x in album(v, "resident-evil-4")["tracks"]] == [("merchant-theme" if i == "the-merchants-theme" else i) for i in order_before], "where it was in the order")
    check(next(x for x in music()["albums"] if x["id"] == "resident-evil-4")["tracks"][[x["id"] for x in album(v, "resident-evil-4")["tracks"]].index("merchant-theme")].get("was") == ["the-merchants-theme"],
          "its former id kept on it (was)")
    code, v = upload("resident-evil-4", wav)
    check(code == 200 and any("already in the album" in x for x in v.get("skipped", [])) and len(album(v, "resident-evil-4")["tracks"]) == 5,
          f"its file dropped again by its first name: still that song, not added twice ({v.get('skipped')})")
    shutil.copyfile(folder / "Merchant Theme.wav", folder / "Merchant Theme!.wav")
    code, v = call("/api/albums/song-title", {"album": "resident-evil-4", "track": "merchant-theme", "title": "Merchant Song"})
    check(code == 400 and "both this song" in v.get("error", "") and (folder / "Merchant Theme.wav").is_file() and (folder / "Merchant Theme!.wav").is_file(),
          f"two files of the song in one folder: refused, neither lost ({v.get('error')})")
    (folder / "Merchant Theme!.wav").unlink()
    with open(built / "merchant-theme.sngw", "rb"):  # the game's file held open: it cannot move
        code, v = call("/api/albums/song-title", {"album": "resident-evil-4", "track": "merchant-theme", "title": "Merchant Song"})
    m = next(x for x in music()["albums"] if x["id"] == "resident-evil-4")
    check(code == 400 and "nothing changed" in v.get("error", "") and (folder / "Merchant Theme.wav").is_file() and not (folder / "Merchant Song.wav").exists()
          and any(x["id"] == "merchant-theme" and x["title"] == "Merchant Theme" for x in m["tracks"]),
          f"a file that cannot move: the others moved back, music.json as it was ({v.get('error')})")
    code, v = call("/api/albums/song-title", {"album": "resident-evil-4", "track": "bitores-mendez-3", "title": "Mercenaries"})
    t = track(v, "resident-evil-4", "mercenaries-2")
    check(code == 200 and t.get("title") == "Mercenaries" and (folder / "Mercenaries (2).ogg").is_file() and (built / "mercenaries-2.sngw").is_file(),
          f"another song's name: the same title, its own file name ({v.get('track')})")
    code, v = call("/api/albums/song-title", {"album": "resident-evil-4", "track": "01-serenity", "title": "01 SERENITY"})
    check(code == 200 and v.get("track") == "01-serenity" and "01 SERENITY.flac" in os.listdir(folder) and (built / "01-serenity.sngw").is_file(),
          f"a new case only: the same id, the file's name changed ({sorted(os.listdir(folder))})")
    code, v = call("/api/albums/song-title", {"album": "goin-rogue", "track": "granade-burst-tech", "title": "Grenade Burst"})
    t = track(v, "goin-rogue", "granade-burst-tech")
    check(code == 200 and t.get("title") == "Grenade Burst", "a song whose file is not on this PC: renamed, its id kept (the PC with the file reads it from the file)")
    old = time.time() - 120
    os.utime(built / "mercenaries-2.sngw", (old, old))  # its file newer than the game's version: a conversion is due
    code, v = call("/api/albums/song-title", {"album": "resident-evil-4", "track": "mercenaries-2", "title": "Mercenaries Boss"})
    t = track(v, "resident-evil-4", "mercenaries-boss")
    check(code == 200 and t.get("convert") is not None, f"a song due to convert: renamed, and it still converts (not hidden by the retag) ({t.get('convert')})")
    v = wait_converted()
    _, _, _, tg = music_pack.probe(built / "mercenaries-boss.sngw")
    check(track(v, "resident-evil-4", "mercenaries-boss").get("built") and tg.get("TITLE") == "Mercenaries Boss", f"converted again under its new name ({tg.get('TITLE')})")
    saved = (TMP / "configs" / "music.json").read_bytes()
    os.replace(folder / "Merchant Theme.wav", folder / "the merchant's theme.wav")  # as the other PC still has it
    _, v = call("/api/albums")
    t = track(v, "resident-evil-4", "merchant-theme")
    check(t.get("folder") is not None and "the-merchants-theme" not in album(v, "resident-evil-4").get("unlisted", []),
          "the desk: a file still named as the song was is that song, not a song to add")
    cfg = music_pack.sync(json.loads(saved.decode("utf-8")))
    m = next(x for x in cfg["albums"] if x["id"] == "resident-evil-4")
    t = next((x for x in m["tracks"] if x["id"] == "merchant-theme"), {})
    check(len(m["tracks"]) == 5 and t.get("source", "").endswith("the merchant's theme.wav") and t.get("plays") == ["character:wesker"] and t.get("title") == "Merchant Theme",
          f"the packer's sync: that file is the renamed song, its places and name kept ({[(x['id'], Path(x['source']).name) for x in m['tracks']]})")
    os.replace(folder / "the merchant's theme.wav", folder / "Merchant Theme.wav")
    (TMP / "configs" / "music.json").write_bytes(saved)
    lines = bugdesk.album_names_to_files(["resident-evil-4"])
    m = next(x for x in music()["albums"] if x["id"] == "resident-evil-4")
    mp = bugdesk.music_places()
    ok = all(Path(x["source"]).stem.startswith(mp.safe_name(x["title"], 100)) and x["id"] == mp.slug(Path(x["source"]).stem)
             and music_pack.probe(built / (x["id"] + ".sngw"))[3].get("TITLE") == x["title"] for x in m["tracks"])
    check(ok and any("mercenaries.mp3 -> Mercenaries.mp3" in line for line in lines),
          f"album-files: every song's file, id and game file named as the song ({[(x['id'], Path(x['source']).name) for x in m['tracks']]}, {lines})")
    code, v = call("/api/albums")
    check(not v["converting"] and all(x["built"] for x in album(v, "resident-evil-4")["tracks"]), "and nothing to convert again")

    # A song of an album made on the other PC: its file joins it.
    br = SRC / "Breaking in.mp3"
    sf.write(str(br), tone(3, 300), 44100, format="MP3")
    code, v = upload("goin-rogue", br)
    t = track(v, "goin-rogue", "breaking-in")
    check(code == 200 and t.get("audio") and t.get("title") == "Breaking In" and t.get("places") == ["menu", "arena", "boss"] and len(album(v, "goin-rogue")["tracks"]) == 3,
          f"Goin' Rogue's Breaking In: the file joins the song, its name and places kept ({t.get('places')})")

    # A .zip on a new unnamed album: named by the .zip's folder.
    plain = io.BytesIO()
    with zipfile.ZipFile(plain, "w") as z:
        z.writestr("Night Shift/track one.ogg", ogg.getvalue())
    (SRC / "night.zip").write_bytes(plain.getvalue())
    code, v = call("/api/albums/new", {})
    code, v = upload(v["album"], SRC / "night.zip")
    check(code == 200 and v.get("album") == "night-shift" and album(v, "night-shift").get("title") == "Night Shift", f"a .zip's folder names an unnamed album ({v.get('album')})")

    # Put it in my game: everything converted, copied with its times; then the game has these albums.
    v = wait_converted()
    check(not v["game"]["same"], "the page says the game has an older copy")
    code, v = call("/api/albums/to-game", {})
    check(code == 400 and "Not on this PC" in v.get("error", ""), "still refused while Goin' Rogue's other songs are not here nor in the game")
    gr = GAME / "RogueMercenaries" / "music" / "goin-rogue"
    gr.mkdir(parents=True)
    for name in ("granade-burst-tech.sngw", "patrols-reaper.sngw", "cover.png"):
        (gr / name).write_bytes(b"from the package")
    re4 = GAME / "RogueMercenaries" / "music" / "resident-evil-4"
    re4.mkdir(parents=True)
    (re4 / "the-merchants-theme.sngw").write_bytes(b"its old name")
    (re4 / "taken-out.sngw").write_bytes(b"a song taken out")
    code, r = call("/api/albums/to-game", {})
    check(code == 200 and r["copied"] >= 8, f"Put it in my game copies the converted songs and covers ({r})")
    check((GAME / "RogueMercenaries" / "configs" / "music.json").read_bytes() == (TMP / "configs" / "music.json").read_bytes(), "and music.json")
    check((gr / "granade-burst-tech.sngw").read_bytes() == b"from the package", "songs only the game has are left as they are")
    check(not (re4 / "the-merchants-theme.sngw").exists() and (re4 / "merchant-theme.sngw").is_file() and r.get("removed") == 1,
          f"a renamed song's old file leaves the game ({r.get('removed')})")
    check((re4 / "taken-out.sngw").is_file(), "a song taken out stays in the game's folder (Put back may need it)")
    _, v = call("/api/albums")
    check(v["game"]["same"], "then the page says the game has these albums")
    os.utime(TMP / "build" / "music" / "night-shift" / "track-one.sngw", None)
    time.sleep(1.1)
    os.utime(TMP / "build" / "music" / "night-shift" / "track-one.sngw", None)
    _, v = call("/api/albums")
    check(not v["game"]["same"], "a song converted again: the game has an older copy")

    # The page itself.
    with urllib.request.urlopen(BASE + "/") as r:
        page = r.read().decode("utf-8")
    check('id="albnew"' in page and "function queueUploads" in page and "/api/albums/upload" in page, "the page has New album and the uploads")
finally:
    print(f"\n{len(FAILS)} failed" if FAILS else "\nall passed", flush=True)
    if os.environ.get("RM_KEEP_TEST") != "1":
        shutil.rmtree(TMP, ignore_errors=True)
    else:
        print(f"kept: {TMP}  (port {PORT})")
sys.exit(1 if FAILS else 0)
