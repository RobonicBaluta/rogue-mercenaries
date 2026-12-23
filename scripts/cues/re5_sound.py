"""RE5's sound effect banks, read without other people's tools: a SPAC bank's waves and an FWSE wave's samples.

Found 2026-12-23 for the cue-sound workshop (desk cue-sound): the game keeps its sound effects in SPAC banks (.spc, version
4) under nativePC_MT\\sound\\se\\<kind> and each stage's nativePC_MT\\stage\\sNNN\\se. A bank is

    "SPAC", u32 version 4, u32 count, ..., u32 at +0x1C: where the audio starts
    count FWSE headers of 0x400 bytes each, from +0x20
    the audio of each wave, one after another in header order

and an FWSE header is "FWSE", u32 version 2, u32 size (THIS header's 0x400 bytes included), u32 header size 0x400, u32
channels, u32 samples, u32 rate (48000), u32 bits 16, i32 loop start, i32 loop end (-1: none). The audio is MT Framework's
4-bit IMA ADPCM: one nibble a sample, the high nibble first, the history and step index starting at 0, each nibble n adding
step * (2n - 15) to the history, which is heard as history >> 4 held to 16 bits (the history itself runs free, as in
vgmstream). A stereo sound is two mono waves in a row. Checked sample for sample against vgmstream (r2023, "MT Framework
4-bit IMA ADPCM") on the waves the cues use and on a made-up wave that saturates both ways (tests/check_cues.py).
"""
from __future__ import annotations

import struct
from pathlib import Path

STEPS = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107,
         118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963,
         1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894,
         6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
         32767]
# The step index moves by the size of the change: the nibbles far from the middle (0 and 15) are the big ones.
INDEX = [8, 6, 4, 2, -1, -1, -1, -1, -1, -1, -1, -1, 2, 4, 6, 8]


class Wave:
    """One wave of a bank: its numbers and its ADPCM bytes."""

    def __init__(self, index: int, channels: int, samples: int, rate: int, loop: tuple[int, int], data: bytes):
        self.index, self.channels, self.samples, self.rate, self.loop, self.data = index, channels, samples, rate, loop, data


def read_bank(path: Path | str) -> list[Wave]:
    b = Path(path).read_bytes()
    if len(b) < 0x20 or b[:4] != b"SPAC":
        raise ValueError(f"{path} is not a SPAC sound bank")
    version, count = struct.unpack_from("<II", b, 4)
    if version != 4:
        raise ValueError(f"{path}: SPAC version {version}, not 4")
    pos = struct.unpack_from("<I", b, 0x1C)[0]
    waves = []
    for k in range(count):
        h = 0x20 + k * 0x400
        if b[h:h + 4] != b"FWSE":
            raise ValueError(f"{path}: wave {k} has no FWSE header")
        size, hsize, channels, samples, rate = struct.unpack_from("<IIIII", b, h + 8)
        ls, le = struct.unpack_from("<ii", b, h + 0x20)
        if hsize != 0x400 or size < hsize:
            raise ValueError(f"{path}: wave {k}: header size {hsize:#x}, size {size:#x}")
        n = size - hsize
        if pos + n > len(b):
            raise ValueError(f"{path}: wave {k} runs past the end of the file")
        waves.append(Wave(k, channels, samples, rate, (ls, le), b[pos:pos + n]))
        pos += n
    return waves


def decode(data: bytes, samples: int) -> list[int]:
    """A mono wave's 16-bit samples."""
    if samples < 0 or samples > 2 * len(data):
        raise ValueError(f"{samples} samples from {len(data)} bytes (two a byte)")
    out = []
    hist, index = 0, 0
    steps, table = STEPS, INDEX
    for i in range(samples):
        n = (data[i >> 1] >> (0 if i & 1 else 4)) & 0xF
        hist += steps[index] * (2 * n - 15)
        index += table[n]
        if index < 0:
            index = 0
        elif index > 88:
            index = 88
        v = hist >> 4
        out.append(32767 if v > 32767 else -32768 if v < -32768 else v)
    return out
