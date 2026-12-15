"""Checks on QEMU's WAV capture (-audiodev wav): what sound reached the emulated
speakers. Shared by tests/bench/audiotest.py and tests/vm/apptest.py (APPTEST_SOUND).
GPLv2."""
import struct
from pathlib import Path


def tone_from(wav, offset=0, hz=None):
    """what the capture holds after byte offset: (peak, main frequency, largest left/right
    difference) of its loud part. The probe plays 440 Hz with both channels equal; a
    garbled stream (wrong buffer, format, position) shows another frequency or unequal
    channels even when it is loud. QEMU's WAV capture only grows while a stream runs."""
    import numpy as np
    wav = Path(wav)
    if not wav.exists():
        return 0, 0, 0
    d = wav.read_bytes()
    ch, rate = struct.unpack("<HI", d[22:28])
    s = d[max(offset, 44):]
    x = np.frombuffer(s[:len(s) // (2 * ch) * 2 * ch], dtype="<i2").reshape(-1, ch).astype(float)
    if len(x) < rate // 10:
        return 0, 0, 0
    loud = np.flatnonzero(np.abs(x[:, 0]) > 2000)
    if len(loud) < rate // 10:
        return int(np.abs(x).max()), 0, 0
    t = x[loud[0]:loud[-1] + 1]
    f = np.abs(np.fft.rfft(t[:, 0] * np.hanning(len(t))))
    hz = float(np.fft.rfftfreq(len(t), 1 / rate)[np.argmax(f)])
    lr = float(np.abs(t[:, 0] - t[:, -1]).max())
    return int(np.abs(t).max()), round(hz), int(lr)


def has_tone(wav, offset=0, hz=440, tol=10, level=4000):
    """the capture after offset holds a clean tone of hz (both channels equal)"""
    pk, f, lr = tone_from(wav, offset)
    return pk > level and abs(f - hz) <= tol and lr < pk // 10, (pk, f, lr)
