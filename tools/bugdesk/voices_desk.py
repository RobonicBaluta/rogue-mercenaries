"""The Merchant's and the announcer's voices on the desk (roadmap merchant-x-announcer-voice; the user's idea on the
workshop, 2026-12-20: "prepare for me a way to have different options and generate voicelines using AI ... so I can have
them say what we need", and "more merchants and announcers in shop"). The Roadmap's Voices view:

- every pack of configs/voices.json with its lines, each take playable (build/voices, made by scripts/voices/make_voices.py);
- a line made in several voices at once (its options), to hear them side by side and keep one: as a pack's voice, or as a
  take of a pack's moment;
- a pack's lines and voice changed, a new pack (a Merchant or an announcer, sold in the game's SHOP), the pack made again;
- the user's own sound files as lines (2026-12-20: "a way to add myself voices like audio, like we do with albums"): dropped
  on a moment as a new take, on a line in place of its made voice, on a pack (sorted by their names or folders), or a pack
  of recordings alone. They are kept as they came in core/voices/<pack>/ (not in the public repository, as the albums'
  masters are not); configs/voices.json's "recordings" says which take each is heard for; make_voices.py makes the game's
  files from them. One taken out waits in core/voices/.removed/.
- a voice, a moment or a line turned off and on again (2026-12-20: "can I also take out or deactivate existing ones?"): a
  pack's "off" and "off_lines", which the game itself reads, so what is off stays here, its files made, to hear and to turn
  on again. The one everyone begins with goes off with another named in its place ("off": "stranger");
- "Put them in my game": voices.json and the packs' files into this PC's game, to hear a change before the next package.

The voices are Kokoro's own (hexgrad/Kokoro-82M, Apache 2.0, offline on this PC in E:/Tools/kokoro-venv): no actor's voice
is copied. A change to configs/voices.json stays uncommitted in the main checkout and rides in the next package's release
commit, as a desk-made album does; the package takes build/voices' .ogg files.
"""
from __future__ import annotations

import hashlib
import json
import os
import re
import shutil
import subprocess
import threading
import time
from pathlib import Path

import pcs  # its Job and run_job: the jobs here follow the same steps, in a list of their own

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
CONFIG = REPO / "configs" / "voices.json"
SOUNDS = REPO / "build" / "voices"
OPTIONS = REPO / "build" / "voices-options"
MASTERS = REPO / "core" / "voices"  # the recordings as they came: <pack>/<moment>-<10 hex>.<ext>
INCOMING = MASTERS / ".incoming"  # uploads as they arrive (the same drive: they move in, not copy)
REMOVED = MASTERS / ".removed"
AUDIO_TYPES = (".wav", ".mp3", ".m4a", ".flac", ".ogg", ".opus", ".aif", ".aiff")
SOUND_MOST = 30 << 20
TAKES_MOST = 8
LAST_TAKE = "it is the moment's last take: turn the moment off instead, to have nothing said there"
MAKER = REPO / "scripts" / "voices" / "make_voices.py"
KOKORO = Path(r"E:\Tools\kokoro-venv\Scripts\python.exe")
KOKORO_ENV = {"HF_HOME": r"E:\Tools\hf-home", "TMP": r"E:\Tools\tmp", "TEMP": r"E:\Tools\tmp"}

PC = "this PC"
KINDS = ("merchant", "announcer")
MERCHANT_MOMENTS = ["greet", "buy", "sell", "refine", "broke", "leave"]
ANNOUNCER_MOMENTS = ["arena", "combo", "boss", "clear", "won", "over", "rank"]
MOMENT_NAMES = {
    "greet": "Greeting", "buy": "A buy", "sell": "A sale", "refine": "A refine or upgrade", "broke": "Not enough Naira",
    "leave": "Goodbye", "arena": "The arena's number", "combo": "Combo milestones", "boss": "A boss comes", "clear": "Arena clear",
    "won": "Run won", "over": "Run over", "rank": "S and S+ ranks",
}
NUMBERED = ("arena", "combo", "rank")  # a file per number (or letter), not a list of takes
# The words of a file's or folder's name that say which moment it is for, in the order they are looked for ("arena clear" is
# the clear, "arena 5" the arena).
NAMES = {
    "merchant": [("greet", "greet greeting greetings welcome hello enter"), ("broke", "broke short poor nomoney cash"),
                 ("refine", "refine upgrade refined upgraded"), ("sell", "sell selling sale sold"), ("buy", "buy buying bought purchase thank thanks"),
                 ("leave", "leave leaving bye goodbye exit")],
    "announcer": [("boss", "boss warning"), ("clear", "clear cleared"), ("won", "won win victory complete"),
                  ("over", "over lose lost defeat dead gameover"), ("combo", "combo combos chain"), ("rank", "rank ranks rated"),
                  ("arena", "arena arenas round stage")],
}
# Kokoro's English voices: a = American, b = British; f woman, m man.
VOICES = ["af_heart", "af_bella", "af_nicole", "af_sarah", "af_sky", "am_adam", "am_echo", "am_eric", "am_fenrir", "am_liam",
          "am_michael", "am_onyx", "am_puck", "bf_alice", "bf_emma", "bf_isabella", "bf_lily", "bm_daniel", "bm_fable",
          "bm_george", "bm_lewis"]
FX = {"none": "Dry", "room": "A small room", "pa": "A PA in a hall", "radio": "A radio", "arena": "A big hall",
      "machine": "A machine voice"}
# The voice maker's reading of Kokoro's voices (by ear, 2026-12-20): what each leans to, 1-3. A described voice starts
# from the three that match its words best.
TRAITS = {
    "am_onyx": {"deep": 3, "calm": 2}, "bm_lewis": {"deep": 3, "cold": 2}, "bm_george": {"deep": 2, "old": 2, "calm": 2, "cold": 1},
    "am_fenrir": {"deep": 2, "rough": 3}, "am_michael": {"warm": 2}, "am_adam": {"rough": 1}, "am_echo": {"calm": 1},
    "am_eric": {"bright": 1}, "bm_daniel": {"calm": 3, "cold": 1}, "bm_fable": {"warm": 2, "old": 1},
    "am_liam": {"young": 3, "bright": 2}, "am_puck": {"young": 2, "bright": 3, "hype": 2},
    "af_bella": {"warm": 3}, "af_heart": {"warm": 2, "calm": 1}, "af_sarah": {"calm": 1}, "af_sky": {"young": 2, "bright": 2},
    "af_nicole": {"soft": 3, "calm": 2}, "bf_emma": {"calm": 2, "cold": 1}, "bf_isabella": {"warm": 1}, "bf_alice": {"cold": 2},
    "bf_lily": {"young": 2, "bright": 1},
}
# Kokoro's own grades of its voices (its VOICES.md), the tie-break: the better-trained voice first.
QUALITY = ["af_heart", "af_bella", "af_nicole", "bf_emma", "am_fenrir", "am_michael", "am_puck", "af_sarah", "bm_george",
           "bm_fable", "af_sky", "bf_isabella", "bm_lewis", "bm_daniel", "am_onyx", "am_echo", "am_eric", "am_liam", "bf_alice",
           "bf_lily", "am_adam"]
# Words a description may use: (pattern, what it changes, the page's note).
WORDS = [
    (r"wom[ae]n|female|lady|girl|she|her", {"gender": "f"}, "a woman"),
    (r"m[ae]n|male|guy|he|him|gentleman", {"gender": "m"}, "a man"),
    (r"british|english|uk|posh|london", {"accent": "b"}, "British"),
    (r"american|usa?|yank", {"accent": "a"}, "American"),
    (r"deep|low|bass|baritone|heavy|dark|gravelly|gravel", {"trait": "deep", "pitch": -2.0}, "deep: lower"),
    (r"cold|menacing|villain\w*|sinister|evil|threatening|icy|calculating|mastermind|ominous", {"trait": "cold", "pitch": -1.0, "speed": -0.06}, "cold: lower, slower"),
    (r"calm|measured|smooth|quiet|steady|composed", {"trait": "calm", "speed": -0.04}, "calm: slower"),
    (r"warm|friendly|kind|cosy|cozy", {"trait": "warm"}, "warm"),
    (r"rough|raspy|gritty|gruff|growl\w*|hoarse", {"trait": "rough"}, "rough"),
    (r"old|older|elderly|veteran|wise", {"trait": "old", "pitch": -0.5, "speed": -0.04}, "older"),
    (r"young|teen\w*|youthful|kid", {"trait": "young", "pitch": 1.0}, "younger: higher"),
    (r"bright|cheerful|happy|upbeat|chirpy", {"trait": "bright"}, "bright"),
    (r"hype\w*|excited|energetic|loud|shout\w*|sports?|fighting", {"trait": "hype", "speed": 0.1}, "excited: faster"),
    (r"soft|whisper\w*|gentle|breathy", {"trait": "soft"}, "soft"),
    (r"slow|slowly|drawl\w*", {"speed": -0.1}, "slow"),
    (r"fast|quick|quickly|rapid", {"speed": 0.1}, "fast"),
    (r"high|higher|squeaky|high-pitched", {"pitch": 2.0}, "higher"),
    (r"lower", {"pitch": -1.0}, "lower"),
    (r"hall|arena|stadium|cathedral|colosseum|echo\w*", {"fx": "arena"}, "a big hall"),
    (r"pa|speakers?|intercom|loudspeaker|facility|tannoy|announcements?", {"fx": "pa"}, "over a PA"),
    (r"radio|comms|walkie|headset|transmission|hq", {"fx": "radio"}, "on a radio"),
    (r"room|close|intimate|studio", {"fx": "room"}, "a small room"),
    (r"robot\w*|machine|computer|ai|synthetic|android|cyborg|digital|artificial", {"fx": "machine"}, "a machine voice"),
]
ID = re.compile(r"[a-z][a-z0-9_]{1,30}")
COLOUR = re.compile(r"#[0-9A-Fa-f]{6}")
FILE = re.compile(r"(?:[a-z0-9_]{2,31}/[a-z]{3,8}/[A-Za-z0-9_]{1,12}|[0-9a-f]{12}/(?:[a-z]{2}_[a-z]{2,12}|v[1-8]))\.(?:wav|ogg)")

JOBS: dict[str, pcs.Job] = {}
JOBS_LOCK = threading.Lock()
CONFIG_LOCK = threading.Lock()


class VoicesError(Exception):
    pass


def voice_label(v: str) -> str:
    accent = {"a": "American", "b": "British"}.get(v[:1], "")
    who = {"f": "woman", "m": "man"}.get(v[1:2], "")
    return f"{v[3:].capitalize()} ({accent} {who})"


def spec_label(v: dict) -> str:
    """A voice in a line: "60% George + 40% Onyx · speed 0.92 · pitch -2 · A machine voice"."""
    mix = v.get("mix") or {}
    who = " + ".join(f"{w}% {k[3:].capitalize()}" for k, w in mix.items()) if len(mix) >= 2 else voice_label(str(v.get("voice", "")))
    return f"{who} · speed {v.get('speed', 1.0):g} · pitch {v.get('pitch', 0.0):+g} · {FX.get(v.get('fx', 'none'), v.get('fx'))}"


# ------------------------------------------------------------------------------------------------------------ the config

def read_now(path: Path) -> bytes:
    """A file swap() replaces, read while it may be doing so: Windows refuses that instant too."""
    until = time.monotonic() + 5
    while True:
        try:
            return path.read_bytes()
        except PermissionError:
            if time.monotonic() > until:
                raise
            time.sleep(0.01)


def read_config() -> dict:
    try:
        return json.loads(read_now(CONFIG).decode("utf-8"))
    except (OSError, ValueError) as e:
        raise VoicesError(f"configs/voices.json could not be read: {e}") from e


def _one(v) -> str:
    return json.dumps(v, ensure_ascii=False)


def dump_config(cfg: dict) -> str:
    """configs/voices.json in its own layout (a pack's facts on a line, its voice on one, a moment's lines on one)."""
    head = [f"  {_one(k)}: {_one(v)}" for k, v in cfg.items() if k != "packs"]
    packs = []
    facts_of = ("id", "kind", "name", "starter", "price", "color", "off")
    skip = (*facts_of, "recordings", "lines")
    for p in cfg.get("packs", []):
        facts = ", ".join(f"{_one(k)}: {_one(p[k])}" for k in facts_of if k in p)
        rows = [f"      {facts}"]
        rows += [f"      {_one(k)}: {_one(v)}" for k, v in p.items() if k not in skip]
        for block in ("recordings", "lines"):  # a recording a line, a moment a line
            if block in p:
                inside = ",\n".join(f"        {_one(k)}: {_one(v)}" for k, v in p[block].items())
                rows.append(f'      "{block}": ' + ("{\n" + inside + "\n      }" if inside else "{}"))
        packs.append("    {\n" + ",\n".join(rows) + "\n    }")
    return "{\n" + ",\n".join(head + ['  "packs": [\n' + ",\n".join(packs) + "\n  ]"]) + "\n}\n"


def swap(src: Path, dst: Path) -> None:
    """os.replace, waiting for a reader: Windows refuses it (PermissionError) while another request is reading the file."""
    until = time.monotonic() + 5
    while True:
        try:
            return os.replace(src, dst)
        except PermissionError:
            if time.monotonic() > until:
                raise
            time.sleep(0.01)


def write_config(cfg: dict) -> None:
    text = dump_config(cfg)
    if json.loads(text) != cfg:  # the layout never changes what it says
        raise VoicesError("configs/voices.json's layout lost something: not written")
    tmp = CONFIG.with_suffix(".tmp")
    tmp.write_text(text, encoding="utf-8", newline="\n")
    swap(tmp, CONFIG)


def find_pack(cfg: dict, pack: str) -> dict:
    for p in cfg.get("packs", []):
        if p.get("id") == pack:
            return p
    raise VoicesError(f"no pack {pack!r} in configs/voices.json")


def on_packs(cfg: dict, kind: str) -> list[dict]:
    return [p for p in cfg.get("packs", []) if p.get("kind") == kind and not p.get("off")]


def starter_of(cfg: dict, kind: str) -> dict | None:
    """The pack every player begins with: the kind's starter, or while it is off the one in its place (as the game reads
    it, core/common/voices.cpp's ParseCatalog)."""
    first = next((p for p in cfg.get("packs", []) if p.get("kind") == kind and p.get("starter")), None)
    on = on_packs(cfg, kind)
    if first is not None and not first.get("off"):
        return first
    named = next((p for p in on if first is not None and p.get("id") == first["off"]), None)
    return named or next((p for p in on if not p.get("price")), on[0] if on and first is not None else None)


def clean_mix(mix) -> dict:
    """A mix of Kokoro's voices as {voice: whole percent}, the heaviest first, summing to 100; {} for fewer than two."""
    if mix in (None, {}, []):
        return {}
    if not isinstance(mix, dict):
        raise VoicesError("a mix is a list of Kokoro's voices with a weight each")
    kept = {}
    for v, w in mix.items():
        if v not in VOICES:
            raise VoicesError(f"{v!r} is not one of Kokoro's voices")
        try:
            w = float(w)
        except (TypeError, ValueError) as e:
            raise VoicesError("a mix's weights are numbers") from e
        if w > 0:
            kept[v] = w
    if len(kept) > 3:
        raise VoicesError("a mix is at most three voices")
    if len(kept) < 2:
        return {}
    total = sum(kept.values())
    out = {v: max(5, round(w * 100 / total)) for v, w in sorted(kept.items(), key=lambda kv: (-kv[1], VOICES.index(kv[0])))}
    first = next(iter(out))
    out[first] += 100 - sum(out.values())  # whole percents that add up
    return out


def clean_voice(body: dict) -> dict:
    mix = clean_mix(body.get("mix"))
    voice = next(iter(mix)) if mix else str(body.get("voice", ""))  # a mix speaks in its heaviest voice's accent
    if voice not in VOICES:
        raise VoicesError(f"{voice!r} is not one of Kokoro's voices")
    fx = str(body.get("fx", "none"))
    if fx not in FX:
        raise VoicesError(f"{fx!r} is not a sound ({', '.join(FX)})")
    try:
        speed = round(float(body.get("speed", 1.0)), 2)
        pitch = round(float(body.get("pitch", 0.0)), 1)
    except (TypeError, ValueError) as e:
        raise VoicesError("the speed and pitch are numbers") from e
    if not 0.6 <= speed <= 1.6 or not -6.0 <= pitch <= 6.0:
        raise VoicesError("the speed goes from 0.6 to 1.6, the pitch from -6 to +6 semitones")
    out = {"model": "kokoro", "voice": voice}
    if mix:
        out["mix"] = mix
    out.update({"speed": speed, "pitch": pitch, "fx": fx})
    return out


ONES = ["zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "eleven", "twelve", "thirteen",
        "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen"]
TENS = ["", "", "twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety"]


def words(n: int) -> str:
    """A number as the voice says it: scripts/voices/make_voices.py's words(), the same (its index keeps the words, so
    a take is stale only when this differs). test_voices_desk.py checks the two agree."""
    if n < 20:
        return ONES[n]
    if n < 100:
        return TENS[n // 10] + ("" if n % 10 == 0 else "-" + ONES[n % 10])
    rest = n % 100
    return ONES[n // 100] + " hundred" + ("" if rest == 0 else " and " + words(rest))


def clean_text(text: str) -> str:
    text = " ".join(str(text or "").split())
    if len(text) > 160:
        raise VoicesError("a line is at most 160 characters (it is said in the middle of a fight)")
    return text


# ----------------------------------------------------------------------------------------------------------------- the view

def numbers(moment: str, arena_max: int, marks: list[int]) -> list[tuple[str, str]]:
    """What a recording of a numbered moment can be heard for: (its key, the page's name)."""
    if moment == "arena":
        return [("each", "Every arena"), *((f"{n:02d}", f"Arena {n}") for n in range(1, arena_max + 1)), ("endless", f"Past arena {arena_max}")]
    if moment == "combo":
        return [("each", "Every milestone"), *((str(m), f"{m} combo") for m in marks)]
    return [("S", "An S"), ("S_plus", "An S+")] if moment == "rank" else []


def rec_facts(pack: dict, key: str) -> dict | None:
    """A take's recording as the page shows it; "own": it came as a take of its own (not in a made line's place)."""
    r = (pack.get("recordings") or {}).get(key)
    if not isinstance(r, dict):
        return None
    return {"name": r.get("name", ""), "fx": r.get("fx", "none"), "own": recorded(pack) or bool(r.get("own")), "here": (MASTERS / r["file"]).is_file()}


def takes(pack: dict, arena_max: int, marks: list[int], index: dict) -> list[dict]:
    """Each moment of the pack with its lines: what each says, its file (if made) and how its text is kept."""
    pid = pack["id"]
    made = index.get(pid, {})
    recs = pack.get("recordings") or {}
    off = pack.get("off_lines") or []
    out = []
    lines = pack.get("lines") or {}
    for moment in (MERCHANT_MOMENTS if pack.get("kind") == "merchant" else ANNOUNCER_MOMENTS):
        v = lines.get(moment)
        row = {"moment": moment, "name": MOMENT_NAMES.get(moment, moment), "off": moment in off, "edits": [], "takes": []}

        def take(stem: str, text: str, said: str | None = None) -> dict:
            # `text` as the page shows it (digits); `said` as make_voices made it (the numbers in words).
            f = SOUNDS / pid / moment / f"{stem}.wav"
            was = made.get(f"{moment}/{stem}", {})
            key = f"{moment}/{stem}" if f"{moment}/{stem}" in recs or moment not in NUMBERED else f"{moment}/each"
            r = recs.get(key)
            stale = (was.get("file"), was.get("fx", "none")) != (r["file"], r.get("fx", "none")) if r else \
                "file" in was or was.get("text") != (text if said is None else said)
            return {"stem": stem, "key": stem, "text": text, "file": f"{pid}/{moment}/{stem}.wav" if f.is_file() else "",
                    "stale": f.is_file() and stale, "rec": rec_facts(pack, f"{moment}/{stem}")}

        if moment in NUMBERED:
            row["numbers"] = [{"key": k, "label": label} for k, label in numbers(moment, arena_max, marks)]
        if moment in NUMBERED and (recorded(pack) or any(k.startswith(f"{moment}/") for k in recs)):
            # The recordings first: each number's, then the one heard for the rest; the made ones only where none is.
            names = dict(numbers(moment, arena_max, marks))
            mine = [k.split("/", 1)[1] for k in recs if k.startswith(f"{moment}/")]
            for stem in sorted((s for s in mine if s in names), key=list(names).index):
                heard = stem if stem != "each" else next((s for s in names if s != "each" and s not in mine), "each")
                row["takes"].append({**take(heard, names[stem]), "key": stem, "rec": rec_facts(pack, f"{moment}/{stem}")})
        if moment in NUMBERED and recorded(pack):
            pass  # recordings alone: no pattern to say
        elif moment == "arena":
            v = v if isinstance(v, dict) else {}
            row["edits"] = [{"key": "each", "label": "Each arena ({n} is its number)", "text": v.get("each", "")},
                            {"key": "endless", "label": f"Past arena {arena_max}", "text": v.get("endless", "")}]
            for n in (1, 5, 12, arena_max):
                row["takes"].append(take(f"{n:02d}", v.get("each", "").replace("{n}", str(n)), v.get("each", "").replace("{n}", words(n))))
            if v.get("endless"):
                row["takes"].append(take("endless", v["endless"]))
        elif moment == "combo":
            v = v if isinstance(v, dict) else {}
            row["edits"] = [{"key": "each", "label": "Each milestone ({n} is the combo)", "text": v.get("each", "")}]
            row["takes"] += [take(str(m), v.get("each", "").replace("{n}", str(m)), v.get("each", "").replace("{n}", words(m))) for m in marks]
        elif moment == "rank":
            v = v if isinstance(v, dict) else {}
            row["edits"] = [{"key": "S", "label": "An S", "text": v.get("S", "")}, {"key": "S_plus", "label": "An S+", "text": v.get("S_plus", "")}]
            row["takes"] += [take(k, v[k]) for k in ("S", "S_plus") if v.get(k)]
        else:
            v = v if isinstance(v, list) else []
            row["edits"] = [{"key": str(i), "label": f"Take {i}", "text": t} for i, t in enumerate(v, 1)]
            row["takes"] = [take(str(i), t) for i, t in enumerate(v, 1)]
            row["list"] = True
        if moment in NUMBERED:
            row["takes"] = _once(row["takes"], f"{moment}/each" in recs)
            names = dict(numbers(moment, arena_max, marks))
            shown = {t["key"] for t in row["takes"]}
            for stem in names:  # a number turned off is always listed, or nothing here would say why it is silent
                if f"{moment}/{stem}" in off and stem not in shown:
                    row["takes"].append(take(stem, names[stem], made.get(f"{moment}/{stem}", {}).get("text")))
        for t in row["takes"]:
            t["off"] = f"{moment}/{t['key']}" in off
        out.append(row)
    return out


def _once(rows: list[dict], each: bool) -> list[dict]:
    """A numbered moment's rows: a number shown once (its recording before its made line), no made line when one recording
    is heard for every number."""
    seen, out = set(), []
    for t in rows:
        if t["key"] in seen or (each and t["rec"] is None):
            continue
        seen.add(t["key"])
        out.append(t)
    return out


def _game_file(a: Path, b: Path) -> bool:
    """The game's copy `b` is the file `a`: the same size and time, or the same bytes."""
    try:
        x, y = a.stat(), b.stat()
    except OSError:
        return False
    return x.st_size == y.st_size and (int(x.st_mtime) == int(y.st_mtime) or a.read_bytes() == b.read_bytes())


def _for_game(cfg: dict, game: Path) -> list[tuple[Path, Path]]:
    """Each pack's .ogg files, those turned off too (the game skips them by voices.json), and where the game has them."""
    sounds = game / "RogueMercenaries" / "sounds" / "voices"
    return [(f, sounds / f.relative_to(SOUNDS)) for p in cfg.get("packs", []) for f in sorted((SOUNDS / p["id"]).glob("*/*.ogg"))]


def in_game(cfg: dict, game: Path | None) -> str:
    """This PC's game has these voices ("same"), others ("differs"), or it was not found ("")."""
    if game is None:
        return ""
    try:
        has = json.loads((game / "RogueMercenaries" / "configs" / "voices.json").read_text(encoding="utf-8-sig"))
    except (OSError, ValueError):
        return "differs"
    return "same" if has == cfg and all(_game_file(a, b) for a, b in _for_game(cfg, game)) else "differs"


def to_game(game: Path | None, running: bool) -> dict:
    """configs/voices.json and the packs' files into this PC's game (closed), the voices.json it had kept beside it once."""
    if game is None:
        raise VoicesError("Resident Evil 5 with Rogue Mercenaries was not found in Steam's library folders")
    if running:
        raise VoicesError("close Resident Evil 5 first: the game reads the voices as it starts")
    with JOBS_LOCK:
        if busy := [j for j in JOBS.values() if j.state == "running"]:
            raise VoicesError(f"still {busy[0].label}: put them in your game once that is done")
    with CONFIG_LOCK:
        raw = read_now(CONFIG)
        copied = 0
        for src, dst in _for_game(json.loads(raw.decode("utf-8")), game):
            if not _game_file(src, dst):
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(src, dst)
                copied += 1
        config = game / "RogueMercenaries" / "configs" / "voices.json"
        kept = config.with_name("voices.json.before-desk")
        if config.is_file() and not kept.exists():
            shutil.copy2(config, kept)
        config.parent.mkdir(parents=True, exist_ok=True)
        config.write_bytes(raw)
    return {"copied": copied}


def view(game: Path | None = None) -> dict:
    cfg = read_config()
    shipped = shipped_ids()
    try:
        index = json.loads(read_now(SOUNDS / "index.json").decode("utf-8"))
    except (OSError, ValueError):
        index = {}
    arena_max = int(cfg.get("arena_max", 40))
    marks = [int(m) for m in cfg.get("combo_marks", [10, 25, 50, 100])]
    packs = []
    begins = {kind: starter_of(cfg, kind) for kind in KINDS}
    for p in cfg.get("packs", []):
        first = begins.get(p.get("kind")) is p
        away = next((x for x in cfg["packs"] if x.get("kind") == p.get("kind") and x.get("starter") and x.get("off")), None)
        packs.append({"off": bool(p.get("off")), "stands_for": away.get("name", "") if first and away is not None else "",
                      "last": on_packs(cfg, p.get("kind")) == [p],
                      "id": p["id"], "kind": p.get("kind"), "name": p.get("name"), "who": p.get("who", ""), "color": p.get("color", ""),
                      "price": p.get("price", 0), "starter": first, "voice": p.get("voice") or {},
                      "own": recorded(p), "removable": not p.get("starter") and not first and p["id"] not in shipped,
                      "moments": takes(p, arena_max, marks, index)})
    sets = []
    if OPTIONS.is_dir():
        for d in sorted((d for d in OPTIONS.iterdir() if d.is_dir()), key=lambda d: d.stat().st_mtime, reverse=True)[:8]:
            try:
                facts = json.loads((d / "made.json").read_text(encoding="utf-8"))
            except (OSError, ValueError):
                continue
            if facts.get("specs"):
                facts["files"] = [{"voice": k, "file": f"{d.name}/{k}.wav", "spec": v, "label": spec_label(v)}
                                  for k, v in facts["specs"].items() if (d / f"{k}.wav").is_file()]
            else:
                facts["files"] = [{"voice": v, "file": f"{d.name}/{v}.wav", "label": voice_label(v)}
                                  for v in facts.get("voices", []) if (d / f"{v}.wav").is_file()]
            sets.append(facts)
    return {"packs": packs, "voices": [{"id": v, "label": voice_label(v)} for v in VOICES], "fx": FX, "options": sets,
            "jobs": jobs_view(), "ready": KOKORO.is_file(), "arena_max": arena_max, "types": list(AUDIO_TYPES), "most": SOUND_MOST, "switches": True,
            "game": in_game(cfg, game)}


def file_bytes(rel: str) -> tuple[bytes, str]:
    """A take (build/voices/<pack>/<moment>/<stem>) or an option (build/voices-options/<set>/<voice>)."""
    if not FILE.fullmatch(rel or ""):
        raise VoicesError("no such voice file")
    root = OPTIONS if re.match(r"[0-9a-f]{12}/", rel) else SOUNDS
    f = root / rel
    if not f.is_file():
        raise VoicesError("no such voice file")
    return read_now(f), "audio/ogg" if rel.endswith(".ogg") else "audio/wav"


# ------------------------------------------------------------------------------------------------------------------ the jobs

def jobs_view() -> list[dict]:
    with JOBS_LOCK:
        keep = [j for j in JOBS.values() if j.state == "running" or time.time() - j.ended < 900]
    return [j.public() for j in sorted(keep, key=lambda j: j.started, reverse=True)]


def _idle() -> None:
    """Refuses before anything is written when a job runs or Kokoro is missing (a change saved, or an options folder
    made, with no job after it would sit there unmade)."""
    if not KOKORO.is_file():
        raise VoicesError(f"Kokoro is not set up on this PC ({KOKORO} is missing)")
    with JOBS_LOCK:
        if running := [j for j in JOBS.values() if j.state == "running"]:
            raise VoicesError(f"busy: {running[0].label}")


def _start(kind: str, label: str, args: list[str], after=None) -> pcs.Job:
    """make_voices.py with Kokoro's Python, one at a time (the model takes a few GB): its lines are the job's steps."""
    if not KOKORO.is_file():
        raise VoicesError(f"Kokoro is not set up on this PC ({KOKORO} is missing)")
    with JOBS_LOCK:
        if running := [j for j in JOBS.values() if j.state == "running"]:
            raise VoicesError(f"busy: {running[0].label}")
        job = pcs.Job(PC, "voices", kind, label)
        JOBS[job.id] = job

    def run(job: pcs.Job) -> dict:
        env = {**os.environ, **KOKORO_ENV}
        proc = subprocess.Popen([str(KOKORO), str(MAKER), *args], cwd=str(REPO), env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                text=True, encoding="utf-8", errors="replace", creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        lines = []
        for line in proc.stdout:
            line = line.rstrip()
            if line:
                lines.append(line)
                job.step = line[:240]
        if proc.wait() != 0:
            raise pcs.PcError(next((ln for ln in reversed(lines) if "Error" in ln), lines[-1] if lines else "make_voices.py failed"))
        result = {"lines": lines[-8:]}
        if after is not None:
            result.update(after() or {})
        return result

    threading.Thread(target=pcs.run_job, args=(job, run), daemon=True, name=f"voices-{kind}").start()
    return job


def recorded(p: dict) -> bool:
    """A pack of recordings alone (RE4's Merchant, one of the user's own files: "model": "files"), none made by Kokoro."""
    return (p.get("voice") or {}).get("model", "kokoro") != "kokoro"


def make_pack(pack: str) -> pcs.Job:
    p = find_pack(read_config(), pack)
    return _start("pack", f"making {p.get('name') or pack}'s lines",
                  ["--pack", pack, "--out", str(SOUNDS), "--config", str(CONFIG), "--masters", str(MASTERS)])


def make_options(body: dict) -> pcs.Job:
    """One line in several voices (at most 8), with one speed, pitch and sound: build/voices-options/<set>/<voice>.wav."""
    text = clean_text(body.get("text", ""))
    if not text:
        raise VoicesError("write the line first")
    voices = [v for v in body.get("voices", []) if v in VOICES][:8]
    if not voices:
        raise VoicesError("pick a voice or more")
    recipe = clean_voice({**body, "voice": voices[0]})
    _idle()
    name, to = _new_set()
    (to / "made.json").write_text(json.dumps({"set": name, "text": text, "voices": voices, "speed": recipe["speed"], "pitch": recipe["pitch"],
                                              "fx": recipe["fx"], "at": time.time()}, ensure_ascii=False), encoding="utf-8")
    try:
        return _start("options", f"\"{text[:40]}\" in {len(voices)} voice{'s' if len(voices) > 1 else ''}",
                      ["--options", text, "--voices", ",".join(voices), "--speed", str(recipe["speed"]), "--pitch", str(recipe["pitch"]),
                       "--fx", recipe["fx"], "--to", str(to)], after=lambda: {"set": name})
    except VoicesError:
        shutil.rmtree(to, ignore_errors=True)  # no job: no empty set left on the page
        raise


# ------------------------------------------------------------------------------------------------------------ the voice maker

def describe(words: str) -> tuple[dict, list[str]]:
    """A voice from a few words ("a deep, cold British man over a facility PA"): the three of Kokoro's voices that match
    them best, mixed 55/30/15, with the pitch, speed and sound the words ask for. Returns the voice and what was read."""
    text = words.lower()
    want: dict = {"traits": []}
    read: list[str] = []
    pitch, speed, fx = 0.0, 1.0, "none"
    for pattern, does, note in WORDS:
        if not re.search(rf"\b(?:{pattern})\b", text):
            continue
        if "gender" in does and "gender" in want:
            continue  # the first one named
        if "accent" in does and "accent" in want:
            continue
        for k, v in does.items():
            if k == "trait":
                want["traits"].append(v)
            elif k == "pitch":
                pitch += v
            elif k == "speed":
                speed += v
            elif k == "fx":
                fx = v if fx == "none" else fx  # the first place named
            else:
                want[k] = v
        read.append(note)
    if not read:
        raise VoicesError("no words the voice maker knows: try deep, cold, calm, warm, rough, old, young, bright, excited, "
                          "British, American, a man or a woman, slow or fast, a hall, a PA, a radio, a machine")

    def score(v: str) -> tuple:
        gender_ok = "gender" not in want or v[1] == want["gender"]
        s = (3 if want.get("accent") == v[0] else 0) + sum(TRAITS.get(v, {}).get(t, 0) for t in want["traits"])
        return (gender_ok, s, -QUALITY.index(v))
    ranked = sorted(VOICES, key=score, reverse=True)
    if "gender" not in want:
        ranked = [v for v in ranked if v[1] == ranked[0][1]]  # one gender in a mix
    top = ranked[:3]
    voice = clean_voice({"mix": dict(zip(top, (55, 30, 15))), "speed": max(0.6, min(1.6, round(speed / 0.02) * 0.02)),
                         "pitch": max(-6.0, min(6.0, round(pitch * 2) / 2)), "fx": fx})
    return voice, read


def variations(base: dict, count: int, seed: int) -> list[dict]:
    """The base and count-1 voices near it: the mix's weights moved, sometimes its lightest voice swapped (or a third
    added) for another of the same gender, the pitch within a semitone, the speed within 0.04. The sound stays."""
    import random
    rng = random.Random(seed)
    out = [base]
    mix0 = base.get("mix") or {base["voice"]: 100}
    gender = base["voice"][1]
    tries = 0
    while len(out) < count and tries < 200:
        tries += 1
        mix = {v: w * rng.uniform(0.6, 1.5) for v, w in mix0.items()}
        others = [v for v in VOICES if v[1] == gender and v not in mix]
        if others and (len(mix) < 2 or rng.random() < 0.5):
            if len(mix) >= 3:
                del mix[min(mix, key=mix.get)]
            mix[rng.choice(others)] = rng.uniform(15, 35)
        v = clean_voice({"mix": mix, "voice": base["voice"], "fx": base["fx"],
                         "speed": max(0.6, min(1.6, round((base["speed"] + rng.choice([-0.04, -0.02, 0.0, 0.02, 0.04])) / 0.02) * 0.02)),
                         "pitch": max(-6.0, min(6.0, base["pitch"] + rng.choice([-1.0, -0.5, 0.0, 0.5, 1.0])))})
        if v not in out:
            out.append(v)
    return out


def _new_set() -> tuple[str, Path]:
    """A new options folder (build/voices-options/<12 hex>); the last dozen kept."""
    import uuid
    OPTIONS.mkdir(parents=True, exist_ok=True)
    for old in sorted((d for d in OPTIONS.iterdir() if d.is_dir()), key=lambda d: d.stat().st_mtime, reverse=True)[12:]:
        shutil.rmtree(old, ignore_errors=True)
    name = uuid.uuid4().hex[:12]
    to = OPTIONS / name
    to.mkdir()
    return name, to


def make_designs(body: dict) -> pcs.Job:
    """The voice maker: one line in up to 8 made voices, from a description ("describe") or around a voice ("base", a
    mix or one of Kokoro's), each a file to hear and keep: build/voices-options/<set>/v1..v8.wav."""
    text = clean_text(body.get("text", ""))
    if not text:
        raise VoicesError("write the line they should say first")
    try:
        count = max(1, min(8, int(body.get("count", 6))))
    except (TypeError, ValueError) as e:
        raise VoicesError("how many voices is a number (1 to 8)") from e
    words = " ".join(str(body.get("describe", "")).split())[:200]
    read: list[str] = []
    if body.get("base"):
        base = clean_voice(body["base"])
    elif words:
        base, read = describe(words)
    else:
        raise VoicesError("describe the voice, or set a mix, first")
    specs = {f"v{i + 1}": v for i, v in enumerate(variations(base, count, int(time.time() * 1000) & 0x7FFFFFFF))}
    _idle()
    name, to = _new_set()
    (to / "specs.json").write_text(json.dumps(specs), encoding="utf-8")
    (to / "made.json").write_text(json.dumps({"set": name, "kind": "designs", "text": text, "describe": words, "read": read,
                                              "specs": specs, "at": time.time()}, ensure_ascii=False), encoding="utf-8")
    label = f"{len(specs)} voice{'s' if len(specs) > 1 else ''} for \"{text[:40]}\""
    try:
        return _start("designs", label, ["--options", text, "--specs", str(to / "specs.json"), "--to", str(to)],
                      after=lambda: {"set": name})
    except VoicesError:
        shutil.rmtree(to, ignore_errors=True)
        raise


# ------------------------------------------------------------------------------------------------------------ the changes

def set_voice(body: dict) -> pcs.Job:
    """A pack's voice (Kokoro's voice, speed, pitch, sound), then the pack made again."""
    pack = str(body.get("pack", ""))
    _idle()
    with CONFIG_LOCK:
        cfg = read_config()
        p = find_pack(cfg, pack)
        if recorded(p):
            raise VoicesError(f"{pack}'s lines are recordings, not made here: it has no made voice to change")
        p["voice"] = clean_voice(body)
        write_config(cfg)
    return make_pack(pack)


def _same_line(p: dict, moment: str, key: str, body: dict) -> None:
    """The line the page showed ("was") is still take `key`: takes are told by their number, and a page read before
    another line was taken out (a second tab, a phone left open) would change the one after it."""
    if "was" not in body or moment in NUMBERED or not key.isdigit():
        return
    takes_ = (p.get("lines") or {}).get(moment) or []
    if not 1 <= int(key) <= len(takes_) or takes_[int(key) - 1] != body["was"]:
        raise VoicesError("that line has changed since this page was read: nothing done. It is read again now")


def set_line(body: dict) -> pcs.Job | None:
    """A moment's line: a take's text ("1", "2"...; "new" adds one; empty text takes it out), the arena's and combo's
    patterns ("each", "endless"), a rank's ("S", "S_plus"). `make`: the pack made again after it."""
    pack, moment, key = str(body.get("pack", "")), str(body.get("moment", "")), str(body.get("key", ""))
    text = clean_text(body.get("text", ""))
    gone = ""
    if body.get("make", True):
        _idle()
    with CONFIG_LOCK:
        cfg = read_config()
        p = find_pack(cfg, pack)
        moments = MERCHANT_MOMENTS if p.get("kind") == "merchant" else ANNOUNCER_MOMENTS
        if moment not in moments:
            raise VoicesError(f"{moment!r} is not one of a {p.get('kind')}'s moments")
        _same_line(p, moment, key, body)
        lines = p.setdefault("lines", {})
        if recorded(p) and (moment in NUMBERED or key == "new"):
            raise VoicesError(f"{p.get('name') or pack}'s lines are recordings: add a sound file")
        if moment in NUMBERED:
            allowed = {"arena": ("each", "endless"), "combo": ("each",), "rank": ("S", "S_plus")}[moment]
            if key not in allowed:
                raise VoicesError(f"{moment}'s lines are {', '.join(allowed)}")
            if key == "each" and "{n}" not in text:
                raise VoicesError("the pattern needs {n} where the number is said")
            block = lines.setdefault(moment, {})
            if text:
                block[key] = text
            elif key == "each":
                raise VoicesError("the pattern cannot be empty")
            else:
                block.pop(key, None)
        else:
            takes_ = lines.setdefault(moment, [])
            if key == "new":
                if not text:
                    raise VoicesError("write the new take first")
                if len(takes_) >= TAKES_MOST:
                    raise VoicesError(f"at most {TAKES_MOST} takes a moment")
                takes_.append(text)
            elif key.isdigit() and 1 <= int(key) <= len(takes_):
                if text:
                    takes_[int(key) - 1] = text
                elif len(takes_) == 1 and not recorded(p):
                    raise VoicesError(LAST_TAKE)
                else:
                    gone = _take_out(p, moment, int(key))
            else:
                raise VoicesError(f"{moment} has no take {key}")
        write_config(cfg)
        _retire(cfg, gone)
    return make_pack(pack) if body.get("make", True) else None


# ------------------------------------------------------------------------------------------------------- the user's own files

def _take_out(p: dict, moment: str, n: int) -> str:
    """A list moment's take `n` out of the pack: the recordings after it move down with their lines. Its own recording's
    file, or ""."""
    del p["lines"][moment][n - 1]
    recs, gone = {}, ""
    for key, r in (p.get("recordings") or {}).items():
        m, _, stem = key.partition("/")
        if m == moment and stem.isdigit():
            if int(stem) == n:
                gone = r["file"]
                continue
            if int(stem) > n:
                key = f"{moment}/{int(stem) - 1}"
        recs[key] = r
    _set_recordings(p, recs)
    off = []  # and those turned off with them
    for key in p.get("off_lines") or []:
        m, _, stem = key.partition("/")
        if m == moment and stem.isdigit():
            if int(stem) == n:
                continue
            if int(stem) > n:
                key = f"{moment}/{int(stem) - 1}"
        off.append(key)
    _set_off(p, off)
    return gone


def _set_off(p: dict, off: list[str]) -> None:
    """The pack's moments and takes turned off, in the moments' order; none: nothing said of it."""
    order = [*MERCHANT_MOMENTS, *ANNOUNCER_MOMENTS]

    def place(key: str) -> tuple:
        m, _, stem = key.partition("/")
        return order.index(m) if m in order else 99, int(stem) if stem.isdigit() else (0 if not stem else 999), stem
    if off:
        p["off_lines"] = sorted(set(off), key=place)
    else:
        p.pop("off_lines", None)


def _set_recordings(p: dict, recs: dict) -> None:
    if recs or recorded(p):
        p["recordings"] = recs
    else:
        p.pop("recordings", None)


def _retire(cfg: dict, file: str) -> None:
    """A recording no take uses any more moves to core/voices/.removed/ (never deleted here)."""
    if not file or any(r.get("file") == file for p in cfg.get("packs", []) for r in (p.get("recordings") or {}).values()):
        return
    src = MASTERS / file
    if src.is_file():
        REMOVED.mkdir(parents=True, exist_ok=True)
        swap(src, REMOVED / f"{time.strftime('%Y%m%d-%H%M%S')}-{src.parent.name}-{src.name}")


def _words_of(name: str) -> list[str]:
    return re.findall(r"[a-z]+|\d+", name.lower())


def guess_moment(kind: str, path: str) -> str:
    """The moment a file's folder or name says ("buy/thanks.mp3", "arena 05.wav", "boss.ogg"), or ""."""
    parts = [x for x in path.replace("\\", "/").split("/") if x]
    if not parts:
        return ""
    for part in [*reversed(parts[:-1]), Path(parts[-1]).stem]:  # its folder first, then its own name
        words_ = set(_words_of(part))
        for moment, names in NAMES.get(kind, []):
            if words_ & set(names.split()):
                return moment
    return ""


def guess_number(moment: str, name: str, arena_max: int, marks: list[int]) -> str:
    """Which number of a numbered moment a file's name says ("arena 5.wav": "05", "S+.mp3": "S_plus"), or ""."""
    stem = Path(name).stem.lower()
    words_ = _words_of(stem)
    if moment == "rank":
        if re.search(r"(?<![a-z])s\s*(?:\+|[ _-]?plus)", stem):
            return "S_plus"
        return "S" if "s" in words_ else ""
    if moment == "arena" and "endless" in words_:
        return "endless"
    n = next((int(w) for w in words_ if w.isdigit()), None)
    if n is None:
        return "each" if {"each", "every", "any", "all"} & set(words_) else ""
    if moment == "arena":
        return f"{n:02d}" if 1 <= n <= arena_max else ""
    return str(n) if n in marks else ""


def _check(path: Path) -> dict:
    """The sound file as make_voices.py reads it: its length, or why it can't be a line."""
    try:
        r = subprocess.run([str(KOKORO), str(MAKER), "--check", str(path)], cwd=str(REPO), env={**os.environ, **KOKORO_ENV}, timeout=120,
                           capture_output=True, text=True, encoding="utf-8", errors="replace", creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
        facts = json.loads(r.stdout.strip().splitlines()[-1])
    except (OSError, ValueError, IndexError, subprocess.TimeoutExpired) as e:
        raise VoicesError("the sound file could not be checked") from e
    if facts.get("error"):
        raise VoicesError(facts["error"])
    return facts


def upload(stream, headers, q: dict) -> dict:
    """POST /api/voices/upload?pack=ID&name=FILE[&path=REL][&moment=M][&key=K], the file as the body, from whichever PC or
    phone the page is open on. No moment: the file's folder or name says it. A list moment: a new take, or in the place of
    take `key`; a numbered one: for number `key`, or the one its name says. The page makes the pack's lines after its last
    file (a sound file added while a job runs waits for the next one)."""
    arg = lambda k: str((q.get(k) or [""])[0])  # noqa: E731
    name = Path(arg("name").replace("\\", "/")).name
    ext = Path(name).suffix.lower()
    try:
        n = int(headers.get("Content-Length") or -1)
    except ValueError:
        n = -1
    if n < 0:
        raise VoicesError("the upload has no length")
    if n > SOUND_MOST:
        raise VoicesError(f"{name}: {n / 1048576:.0f} MB, over the {SOUND_MOST >> 20} MB a line may be")
    INCOMING.mkdir(parents=True, exist_ok=True)
    if shutil.disk_usage(INCOMING).free < n + (512 << 20):
        raise VoicesError(f"{name}: the desk's PC is short of disk space")
    tmp = INCOMING / f"{os.urandom(8).hex()}{ext if ext in AUDIO_TYPES else '.bin'}"
    try:
        digest = hashlib.sha1()
        with open(tmp, "wb") as fh:  # the whole body first: a refusal before it is read drops the page's connection
            left = n
            while left > 0:
                chunk = stream.read(min(1 << 20, left))
                if not chunk:
                    raise VoicesError(f"{name}: the upload stopped before its end")
                fh.write(chunk)
                digest.update(chunk)
                left -= len(chunk)
        if ext not in AUDIO_TYPES:
            raise VoicesError(f"{name or 'That file'}: not a sound file ({' '.join(AUDIO_TYPES)})")
        if not KOKORO.is_file():
            raise VoicesError(f"Kokoro's Python is not set up on this PC ({KOKORO} is missing): it makes the game's files")
        _place(read_config(), arg("pack"), arg("moment"), arg("key"), arg("path") or name, name)  # refused before the check
        try:
            seconds = _check(tmp).get("seconds", 0)
        except VoicesError as e:
            raise VoicesError(f"{name}: {e}") from e
        with CONFIG_LOCK:
            cfg = read_config()
            p, moment, key = _place(cfg, arg("pack"), arg("moment"), arg("key"), arg("path") or name, name)
            if arg("key") and "was" in q:
                _same_line(p, moment, key, {"was": arg("was")})
            file = f"{p['id']}/{moment}-{digest.hexdigest()[:10]}{ext}"
            (MASTERS / p["id"]).mkdir(parents=True, exist_ok=True)
            swap(tmp, MASTERS / file)
            says = clean_text(re.sub(r"[_\s]+", " ", Path(name).stem)[:160])
            recs = dict(p.get("recordings") or {})
            was = recs.get(f"{moment}/{key}") or {}
            rec = {"file": file, "name": name[:120], "fx": was.get("fx", "none")}
            if moment not in NUMBERED:
                list_ = p.setdefault("lines", {}).setdefault(moment, [])
                if int(key) > len(list_):
                    list_.append(says)
                    rec["own"] = True
                elif was.get("own") or recorded(p):
                    list_[int(key) - 1] = says
                    rec["own"] = True
            recs[f"{moment}/{key}"] = rec
            _set_recordings(p, recs)
            write_config(cfg)
            _retire(cfg, was.get("file", ""))
    finally:
        tmp.unlink(missing_ok=True)
    return {"pack": p["id"], "moment": moment, "key": key, "name": name, "seconds": seconds,
            "where": f"{MOMENT_NAMES[moment]}{'' if moment not in NUMBERED else ' (' + dict(numbers(moment, 99, _marks(cfg))).get(key, key) + ')'}"
                     f"{', which is off' if {moment, f'{moment}/{key}'} & set(p.get('off_lines') or []) else ''}"}


def _marks(cfg: dict) -> list[int]:
    return [int(m) for m in cfg.get("combo_marks", [10, 25, 50, 100])]


def _place(cfg: dict, pack: str, moment: str, key: str, path: str, name: str) -> tuple[dict, str, str]:
    """Where an uploaded file goes: its pack, its moment and the take (a list moment's number, a numbered one's key)."""
    p = find_pack(cfg, pack)
    moments = MERCHANT_MOMENTS if p.get("kind") == "merchant" else ANNOUNCER_MOMENTS
    moment = moment or guess_moment(str(p.get("kind")), path)
    if not moment:
        raise VoicesError(f"{name}: nothing in its name says when it is heard. Drop it on the moment itself, or name it after one ({', '.join(moments)})")
    if moment not in moments:
        raise VoicesError(f"{moment!r} is not one of a {p.get('kind')}'s moments")
    if moment in NUMBERED:
        arena_max, marks = int(cfg.get("arena_max", 40)), _marks(cfg)
        key = key or guess_number(moment, name, arena_max, marks)
        if key not in dict(numbers(moment, arena_max, marks)):
            which = {"arena": f"which arena (1 to {arena_max}, \"endless\" or \"every\")", "combo": f"which milestone ({', '.join(map(str, marks))} or \"every\")",
                     "rank": "S or S+"}[moment]
            raise VoicesError(f"{name}: say {which}: pick it beside Add audio, or put it in the file's name")
        return p, moment, key
    have = len((p.get("lines") or {}).get(moment) or [])
    if key and key != "new":
        if not key.isdigit() or not 1 <= int(key) <= have:
            raise VoicesError(f"{moment} has no take {key}")
        return p, moment, str(int(key))
    if have >= TAKES_MOST:
        raise VoicesError(f"{name}: {MOMENT_NAMES[moment]} has {TAKES_MOST} takes already")
    return p, moment, str(have + 1)


def set_recording(body: dict) -> pcs.Job:
    """A recording's sound ("fx"), or the recording taken out ("remove"): a made line goes back to its voice, a take that
    came as a recording goes with it."""
    pack, moment, key = str(body.get("pack", "")), str(body.get("moment", "")), str(body.get("key", ""))
    _idle()
    with CONFIG_LOCK:
        cfg = read_config()
        p = find_pack(cfg, pack)
        recs = dict(p.get("recordings") or {})
        rec = recs.get(f"{moment}/{key}")
        if rec is None:
            raise VoicesError("no recording there")
        _same_line(p, moment, key, body)
        gone = ""
        if body.get("remove"):
            if moment not in NUMBERED and (recorded(p) or rec.get("own")):
                if len(p["lines"][moment]) == 1 and not recorded(p):
                    raise VoicesError(LAST_TAKE)
                gone = _take_out(p, moment, int(key))
            else:
                gone = recs.pop(f"{moment}/{key}")["file"]
                _set_recordings(p, recs)
        else:
            fx = str(body.get("fx", "none"))
            if fx not in FX:
                raise VoicesError(f"{fx!r} is not a sound ({', '.join(FX)})")
            recs[f"{moment}/{key}"] = {**rec, "fx": fx}
            _set_recordings(p, recs)
        write_config(cfg)
        _retire(cfg, gone)
    return make_pack(pack)


# ---------------------------------------------------------------------------------------------------------------- on and off

def switch_line(body: dict) -> None:
    """A moment ("key" empty), or one of its takes or numbers, off or on again: its words and files stay, the game says
    nothing there (no words on the HUD either). Nothing is made again."""
    pack, moment, key = str(body.get("pack", "")), str(body.get("moment", "")), str(body.get("key", ""))
    with CONFIG_LOCK:
        cfg = read_config()
        p = find_pack(cfg, pack)
        if moment not in (MERCHANT_MOMENTS if p.get("kind") == "merchant" else ANNOUNCER_MOMENTS):
            raise VoicesError(f"{moment!r} is not one of a {p.get('kind')}'s moments")
        _same_line(p, moment, key, body)
        line = f"{moment}/{key}" if key else moment
        off = [k for k in p.get("off_lines") or [] if k != line]
        if body.get("off"):
            if key and moment in NUMBERED:
                known = key != "each" and key in dict(numbers(moment, int(cfg.get("arena_max", 40)), _marks(cfg)))
            else:
                known = not key or (key.isdigit() and key == str(int(key)) and 1 <= int(key) <= len((p.get("lines") or {}).get(moment) or []))
            if not known:
                raise VoicesError(f"{moment} has no {key}")
            off.append(line)
        _set_off(p, off)
        write_config(cfg)


def switch_pack(body: dict) -> None:
    """A voice out of the game's SHOP, or back in it. Players who bought it keep it in their save: while it is off they hear
    the one everyone begins with, and they have it again when it is on. That one goes off only with another in its place
    ("instead"), everyone's and free meanwhile; turned on again it has its place back, and the other its price."""
    with CONFIG_LOCK:
        cfg = read_config()
        p = find_pack(cfg, str(body.get("pack", "")))
        kind, name = p.get("kind"), p.get("name") or p["id"]
        if not body.get("off"):
            p.pop("off", None)
            return write_config(cfg)
        if p.get("off"):
            return None
        others = [x for x in on_packs(cfg, kind) if x is not p]
        if not others:
            raise VoicesError(f"{name} is the last {kind} on: one stays (a player turns the {kind}'s voice off in MOD SETTINGS)")
        if starter_of(cfg, kind) is p:
            instead = next((x for x in others if x["id"] == body.get("instead")), None)
            if instead is None:
                raise VoicesError(f"everyone begins with {name}: pick who takes its place")
            p["off"] = True
            first = next((x for x in cfg["packs"] if x.get("kind") == kind and x.get("starter")), p)  # p, or the one p stood in for
            first["starter"], first["off"] = True, instead["id"]
        else:
            p["off"] = True
        return write_config(cfg)


_shipped: dict = {"at": 0.0, "ids": None}


def shipped_ids() -> set[str]:
    """The packs of the committed configs/voices.json: players may own them, so the page never takes one out."""
    if _shipped["ids"] is None or time.time() - _shipped["at"] > 60:
        try:
            r = subprocess.run(["git", "show", "HEAD:configs/voices.json"], cwd=str(REPO), capture_output=True, timeout=20,
                               creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
            ids = {p["id"] for p in json.loads(r.stdout.decode("utf-8"))["packs"]}
        except (OSError, ValueError, KeyError, subprocess.TimeoutExpired):
            ids = {p["id"] for p in read_config().get("packs", [])}  # not known: none can go
        _shipped.update(at=time.time(), ids=ids)
    return _shipped["ids"]


def remove_pack(body: dict) -> None:
    """A pack made here and in no version yet, taken out: its recordings to core/voices/.removed/, its made files gone."""
    _idle()
    with CONFIG_LOCK:
        cfg = read_config()
        p = find_pack(cfg, str(body.get("pack", "")))
        if p.get("starter") or p["id"] in shipped_ids():
            raise VoicesError(f"{p.get('name')} is in the game already: players may have bought it. Turn it off instead")
        if starter_of(cfg, p.get("kind")) is p:
            raise VoicesError(f"everyone begins with {p.get('name')} now: turn it off first, with another in its place")
        cfg["packs"] = [x for x in cfg["packs"] if x is not p]
        write_config(cfg)
        for r in (p.get("recordings") or {}).values():
            _retire(cfg, r.get("file", ""))
        shutil.rmtree(SOUNDS / p["id"], ignore_errors=True)


def new_pack(body: dict) -> pcs.Job | None:
    """A new Merchant or announcer for the SHOP: its name, who it is, price, colour and voice; its lines start as the
    starter's of its kind (change them here). "own": a pack of the user's own sound files alone, empty until they come."""
    kind = str(body.get("kind", ""))
    if kind not in KINDS:
        raise VoicesError("a pack is a merchant or an announcer")
    name = " ".join(str(body.get("name", "")).split())
    if not 3 <= len(name) <= 32:
        raise VoicesError("its name is 3 to 32 characters (the SHOP's square)")
    pid = str(body.get("id") or re.sub(r"[^a-z0-9]+", "_", name.lower()).strip("_"))[:31]
    if not ID.fullmatch(pid):
        raise VoicesError(f"{pid!r} cannot be a pack's id (a-z, 0-9, _)")
    color = str(body.get("color") or "#888888")
    if not COLOUR.fullmatch(color):
        raise VoicesError("its colour is #RRGGBB")
    try:
        price = int(body.get("price", 150))
    except (TypeError, ValueError) as e:
        raise VoicesError("its price is a number of Credits") from e
    if not 1 <= price <= 100000:
        raise VoicesError("its price is 1 to 100,000 Credits")
    own = bool(body.get("own"))
    voice = {"model": "files"} if own else clean_voice(body)
    if not own:
        _idle()
    with CONFIG_LOCK:
        cfg = read_config()
        if any(p.get("id") == pid for p in cfg.get("packs", [])):
            raise VoicesError(f"there is a pack {pid} already")
        starter = next((p for p in cfg.get("packs", []) if p.get("kind") == kind and p.get("starter")), None)
        pack = {"id": pid, "kind": kind, "name": name, "price": price, "color": color.upper(),
                "who": clean_text(body.get("who", "")) or name, "voice": voice}
        if own:
            pack["recordings"] = {}
        pack["lines"] = {} if own else json.loads(json.dumps((starter or {}).get("lines") or {}))
        cfg.setdefault("packs", []).append(pack)
        write_config(cfg)
    return None if own else make_pack(pid)


def keep_option(body: dict) -> pcs.Job:
    """An option kept: its voice as the pack's ("voice"), or its line as a new take of a pack's moment ("take", with the
    option's voice only if the pack has it)."""
    rel = str(body.get("set", ""))
    if not re.fullmatch(r"[0-9a-f]{12}", rel):
        raise VoicesError("no such options")
    try:
        facts = json.loads((OPTIONS / rel / "made.json").read_text(encoding="utf-8"))
    except (OSError, ValueError) as e:
        raise VoicesError("those options are gone") from e
    voice = str(body.get("voice", ""))
    if facts.get("specs"):  # the voice maker's: each its own mix, pitch, speed and sound
        if voice not in facts["specs"]:
            raise VoicesError(f"{voice} is not among those options")
        if body.get("as") == "voice":
            return set_voice({"pack": body.get("pack"), **facts["specs"][voice]})
        return set_line({"pack": body.get("pack"), "moment": body.get("moment"), "key": "new", "text": facts["text"]})
    if voice not in facts.get("voices", []):
        raise VoicesError(f"{voice} is not among those options")
    if body.get("as") == "voice":
        return set_voice({"pack": body.get("pack"), "voice": voice, "speed": facts["speed"], "pitch": facts["pitch"], "fx": facts["fx"]})
    return set_line({"pack": body.get("pack"), "moment": body.get("moment"), "key": "new", "text": facts["text"]})
