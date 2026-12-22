"""Original synthesized cues for the flashlight, inventory, retry points and mission completion.

Footsteps and landings are built from real recordings by build-player-footsteps.py.
Outputs mono PCM16 / 44100 Hz. No synthesis or sample allocation happens in-game.
"""
from pathlib import Path
import math
import random
import struct
import wave

RATE = 44100
ROOT = Path(__file__).resolve().parents[1] / 'assets' / 'audio' / 'player'


def write(name, samples):
    peak = max(abs(value) for value in samples)
    gain = min(1.0, 0.78 / max(peak, 0.001))
    pcm = bytearray()
    for i, value in enumerate(samples):
        fade = min(1.0, i / 45, (len(samples) - 1 - i) / 220)
        pcm.extend(struct.pack('<h', round(value * gain * fade * 32767)))
    with wave.open(str(ROOT / name), 'wb') as output:
        output.setnchannels(1)
        output.setsampwidth(2)
        output.setframerate(RATE)
        output.writeframes(pcm)


def inventory_pickup():
    # A short fabric slide into a pouch and a pair of dry clasp contacts; no recorded samples.
    rng = random.Random(3319)
    samples = []
    filtered = 0.0
    for i in range(round(0.23 * RATE)):
        t = i / RATE
        filtered += 0.22 * (rng.uniform(-1, 1) - filtered)
        slide = min(1.0, t / 0.026) * max(0.0, 1.0 - t / 0.12)
        value = 0.37 * filtered * slide
        for start, pitch, strength in ((0.074, 1630, 0.31), (0.117, 970, 0.39)):
            age = t - start
            if age > 0:
                phase = math.tau * pitch * age
                contact = math.sin(phase) + 0.22 * math.sin(phase * 2.71)
                value += strength * min(1.0, age / 0.0015) * math.exp(-age * 92) * contact
        samples.append(value)
    return samples


def retry_point():
    # A two-stroke stamp in a pocket log: low return spring, then a short metallic seal.
    # Leave space for the panel's click before the stamp lands.
    samples = [0.0] * round(RATE * 0.39)
    for start, pitch, strength in ((0.09, 286, 0.54), (0.23, 572, 0.42)):
        for i in range(round(0.15 * RATE)):
            t = i / RATE
            phase = math.tau * pitch * t
            body = math.exp(-t * 29) * (math.sin(phase) + 0.25 * math.sin(phase * 2.64))
            strike = 0.38 * math.exp(-t * 135) * math.sin(phase * 5.2)
            samples[round(start * RATE) + i] += strength * min(t / 0.002, 1.0) * (body + strike)
    return samples


def mission_complete():
    # A quiet ascending fifth, not another mechanism moving in the room.
    samples = [0.0] * round(RATE * 0.36)
    for start, duration, frequency in ((0.0, 0.13, 440.0), (0.14, 0.22, 660.0)):
        length = round(duration * RATE)
        offset = round(start * RATE)
        for i in range(length):
            t = i / RATE
            edge = min(1.0, t / 0.008, (length - 1 - i) / (RATE * 0.025))
            phase = math.tau * frequency * t
            samples[offset + i] = 0.24 * edge * math.exp(-7 * t) * (math.sin(phase) + 0.12 * math.sin(2 * phase))
    return samples


if __name__ == '__main__':
    ROOT.mkdir(parents=True, exist_ok=True)
    rng = random.Random(882)
    click = []
    for i in range(int(RATE * 0.09)):
        t = i / RATE
        value = rng.uniform(-1, 1) * math.exp(-t * 260) * 0.16
        if t > 0.018:
            s = t - 0.018
            value += (rng.uniform(-1, 1) * 0.18 + math.sin(s * 2 * math.pi * 850) * 0.07) * math.exp(-s * 210)
        click.append(value)
    write('flashlight_switch.wav', click)
    write('inventory_pickup.wav', inventory_pickup())
    write('retry_point.wav', retry_point())
    write('mission_complete.wav', mission_complete())
    print('Generated flashlight, inventory, retry and mission completion cues in', ROOT)
