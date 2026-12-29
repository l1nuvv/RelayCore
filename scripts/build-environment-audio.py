"""Original mono PCM16 equipment loops and environmental one-shots.

Noise is filtered per source; integer-period harmonics and a seam crossfade avoid loop clicks.
These sounds describe equipment, never player surface contacts.
"""
from pathlib import Path
import math
import random
import struct
import wave

RATE = 44100
ROOT = Path(__file__).resolve().parents[1] / "assets/audio/environment"


def build(kind, seconds=6.4):
    rng = random.Random(304)
    samples = []
    low = medium = steam = 0.0
    for i in range(round(seconds * RATE)):
        t = i / RATE
        noise = rng.uniform(-1, 1)
        low += (noise - low) * 0.025
        medium += (noise - medium) * 0.32
        if kind == "ventilation":
            motor = math.sin(2 * math.pi * 50 * t) * 0.028 + math.sin(2 * math.pi * 100 * t) * 0.009
            value = motor + low * 0.25 + medium * 0.025 * (0.85 + 0.15 * math.sin(2 * math.pi * 12.5 * t))
        elif kind == "drive":
            # 1440 rpm induction motor, belt beat and gear mesh under changing load.
            phase = 2 * math.pi * t
            load = .75 + .18 * math.sin(.3125 * phase) + .07 * math.cos(.9375 * phase)
            value = .018 * math.sin(50 * phase) + load * (
                .027 * math.sin(47.96875 * phase) + .011 * math.sin(143.90625 * phase)
                + .005 * math.sin(575.625 * phase) + .064 * medium)
        elif kind == "steam":
            steam += (noise - steam) * 0.12
            value = (steam - low) * 0.16 * (0.92 + 0.08 * math.sin(2 * math.pi * 0.3125 * t))
        else:
            burst = t % 3.2
            envelope = max(0, 1 - burst / 0.38) ** 2
            value = (noise - medium) * envelope * 0.16
        samples.append(value)
    seam = round(RATE * 0.025)
    for i in range(seam):
        blend = i / (seam - 1)
        samples[i] = samples[-seam + i] * (1 - blend) + samples[i] * blend
    # Zero endpoints avoid clicks when a session starts or ends.
    for i in range(80):
        samples[i] *= i / 80
        samples[-1 - i] *= i / 80
    return [round(sample * 32767) for sample in samples]


def equalization():
    # Valve opens after the control clicks: an airy jet, a falling pipe note, then the seat closes.
    rng = random.Random(46027)
    n = round(1.05 * RATE)
    samples = []
    low = high = phase = 0.0
    for i in range(n):
        t = i / RATE - 0.055
        if t < 0:
            samples.append(0)
            continue
        noise = rng.uniform(-1, 1)
        low += 0.045 * (noise - low)
        high += (0.50 - 0.30 * min(t, 1)) * (noise - high)
        jet = min(t / 0.060, 1) * math.exp(-2.2 * t) * min((n - 1 - i) / (0.14 * RATE), 1)
        phase += math.tau * (240 + 370 * math.exp(-3.3 * t)) / RATE
        pipe = math.sin(phase) + 0.19 * math.sin(phase * 2)
        value = jet * (0.64 * (high - low) + 0.060 * pipe)
        seat = t - 0.81
        if seat > 0:
            value += 0.10 * min(seat / 0.003, 1) * math.exp(-53 * seat) * math.sin(math.tau * 178 * seat)
        samples.append(round(value * 32767))
    samples[-1] = 0
    return samples


def intake_impacts(pipe):
    # Leave silence across the drip loop seam. Both knocks share one spatial voice.
    rng = random.Random(505)
    if pipe:
        events = ((0.12, 1.0), (0.56, 0.83))
        modes = ((161, 0.34, 8), (428, 0.23, 12), (1043, 0.11, 23))
        duration = 1.6
    else:
        events = ((0.34, 0.9), (1.87, 0.72), (2.16, 0.42), (4.72, 1.0), (6.48, 0.65))
        modes = ((712, 0.074, 22), (1541, 0.06, 31), (2670, 0.036, 52))
        duration = 8.0
    samples = [0] * round(duration * RATE)
    for onset, gain in events:
        start = round(onset * RATE)
        for i in range(RATE):
            t = i / RATE
            impact = rng.uniform(-1, 1) * (0.31 if pipe else 0.09) * math.exp(-185 * t)
            for frequency, amplitude, decay in modes:
                impact += amplitude * math.exp(-decay * t) * math.sin(math.tau * frequency * t)
            if not pipe:
                # The small bubble rises in pitch against the fixed casing resonance.
                impact += 0.1 * math.exp(-49 * t) * math.sin(math.tau * (960 + 8200 * t) * t)
            envelope = min(1, t / 0.001, (1 - t) / 0.05)
            samples[start + i] += round(32767 * gain * envelope * impact)
    return samples


def write_wav(name, samples):
    with wave.open(str(ROOT / f"{name}.wav"), "wb") as output:
        output.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
        output.writeframes(struct.pack(f"<{len(samples)}h", *samples))


if __name__ == "__main__":
    ROOT.mkdir(parents=True, exist_ok=True)
    for kind in ("ventilation", "steam", "electrical", "drive"):
        write_wav(kind, build(kind))
    write_wav("sluice_equalize", equalization())
    write_wav("intake_drips", intake_impacts(pipe=False))
    write_wav("pipe_knocks", intake_impacts(pipe=True))
    print("Built five environmental loops and two one-shots")
