"""Rogue Desk's Voices view (voices_desk.py, voices.js; roadmap merchant-x-announcer-voice, 2026-12-20), on a desk of its own.

The module's config, sounds and options folders point at a temporary copy (the real configs/voices.json and build/voices are
not touched); Kokoro is never run (the jobs' runner is replaced by one that records what it was asked). Checks: the config's
own layout says the same as the real file and writes it back unchanged; the view lists every pack and moment with its
takes; a line changed, added and taken out (and the refusals: a pattern without {n}, the last take, an unknown moment); a
pack's voice; a new pack starting from its kind's starter; an option kept as a voice and as a take; the files served only
from the two folders; the desk's routes (the page's header needed to change anything) and the page's Voices button.

    python tools/bugdesk/test_voices_desk.py      prints each check; exit 0 when all pass
"""
from __future__ import annotations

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

    # RE4's Merchant: his own recordings, read-only here.
    re4 = next(p for p in V.view()["packs"] if p["id"] == "re4_merchant")
    check(re4["voice"]["model"] == "files" and [m["moment"] for m in re4["moments"]] == V.MERCHANT_MOMENTS, "RE4's Merchant is listed with his six moments")
    check("recordings" in raises(V.set_line, {"pack": "re4_merchant", "moment": "buy", "key": "1", "text": "Hello."}), "his words can't change")
    check("recordings" in raises(V.make_pack, "re4_merchant"), "nor be made again")
    check("recordings" in raises(V.set_voice, {"pack": "re4_merchant", "voice": "am_onyx"}), "nor his voice")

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
    code, raw = call("/voices.js")
    check(code == 200 and b"function renderVoices" in raw, "the page's script is served")
    page = (HERE / "index.html").read_text(encoding="utf-8")
    check('data-view="voices"' in page and "/voices.js" in page and "'voices'" in page, "the page has the Voices view on the roadmap's bar")
finally:
    shutil.rmtree(TMP, ignore_errors=True)

print(f"{len(FAILS)} failed" if FAILS else "all passed")
sys.exit(1 if FAILS else 0)
