"""RE5 texture (.tex, "TEX\\0" version 0x70 = 112) helpers: decode mip 0 to a PIL image, and write a .tex from RGBA mips
(DXT1 or DXT5 via Pillow's BCn encoder) with the header fields of a reference .tex.

Header (40 bytes): "TEX\\0", u16 version 0x70, u16 bits (type b4 | encoded_type b4 | depend_screen b1 | render_target b1
| attr b6), u8 mip count, u8 image count, u16 pad, u16 width, u16 height, u32 depth, char[4] format, f32 r,g,b,a; then u32
offset per mip (from the file start), then the blocks.
"""
import io
import struct


def read_header(b):
    if b[:4] != b"TEX\0":
        raise ValueError("not a TEX file")
    version, bits = struct.unpack_from("<HH", b, 4)
    mips, images = b[8], b[9]
    w, h = struct.unpack_from("<HH", b, 12)
    depth, = struct.unpack_from("<I", b, 16)
    fmt = bytes(b[20:24])
    rgba = struct.unpack_from("<4f", b, 24)
    offsets = struct.unpack_from(f"<{mips * images}I", b, 40)
    return {"version": version, "bits": bits, "type": bits & 15, "encoded_type": (bits >> 4) & 15,
            "depend_screen": (bits >> 8) & 1, "render_target": (bits >> 9) & 1, "attr": bits >> 10,
            "mips": mips, "images": images, "width": w, "height": h, "depth": depth, "format": fmt, "rgba": rgba,
            "offsets": offsets}


def _dds_header(w, h, fourcc, size):
    return (b"DDS " + struct.pack("<7I", 124, 0x1 | 0x2 | 0x4 | 0x1000 | 0x80000, h, w, size, 0, 0) + b"\0" * 44 +
            struct.pack("<4I", 32, 4, struct.unpack("<I", fourcc)[0], 0) + b"\0" * 16 + struct.pack("<5I", 0x1000, 0, 0, 0, 0))


def block_bytes(w, h, fmt):
    return max(1, (w + 3) // 4) * max(1, (h + 3) // 4) * (8 if fmt == b"DXT1" else 16)


def decode(b, mip=0):
    hd = read_header(b)
    w, h = max(1, hd["width"] >> mip), max(1, hd["height"] >> mip)
    size = block_bytes(w, h, hd["format"])
    at = hd["offsets"][mip]
    from PIL import Image  # Pillow only where pixels are needed (Blender's Python has none)
    return Image.open(io.BytesIO(_dds_header(w, h, hd["format"], size) + b[at:at + size])).convert("RGBA")


def encode_blocks(img, fmt):
    """One mip's DXT blocks (Pillow's encoder)."""
    out = io.BytesIO()
    mode = "RGBA" if fmt == b"DXT5" else "RGB"
    img.convert(mode).save(out, "DDS", pixel_format=fmt.decode())
    data = out.getvalue()
    return data[128:]


def mip_chain(img, count):
    from PIL import Image
    mips = [img]
    for _ in range(count - 1):
        w, h = mips[-1].size
        mips.append(mips[-1].resize((max(1, w // 2), max(1, h // 2)), Image.LANCZOS if w > 4 else Image.BOX))
    return mips


def flat_normal_blocks(w, h):
    """DXT5 blocks of a flat normal in the base's swizzle (R = B = 255, G = Y, A = X): alpha 128 exactly, green as the
    4-colour mode's 2/3 point between 130 and 125 (128.3: RGB565 has no 6-bit green that decodes to 128)."""
    alpha = bytes([128, 128, 0, 0, 0, 0, 0, 0])
    c0 = (31 << 11) | (32 << 5) | 31  # 255, 130, 255
    c1 = (31 << 11) | (31 << 5) | 31  # 255, 125, 255
    colour = struct.pack("<HHI", c0, c1, 0xAAAAAAAA)  # every texel index 2: (2 c0 + c1) / 3
    return (alpha + colour) * (max(1, (w + 3) // 4) * max(1, (h + 3) // 4))


def build_dds(img, fmt, mip_count, flat_normal=False):
    """A DDS (header + every mip's blocks) Albam's texture exporter can read (DDSHeader.from_bl_image)."""
    w, h = img.size
    if flat_normal:
        blocks = b"".join(flat_normal_blocks(max(1, w >> m), max(1, h >> m)) for m in range(mip_count))
    else:
        blocks = b"".join(encode_blocks(m, fmt) for m in mip_chain(img, mip_count))
    flags = 0x1 | 0x2 | 0x4 | 0x1000 | 0x80000 | 0x20000
    caps = 0x1000 | 0x400000 | 0x8
    hdr = (b"DDS " + struct.pack("<7I", 124, flags, h, w, block_bytes(w, h, fmt), 0, mip_count) + b"\0" * 44 +
           struct.pack("<4I", 32, 4, struct.unpack("<I", fmt)[0], 0) + b"\0" * 16 + struct.pack("<5I", caps, 0, 0, 0, 0))
    return hdr + blocks
