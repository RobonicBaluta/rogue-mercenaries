"""The Merchant's and the announcer's voices on the desk (roadmap merchant-x-announcer-voice; the user's idea on the
workshop, 2026-12-20: "prepare for me a way to have different options and generate voicelines using AI ... so I can have
them say what we need", and "more merchants and announcers in shop"). The Roadmap's Voices view:

- every pack of configs/voices.json with its lines, each take playable (build/voices, made by scripts/voices/make_voices.py);
- a line made in several voices at once (its options), to hear them side by side and keep one: as a pack's voice, or as a
  take of a pack's moment;
- a pack's lines and voice changed, a new pack (a Merchant or an announcer, sold in the game's SHOP), the pack made again.

The voices are Kokoro's own (hexgrad/Kokoro-82M, Apache 2.0, offline on this PC in E:/Tools/kokoro-venv): no actor's voice
is copied. A change to configs/voices.json stays uncommitted in the main checkout and rides in the next package's release
commit, as a desk-made album does; the package takes build/voices' .ogg files.
"""
from __future__ import annotations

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

def read_config() -> dict:
    try:
        return json.loads(CONFIG.read_text(encoding="utf-8"))
    except (OSError, ValueError) as e:
        raise VoicesError(f"configs/voices.json could not be read: {e}") from e


def _one(v) -> str:
    return json.dumps(v, ensure_ascii=False)


def dump_config(cfg: dict) -> str:
    """configs/voices.json in its own layout (a pack's facts on a line, its voice on one, a moment's lines on one)."""
    head = [f"  {_one(k)}: {_one(v)}" for k, v in cfg.items() if k != "packs"]
    packs = []
    for p in cfg.get("packs", []):
        facts = ", ".join(f"{_one(k)}: {_one(p[k])}" for k in ("id", "kind", "name", "starter", "price", "color") if k in p)
        rows = [f"      {facts}"]
        rows += [f"      {_one(k)}: {_one(v)}" for k, v in p.items() if k not in ("id", "kind", "name", "starter", "price", "color", "lines")]
        lines = p.get("lines") or {}
        moments = ",\n".join(f"        {_one(m)}: {_one(v)}" for m, v in lines.items())
        rows.append('      "lines": {\n' + moments + "\n      }")
        packs.append("    {\n" + ",\n".join(rows) + "\n    }")
    return "{\n" + ",\n".join(head + ['  "packs": [\n' + ",\n".join(packs) + "\n  ]"]) + "\n}\n"


def write_config(cfg: dict) -> None:
    text = dump_config(cfg)
    if json.loads(text) != cfg:  # the layout never changes what it says
        raise VoicesError("configs/voices.json's layout lost something: not written")
    tmp = CONFIG.with_suffix(".tmp")
    tmp.write_text(text, encoding="utf-8", newline="\n")
    os.replace(tmp, CONFIG)


def find_pack(cfg: dict, pack: str) -> dict:
    for p in cfg.get("packs", []):
        if p.get("id") == pack:
            return p
    raise VoicesError(f"no pack {pack!r} in configs/voices.json")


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

def takes(pack: dict, arena_max: int, marks: list[int], index: dict) -> list[dict]:
    """Each moment of the pack with its lines: what each says, its file (if made) and how its text is kept."""
    pid = pack["id"]
    made = index.get(pid, {})
    out = []
    lines = pack.get("lines") or {}
    for moment in (MERCHANT_MOMENTS if pack.get("kind") == "merchant" else ANNOUNCER_MOMENTS):
        v = lines.get(moment)
        row = {"moment": moment, "name": MOMENT_NAMES.get(moment, moment), "edits": [], "takes": []}

        def take(stem: str, text: str, said: str | None = None) -> dict:
            # `text` as the page shows it (digits); `said` as make_voices made it (the numbers in words).
            f = SOUNDS / pid / moment / f"{stem}.wav"
            return {"stem": stem, "text": text, "file": f"{pid}/{moment}/{stem}.wav" if f.is_file() else "",
                    "stale": f.is_file() and made.get(f"{moment}/{stem}", {}).get("text") != (text if said is None else said)}
        if moment == "arena":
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
            row["takes"] = [take(str(m), v.get("each", "").replace("{n}", str(m)), v.get("each", "").replace("{n}", words(m))) for m in marks]
        elif moment == "rank":
            v = v if isinstance(v, dict) else {}
            row["edits"] = [{"key": "S", "label": "An S", "text": v.get("S", "")}, {"key": "S_plus", "label": "An S+", "text": v.get("S_plus", "")}]
            row["takes"] = [take(k, v[k]) for k in ("S", "S_plus") if v.get(k)]
        else:
            v = v if isinstance(v, list) else []
            row["edits"] = [{"key": str(i), "label": f"Take {i}", "text": t} for i, t in enumerate(v, 1)]
            row["takes"] = [take(str(i), t) for i, t in enumerate(v, 1)]
            row["list"] = True
        out.append(row)
    return out


def view() -> dict:
    cfg = read_config()
    try:
        index = json.loads((SOUNDS / "index.json").read_text(encoding="utf-8"))
    except (OSError, ValueError):
        index = {}
    arena_max = int(cfg.get("arena_max", 40))
    marks = [int(m) for m in cfg.get("combo_marks", [10, 25, 50, 100])]
    packs = []
    for p in cfg.get("packs", []):
        packs.append({"id": p["id"], "kind": p.get("kind"), "name": p.get("name"), "who": p.get("who", ""), "color": p.get("color", ""),
                      "price": p.get("price", 0), "starter": bool(p.get("starter")), "voice": p.get("voice") or {},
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
            "jobs": jobs_view(), "ready": KOKORO.is_file(), "arena_max": arena_max}


def file_bytes(rel: str) -> tuple[bytes, str]:
    """A take (build/voices/<pack>/<moment>/<stem>) or an option (build/voices-options/<set>/<voice>)."""
    if not FILE.fullmatch(rel or ""):
        raise VoicesError("no such voice file")
    root = OPTIONS if re.match(r"[0-9a-f]{12}/", rel) else SOUNDS
    f = root / rel
    if not f.is_file():
        raise VoicesError("no such voice file")
    return f.read_bytes(), "audio/ogg" if rel.endswith(".ogg") else "audio/wav"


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
    """A pack whose lines are recordings (RE4's Merchant: "model": "files"), not made by Kokoro."""
    return (p.get("voice") or {}).get("model", "kokoro") != "kokoro"


def make_pack(pack: str) -> pcs.Job:
    if recorded(find_pack(read_config(), pack)):
        raise VoicesError(f"{pack}'s lines are recordings (scripts/voices/{pack}.py makes them from the game's files), not made here")
    return _start("pack", f"making {pack}'s lines", ["--pack", pack, "--out", str(SOUNDS), "--config", str(CONFIG)])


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
            raise VoicesError(f"{pack}'s lines are recordings, not made here: its voice can't change")
        p["voice"] = clean_voice(body)
        write_config(cfg)
    return make_pack(pack)


def set_line(body: dict) -> pcs.Job | None:
    """A moment's line: a take's text ("1", "2"...; "new" adds one; empty text takes it out), the arena's and combo's
    patterns ("each", "endless"), a rank's ("S", "S_plus"). `make`: the pack made again after it."""
    pack, moment, key = str(body.get("pack", "")), str(body.get("moment", "")), str(body.get("key", ""))
    text = clean_text(body.get("text", ""))
    if body.get("make", True):
        _idle()
    with CONFIG_LOCK:
        cfg = read_config()
        p = find_pack(cfg, pack)
        if recorded(p):
            raise VoicesError(f"{pack}'s lines are recordings: their words can't be changed")
        moments = MERCHANT_MOMENTS if p.get("kind") == "merchant" else ANNOUNCER_MOMENTS
        if moment not in moments:
            raise VoicesError(f"{moment!r} is not one of a {p.get('kind')}'s moments")
        lines = p.setdefault("lines", {})
        if moment in ("arena", "combo", "rank"):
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
                if len(takes_) >= 8:
                    raise VoicesError("at most 8 takes a moment")
                takes_.append(text)
            elif key.isdigit() and 1 <= int(key) <= len(takes_):
                if text:
                    takes_[int(key) - 1] = text
                elif len(takes_) == 1:
                    raise VoicesError("a moment keeps one take at least")
                else:
                    del takes_[int(key) - 1]
            else:
                raise VoicesError(f"{moment} has no take {key}")
        write_config(cfg)
    return make_pack(pack) if body.get("make", True) else None


def new_pack(body: dict) -> pcs.Job:
    """A new Merchant or announcer for the SHOP: its name, who it is, price, colour and voice; its lines start as the
    starter's of its kind (change them here)."""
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
    _idle()
    with CONFIG_LOCK:
        cfg = read_config()
        if any(p.get("id") == pid for p in cfg.get("packs", [])):
            raise VoicesError(f"there is a pack {pid} already")
        starter = next((p for p in cfg.get("packs", []) if p.get("kind") == kind and p.get("starter")), None)
        pack = {"id": pid, "kind": kind, "name": name, "price": price, "color": color.upper(),
                "who": clean_text(body.get("who", "")) or name, "voice": clean_voice(body),
                "lines": json.loads(json.dumps((starter or {}).get("lines") or {}))}
        cfg.setdefault("packs", []).append(pack)
        write_config(cfg)
    return make_pack(pid)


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
