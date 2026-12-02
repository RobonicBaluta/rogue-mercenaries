"""Makes the archives tests/test_mod_extract.cpp unpacks (2026-12-02; the mod's own unpacker, mod_extract.cpp).

RAR: written here from RAR 5.0's published format (https://www.rarlab.com/technote.htm), files stored, not compressed
(making compressed RAR data is RAR's own, which UnRAR's licence keeps out). 7z: Windows' tar.exe (libarchive) with
--format 7zip, when this PC's tar can write it.

    python -I tests/fixtures/archives/make_archives.py
"""
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))


def vint(n):
    out = bytearray()
    while True:
        b = n & 0x7F
        n >>= 7
        out.append(b | 0x80 if n else b)
        if not n:
            return bytes(out)


def block(htype, body, data=b"", with_data=False):
    flags = 0x0002 if (data or with_data) else 0
    fields = vint(htype) + vint(flags)
    if flags & 0x0002:
        fields += vint(len(data))
    fields += body
    size = vint(len(fields))
    return struct.pack("<I", zlib.crc32(size + fields) & 0xFFFFFFFF) + size + fields + data


def file_block(name, data=None):
    folder = data is None
    raw = name.encode("utf-8")
    body = vint(0x0001 if folder else 0x0004)  # a folder; or the data's CRC32 present
    body += vint(0 if folder else len(data))     # unpacked size
    body += vint(0x10 if folder else 0x20)       # Windows attributes
    if not folder:
        body += struct.pack("<I", zlib.crc32(data) & 0xFFFFFFFF)
    body += vint(0)                              # compression: version 0, stored, 128 KB dictionary
    body += vint(0)                              # host: Windows
    body += vint(len(raw)) + raw
    return block(2, body, b"" if folder else data, with_data=not folder)


def rar(entries):
    out = b"Rar!\x1a\x07\x01\x00" + block(1, vint(0))
    for name, data in entries:
        out += file_block(name, data)
    return out + block(5, vint(0))


def main():
    big = bytes((i * 131 + (i >> 7)) & 0xFF for i in range(3000)) + b"A" * 9000
    files = {"readme.txt": b"hello from a mod\r\n", "sub/data.bin": big}
    with open(os.path.join(HERE, "stored.rar"), "wb") as f:
        f.write(rar([("sub", None), ("readme.txt", files["readme.txt"]), ("sub/data.bin", files["sub/data.bin"])]))
    with open(os.path.join(HERE, "escape.rar"), "wb") as f:
        f.write(rar([("../escape.txt", b"outside"), ("C:/abs.txt", b"drive"), ("sub/../../up.txt", b"up"),
                     ("ok/inside.txt", b"inside"), ("CON.txt", b"device"), ("bad?name*.txt", b"chars")]))
    tar = os.path.join(os.environ.get("SystemRoot", r"C:\Windows"), "System32", "tar.exe")
    if not os.path.exists(tar):
        print("no tar.exe: the 7z archives are not remade")
        return
    work = tempfile.mkdtemp(prefix="rm-7z-")
    try:
        for rel, data in files.items():
            path = os.path.join(work, *rel.split("/"))
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "wb") as f:
                f.write(data)
        for name, method in (("lzma2.7z", "lzma2"), ("ppmd.7z", "ppmd"), ("bzip2.7z", "bzip2")):
            out = os.path.join(HERE, name)
            if os.path.exists(out):
                os.remove(out)
            subprocess.run([tar, "--format", "7zip", "--options", "7zip:compression=" + method, "-cf", out, "-C", work,
                            "readme.txt", "sub"], check=True)
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print("made", sorted(n for n in os.listdir(HERE) if n.endswith((".rar", ".7z"))))


if __name__ == "__main__":
    sys.exit(main())
