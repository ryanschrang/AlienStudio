#!/usr/bin/env python3
"""Writes the Starter Pack's EDM and pop material: synthesized samples and written MIDI clips.

Unlike the rest of the pack, this material is made by the Alien Studio project, entirely by
this script (no recordings, no third-party data), and released as CC0-1.0. It needs numpy
only. Running it again writes the same files.

    python tools/build_starter_edm.py

tools/build_starter_pack.py calls build() too, so rebuilding the whole pack keeps these.
"""
import csv
import struct
import wave
from pathlib import Path

import numpy as np

OUT = Path(__file__).resolve().parent.parent / "content" / "Starter Pack"
SOURCE, LICENSE = "alien", "CC0-1.0"
RATE = 44100
TAU = 2 * np.pi

# ---- synthesis -----------------------------------------------------------------------------------

def seconds(length):
    return np.arange(int(RATE * length)) / RATE


def noise(n, seed):
    return np.random.default_rng(seed).uniform(-1.0, 1.0, n)


def band(x, low=0.0, high=RATE / 2):
    """Keeps low..high Hz, with soft edges (an FFT filter: these are offline one-shots)."""
    f = np.fft.rfftfreq(len(x), 1 / RATE)
    gain = 1 / (1 + (low / np.maximum(f, 1e-6)) ** 6) / (1 + (f / high) ** 6)
    return np.fft.irfft(np.fft.rfft(x) * gain, len(x))


def swept(x, cutoff):
    """A two-stage low-pass whose cutoff (Hz, one per sample) moves."""
    a = 1 - np.exp(-TAU * np.minimum(cutoff, 0.45 * RATE) / RATE)
    y = np.empty_like(x)
    one = two = 0.0
    for i in range(len(x)):
        one += a[i] * (x[i] - one)
        two += a[i] * (one - two)
        y[i] = two
    return y


def phase(freq):
    return np.cumsum(np.broadcast_to(freq, freq.shape)) / RATE


def saw(freq, offset=0.0):
    """A band-limited enough (PolyBLEP) sawtooth following `freq`, one value per sample."""
    p = (phase(freq) + offset) % 1.0
    dt = freq / RATE
    y = 2 * p - 1
    lo, hi = p < dt, p > 1 - dt
    t = p[lo] / dt[lo]
    y[lo] -= t + t - t * t - 1
    t = (p[hi] - 1) / dt[hi]
    y[hi] -= t * t + t + t + 1
    return y


def note_hz(note):
    return 440.0 * 2 ** ((note - 69) / 12)


def supersaw(note, length, seed, cents=18.0):
    """Seven detuned saws, spread across the stereo field."""
    t = seconds(length)
    rng = np.random.default_rng(seed)
    out = np.zeros((len(t), 2))
    for v in range(-3, 4):
        voice = saw(np.full(len(t), note_hz(note) * 2 ** (v * cents / 3 / 1200)), rng.random())
        pan = 0.5 + v / 8
        out[:, 0] += voice * (1 - pan)
        out[:, 1] += voice * pan
    return out


def kick(start, end, sweep, decay, click=0.4, drive=1.5, length=0.6, seed=1):
    t = seconds(length)
    body = np.sin(TAU * phase(end + (start - end) * np.exp(-t / sweep))) * np.exp(-t / decay)
    tick = band(noise(len(t), seed), 1500, 9000) * np.exp(-t / 0.004)
    return np.tanh(drive * body) + click * tick


def clap(seed, tail=0.12, low=900, high=6000):
    t = seconds(0.6)
    env = np.zeros_like(t)
    for at in (0.0, 0.011, 0.023):
        env += np.where(t >= at, np.exp(-(t - at) / 0.008), 0)
    env += np.where(t >= 0.032, np.exp(-(t - 0.032) / tail), 0)
    return np.stack([band(noise(len(t), seed + side), low, high) * env for side in (0, 1)], axis=1)


def snare(tone, seed, decay=0.14, bright=9000):
    t = seconds(0.6)
    body = np.sin(TAU * phase(tone * (1 + 0.6 * np.exp(-t / 0.02)))) * np.exp(-t / 0.07)
    rattle = band(noise(len(t), seed), 1200, bright) * np.exp(-t / decay)
    return 0.8 * body + rattle


def hat(decay, seed, length=None):
    t = seconds(length or min(1.6, decay * 7))
    metal = sum(np.sign(np.sin(TAU * f * t)) for f in (317, 465, 647, 787, 891, 1231))
    x = 0.25 * metal + noise(len(t), seed)
    return band(x, 7500, 16000) * np.exp(-t / decay)


def snap(seed):
    t = seconds(0.3)
    return (band(noise(len(t), seed), 1800, 5200) * (np.exp(-t / 0.012) + 0.25 * np.exp(-t / 0.08))
            + 0.3 * np.sin(TAU * 1900 * t) * np.exp(-t / 0.01))


def shaker(seed):
    t = seconds(0.22)
    return band(noise(len(t), seed), 5000, 13000) * np.minimum(1, t / 0.012) * np.exp(-t / 0.05)


def bass_808(note, length=1.8, drive=2.0):
    t = seconds(length)
    f = note_hz(note) * (1 + 1.5 * np.exp(-t / 0.018))
    return np.tanh(drive * np.sin(TAU * phase(f)) * np.exp(-t / (length * 0.45))) * np.minimum(1, t / 0.002) * np.minimum(1, (length - t) / 0.15)


def sub(note, length=1.5):
    t = seconds(length)
    return np.sin(TAU * note_hz(note) * t) * np.minimum(1, t / 0.005) * np.exp(-t / 1.2)


def reese(note, length=2.0):
    t = seconds(length)
    f = note_hz(note)
    x = saw(np.full(len(t), f * 0.993)) + saw(np.full(len(t), f * 1.007), 0.37) + 1.2 * np.sin(TAU * f / 2 * t)
    return np.tanh(band(x, 30, 700)) * np.minimum(1, t / 0.008) * np.exp(-t / 1.8)


def donk(note):
    t = seconds(0.4)
    f = note_hz(note)
    wobble = 3.0 * np.exp(-t / 0.05) * np.sin(TAU * f * 2 * t)
    return np.sin(TAU * f * t + wobble) * np.exp(-t / 0.11)


def stab(notes, length, seed, attack=0.003, decay=0.5, top=9000.0, floor=900.0, fall=0.25):
    t = seconds(length)
    x = sum(supersaw(n, length, seed + n) for n in notes)
    cutoff = floor + (top - floor) * np.exp(-t / fall)
    x = np.stack([swept(x[:, side], cutoff) for side in (0, 1)], axis=1)
    return x * (np.minimum(1, t / attack) * np.exp(-t / decay))[:, None]


def pluck(notes, length, seed):
    return stab(notes, length, seed, decay=0.22, top=11000.0, floor=250.0, fall=0.06)


def keys(notes, length=2.0):
    """A soft FM electric piano chord."""
    t = seconds(length)
    out = 0
    for n in notes:
        f = note_hz(n)
        out = out + np.sin(TAU * f * t + 1.6 * np.exp(-t / 0.5) * np.sin(TAU * f * t))
    return out * np.minimum(1, t / 0.003) * np.exp(-t / 0.9)


def bell(note):
    t = seconds(1.8)
    f = note_hz(note)
    return np.sin(TAU * f * t + 3.0 * np.exp(-t / 0.6) * np.sin(TAU * f * 3.5 * t)) * np.exp(-t / 0.5)


def riser(length, seed):
    """Noise that opens up and gets louder, for the bar before a drop."""
    t = seconds(length)
    u = t / length
    cutoff = 200 * (14000 / 200) ** u
    return np.stack([swept(noise(len(t), seed + side), cutoff) * u ** 2 for side in (0, 1)], axis=1)


def tone_riser(length):
    t = seconds(length)
    u = t / length
    f = note_hz(48) * 2 ** (2 * u)
    x = saw(f) + saw(f * 1.01, 0.5)
    return band(x, 100, 9000) * u ** 1.5 * (1 - 0.5 * u * (np.sin(TAU * phase(4 + 12 * u)) > 0))


def downlifter(length, seed):
    return riser(length, seed)[::-1].copy()


def impact(seed):
    t = seconds(3.0)
    boom = np.sin(TAU * phase(35 + 80 * np.exp(-t / 0.09))) * np.exp(-t / 0.7)
    wash = np.stack([band(noise(len(t), seed + side), 80, 5000) * np.exp(-t / 0.55) for side in (0, 1)], axis=1)
    return np.tanh(2 * boom)[:, None] + 0.45 * wash


def sub_drop():
    t = seconds(2.5)
    return np.sin(TAU * phase(30 + 130 * np.exp(-t / 0.6))) * np.minimum(1, t / 0.004) * np.exp(-t / 1.3)


def reverse_cymbal(seed):
    t = seconds(2.0)
    return np.stack([band(noise(len(t), seed + side), 3000, 15000) * np.exp(-(2.0 - t) / 0.45) for side in (0, 1)], axis=1)


def snare_roll(bpm, seed):
    """One bar of snares doubling from quarters to thirty-seconds."""
    step = 60 / bpm / 8   # a 32nd note
    out = np.zeros((int(RATE * step * 32), 2))
    at = [0, 8, 16, 20, 24, 26] + list(range(28, 32))
    hit = snare(200, seed, decay=0.08)
    for i, s in enumerate(at):
        place(out, hit * (0.35 + 0.65 * i / len(at)), s * step)
    return out

# ---- loops ---------------------------------------------------------------------------------------

def stereo(x):
    return np.repeat(x[:, None], 2, axis=1) if x.ndim == 1 else x


def place(out, x, at, gain=1.0):
    x = stereo(x)
    start = int(round(at * RATE))
    n = min(len(x), len(out) - start)
    if n > 0:
        out[start:start + n] += x[:n] * gain


def loop(bpm, layers, duck=False):
    """One 4/4 bar: each layer is (sound, gain, 16th steps). `duck` pumps everything but the kick."""
    step = 60 / bpm / 4
    out = np.zeros((int(round(RATE * step * 16)), 2))
    kicks = np.zeros_like(out)
    for i, (sound, gain, steps) in enumerate(layers):
        peak = np.max(np.abs(sound))
        for s in steps:
            place(kicks if duck and i == 0 else out, sound, s * step, gain / peak)
    if duck:
        since = (np.arange(len(out)) / RATE) % (60 / bpm)
        out *= (1 - 0.8 * np.exp(-since / 0.09))[:, None]
    return out + kicks

# ---- files ---------------------------------------------------------------------------------------

def write_wav(path, data, fade=0.03, trim=True):
    data = stereo(np.asarray(data, dtype=np.float64)).copy()
    peak = np.max(np.abs(data))
    if trim:
        loud = np.nonzero(np.max(np.abs(data), axis=1) > peak * 0.001)[0]
        data = data[:min(len(data), loud[-1] + int(RATE * 0.02))]
    n = min(len(data), int(RATE * fade))
    data[-n:] *= np.linspace(1.0, 0.0, n)[:, None]
    data *= 10 ** (-1 / 20) / np.max(np.abs(data))
    rng = np.random.default_rng(len(data))
    dither = (rng.random(data.shape) - rng.random(data.shape)) / 32768.0
    pcm = np.clip(np.round((data + dither) * 32767.0), -32768, 32767).astype("<i2")
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as f:
        f.setnchannels(2)
        f.setsampwidth(2)
        f.setframerate(RATE)
        f.writeframes(pcm.tobytes())


PPQ = 96
SIXTEENTH = PPQ // 4


def variable_length(n):
    out = [n & 0x7F]
    while n > 0x7F:
        n >>= 7
        out.append(0x80 | (n & 0x7F))
    return bytes(reversed(out))


def write_midi(path, bpm, notes, bars=4, channel=0):
    """notes: (start, length, note, velocity), times in 16th steps."""
    events = []
    for start, length, note, velocity in notes:
        assert 0 <= start < bars * 16 and length > 0 and start + length <= bars * 16
        events.append((int(start * SIXTEENTH), 1, bytes((0x90 | channel, note, velocity))))
        events.append((int((start + length) * SIXTEENTH), 0, bytes((0x80 | channel, note, 0))))
    track = bytearray(b"\x00\xff\x51\x03" + int(60_000_000 / bpm).to_bytes(3, "big") + b"\x00\xff\x58\x04\x04\x02\x18\x08")
    last = 0
    for at, _, message in sorted(events):
        track += variable_length(at - last) + message
        last = at
    track += variable_length(bars * 16 * SIXTEENTH - last) + b"\xff\x2f\x00"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(b"MThd" + struct.pack(">IHHH", 6, 0, 1, PPQ) + b"MTrk" + struct.pack(">I", len(track)) + bytes(track))

# ---- the clips -----------------------------------------------------------------------------------

CHORD = {
    "C": (48, 60, 64, 67), "Cadd9": (48, 62, 64, 67), "Dm": (50, 62, 65, 69), "Dm7": (50, 60, 65, 69),
    "Em": (52, 59, 64, 67), "Em7": (52, 59, 62, 67), "F": (41, 60, 65, 69), "Fmaj7": (41, 60, 64, 69),
    "G": (43, 59, 62, 67), "Gsus4": (43, 60, 62, 67), "Am": (45, 60, 64, 69), "Am7": (45, 60, 64, 67),
    "Bb": (46, 58, 62, 65), "E": (40, 59, 64, 68),
}

# Rhythms within one bar, as (16th step, length).
HELD = [(0, 16)]
PUSHED = [(0, 3), (3, 3), (6, 4), (10, 3), (13, 3)]   # the syncopated future-bass / EDM drop rhythm
OFFBEAT = [(2, 2), (6, 2), (10, 2), (14, 2)]          # house piano
PULSE = [(i, 2) for i in range(0, 16, 2)]             # pop eighths
BALLAD = [(0, 6), (6, 2), (8, 6), (14, 2)]

# (folder, name, bpm, chords one per bar, rhythm)
PROGRESSIONS = [
    ("EDM", "Festival Anthem - Am F C G", 128, "Am F C G", PUSHED),
    ("EDM", "Big Room Lift - F G Am C", 128, "F G Am C", PUSHED),
    ("EDM", "House Piano - Am7 Dm7 Fmaj7 Em7", 124, "Am7 Dm7 Fmaj7 Em7", OFFBEAT),
    ("EDM", "Deep House - Dm7 Am7 Bb Fmaj7", 122, "Dm7 Am7 Bb Fmaj7", OFFBEAT),
    ("EDM", "Future Bass - Fmaj7 G Em7 Am7", 150, "Fmaj7 G Em7 Am7", PUSHED),
    ("EDM", "Trance Pads - Am G F E", 138, "Am G F E", HELD),
    ("Pop", "Radio Pop - C G Am F", 104, "C G Am F", PULSE),
    ("Pop", "Sad Pop - Am F C G", 90, "Am F C G", BALLAD),
    ("Pop", "Summer Pop - F G C Am", 112, "F G C Am", OFFBEAT),
    ("Pop", "Power Ballad - C Em F Gsus4", 72, "C Em F Gsus4", BALLAD),
    ("Pop", "Synth Pop - Am C G F", 118, "Am C G F", PULSE),
    ("Pop", "Dream Pop - Cadd9 Am7 Fmaj7 G", 96, "Cadd9 Am7 Fmaj7 G", HELD),
]


def progression(chords, rhythm):
    return [(bar * 16 + at, length, note, 96 if at == 0 else 84)
            for bar, name in enumerate(chords.split()) for at, length in rhythm for note in CHORD[name]]


# (name, bpm, root per bar, rhythm as (step, length, semitones above the root))
BASSES = [
    ("Rolling House Bass", 124, [33, 41, 36, 43], [(2, 2, 0), (6, 2, 0), (10, 2, 0), (14, 1, 12), (15, 1, 0)]),
    ("Sidechain Eighth Bass", 128, [33, 41, 36, 43], [(i, 2, 0) for i in range(0, 16, 2)]),
    ("Octave Disco Bass", 118, [33, 36, 43, 41], [(i, 2, 12 * (i // 2 % 2)) for i in range(0, 16, 2)]),
    ("Trap 808 Line", 140, [33, 33, 29, 31], [(0, 6, 0), (7, 3, 0), (10, 4, 0), (14, 2, 12)]),
    ("Future Bass Sub", 150, [41, 43, 40, 45], [(0, 3, 0), (3, 3, 0), (6, 4, 0), (10, 6, 0)]),
    ("Pop Root Bass", 104, [36, 43, 33, 41], [(0, 6, 0), (6, 2, 0), (8, 6, 0), (14, 2, 7)]),
    ("Funk Pop Bass", 112, [33, 38, 36, 43], [(0, 2, 0), (3, 1, 0), (4, 2, 12), (7, 1, 10), (8, 2, 0), (11, 2, 7), (14, 2, 10)]),
    ("Tech House Groove", 126, [33, 33, 33, 31], [(2, 1, 0), (3, 1, 0), (6, 2, 0), (10, 1, 0), (11, 2, 3), (14, 2, -2)]),
]

# (name, bpm, notes per bar as (step, length, note))
MELODIES = [
    ("Festival Lead", 128, [
        [(0, 3, 76), (3, 3, 76), (6, 4, 74), (10, 3, 72), (13, 3, 74)], [(0, 3, 72), (3, 3, 72), (6, 4, 69), (10, 6, 72)],
        [(0, 3, 76), (3, 3, 76), (6, 4, 79), (10, 3, 76), (13, 3, 74)], [(0, 6, 74), (6, 4, 71), (10, 6, 74)]]),
    ("Pluck Arp Am F C G", 126, [[(i, 1, c[(0, 1, 2, 1)[i % 4]] + (12 if i % 8 >= 4 else 0)) for i in range(16)]
                                 for c in ((69, 72, 76), (65, 69, 72), (72, 76, 79), (67, 71, 74))]),
    ("Trance Arp", 138, [[(i, 1, c[i % 3] + 12 * (i % 6 // 3)) for i in range(16)]
                         for c in ((69, 72, 76), (67, 71, 74), (65, 69, 72), (64, 68, 71))]),
    ("Pop Hook", 104, [
        [(0, 2, 76), (2, 2, 79), (4, 4, 76), (10, 2, 74), (12, 4, 72)], [(0, 2, 74), (2, 2, 74), (4, 4, 71), (12, 4, 67)],
        [(0, 2, 72), (2, 2, 76), (4, 4, 72), (10, 2, 71), (12, 4, 69)], [(0, 6, 69), (6, 2, 72), (8, 8, 72)]]),
    ("Vocal Chop Phrase", 100, [
        [(0, 2, 81), (3, 2, 79), (6, 4, 76), (12, 2, 79)], [(2, 2, 76), (4, 2, 74), (8, 6, 72)],
        [(0, 2, 81), (3, 2, 79), (6, 4, 84), (12, 2, 81)], [(0, 4, 79), (6, 2, 76), (8, 8, 74)]]),
    ("Chip Riff", 130, [[(i, 1, n) for i, n in zip((0, 2, 3, 6, 8, 10, 11, 14), (69, 81, 76, 72, 74, 76, 72, 67))]] * 4),
]

K, S, CLAP, CH, OH, SHAKE, RIM, RIDE = 36, 38, 39, 42, 46, 70, 37, 51
FOUR = [0, 4, 8, 12]

# (name, bpm, {drum note: steps in one bar}); the last bar of the four gets a small fill.
GROOVES = [
    ("House", 124, {K: FOUR, CLAP: [4, 12], CH: [0, 4, 8, 12], OH: [2, 6, 10, 14]}),
    ("Big Room", 128, {K: FOUR, CLAP: [4, 12], OH: [2, 6, 10, 14], RIDE: [0, 4, 8, 12]}),
    ("Tech House", 126, {K: FOUR, CLAP: [4, 12], CH: [1, 3, 5, 7, 9, 11, 13, 15], OH: [2, 10], RIM: [3, 11, 14]}),
    ("Trance", 138, {K: FOUR, CLAP: [4, 12], CH: [1, 3, 5, 7, 9, 11, 13, 15], OH: [2, 6, 10, 14]}),
    ("UK Garage", 132, {K: [0, 10], S: [4, 12], CH: [0, 3, 6, 8, 11, 14], OH: [2], RIM: [7, 15]}),
    ("Trap", 140, {K: [0, 7, 10], CLAP: [8], CH: list(range(16)), OH: [6]}),
    ("Future Bass", 150, {K: [0, 6], S: [8], CH: [0, 2, 4, 6, 8, 10, 12, 13, 14, 15]}),
    ("Drum and Bass", 174, {K: [0, 10], S: [4, 12], CH: [0, 2, 4, 6, 8, 10, 12, 14]}),
    ("Dance Pop", 116, {K: FOUR, CLAP: [4, 12], CH: [0, 2, 4, 6, 8, 10, 12, 14], SHAKE: list(range(16))}),
    ("Pop Backbeat", 100, {K: [0, 7, 8], S: [4, 12], CH: [0, 2, 4, 6, 8, 10, 12, 14]}),
    ("Pop Ballad", 76, {K: [0, 8, 10], RIM: [4, 12], CH: [0, 2, 4, 6, 8, 10, 12, 14]}),
]


def groove(parts):
    notes = []
    for bar in range(4):
        for note, steps in parts.items():
            for step in steps:
                accent = 112 if step % 4 == 0 or note in (K, S, CLAP) else 80
                notes.append((bar * 16 + step, 1, note, accent))
    used = {(n[0], n[2]) for n in notes}
    fill = CLAP if CLAP in parts else S
    notes += [(48 + step, 1, fill, velocity) for step, velocity in ((14, 76), (15, 100)) if (48 + step, fill) not in used]
    return notes

# ---- build ---------------------------------------------------------------------------------------

def samples():
    """(path under the pack, sound, write_wav options)."""
    kicks = {
        "808 Kick": kick(150, 45, 0.04, 0.42, click=0.2, length=1.3),
        "House Kick": kick(180, 52, 0.028, 0.2, click=0.5, drive=2.0),
        "Big Room Kick": kick(320, 48, 0.035, 0.28, click=0.6, drive=4.0, length=0.8),
        "Pop Kick": kick(140, 58, 0.022, 0.14, click=0.45, drive=1.3, length=0.45),
        "Trap Kick": kick(220, 40, 0.02, 0.3, click=0.7, drive=2.5, length=0.9),
    }
    claps = {"EDM Clap": clap(11), "Big Clap": clap(23, tail=0.22, low=700), "Tight Clap": clap(31, tail=0.05, low=1200, high=8000),
             "Finger Snap": snap(5)}
    snares = {"EDM Snare": snare(200, 41, decay=0.16), "Pop Snare": snare(185, 43, decay=0.11, bright=7000),
              "Trap Snare": snare(240, 47, decay=0.09, bright=12000)}
    hats = {"EDM Hat Closed": hat(0.03, 51), "EDM Hat Open": hat(0.2, 53), "Trap Hat": hat(0.018, 57, 0.15)}
    for folder, sounds in (("Kicks", kicks), ("Claps", claps), ("Snares", snares), ("Hats", hats)):
        for name, sound in sounds.items():
            yield f"Drums/{folder}/{name}.wav", sound, {}
    yield "Drums/Percussion/EDM Shaker.wav", shaker(61), {}

    for name, sound in (("808 Bass C", bass_808(36)), ("808 Bass C Dirty", bass_808(36, drive=6.0)), ("Sub Bass C", sub(36)),
                        ("Reese Bass C", reese(36)), ("Donk Bass C", donk(48))):
        yield f"Sounds/Bass/{name}.wav", sound, {}
    for name, sound in (("Supersaw Stab C Minor", stab((48, 60, 63, 67), 1.2, 71)),
                        ("Supersaw Chord C Major", stab((48, 60, 64, 67, 72), 3.0, 73, attack=0.01, decay=2.0, floor=3000.0)),
                        ("Pluck C", pluck((60,), 0.9, 79)), ("Pluck Chord A Minor", pluck((57, 60, 64, 69), 1.0, 83)),
                        ("Pop Keys C Major", keys((60, 64, 67))), ("Pop Keys A Minor", keys((57, 60, 64))),
                        ("Bell C", bell(72))):
        yield f"Sounds/Synths/{name}.wav", sound, {}
    for name, sound in (("Noise Riser 1 Bar 128 BPM", riser(1.875, 91)), ("Noise Riser 2 Bars 128 BPM", riser(3.75, 93)),
                        ("Synth Riser 2 Bars 128 BPM", tone_riser(3.75)), ("Downlifter", downlifter(3.0, 97)),
                        ("Impact", impact(101)), ("Sub Drop", sub_drop()), ("Reverse Cymbal", reverse_cymbal(103)),
                        ("Snare Roll 1 Bar 128 BPM", snare_roll(128, 107))):
        yield f"Sounds/FX/{name}.wav", sound, {"trim": False, "fade": 0.01}

    house, big, trap, pop = kicks["House Kick"], kicks["Big Room Kick"], kicks["808 Kick"], kicks["Pop Kick"]
    closed, opened, soft = hats["EDM Hat Closed"], hats["EDM Hat Open"], shaker(61)
    chord = stab((45, 57, 60, 64), 0.5, 109)
    loops = (
        ("House Beat", 124, [(house, 1.0, FOUR), (claps["EDM Clap"], 0.6, [4, 12]), (opened, 0.35, [2, 6, 10, 14]),
                             (soft, 0.2, range(16))], False),
        ("Big Room Beat", 128, [(big, 1.0, FOUR), (claps["Big Clap"], 0.6, [4, 12]), (opened, 0.35, [2, 6, 10, 14])], False),
        ("Trap Beat", 140, [(trap, 1.0, [0, 10]), (claps["Tight Clap"], 0.7, [8]), (hats["Trap Hat"], 0.35, range(16))], False),
        ("Pop Beat", 100, [(pop, 1.0, [0, 7, 8]), (snares["Pop Snare"], 0.7, [4, 12]), (closed, 0.3, range(0, 16, 2))], False),
        ("Pumping Chords A Minor", 128, [(house, 0.0, FOUR), (chord, 0.8, [0, 3, 6, 10, 13])], True),
        ("Pumping Bass A", 128, [(house, 0.0, FOUR), (reese(33, 0.25), 0.8, range(0, 16, 2))], True),
    )
    for name, bpm, layers, duck in loops:
        yield f"Sounds/Loops/{name} {bpm} BPM.wav", loop(bpm, layers, duck), {"trim": False, "fade": 0.004}


def clips():
    """(path under the pack, bpm, notes, MIDI channel)."""
    for folder, name, bpm, chords, rhythm in PROGRESSIONS:
        yield f"MIDI/Chord Progressions/{folder}/{name}.mid", bpm, progression(chords, rhythm), 0
    for name, bpm, roots, rhythm in BASSES:
        yield (f"MIDI/Bass Lines/{name} {bpm} BPM.mid", bpm,
               [(bar * 16 + at, length, root + up, 108 if at % 4 == 0 else 92)
                for bar, root in enumerate(roots) for at, length, up in rhythm], 0)
    for name, bpm, bars in MELODIES:
        yield (f"MIDI/Melodies/{name} {bpm} BPM.mid", bpm,
               [(bar * 16 + at, length, note, 104 if at % 4 == 0 else 88)
                for bar, notes in enumerate(bars) for at, length, note in notes], 0)
    for name, bpm, parts in GROOVES:
        yield f"MIDI/Drum Grooves/{name} {bpm} BPM.mid", bpm, groove(parts), 9


def build(out=OUT):
    """Writes the files and returns their manifest rows."""
    rows = []
    for path, sound, options in samples():
        write_wav(out / path, sound, **options)
        rows.append((path, SOURCE, LICENSE, "tools/build_starter_edm.py"))
    for path, bpm, notes, channel in clips():
        write_midi(out / path, bpm, notes, channel=channel)
        rows.append((path, SOURCE, LICENSE, "tools/build_starter_edm.py"))
    return rows


def main():
    with open(OUT / "manifest.csv", newline="", encoding="utf-8") as f:
        header, *existing = list(csv.reader(f))
    rows = build()
    rows += [tuple(r) for r in existing if r[1] != SOURCE]
    with open(OUT / "manifest.csv", "w", newline="", encoding="utf-8") as f:
        writer = csv.writer(f, lineterminator="\n")
        writer.writerow(header)
        writer.writerows(sorted(rows))
    print(len(rows), "files")


if __name__ == "__main__":
    main()
