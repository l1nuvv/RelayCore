"""Build original short combat cues: mono PCM16, 44100 Hz, no runtime synthesis."""
from pathlib import Path
import math
import random
import struct
import wave

RATE = 44100
ROOT = Path(__file__).resolve().parents[1] / "assets/audio/combat"


def write(name, duration, sound):
    rng = random.Random(3003)
    samples = [sound(i / RATE, rng.uniform(-1, 1)) for i in range(round(duration * RATE))]
    peak = max(abs(v) for v in samples)
    gain = min(1, 0.72 / peak)
    pcm = bytearray()
    for i, value in enumerate(samples):
        fade = min(1, i / 30, (len(samples) - 1 - i) / 220)
        pcm.extend(struct.pack("<h", round(value * gain * fade * 32767)))
    with wave.open(str(ROOT / name), "wb") as output:
        output.setnchannels(1)
        output.setsampwidth(2)
        output.setframerate(RATE)
        output.writeframes(pcm)


def tone(t, frequency):
    return math.sin(2 * math.pi * frequency * t)


def pistol_report():
    low = 0.0
    direct = []

    def sample(t, noise):
        nonlocal low
        low += 0.22 * (noise - low)
        crack = (noise - low) * math.exp(-t * 170)
        body = low * 2.1 * math.exp(-t * 55)
        direct.append(crack + body)
        value = direct[-1]
        # Short, quiet room reflections; no oscillator or pitched tail.
        for delay, gain in ((0.011, 0.17), (0.023, 0.10), (0.041, 0.05)):
            index = len(direct) - 1 - round(delay * RATE)
            if index >= 0:
                value += direct[index] * gain
        if t >= 0.038:
            value += (noise - low) * 0.10 * math.exp(-(t - 0.038) * 180)
        return value

    return sample


def shotgun_report():
    low = 0.0
    direct = []

    def sample(t, noise):
        nonlocal low
        low += 0.09 * (noise - low)
        value = (noise - low) * math.exp(-t * 110) + 3.6 * low * math.exp(-t * 30)
        direct.append(value)
        for delay, gain in ((0.016, 0.20), (0.035, 0.12), (0.060, 0.06)):
            index = len(direct) - 1 - round(delay * RATE)
            if index >= 0:
                value += direct[index] * gain
        return value

    return sample


def build_mechanics():
    # Integer cycles over one second, with a quiet seam under the PCM fade.
    write("rover_motor.wav", 1, lambda t, n:
          (.23*tone(t, 87) + .12*tone(t, 174) + .065*tone(t, 522)) *
          (.84 + .16*tone(t, 29)) + .012*n)
    for name, duration, pitch in (("pump_back", .16, 320), ("pump_forward", .21, 210)):
        def stroke(t, n):
            u = t / duration
            lock = max(0, t - duration + .046)
            return (.09*n + .042*tone(t, pitch*(1 + .32*u))) * math.sin(math.pi*u) + (
                (.42*n + .31*tone(lock, pitch) + .14*tone(lock, 1680))*math.exp(-78*lock)
                if lock > 0 else 0)
        write(name + ".wav", duration, stroke)
    write("impact_glass.wav", .21, lambda t, n:
          .26*n*math.exp(-155*t) + (.14*tone(t, 3721) + .11*tone(t, 5810))*math.exp(-23*t))
    write("impact_crate.wav", .14, lambda t, n:
          (.43*n + .38*tone(t, 224) + .19*tone(t, 481))*math.exp(-53*t))


def build_impacts():
    write("impact_hard.wav", .11, lambda t, n: .55*n*math.exp(-95*t) + .16*tone(t, 180)*math.exp(-55*t))
    write("impact_metal.wav", .19, lambda t, n: .24*n*math.exp(-110*t) + (.25*tone(t, 3100) + .13*tone(t, 4730))*math.exp(-28*t))


def build_containment():
    # Original mono synthesis. Shared motor harmonics tie the contactor, pump and brake together.
    decay = math.exp
    write("contactor.wav", .32, lambda t, n:
          (.5*n + .38*tone(t, 230))*decay(-48*t) + .16*tone(t, 100)*decay(-8*t))
    write("hydraulics.wav", 2, lambda t, n:
          (.26*tone(t, 85) + .14*tone(t, 170) + .07*tone(t, 343))*(.82+.14*tone(t, 5)) + .035*n)
    write("drive_start.wav", .82, lambda t, n:
          (.24*tone(t, 41+28*t)+.12*tone(t, 82+56*t)+.06*n)*min(1,t*20, (.82-t)*4))
    write("guardian_lift.wav", .89, lambda t, n:
          (.31*tone(t, 165+165*t)+.15*tone(t, 337+330*t))*min(1,t*15,max(0,(.72-t)*9))
          + .28*n*max(0,t-.65)*4)
    write("guardian_slam.wav", .85, lambda t, n:
          (.63*tone(t, 103-72*t)+.28*tone(t, 187))*decay(-7*t)
          + .48*n*decay(-21*t) + .14*tone(t, 726)*decay(-6*t))
    write("pressure_release.wav", 1.26, lambda t, n:
          (.16*n+.13*tone(t, 138-29*t))*min(1,t*14)*decay(-2.6*t))
    write("clutch.wav", .46, lambda t, n:
          (.28*n+.38*tone(t, 132)+.18*tone(t, 418))*decay(-12*t)+.09*n*decay(-3*t))
    write("brake.wav", .63, lambda t, n:
          (.22*tone(t, 170-95*t)+.1*n)*decay(-4*t)+.28*n*decay(-53*t))
    write("bolts.wav", .78, lambda t, n:
          (.43*n+.48*tone(t, 96))*decay(-15*t)+(.19*tone(t, 401)+.11*tone(t, 817))*decay(-6*t))


def build_discharge():
    # One contactor per phase. Keep the switch transient independent of the coil envelope.
    def coil(duration, locked):
        def sample(t, noise):
            u = t / duration
            switch = (.42 * noise + .32 * tone(t, 242) + .24 * tone(t, 910)) * math.exp(-58 * t)
            winding = tone(t, 100) + .5 * tone(t, 200) + .4 * tone(t, 400 + 110 * u)
            servo = tone(t, 620 - 215 * u) * math.sin(math.pi * u)
            if not locked:
                return switch + .082 * servo + .06 * winding + .025 * noise
            corona = max(0, tone(t, 13 + 6 * u) + .46 * tone(t, 37)) ** 5
            return switch + (.063 + .073 * u) * winding + u * (.08 * noise * corona + .08 * tone(t, 790 + 224 * u))
        return sample

    low = 0
    tail = []

    def strike(t, noise):
        nonlocal low
        low += .16 * (noise - low)
        leader = sum(math.exp(-92 * (t - s)) for s in (0, .024, .076, .129, .21, .34) if t >= s)
        snap = (.73 * noise + .31 * tone(t, 1260)) * leader * math.exp(-6 * t)
        body = (.67 * tone(t, 132 - 80 * min(t, .6)) + 1.4 * low) * math.exp(-8 * t)
        echo = sum(tail[-delay] * gain for delay, gain in ((2891, .29), (4079, .22), (6269, .2)) if len(tail) >= delay)
        tail.append(snap + body + echo)
        return math.tanh(1.7 * tail[-1])

    write("discharge_track.wav", .6, coil(.6, False))
    write("discharge_lock.wav", 1.2, coil(1.2, True))
    write("discharge_strike.wav", 1.35, strike)


def build_relay():
    """Two original, short layers of one successful fictional transfer."""
    # A local mechanical contact doublet. Rounded envelopes, not a broadband report.
    def contact(t, noise):
        tick = sum((.16 * tone(t - onset, 710) + .09 * tone(t - onset, 1120) + .04 * noise)
                   * math.exp(-68 * (t - onset)) for onset in (0, .038) if t >= onset)
        return tick + .12 * tone(t, 186) * math.exp(-24 * t)

    # The remote contact settles after the local doublet; audible harmonics keep it
    # directional at range without needing excessive level or a long charge loop.
    def arrival(t, noise):
        if t < .028:
            return 0
        u = t - .028
        envelope = min(1, u / .012) * math.exp(-12 * u)
        phase = 2 * math.pi * (680 * u - 480 * u * u)
        return envelope * (.32 * math.sin(phase) + .14 * math.sin(2 * phase)
                           + .08 * tone(u, 255) + .035 * noise * math.exp(-30 * u))

    write("relay_contact.wav", .19, contact)
    write("relay_arrival.wav", .34, arrival)


if __name__ == "__main__":
    import argparse

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--impacts-only", action="store_true")
    parser.add_argument("--containment-only", action="store_true")
    parser.add_argument("--discharge-only", action="store_true")
    parser.add_argument("--relay-only", action="store_true")
    args = parser.parse_args()
    ROOT.mkdir(parents=True, exist_ok=True)
    if args.relay_only:
        build_relay()
        raise SystemExit(0)
    if args.discharge_only:
        build_discharge()
        raise SystemExit(0)
    if args.containment_only:
        build_containment()
        raise SystemExit(0)
    build_impacts()
    if args.impacts_only:
        print("Generated 2 impact cues in", ROOT)
        raise SystemExit(0)
    build_containment()
    build_discharge()
    build_relay()
    build_mechanics()
    # Dry report, metal impact, rising motor, heavy discharge, servo strike,
    # falling motor with debris, and a low body impact have distinct envelopes.
    write("weapon_fire.wav", .16, pistol_report())
    write("shotgun_fire.wav", .30, shotgun_report())
    write("weapon_hit.wav", .12, lambda t, n: (.25*n + .22*tone(t, 1750) + .12*tone(t, 2630)) * math.exp(-48*t))
    write("threat_windup.wav", .30, lambda t, n: .24 * math.sin(2*math.pi*(350*t + 1100*t*t)) * min(1, t*35) + .05*n)
    write("turret_fire.wav", .23, lambda t, n: (.52*n + .32*tone(t, 75)) * math.exp(-23*t))
    write("rover_attack.wav", .20, lambda t, n: (.26*n + .22*tone(t, 420)) * math.exp(-22*t))
    write("destroyed.wav", .55, lambda t, n: .34*n*math.exp(-9*t) + .20*math.sin(2*math.pi*(480*t-330*t*t))*math.exp(-5*t))
    write("player_hurt.wav", .20, lambda t, n: (.35*tone(t, 62) + .13*n) * math.exp(-22*t))
    print("Generated 29 combat cues in", ROOT)
