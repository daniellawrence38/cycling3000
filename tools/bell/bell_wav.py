#!/usr/bin/env python3
"""Render the bell sounds to WAV (standard library only).

  bell_piezo_preview.wav  what cc_bell_pattern() sounds like on a square-wave
                          piezo drive (pattern copied from core/src/bell.c)
  bell.wav                a sampled "ding-ding" for the phone relay or an
                          I2S amp (MAX98357A): 16 kHz mono 16-bit

Run: python3 bell_wav.py   (writes next to this script)
"""
import math
import struct
import wave
from pathlib import Path

HERE = Path(__file__).resolve().parent

# keep in step with core/src/bell.c PATTERN
PATTERN = [(4000, 40, 100), (3990, 50, 70), (3980, 60, 45), (3970, 70, 25), (3960, 60, 12),
           (0, 60, 0),
           (4000, 40, 100), (3990, 50, 70), (3980, 70, 45), (3970, 90, 25), (3960, 110, 12),
           (3950, 120, 5)]


def write(path, rate, samples):
    with wave.open(str(path), "wb") as w:
        w.setnchannels(1); w.setsampwidth(2); w.setframerate(rate)
        w.writeframes(b"".join(struct.pack("<h", max(-32767, min(32767, int(s * 32767)))) for s in samples))


def piezo(rate=48000):
    out, phase = [], 0.0
    for f, ms, lvl in PATTERN:
        for _ in range(int(rate * ms / 1000)):
            if f:
                phase = (phase + f / rate) % 1.0
                out.append((1.0 if phase < 0.5 else -1.0) * 0.5 * lvl / 100)
            else:
                out.append(0.0)
    return out


def bell(rate=16000):
    # inharmonic partials of a small bicycle bell, each with its own decay
    partials = [(2350, 1.00, 0.55), (2790, 0.55, 0.40), (4150, 0.35, 0.25), (5600, 0.20, 0.15), (6900, 0.10, 0.10)]
    strike = [0.0, 0.22]            # two strikes 220 ms apart
    total = int(rate * 0.95)
    out = [0.0] * total
    for t0 in strike:
        start = int(t0 * rate)
        for n in range(total - start):
            t = n / rate
            s = sum(a * math.exp(-t / tau) * math.sin(2 * math.pi * f * t) for f, a, tau in partials)
            out[start + n] += s * (1 - math.exp(-t / 0.0015))   # soft attack, no click
    peak = max(abs(x) for x in out) or 1.0
    return [x / peak * 0.9 for x in out]


if __name__ == "__main__":
    write(HERE / "bell_piezo_preview.wav", 48000, piezo())
    write(HERE / "bell.wav", 16000, bell())
    print("wrote bell_piezo_preview.wav and bell.wav")
