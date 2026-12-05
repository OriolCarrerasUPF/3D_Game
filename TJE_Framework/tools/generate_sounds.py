"""Generate the ARKFALL action sounds in data/audio/ (plan P11 item 6).

The sounds are synthesised here (sine/square tones, shaped noise), so they belong to the
project and need no licence. Run from TJE_Framework/:  python tools/generate_sounds.py
Output: 16-bit mono WAV, 22050 Hz. The result is deterministic (fixed noise seed).
"""

import math
import random
import struct
import wave
from pathlib import Path

RATE = 22050
OUT = Path(__file__).resolve().parent.parent / "data" / "audio"


def envelope(i, n, attack=0.01, release=0.3):
    t = i / RATE
    length = n / RATE
    a = min(1.0, t / attack) if attack > 0 else 1.0
    r = min(1.0, (length - t) / (release * length)) if release > 0 else 1.0
    return max(0.0, min(a, r))


def tone(freq, seconds, volume=0.5, shape="sine", freq_end=None, release=0.3):
    n = int(seconds * RATE)
    out = []
    phase = 0.0
    for i in range(n):
        f = freq if freq_end is None else freq + (freq_end - freq) * i / n
        phase += 2.0 * math.pi * f / RATE
        s = math.sin(phase)
        if shape == "square":
            s = 0.6 if s >= 0 else -0.6
        out.append(s * volume * envelope(i, n, release=release))
    return out


def noise(seconds, volume=0.4, smooth=0.9, seed=7):
    rng = random.Random(seed)
    n = int(seconds * RATE)
    out, last = [], 0.0
    for i in range(n):
        last = smooth * last + (1.0 - smooth) * rng.uniform(-1.0, 1.0)
        out.append(last * volume * 4.0 * envelope(i, n, attack=0.2, release=0.5))
    return out


def mix(*tracks):
    n = max(len(t) for t in tracks)
    return [sum(t[i] for t in tracks if i < len(t)) for i in range(n)]


def concat(*tracks):
    out = []
    for t in tracks:
        out.extend(t)
    return out


def engine_loop(seconds, seed=11):
    """Rocket engine roar that loops without a seam (the game plays it in a loop and sets
    its volume and pitch every frame from the shuttle's height and thrust): a deep rumble,
    a mid roar and sparse crackles, all shaped noise, plus a low throbbing hum. The tail is
    crossfaded into the head so the loop point cannot be heard."""
    rng = random.Random(seed)
    fade = int(0.5 * RATE)
    n = int(seconds * RATE) + fade
    out = []
    deep = deep2 = roar = crackle = 0.0
    for i in range(n):
        t = i / RATE
        deep = 0.985 * deep + 0.015 * rng.uniform(-1.0, 1.0)
        deep2 = 0.9 * deep2 + 0.1 * deep          # second pole: a darker rumble
        roar = 0.80 * roar + 0.20 * rng.uniform(-1.0, 1.0)
        if rng.random() < 0.0025:                 # ~55 pops per second
            crackle += rng.uniform(-1.0, 1.0)
        crackle *= 0.93
        surge = 1.0 + 0.18 * math.sin(2 * math.pi * 1.5 * t) + 0.10 * math.sin(2 * math.pi * 3.7 * t + 1.0)
        hum = math.sin(2 * math.pi * 46.0 * t) * (0.6 + 0.4 * math.sin(2 * math.pi * 7.0 * t))
        out.append(surge * (9.0 * deep2 + 0.55 * roar + 0.35 * crackle) + 0.22 * hum)
    body = out[:n - fade]
    for i in range(fade):                         # loop crossfade
        a = i / fade
        body[i] = body[i] * a + out[n - fade + i] * (1.0 - a)
    peak = max(abs(v) for v in body)
    return [v * 0.9 / peak for v in body]


def write(name, samples):
    OUT.mkdir(parents=True, exist_ok=True)
    with wave.open(str(OUT / name), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        w.writeframes(b"".join(struct.pack("<h", int(max(-1.0, min(1.0, s)) * 32000)) for s in samples))
    print(f"{name}: {len(samples) / RATE:.2f} s")


def main():
    write("ui_click.wav", tone(1400, 0.045, 0.35, release=0.6))
    write("build.wav", concat(tone(330, 0.07, 0.4), tone(495, 0.11, 0.4)))
    write("refused.wav", concat(tone(190, 0.09, 0.35, "square"), tone(150, 0.12, 0.35, "square")))
    write("rocket.wav", mix(noise(1.4, 0.45, 0.92), tone(70, 1.4, 0.35, freq_end=45, release=0.5)))
    write("rocket_engine.wav", engine_loop(4.0))
    write("death.wav", tone(260, 0.5, 0.35, freq_end=170, release=0.6))
    notes = [523.25, 659.25, 783.99, 1046.5]
    write("victory.wav", concat(*[tone(f, 0.16 if i < 3 else 0.5, 0.4, release=0.4) for i, f in enumerate(notes)]))
    write("defeat.wav", concat(tone(392.0, 0.3, 0.4), tone(329.63, 0.3, 0.4), tone(261.63, 0.7, 0.4, release=0.6)))


if __name__ == "__main__":
    main()
