"""Wesker's style calls (adapters/re5/src/style_voice.cpp): the five clips the packages carry in RogueMercenaries\\sounds\\style,
cut from the game's own audio (research/re5-engine-map.md "Voice lines"); they stay out of the repository.

D, C and B are his radio lines, his voice alone. A and S are cutscene lines: the 5.1 mix's centre channel (channel 2 as
libsndfile reads it), his voice separated from the scene's sound by Demucs (htdemucs_ft) over a window around the line.
The cut points come from forced alignment of the lines' subtitles (2026-12-03); each end then moves to the quietest 10 ms
near it (before a word's start, after a word's end), with a 5 ms fade in, a 25 ms fade out, peaks at -1 dBFS, 16-bit PCM.

Runs with the Demucs environment (torch, demucs, numpy, soundfile; the model weights download into TORCH_HOME once):

    E:\\Tools\\demucs-venv\\Scripts\\python scripts\\wesker_calls\\make_calls.py "<game folder>" build\\style_calls

Names after the folders make only those (the radio lines need no Demucs: any Python with numpy and soundfile):

    python scripts\\wesker_calls\\make_calls.py "<game folder>" build\\style_calls uroboros_transform uroboros_end
"""
import os
import sys

os.environ.setdefault("TORCH_HOME", r"E:\Tools\torch-home")

import numpy as np
import soundfile as sf

# letter, the stream (under nativePC_MT\sound), a cutscene's Demucs window (start, end) or None, the cut (start, end or
# None for the clip's end), the search window (s), and the line.
CALLS = [
    ("D", r"bgm\oto\radio_voice\s508_85_Wesker.sngw", None, 0.48, None, 0.12, "How disappointing. (the volcano fight)"),
    ("C", r"bgm\oto\radio_voice\s508_94_Wesker.sngw", None, 0.0, None, 0.0, "Chriiis! (the volcano fight)"),
    ("B", r"bgm\oto\radio_voice\s508_72_Wesker.sngw", None, 4.16, None, 0.10,
     "Natural selection leaves the survivors stronger and better. (the volcano fight)"),
    ("A", r"bgm\oto\event\s504_ev00.sngw", (118.0, 126.0), 121.94, 122.65, 0.05, "Arrogant even until the end. (Spencer's death)"),
    ("S", r"bgm\oto\event\s507ev9000.sngw", (36.0, 46.0), 43.17, 44.45, 0.10,
     "Uroboros will be released into the atmosphere, ensuring complete global saturation. (the bomber)"),
    # His Uroboros form's lines (the Uroboros Wesker Oomph workshop, 2026-12-10, "his voice": a line as he transforms and as
    # it ends; style_voice.cpp's sounds\uroboros\transform.wav and end.wav, packaged from these two). The volcano fight's
    # radio lines (stage 5 messages 876 and 896), his voice alone.
    ("uroboros_transform", r"bgm\oto\radio_voice\s508_76_Wesker.sngw", None, 0.0, None, 0.0,
     "The human race requires judgment. (the volcano fight)"),
    ("uroboros_end", r"bgm\oto\radio_voice\s508_96_Wesker.sngw", None, 0.0, None, 0.0, "This isn't over! (the volcano fight)"),
]


def separate(mono, rate):
    """Demucs's vocals of `mono` (float32, `rate` Hz), back at `rate`."""
    import torch
    import torchaudio.functional as AF
    from demucs.apply import apply_model
    from demucs.pretrained import get_model

    model = get_model("htdemucs_ft")
    model.eval()
    x = AF.resample(torch.from_numpy(mono.copy())[None], rate, model.samplerate)
    mix = x.repeat(model.audio_channels, 1)
    ref = mix.mean(0)
    with torch.no_grad():
        out = apply_model(model, ((mix - ref.mean()) / (ref.std() + 1e-8))[None], device="cpu", shifts=2, split=True,
                          overlap=0.25, progress=False)[0]
    out = out * (ref.std() + 1e-8) + ref.mean()
    vocals = AF.resample(out[model.sources.index("vocals")].mean(0, keepdim=True), model.samplerate, rate)[0].numpy()
    return vocals[: len(mono)]


def envelope(x, rate):
    w = int(rate * 0.01)
    n = len(x) // w
    return np.sqrt((x[: n * w].reshape(n, w) ** 2).mean(axis=1)), w


def snap(x, rate, t, window, start):
    if window <= 0:
        return int(t * rate)
    env, w = envelope(x, rate)
    lo, hi = (t - window, t + 0.01) if start else (t - 0.01, t + window)
    a, b = max(0, int(lo * rate) // w), min(len(env), int(hi * rate) // w + 1)
    return (a + int(np.argmin(env[a:b]))) * w if b > a else int(t * rate)


def trim(x, rate, floor_db=-45.0):
    env, w = envelope(x, rate)
    loud = np.where(env > env.max() * 10 ** (floor_db / 20))[0]
    return max(0, loud[0] * w - int(0.02 * rate)), min(len(x), (loud[-1] + 1) * w + int(0.05 * rate))


def main():
    game, out, only = sys.argv[1], sys.argv[2], set(sys.argv[3:])
    sound = os.path.join(game, "nativePC_MT", "sound")
    os.makedirs(out, exist_ok=True)
    for letter, rel, window, start, end, search, line in CALLS:
        if only and letter not in only:
            continue
        audio, rate = sf.read(os.path.join(sound, rel), dtype="float32", always_2d=True)
        if window is not None:  # a cutscene: its centre channel's window, the voice separated
            if audio.shape[1] != 6:
                sys.exit(f"{rel}: {audio.shape[1]} channels, not 5.1")
            x = separate(audio[int(window[0] * rate): int(window[1] * rate), 2], rate)
            start -= window[0]
            end = end - window[0] if end is not None else None
        else:
            x = audio.mean(axis=1)
        a = snap(x, rate, start, search, True)
        b = snap(x, rate, end, search, False) if end is not None else len(x)
        piece = x[a:b]
        t0, t1 = trim(piece, rate)
        piece = piece[t0:t1].copy()
        fi, fo = int(0.005 * rate), int(0.025 * rate)
        piece[:fi] *= np.linspace(0.0, 1.0, fi)
        piece[-fo:] *= np.linspace(1.0, 0.0, fo)
        piece *= 10 ** (-1 / 20) / (float(np.max(np.abs(piece))) or 1.0)
        sf.write(os.path.join(out, letter + ".wav"), piece, rate, subtype="PCM_16")
        print(f"{letter}.wav: {len(piece) / rate:.2f} s from {os.path.basename(rel)}"
              f"{' (Demucs)' if window else ''}: {line}")


if __name__ == "__main__":
    main()
