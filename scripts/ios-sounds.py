#!/usr/bin/env python3
# Usage: scripts/ios-sounds.py [--wav DIR]
# The iPhone app's gesture sounds (ios/Bro/App/Sounds.swift), made from
# nothing but sines and filtered noise, as long as the animations they go
# with: drop (the "+" jumps off the bar), open (the new tab opens out of it,
# 0.5 s), next and previous (the page slides, 0.23 s). Quiet on purpose:
# iOS plays them at the ringer's volume, as they are.
import math, random, struct, subprocess, sys, tempfile, wave
from pathlib import Path

RATE = 44100
OUT = Path(__file__).resolve().parent.parent / "ios/Bro/Resources/Sounds"


def ease(x):
    x = min(1, max(0, x))
    return x * x * (3 - 2 * x)


def bell(t, peak, length):
    """0 to 1 at `peak`, back to 0 at `length`, smooth."""
    return ease(t / peak) if t < peak else ease((length - t) / (length - peak))


def air(length, low, high, peak, seed, q=1.1):
    """Noise through a band sliding from `low` to `high` Hz."""
    rng = random.Random(seed)
    out, a, b = [], 0.0, 0.0
    for i in range(int(length * RATE)):
        t = i / RATE
        f = low * (high / low) ** ease(t / length)
        g = 2 * math.sin(math.pi * f / RATE)
        top = rng.uniform(-1, 1) - a - q * b
        b += g * top
        a += g * b
        out.append(b * bell(t, peak, length))
    return out


def note(length, start, end, glide, decay, attack=0.004):
    """A round tone gliding from `start` to `end` Hz, dying away."""
    out, phase = [], 0.0
    for i in range(int(length * RATE)):
        t = i / RATE
        f = start * (end / start) ** ease(t / glide)
        phase += 2 * math.pi * f / RATE
        tail = ease((length - t) / 0.02)
        tone = math.sin(phase) + 0.12 * math.sin(2 * phase)
        out.append(tone * ease(t / attack) * math.exp(-t / decay) * tail)
    return out


def mix(length, *parts):
    """(samples, level, at): each brought to its level."""
    out = [0.0] * int(length * RATE)
    for samples, level, at in parts:
        top = max(abs(s) for s in samples)
        first = int(at * RATE)
        for i, s in enumerate(samples):
            if first + i < len(out):
                out[first + i] += s / top * level
    return out


SOUNDS = {
    # A water drop: up, short.
    "drop": mix(0.16, (note(0.16, 430, 900, 0.06, 0.035), 0.20, 0)),
    # The air of the opening, and two soft notes going up with it.
    "open": mix(0.62,
                (air(0.5, 350, 2400, 0.19, 1), 0.10, 0),
                (note(0.5, 523, 523, 1, 0.13, 0.02), 0.08, 0.04),
                (note(0.46, 784, 784, 1, 0.14, 0.02), 0.09, 0.15)),
    # A page going by, then landing.
    "next": mix(0.3, (air(0.23, 600, 2100, 0.07, 2), 0.13, 0),
                (note(0.1, 520, 460, 0.05, 0.02), 0.08, 0.17)),
    "previous": mix(0.3, (air(0.23, 2100, 600, 0.07, 3), 0.13, 0),
                    (note(0.1, 430, 380, 0.05, 0.02), 0.08, 0.17)),
}


def main():
    wavs = Path(sys.argv[2]) if sys.argv[1:2] == ["--wav"] else Path(tempfile.mkdtemp())
    OUT.mkdir(parents=True, exist_ok=True)
    for name, samples in SOUNDS.items():
        wav = wavs / f"{name}.wav"
        with wave.open(str(wav), "wb") as f:
            f.setnchannels(1)
            f.setsampwidth(2)
            f.setframerate(RATE)
            f.writeframes(b"".join(struct.pack("<h", int(max(-1, min(1, s)) * 32767))
                                   for s in samples))
        subprocess.run(["afconvert", "-f", "caff", "-d", "LEI16", str(wav),
                        str(OUT / f"{name}.caf")], check=True)
        print(f"{name}: {len(samples) / RATE:.2f} s")


main()
