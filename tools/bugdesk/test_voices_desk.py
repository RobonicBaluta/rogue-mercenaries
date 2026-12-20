"""Rogue Desk's Voices view (voices_desk.py, voices.js; roadmap merchant-x-announcer-voice, 2026-12-20), on a desk of its own.

The module's config, sounds and options folders point at a temporary copy (the real configs/voices.json and build/voices are
not touched); Kokoro is never run (the jobs' runner is replaced by one that records what it was asked). Checks: the config's
own layout says the same as the real file and writes it back unchanged; the view lists every pack and moment with its
takes; a line changed, added and taken out (and the refusals: a pattern without {n}, the last take, an unknown moment); a
pack's voice; a new pack starting from its kind's starter; an option kept as a voice and as a take; the files served only
from the two folders; the desk's routes (the page's header needed to change anything) and the page's Voices button; the user's
own sound files (2026-12-20): where a file goes by its name, the uploads, takes that move down with their recordings, a pack
of recordings alone, and, where Kokoro's Python is (this PC), make_voices.py itself making them.

    python tools/bugdesk/test_voices_desk.py      prints each check; exit 0 when all pass
"""
from __future__ import annotations

import io
import json
import shutil
import socket
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.request
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
TMP = Path(tempfile.mkdtemp(prefix="rm-voices-test-"))
sys.path.insert(0, str(HERE))
import pcs  # noqa: E402
import voices_desk as V  # noqa: E402

FAILS: list[str] = []


def check(ok: bool, what: str) -> None:
    print(("ok   " if ok else "FAIL ") + what, flush=True)
    if not ok:
        FAILS.append(what)


def raises(fn, *args) -> str:
    try:
        fn(*args)
    except V.VoicesError as e:
        return str(e)
    return ""


REAL = (REPO / "configs" / "voices.json").read_text(encoding="utf-8")
(TMP / "voices.json").write_text(REAL, encoding="utf-8", newline="\n")
V.CONFIG = TMP / "voices.json"
V.SOUNDS = TMP / "sounds"
V.OPTIONS = TMP / "options"
V.MASTERS, V.INCOMING, V.REMOVED = TMP / "masters", TMP / "masters" / ".incoming", TMP / "masters" / ".removed"
V.shipped_ids = lambda: {p["id"] for p in json.loads(REAL)["packs"]}
REAL_CHECK, REAL_KOKORO = V._check, V.KOKORO
V._check = lambda path: {"seconds": 1.0}
(V.SOUNDS / "courier" / "greet").mkdir(parents=True)
(V.SOUNDS / "courier" / "greet" / "1.wav").write_bytes(b"RIFF....WAVE")
(V.SOUNDS / "index.json").write_text(json.dumps({"courier": {"greet/1": {"text": "Keep it down. What do you need?"}}}), encoding="utf-8")
(TMP / "outside.wav").write_bytes(b"outside")
ASKED: list[list[str]] = []


def fake_start(kind, label, args, after=None):
    ASKED.append([kind, *args])
    job = pcs.Job(V.PC, "voices", kind, label)
    job.state, job.ended = "done", time.time()
    return job


V._start = fake_start
V.KOKORO = Path(sys.executable)  # "set up": the page's buttons on

try:
    cfg = V.read_config()
    check(json.loads(V.dump_config(cfg)) == json.loads(REAL), "the config's own layout says what configs/voices.json says")
    check(V.dump_config(cfg) == REAL.replace("\r\n", "\n"), "and writes the shipped file back byte for byte")

    view = V.view()
    ids = [p["id"] for p in view["packs"]]
    check(ids == [p["id"] for p in cfg["packs"]] and len(ids) >= 6, "the view lists every pack in order")
    courier = view["packs"][0]
    check([m["moment"] for m in courier["moments"]] == V.MERCHANT_MOMENTS, "a Merchant's six moments")
    greet = courier["moments"][0]
    check(greet["takes"][0]["file"] == "courier/greet/1.wav" and not greet["takes"][0]["stale"] and greet["takes"][1]["file"] == "",
          "a made take has its file, one not made has none")
    pa = next(p for p in view["packs"] if p["kind"] == "announcer")
    arena = next(m for m in pa["moments"] if m["moment"] == "arena")
    check([e["key"] for e in arena["edits"]] == ["each", "endless"] and "5" in arena["takes"][1]["text"],
          "the arena's pattern and its numbered takes")
    check(len(view["voices"]) == 21 and view["voices"][0]["label"].startswith("Heart (American woman)"), "Kokoro's 21 voices, named")

    V.set_line({"pack": "courier", "moment": "greet", "key": "1", "text": "  Quiet.   What do you need? "})
    check(V.read_config()["packs"][0]["lines"]["greet"][0] == "Quiet. What do you need?" and ASKED[-1][:3] == ["pack", "--pack", "courier"],
          "a take changed (its spaces tidied) and the pack made again")
    check(V.view()["packs"][0]["moments"][0]["takes"][0]["stale"], "a made take whose line changed is marked as not made since")
    V.set_line({"pack": "courier", "moment": "buy", "key": "new", "text": "Pleasure doing business."})
    V.set_line({"pack": "courier", "moment": "buy", "key": "2", "text": ""})
    check(V.read_config()["packs"][0]["lines"]["buy"] == ["You didn't get that from me.", "Good choice. Quietly now.", "Pleasure doing business."],
          "a take added at the end, one taken out")
    check("{n}" in raises(V.set_line, {"pack": "tricell_pa", "moment": "arena", "key": "each", "text": "Arena!"}),
          "an arena pattern without {n} is refused")
    check("moments" in raises(V.set_line, {"pack": "courier", "moment": "arena", "key": "each", "text": "Arena {n}."}),
          "a Merchant has no arena line")
    V.set_line({"pack": "courier", "moment": "broke", "key": "1", "text": ""})
    V.set_line({"pack": "courier", "moment": "broke", "key": "1", "text": ""})
    check("one take" in raises(V.set_line, {"pack": "courier", "moment": "broke", "key": "1", "text": ""}),
          "the last take of a moment stays")
    check("160" in raises(V.set_line, {"pack": "courier", "moment": "buy", "key": "1", "text": "x" * 161}), "a line is at most 160 characters")

    V.set_voice({"pack": "stranger", "voice": "bm_george", "speed": 0.9, "pitch": -3, "fx": "pa"})
    check(next(p for p in V.read_config()["packs"] if p["id"] == "stranger")["voice"] ==
          {"model": "kokoro", "voice": "bm_george", "speed": 0.9, "pitch": -3.0, "fx": "pa"}, "a pack's voice changed")
    check("Kokoro" in raises(V.set_voice, {"pack": "stranger", "voice": "someone_else"}), "only Kokoro's voices")
    check("pitch" in raises(V.set_voice, {"pack": "stranger", "voice": "bm_george", "pitch": 9}), "the pitch stays within 6 semitones")

    V.new_pack({"kind": "announcer", "name": "Kijuju Radio", "who": "A local DJ calling the fights.", "price": 200, "color": "#22aa66",
                "voice": "am_puck", "speed": 1.05, "pitch": 0, "fx": "radio"})
    made = V.read_config()["packs"][-1]
    starter = next(p for p in V.read_config()["packs"] if p["kind"] == "announcer" and p.get("starter"))
    check(made["id"] == "kijuju_radio" and made["price"] == 200 and made["color"] == "#22AA66" and made["lines"] == starter["lines"]
          and "starter" not in made, "a new announcer for the SHOP, its lines the starter's")
    check("already" in raises(V.new_pack, {"kind": "announcer", "name": "Kijuju Radio", "voice": "am_puck"}), "no second pack of one id")

    V.OPTIONS.mkdir()
    (V.OPTIONS / "0123456789ab").mkdir()
    (V.OPTIONS / "0123456789ab" / "made.json").write_text(json.dumps(
        {"set": "0123456789ab", "text": "Pleasure, stranger.", "voices": ["bm_fable", "am_onyx"], "speed": 1.0, "pitch": -1.0, "fx": "room", "at": 1}))
    (V.OPTIONS / "0123456789ab" / "bm_fable.wav").write_bytes(b"RIFF")
    sets = V.view()["options"]
    check(len(sets) == 1 and [f["voice"] for f in sets[0]["files"]] == ["bm_fable"], "an option set lists the voices made so far")
    V.keep_option({"set": "0123456789ab", "voice": "bm_fable", "as": "voice", "pack": "quartermaster"})
    check(next(p for p in V.read_config()["packs"] if p["id"] == "quartermaster")["voice"]["voice"] == "bm_fable", "an option kept as a pack's voice")
    V.keep_option({"set": "0123456789ab", "voice": "bm_fable", "as": "take", "pack": "stranger", "moment": "sell"})
    check(next(p for p in V.read_config()["packs"] if p["id"] == "stranger")["lines"]["sell"][-1] == "Pleasure, stranger.", "and as a new take")
    check("among" in raises(V.keep_option, {"set": "0123456789ab", "voice": "af_sky", "as": "voice", "pack": "courier"}),
          "a voice not in the set is refused")

    # An arena's and a combo's take made by make_voices keep the number in words in its index: made, not stale.
    import ast
    tree = ast.parse((REPO / "scripts" / "voices" / "make_voices.py").read_text(encoding="utf-8"))
    keep = [n for n in tree.body if (isinstance(n, ast.Assign) and n.targets[0].id in ("ONES", "TENS"))
            or (isinstance(n, ast.FunctionDef) and n.name == "words")]
    space: dict = {}
    exec(compile(ast.Module(body=keep, type_ignores=[]), "make_voices.py", "exec"), space)
    check(all(V.words(n) == space["words"](n) for n in range(1000)), "the desk says numbers as make_voices.py does (0 to 999)")
    pa = next(p for p in V.read_config()["packs"] if p["id"] == "tricell_pa")["lines"]
    for moment, stem, n in (("arena", "05", 5), ("combo", "25", 25)):
        (V.SOUNDS / "tricell_pa" / moment).mkdir(parents=True, exist_ok=True)
        (V.SOUNDS / "tricell_pa" / moment / f"{stem}.wav").write_bytes(b"RIFF")
    index = json.loads((V.SOUNDS / "index.json").read_text(encoding="utf-8"))
    index["tricell_pa"] = {"arena/05": {"text": pa["arena"]["each"].replace("{n}", "five")},
                           "combo/25": {"text": pa["combo"]["each"].replace("{n}", "twenty-five")}}
    (V.SOUNDS / "index.json").write_text(json.dumps(index), encoding="utf-8")
    moments = {m["moment"]: m for m in next(p for p in V.view()["packs"] if p["id"] == "tricell_pa")["moments"]}
    five = next(t for t in moments["arena"]["takes"] if t["stem"] == "05")
    twenty_five = next(t for t in moments["combo"]["takes"] if t["stem"] == "25")
    check(five["file"] and not five["stale"] and "5" in five["text"], "an arena's take made in words is not stale (the page shows 5)")
    check(twenty_five["file"] and not twenty_five["stale"], "nor a combo's")

    # A job running: nothing is written before the refusal (no empty option set, no line saved unmade, no pack).
    busy = pcs.Job(V.PC, "voices", "pack", "making courier's lines")
    busy.state = "running"
    V.JOBS[busy.id] = busy
    sets_before = sorted(d.name for d in V.OPTIONS.iterdir())
    config_before = V.CONFIG.read_bytes()
    check("busy" in raises(V.make_options, {"text": "Arena one.", "voices": ["am_onyx"]})
          and sorted(d.name for d in V.OPTIONS.iterdir()) == sets_before, "busy: no options folder is made")
    check("busy" in raises(V.set_line, {"pack": "courier", "moment": "buy", "key": "1", "text": "Not now."})
          and V.CONFIG.read_bytes() == config_before, "busy: a line is not saved")
    check("busy" in raises(V.new_pack, {"kind": "merchant", "name": "Busy Trader", "voice": "am_puck"})
          and V.CONFIG.read_bytes() == config_before, "busy: no pack is added")
    check("busy" in raises(V.keep_option, {"set": "0123456789ab", "voice": "bm_fable", "as": "voice", "pack": "courier"})
          and V.CONFIG.read_bytes() == config_before, "busy: an option is not kept")
    del V.JOBS[busy.id]

    # The voice maker: mixes, a voice described in words, variations near it, kept for a pack.
    check(V.clean_mix({"am_onyx": 1, "bm_george": 3}) == {"bm_george": 75, "am_onyx": 25}, "a mix in whole percents, the heaviest first")
    check(sum(V.clean_mix({"am_onyx": 1, "bm_george": 1, "bm_lewis": 1}).values()) == 100, "a mix of three adds up to 100")
    check(V.clean_mix({"am_onyx": 5}) == {} and V.clean_mix(None) == {}, "one voice is no mix")
    check("three" in raises(V.clean_mix, {"am_onyx": 1, "bm_george": 1, "bm_lewis": 1, "af_sky": 1}), "a mix is at most three voices")
    check("Kokoro" in raises(V.clean_mix, {"someone": 50, "am_onyx": 50}), "a mix only of Kokoro's voices")
    mixed = V.clean_voice({"mix": {"am_onyx": 30, "bm_george": 70}, "voice": "af_sky", "fx": "machine"})
    check(mixed["voice"] == "bm_george" and mixed["mix"] == {"bm_george": 70, "am_onyx": 30} and mixed["fx"] == "machine",
          "a mixed voice speaks in its heaviest voice's accent; the machine sound")
    villain, read = V.describe("a deep, cold British man over a facility PA")
    check(all(v.startswith("bm_") for v in villain["mix"]) and villain["fx"] == "pa" and villain["pitch"] < 0 and villain["speed"] < 1,
          "described: British men, lower, slower, over a PA")
    check(read[:2] == ["a man", "British"], "and what it read is told back")
    radio, _ = V.describe("calm woman on the radio")
    check(all(v[1] == "f" for v in radio["mix"]) and radio["fx"] == "radio", "a calm woman on the radio")
    robot, _ = V.describe("a robotic AI voice")
    check(robot["fx"] == "machine", "an AI voice gets the machine sound")
    check("words" in raises(V.describe, "purple elephant"), "words it doesn't know are said so")
    near = V.variations(villain, 6, 7)
    check(len(near) == 6 and near[0] == villain and len({json.dumps(v, sort_keys=True) for v in near}) == 6, "six different voices, the first the described one")
    check(all(v["voice"][1] == "m" and v["fx"] == "pa" and all(k[1] == "m" for k in v.get("mix", {})) for v in near),
          "each near it: men only, the same sound")
    asked = len(ASKED)
    V.make_designs({"text": "Arena twelve. No survivors.", "describe": "a deep, cold British man over a facility PA", "count": 6})
    run = ASKED[-1]
    to = Path(run[run.index("--to") + 1])
    specs = json.loads((to / "specs.json").read_text(encoding="utf-8"))
    check(len(ASKED) == asked + 1 and run[0] == "designs" and "--specs" in run and sorted(specs) == [f"v{i}" for i in range(1, 7)],
          "the maker makes six voices in one job (make_voices.py --specs)")
    (to / "v1.wav").write_bytes(b"RIFF")
    (to / "v2.wav").write_bytes(b"RIFF")
    made = next(s_ for s_ in V.view()["options"] if s_["set"] == to.name)
    check([f["voice"] for f in made["files"]] == ["v1", "v2"] and "%" in made["files"][0]["label"] and made["read"][0] == "a man",
          "the page lists the voices made so far, each with its mix")
    check(bool(V.file_bytes(f"{to.name}/v1.wav")[0]), "a made voice is served")
    V.keep_option({"set": to.name, "voice": "v2", "as": "voice", "pack": "hype"})
    check(next(p for p in V.read_config()["packs"] if p["id"] == "hype")["voice"] == specs["v2"], "a made voice kept as a pack's voice, its mix too")
    check("among" in raises(V.keep_option, {"set": to.name, "voice": "v7", "as": "voice", "pack": "hype"}), "a voice not made is refused")
    check("mix" in raises(V.make_designs, {"text": "Arena one."}), "nothing to make from is said so")
    V.make_designs({"text": "Arena one.", "base": {"mix": {"am_onyx": 60, "bm_lewis": 40}, "fx": "arena"}, "count": 1})
    one = json.loads((Path(ASKED[-1][ASKED[-1].index("--to") + 1]) / "specs.json").read_text(encoding="utf-8"))
    check(list(one) == ["v1"] and one["v1"]["mix"] == {"am_onyx": 60, "bm_lewis": 40}, "hear just this mix: exactly it")

    # RE4's Merchant: recordings alone, like a pack of the user's own files.
    re4 = next(p for p in V.view()["packs"] if p["id"] == "re4_merchant")
    check(re4["voice"]["model"] == "files" and [m["moment"] for m in re4["moments"]] == V.MERCHANT_MOMENTS, "RE4's Merchant is listed with his six moments")
    check(re4["own"] and re4["moments"][0]["takes"][0]["rec"]["name"] == "em18-006.wav" and re4["moments"][0]["takes"][0]["text"] == "Welcome!",
          "his Welcome is the one in his full voice (em18's, not bio4evt's radio one)")
    check("add a sound file" in raises(V.set_line, {"pack": "re4_merchant", "moment": "buy", "key": "new", "text": "Hello."}), "a made line can't join recordings")
    check("recordings" in raises(V.set_voice, {"pack": "re4_merchant", "voice": "am_onyx"}), "nor has he a made voice to change")

    # Where a file goes, by its folder or its name.
    guesses = {"buy_1.mp3": "buy", "greet/hello there.wav": "greet", "Goodbye.ogg": "leave", "not enough cash.mp3": "broke", "upgrade 2.m4a": "refine", "line7.wav": ""}
    check({f: V.guess_moment("merchant", f) for f in guesses} == guesses, "a Merchant's file goes where its folder or name says")
    guesses = {"arena 05.wav": "arena", "arena clear.mp3": "clear", "boss.ogg": "boss", "Combo25.wav": "combo", "rank S+.mp3": "rank", "run over.wav": "over", "you win.wav": "won"}
    check({f: V.guess_moment("announcer", f) for f in guesses} == guesses, "and an announcer's (arena clear is the clear)")
    marks = [10, 25, 50, 100]
    said = [("arena", "arena 5.wav", "05"), ("arena", "Arena40.mp3", "40"), ("arena", "arena 41.mp3", ""), ("arena", "endless arena.ogg", "endless"), ("arena", "every arena.ogg", "each"),
            ("arena", "arena.ogg", ""), ("combo", "combo 25.wav", "25"), ("combo", "combo 30.wav", ""), ("rank", "rank S.wav", "S"), ("rank", "S+.wav", "S_plus"), ("rank", "s_plus.wav", "S_plus"), ("rank", "rank A.wav", "")]
    check([V.guess_number(m, f, 40, marks) for m, f, _ in said] == [k for *_, k in said], "and which number its name says")

    def up(pack: str, name: str, data: bytes = b"sound", **more) -> dict:
        return V.upload(io.BytesIO(data), {"Content-Length": str(len(data))}, {"pack": [pack], "name": [name], **{k: [v] for k, v in more.items()}})

    def pack_now(pid: str) -> dict:
        return next(p for p in V.read_config()["packs"] if p["id"] == pid)

    # A new take, a line's made voice replaced, and both undone; the recordings move down with their lines.
    had = list(pack_now("courier")["lines"]["buy"])
    r = up("courier", "buy_thanks_friend.mp3", b"one")
    check((r["moment"], r["key"]) == ("buy", str(len(had) + 1)) and pack_now("courier")["lines"]["buy"] == [*had, "buy thanks friend"], "a file named for the buy is a new take of it, its name the words")
    r = up("courier", "me.wav", b"two", moment="buy", key="1")
    courier = pack_now("courier")
    check(courier["lines"]["buy"][0] == had[0] and "own" not in courier["recordings"]["buy/1"] and (V.MASTERS / courier["recordings"]["buy/1"]["file"]).read_bytes() == b"two",
          "a file on a line takes its made voice's place, the words stay")
    up("courier", "third.wav", b"three", moment="buy")
    check(json.loads(V.dump_config(V.read_config())) == V.read_config(), "the config's layout keeps the recordings")
    row = V.view()["packs"][0]["moments"][1]
    check([bool(t["rec"]) for t in row["takes"]] == [True, *[False] * (len(had) - 1), True, True] and row["takes"][-1]["rec"]["own"] and not row["takes"][0]["rec"]["own"],
          "the view says which takes are the user's files")
    V.set_line({"pack": "courier", "moment": "buy", "key": str(len(had) + 1), "text": ""})
    courier = pack_now("courier")
    check(courier["lines"]["buy"] == [*had, "third"] and courier["recordings"][f"buy/{len(had) + 1}"]["name"] == "third.wav" and len(courier["recordings"]) == 2,
          "a take taken out: the one after it moves down with its recording")
    check([f.read_bytes() for f in V.REMOVED.iterdir()] == [b"one"], "its file waits in .removed")
    V.set_recording({"pack": "courier", "moment": "buy", "key": "1", "fx": "radio"})
    check(pack_now("courier")["recordings"]["buy/1"]["fx"] == "radio" and ASKED[-1][:3] == ["pack", "--pack", "courier"], "a recording's sound changed, the pack made again")
    V.set_recording({"pack": "courier", "moment": "buy", "key": "1", "remove": True})
    V.set_recording({"pack": "courier", "moment": "buy", "key": str(len(had) + 1), "remove": True})
    check(pack_now("courier")["lines"]["buy"] == had and "recordings" not in pack_now("courier"), "the made line back in its place, the added take gone")
    V._set_recordings(p := pack_now("courier"), {})
    check("recordings" not in p, "a made pack without recordings says nothing of them")

    # A numbered moment: the number in the name, the one picked, every number at once.
    up("tricell_pa", "arena 5.wav", b"five")
    up("tricell_pa", "whatever.wav", b"ten", moment="combo", key="10")
    arena = next(m for m in next(p for p in V.view()["packs"] if p["id"] == "tricell_pa")["moments"] if m["moment"] == "arena")
    check(arena["takes"][0]["key"] == "05" and arena["takes"][0]["rec"] and [t["key"] for t in arena["takes"]].count("05") == 1, "arena 5's own file, shown once")
    up("tricell_pa", "every.wav", b"all", moment="arena")
    arena = next(m for m in next(p for p in V.view()["packs"] if p["id"] == "tricell_pa")["moments"] if m["moment"] == "arena")
    check([t["key"] for t in arena["takes"]] == ["each", "05"], "one file for every arena: only the files are heard")
    check("nothing in its name" in raises(up, "tricell_pa", "hello.wav", b"x"), "a file that says nothing is refused with the way out")
    check("which arena" in raises(lambda: up("tricell_pa", "arena.wav", b"x")), "an arena file without its number: which one")

    # A pack of the user's own files.
    before = len(ASKED)
    check(V.new_pack({"kind": "merchant", "name": "My Trader", "price": 10, "color": "#112233", "own": True}) is None and len(ASKED) == before
          and pack_now("my_trader")["voice"] == {"model": "files"} and pack_now("my_trader")["lines"] == {}, "a pack of recordings alone starts empty, nothing made")
    check(json.loads(V.dump_config(V.read_config())) == V.read_config(), "and the layout keeps it")
    up("my_trader", "welcome.wav", b"hi")
    V.set_recording({"pack": "my_trader", "moment": "greet", "key": "1", "remove": True})
    check(pack_now("my_trader")["lines"]["greet"] == [] and pack_now("my_trader")["recordings"] == {}, "its last take can go (silent there)")
    for n in range(V.TAKES_MOST):
        up("my_trader", f"sell {n}.wav", str(n).encode())
    check("takes already" in raises(lambda: up("my_trader", "sell more.wav")), f"at most {V.TAKES_MOST} takes a moment")
    check("in the game already" in raises(V.remove_pack, {"pack": "stranger"}) and "in the game already" in raises(V.remove_pack, {"pack": "courier"}), "a pack of a version can't be taken out")
    V.remove_pack({"pack": "my_trader"})
    check("no pack" in raises(lambda: V.find_pack(V.read_config(), "my_trader")) and not any((V.MASTERS / "my_trader").iterdir()), "one made here can, its files to .removed")

    # Refusals leave nothing behind.
    was, files = V.CONFIG.read_bytes(), sorted(f.name for f in (V.MASTERS / "courier").iterdir())
    check("not a sound file" in raises(lambda: up("courier", "buy.exe")), "only sound files")
    check("over the 30 MB" in raises(lambda: V.upload(io.BytesIO(b""), {"Content-Length": str(31 << 20)}, {"pack": ["courier"], "name": ["buy.wav"]})), "at most 30 MB")
    check("stopped" in raises(lambda: V.upload(io.BytesIO(b"ab"), {"Content-Length": "5"}, {"pack": ["courier"], "name": ["buy.wav"]})), "a file cut short")
    check("no pack" in raises(lambda: up("../evil", "buy.wav")) and "moments" in raises(lambda: up("courier", "buy.wav", moment="../x")), "no pack or moment of another name")
    check(V.CONFIG.read_bytes() == was and sorted(f.name for f in (V.MASTERS / "courier").iterdir()) == files and not any(V.INCOMING.iterdir()), "nothing kept of any of them")

    # The real maker on real sound files (this PC's Kokoro Python; no voice model is loaded for recordings).
    kokoro = Path(r"E:\Tools\kokoro-venv\Scripts\python.exe")
    if kokoro.is_file():
        import math
        import os
        import struct
        import subprocess
        import wave

        def tone(seconds: float, gain: float, rate: int = 44100, quiet: float = 0.5) -> bytes:
            buf = io.BytesIO()
            with wave.open(buf, "wb") as w:
                w.setnchannels(2); w.setsampwidth(2); w.setframerate(rate)  # noqa: E702
                q = b"\0\0\0\0" * int(rate * quiet)
                w.writeframes(q + b"".join(struct.pack("<hh", *[int(32767 * gain * math.sin(i * 0.05))] * 2) for i in range(int(rate * seconds))) + q)
            return buf.getvalue()
        V._check, V.KOKORO = REAL_CHECK, kokoro
        V.new_pack({"kind": "announcer", "name": "My Voice", "price": 5, "own": True})
        good = up("my_voice", "every arena.wav", tone(0.6, 0.1))
        check(0.5 < good["seconds"] < 0.9, f"a real file is checked, the quiet at its ends not counted ({good['seconds']} s)")
        up("my_voice", "arena 3.wav", tone(0.3, 0.5, 22050))
        up("my_voice", "boss.wav", tone(0.4, 0.05))
        check("no sound" in raises(lambda: up("my_voice", "clear.wav", tone(0.5, 0.0))), "a silent file is refused")
        check("seconds long" in raises(lambda: up("my_voice", "clear.wav", tone(21, 0.2, 8000))), "and one of 21 seconds")
        check("can't be read" in raises(lambda: up("my_voice", "clear.mp3", b"not an mp3 at all")), "and one that is no sound")

        def make() -> tuple[int, str]:
            r = subprocess.run([str(kokoro), str(V.MAKER), "--pack", "my_voice", "--out", str(V.SOUNDS), "--config", str(V.CONFIG), "--masters", str(V.MASTERS)],
                               capture_output=True, text=True, env={**os.environ, **V.KOKORO_ENV}, timeout=300)
            return r.returncode, r.stdout + r.stderr
        code, out = make()
        arenas = sorted(f.stem for f in (V.SOUNDS / "my_voice" / "arena").glob("*.ogg"))
        check(code == 0 and len(arenas) == 41 and "43 made" not in out and "42 made" in out, f"one file for every arena makes each number's, arena 3 its own ({out.strip().splitlines()[-1]})")
        with wave.open(str(V.SOUNDS / "my_voice" / "boss" / "1.wav")) as w:
            peak = max(abs(x) for x in struct.unpack(f"<{w.getnframes()}h", w.readframes(w.getnframes())))
            check((w.getnchannels(), w.getframerate()) == (1, 22050) and 0.85 < peak / 32768 < 0.93 and w.getnframes() / 22050 < 0.6, "a quiet stereo file comes out at the packs' level, mono, trimmed")
        sizes = {s: (V.SOUNDS / "my_voice" / "arena" / f"{s}.wav").stat().st_size for s in ("02", "03", "endless")}
        check(sizes["02"] == sizes["endless"] != sizes["03"], "arena 3 is its own file's")
        v = next(p for p in V.view()["packs"] if p["id"] == "my_voice")
        check(all(t["file"] and not t["stale"] for m in v["moments"] for t in m["takes"]), "the page finds each made and up to date")
        code, out = make()
        check(code == 0 and "0 made, 42 kept" in out, "made again: every file kept")
        cfg_ = V.read_config()
        V.find_pack(cfg_, "my_voice")["recordings"]["boss/1"]["fx"] = "pa"
        V.write_config(cfg_)
        v = next(p for p in V.view()["packs"] if p["id"] == "my_voice")
        check(next(m for m in v["moments"] if m["moment"] == "boss")["takes"][0]["stale"], "another sound: the page says it is not made yet")
        code, out = make()
        check(code == 0 and "1 made, 41 kept" in out, "and only that one is made")
        # The page reads index.json while a pack is made: Windows refuses to replace a file being read, the maker waits.
        stop = threading.Event()

        def reading() -> None:
            while not stop.is_set():
                with open(V.SOUNDS / "index.json", "rb"):
                    time.sleep(0.03)
                time.sleep(0.005)
        reader = threading.Thread(target=reading, daemon=True)
        reader.start()
        shutil.rmtree(V.SOUNDS / "my_voice")
        code, out = make()
        stop.set()
        reader.join()
        check(code == 0 and "42 made" in out, f"made while the page reads its index ({out.strip().splitlines()[-1]})")
        (V.MASTERS / V.find_pack(cfg_, "my_voice")["recordings"]["arena/03"]["file"]).unlink()
        code, out = make()
        check(code == 0 and "stays" in out, "a file gone from core/voices: the one made before stays")
        V._check, V.KOKORO = (lambda path: {"seconds": 1.0}), Path(sys.executable)
    else:
        print("skip the maker itself: Kokoro's Python is not on this PC")

    data, ctype = V.file_bytes("courier/greet/1.wav")
    check(data.startswith(b"RIFF") and ctype == "audio/wav", "a take is served")
    check(bool(V.file_bytes("0123456789ab/bm_fable.wav")[0]), "an option is served")
    check(all(raises(V.file_bytes, bad) for bad in ("../outside.wav", "courier/greet/../../outside.wav", "courier/greet/1.exe", "")),
          "nothing outside the two folders")

    # The desk's routes.
    import bugdesk
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
    bugdesk.CHATS_DIR = TMP / "chats"
    bugdesk.albums_start = lambda: None
    threading.Thread(target=bugdesk.serve, args=(None, port, False), daemon=True).start()
    base = f"http://127.0.0.1:{port}"
    for _ in range(100):
        try:
            urllib.request.urlopen(base + "/api/voices", timeout=2)
            break
        except (urllib.error.URLError, OSError):
            time.sleep(0.1)

    def call(path: str, body: dict | None = None, page: bool = True) -> tuple[int, dict | bytes]:
        head = {"Content-Type": "application/json", **({"X-Bugdesk": "1"} if page else {})}
        req = urllib.request.Request(base + path, data=None if body is None else json.dumps(body).encode(), headers=head,
                                     method="GET" if body is None else "POST")
        try:
            with urllib.request.urlopen(req, timeout=10) as r:
                raw = r.read()
                return r.status, json.loads(raw) if r.headers.get_content_type() == "application/json" else raw
        except urllib.error.HTTPError as e:
            raw = e.read()
            try:
                return e.code, json.loads(raw)
            except ValueError:
                return e.code, raw

    code, j = call("/api/voices")
    check(code == 200 and "kijuju_radio" in [p["id"] for p in j["packs"]], "GET /api/voices")
    code, raw = call("/api/voices/file?f=courier/greet/1.wav")
    check(code == 200 and raw.startswith(b"RIFF"), "GET /api/voices/file")
    code, _ = call("/api/voices/file?f=../outside.wav")
    check(code == 404, "a file outside is a 404")
    before = len(ASKED)
    code, j = call("/api/voices/make", {"pack": "courier"}, page=False)
    check(code == 403 and len(ASKED) == before, "a change without the page's header is refused")
    code, j = call("/api/voices/make", {"pack": "courier"})
    check(code == 200 and j["job"]["kind"] == "voices" and ASKED[-1][:3] == ["pack", "--pack", "courier"], "POST /api/voices/make starts a job")
    code, j = call("/api/voices/line", {"pack": "courier", "moment": "nope", "key": "1", "text": "x"})
    check(code == 400 and "moments" in j["error"], "a refusal comes back as the page's error")
    def send(path: str, data: bytes, page: bool = True) -> tuple[int, dict]:
        req = urllib.request.Request(base + path, data=data, headers={"X-Bugdesk": "1"} if page else {}, method="POST")
        try:
            with urllib.request.urlopen(req, timeout=10) as r:
                return r.status, json.loads(r.read())
        except urllib.error.HTTPError as e:
            raw_ = e.read()
            return e.code, json.loads(raw_) if raw_.startswith(b"{") else {}

    code, j = send("/api/voices/upload?pack=stranger&name=goodbye%20friend.mp3", b"bye")
    check(code == 200 and j["moment"] == "leave" and j["where"] == "Goodbye" and pack_now("stranger")["lines"]["leave"][-1] == "goodbye friend", "POST /api/voices/upload adds the file")
    was = V.CONFIG.read_bytes()
    code, j = send("/api/voices/upload?pack=stranger&name=photo.png", b"x" * 300000)
    check(code == 400 and "not a sound file" in j["error"] and V.CONFIG.read_bytes() == was, "a refusal after the body comes back in words")
    check(send("/api/voices/upload?pack=stranger&name=buy.wav", b"x", page=False)[0] == 403 and V.CONFIG.read_bytes() == was, "nor without the page's header")
    code, raw = call("/voices.js")
    check(code == 200 and b"function renderVoices" in raw, "the page's script is served")
    page = (HERE / "index.html").read_text(encoding="utf-8")
    check('data-view="voices"' in page and "/voices.js" in page and "'voices'" in page, "the page has the Voices view on the roadmap's bar")
finally:
    shutil.rmtree(TMP, ignore_errors=True)

print(f"{len(FAILS)} failed" if FAILS else "all passed")
sys.exit(1 if FAILS else 0)
