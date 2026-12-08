"""Read .m4a songs (AAC or Apple Lossless) with Windows' own decoder, Media Foundation: no extra software.

The album masters' other formats go through libsndfile (soundfile), which has no AAC; the user's Resident Evil soundtrack
albums came as .m4a (2026-12-08: "m4a format"). Windows 10 and later decode them with Media Foundation's Source Reader,
asked here for 32-bit float PCM. The GUIDs and the interfaces' method slots are the Windows SDK's (10.0.26100: mfapi.h,
mfreadwrite.h, mfobjects.h).

    read(path) -> (samples x channels float64 array, sample rate)
"""
import ctypes
import sys
import uuid

import numpy as np

SUFFIXES = {".m4a"}

HRESULT = ctypes.HRESULT  # a failed call raises OSError with the HRESULT
MF_VERSION = 0x00020070  # MF_SDK_VERSION 2, MF_API_VERSION 0x70
MFSTARTUP_FULL = 0
FIRST_AUDIO = 0xFFFFFFFD  # MF_SOURCE_READER_FIRST_AUDIO_STREAM
ALL_STREAMS = 0xFFFFFFFE  # MF_SOURCE_READER_ALL_STREAMS
READERF_ERROR, READERF_ENDOFSTREAM, READERF_TYPECHANGED = 0x1, 0x2, 0x20

# Vtable slots (IUnknown 0-2; IMFAttributes 3-32; then each interface's own).
SR_SET_STREAM_SELECTION, SR_GET_CURRENT_TYPE, SR_SET_CURRENT_TYPE, SR_READ_SAMPLE = 4, 6, 7, 9  # IMFSourceReader
ATTR_GET_UINT32, ATTR_SET_GUID = 7, 24  # IMFAttributes (IMFMediaType)
SAMPLE_TO_CONTIGUOUS = 41  # IMFSample::ConvertToContiguousBuffer
BUF_LOCK, BUF_UNLOCK = 3, 4  # IMFMediaBuffer
RELEASE = 2


class GUID(ctypes.Structure):
    _fields_ = [("Data1", ctypes.c_uint32), ("Data2", ctypes.c_uint16), ("Data3", ctypes.c_uint16), ("Data4", ctypes.c_ubyte * 8)]


def _guid(text):
    g = GUID()
    ctypes.memmove(ctypes.byref(g), uuid.UUID(text).bytes_le, 16)
    return g


MF_MT_MAJOR_TYPE = _guid("48eba18e-f8c9-4687-bf11-0a74c9f96a8f")
MF_MT_SUBTYPE = _guid("f7e34c9a-42e8-4714-b74b-cb29d72c35e5")
MF_MT_AUDIO_NUM_CHANNELS = _guid("37e48bf5-645e-4c5b-89de-ada9e29b696a")
MF_MT_AUDIO_SAMPLES_PER_SECOND = _guid("5faeeae7-0290-4c31-9e8a-c534f68d9dba")
MFMediaType_Audio = _guid("73647561-0000-0010-8000-00aa00389b71")
MFAudioFormat_Float = _guid("00000003-0000-0010-8000-00aa00389b71")  # WAVE_FORMAT_IEEE_FLOAT

_started = False


def _com(obj, slot, restype, *argtypes):
    """The COM object's method in that vtable slot, called with the object first."""
    vtbl = ctypes.cast(obj, ctypes.POINTER(ctypes.POINTER(ctypes.c_void_p))).contents
    fn = ctypes.WINFUNCTYPE(restype, ctypes.c_void_p, *argtypes)(vtbl[slot])
    return lambda *args: fn(obj, *args)


def _release(obj):
    if obj:
        _com(obj, RELEASE, ctypes.c_ulong)()


def _start():
    global _started
    if _started:
        return
    if sys.platform != "win32":
        raise RuntimeError(".m4a songs need Windows (its Media Foundation decodes them)")
    ctypes.windll.ole32.CoInitializeEx(None, 0)  # COINIT_MULTITHREADED; already initialised is fine
    mfplat = ctypes.windll.mfplat
    mfplat.MFStartup.restype = HRESULT
    mfplat.MFStartup.argtypes = [ctypes.c_ulong, ctypes.c_ulong]
    mfplat.MFStartup(MF_VERSION, MFSTARTUP_FULL)
    _started = True


def read(path):
    """The song as float64 samples (samples x channels) and its sample rate."""
    _start()
    mfplat, mfreadwrite = ctypes.windll.mfplat, ctypes.windll.mfreadwrite
    mfreadwrite.MFCreateSourceReaderFromURL.restype = HRESULT
    mfreadwrite.MFCreateSourceReaderFromURL.argtypes = [ctypes.c_wchar_p, ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p)]
    mfplat.MFCreateMediaType.restype = HRESULT
    mfplat.MFCreateMediaType.argtypes = [ctypes.POINTER(ctypes.c_void_p)]

    reader, want, got = ctypes.c_void_p(), ctypes.c_void_p(), ctypes.c_void_p()
    try:
        mfreadwrite.MFCreateSourceReaderFromURL(str(path), None, ctypes.byref(reader))
        select = _com(reader, SR_SET_STREAM_SELECTION, HRESULT, ctypes.c_uint32, ctypes.c_int)
        select(ALL_STREAMS, 0)
        select(FIRST_AUDIO, 1)  # the song only (no cover-art stream)
        mfplat.MFCreateMediaType(ctypes.byref(want))
        set_guid = _com(want, ATTR_SET_GUID, HRESULT, ctypes.POINTER(GUID), ctypes.POINTER(GUID))
        set_guid(ctypes.byref(MF_MT_MAJOR_TYPE), ctypes.byref(MFMediaType_Audio))
        set_guid(ctypes.byref(MF_MT_SUBTYPE), ctypes.byref(MFAudioFormat_Float))
        _com(reader, SR_SET_CURRENT_TYPE, HRESULT, ctypes.c_uint32, ctypes.c_void_p, ctypes.c_void_p)(FIRST_AUDIO, None, want)
        _com(reader, SR_GET_CURRENT_TYPE, HRESULT, ctypes.c_uint32, ctypes.POINTER(ctypes.c_void_p))(FIRST_AUDIO, ctypes.byref(got))
        get_u32 = _com(got, ATTR_GET_UINT32, HRESULT, ctypes.POINTER(GUID), ctypes.POINTER(ctypes.c_uint32))
        channels, rate = ctypes.c_uint32(), ctypes.c_uint32()
        get_u32(ctypes.byref(MF_MT_AUDIO_NUM_CHANNELS), ctypes.byref(channels))
        get_u32(ctypes.byref(MF_MT_AUDIO_SAMPLES_PER_SECOND), ctypes.byref(rate))

        read_sample = _com(reader, SR_READ_SAMPLE, HRESULT, ctypes.c_uint32, ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32),
                           ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_int64), ctypes.POINTER(ctypes.c_void_p))
        chunks = []
        while True:
            index, flags, stamp, sample = ctypes.c_uint32(), ctypes.c_uint32(), ctypes.c_int64(), ctypes.c_void_p()
            read_sample(FIRST_AUDIO, 0, ctypes.byref(index), ctypes.byref(flags), ctypes.byref(stamp), ctypes.byref(sample))
            if sample:
                buf = ctypes.c_void_p()
                try:
                    _com(sample, SAMPLE_TO_CONTIGUOUS, HRESULT, ctypes.POINTER(ctypes.c_void_p))(ctypes.byref(buf))
                    data, most, length = ctypes.c_void_p(), ctypes.c_uint32(), ctypes.c_uint32()
                    _com(buf, BUF_LOCK, HRESULT, ctypes.POINTER(ctypes.c_void_p), ctypes.POINTER(ctypes.c_uint32),
                         ctypes.POINTER(ctypes.c_uint32))(ctypes.byref(data), ctypes.byref(most), ctypes.byref(length))
                    try:
                        chunks.append(ctypes.string_at(data.value, length.value))
                    finally:
                        _com(buf, BUF_UNLOCK, HRESULT)()
                finally:
                    _release(buf)
                    _release(sample)
            if flags.value & READERF_ERROR:
                raise RuntimeError(f"{path}: Windows could not decode it")
            if flags.value & READERF_TYPECHANGED:
                raise RuntimeError(f"{path}: its format changes partway through")
            if flags.value & READERF_ENDOFSTREAM:
                break
    finally:
        _release(got)
        _release(want)
        _release(reader)
    if not channels.value or not rate.value:
        raise RuntimeError(f"{path}: no audio in it")
    pcm = np.frombuffer(b"".join(chunks), dtype=np.float32)
    pcm = pcm[: len(pcm) - len(pcm) % channels.value]
    return pcm.reshape(-1, channels.value).astype(np.float64), int(rate.value)


if __name__ == "__main__":
    for p in sys.argv[1:]:
        x, fs = read(p)
        print(f"{p}: {x.shape[0] / fs:.2f} s, {fs} Hz, {x.shape[1]} ch, peak {np.abs(x).max():.3f}")
