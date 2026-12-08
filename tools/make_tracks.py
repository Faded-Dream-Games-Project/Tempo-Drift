#!/usr/bin/env python3
"""Tempo Drift — bundled track synthesizer.

Generates the three original CC0 tracks shipped with the game (assets/music/).
Pure Python standard library, fully deterministic (fixed RNG seed): running it
twice produces byte-identical files.

The music is composed for this project: chord loops, bass lines and lead
melodies written as note lists below, rendered with simple synthesized
instruments (kick, hats, bass, lead, pad). No third-party samples.

Usage: python3 tools/make_tracks.py
"""

import hashlib
import math
import os
import struct
import random
import wave

RATE = 22050  # mono 16-bit; ~2.5 MB per minute keeps the repo small

# ---------------------------------------------------------------------------
# instruments


def render_kick(dur=0.14):
    n = int(dur * RATE)
    out = [0.0] * n
    for i in range(n):
        t = i / RATE
        f = 38 + 92 * math.exp(-t * 26)
        env = math.exp(-t * 15)
        out[i] = math.sin(2 * math.pi * f * t) * env * 0.9
    return out


def render_hat(dur=0.05, seed=1):
    rng = random.Random(seed)
    n = int(dur * RATE)
    out = [0.0] * n
    prev = 0.0
    for i in range(n):
        t = i / RATE
        w = rng.uniform(-1, 1)
        h = w - prev  # crude high-pass
        prev = w
        out[i] = h * math.exp(-t * 90) * 0.35
    return out


def render_snare(dur=0.16, seed=7):
    rng = random.Random(seed)
    n = int(dur * RATE)
    out = [0.0] * n
    prev = 0.0
    for i in range(n):
        t = i / RATE
        w = rng.uniform(-1, 1)
        h = w - prev
        prev = w
        tone = math.sin(2 * math.pi * 185 * t) * math.exp(-t * 30)
        out[i] = (h * math.exp(-t * 24) * 0.45 + tone * 0.5)
    return out


def square_wave(freq, t, duty=0.5):
    p = (freq * t) % 1.0
    return 1.0 if p < duty else -1.0


def saw_wave(freq, t):
    return 2.0 * ((freq * t) % 1.0) - 1.0


def render_bass(freq, dur, t0, seed=0):
    n = int(dur * RATE)
    out = [0.0] * n
    for i in range(n):
        t = i / RATE
        env = min(1.0, t * 60) * math.exp(-t * 2.2)
        s = square_wave(freq, t, 0.5) * 0.6 + saw_wave(freq / 2, t) * 0.4
        out[i] = s * env * 0.5
    return out


def render_lead(freq, dur, t0, seed=0):
    n = int(dur * RATE)
    out = [0.0] * n
    vib = 5.5
    for i in range(n):
        t = i / RATE
        env = min(1.0, t * 40) * math.exp(-t * 3.2)
        f = freq * (1.0 + 0.006 * math.sin(2 * math.pi * vib * t))
        s = math.sin(2 * math.pi * f * t) * 0.55 + square_wave(f, t, 0.25) * 0.2
        out[i] = s * env * 0.42
    return out


def render_pad(freqs, dur):
    n = int(dur * RATE)
    out = [0.0] * n
    for i in range(n):
        t = i / RATE
        env = min(1.0, t * 3) * min(1.0, (dur - t) * 3)
        s = 0.0
        for k, f in enumerate(freqs):
            s += math.sin(2 * math.pi * f * t + k) / len(freqs)
        out[i] = s * env * 0.3
    return out


def midi_hz(m):
    return 440.0 * 2 ** ((m - 69) / 12.0)


class Song:
    def __init__(self, bpm):
        self.bpm = bpm
        self.beat = 60.0 / bpm
        self.length = 0.0
        self.buf = []

    def ensure(self, seconds):
        need = int(seconds * RATE) + 2
        if len(self.buf) < need:
            self.buf.extend([0.0] * (need - len(self.buf)))

    def add(self, samples, at):
        start = int(at * RATE)
        self.ensure(start / RATE + len(samples) / RATE)
        for i, s in enumerate(samples):
            j = start + i
            if j < len(self.buf):
                self.buf[j] += s

    def note(self, kind, midi, beat_time, dur_beats):
        at = beat_time * self.beat
        dur = dur_beats * self.beat
        if kind == "kick":
            self.add(render_kick(), at)
        elif kind == "hat":
            self.add(render_hat(seed=int(beat_time * 31) & 0xFF), at)
        elif kind == "snare":
            self.add(render_snare(seed=int(beat_time * 17) & 0xFF), at)
        elif kind == "bass":
            self.add(render_bass(midi_hz(midi), dur, at), at)
        elif kind == "lead":
            self.add(render_lead(midi_hz(midi), dur, at), at)
        elif kind == "pad":
            self.add(render_pad(midi, dur), at)


# ---------------------------------------------------------------------------
# composition helpers: chord roots per section, scales


def build_track1():
    """First Pulse - 100 BPM, A minor, 8 bars intro + 40 bars main. 60 s."""
    s = Song(100)
    bars = 44
    for bar in range(bars):
        b0 = bar * 4
        # drums: four-on-the-floor from bar 4
        if bar >= 4:
            for b in range(4):
                s.note("kick", 0, b0 + b, 1)
                s.note("hat", 0, b0 + b + 0.5, 0.5)
            if bar % 2 == 1:
                s.note("snare", 0, b0 + 1, 1)
                s.note("snare", 0, b0 + 3, 1)
        elif bar >= 2:
            for b in range(4):
                s.note("hat", 0, b0 + b, 0.5)
        # bass follows the chord loop Am F C G
        roots = [45, 41, 48, 43]  # A2 F2 C3 G2
        root = roots[bar % 4]
        if bar >= 4:
            s.note("bass", root, b0 + 0, 1.5)
            s.note("bass", root, b0 + 1.5, 0.5)
            s.note("bass", root + 12, b0 + 2, 1)
            s.note("bass", root, b0 + 3, 1)
        # pad
        if bar % 2 == 0:
            pad_notes = [midi_hz(root + 12), midi_hz(root + 19), midi_hz(root + 23)]
            s.note("pad", pad_notes, b0, 4)
        # lead melody enters at bar 12: pentatonic phrase
        if bar >= 12 and (bar % 8) < 6:
            phrase = [
                (0, 0.5), (2, 0.5), (4, 1.0), (2, 0.5), (0, 0.5),
                (-1, 1.0), (0, 1.0),
            ]
            t = b0
            for step, dur in phrase:
                deg = [57, 60, 62, 64, 67, 69, 72][step % 7]
                s.note("lead", deg, t, dur)
                t += dur
    return s, bars * 4 * s.beat


def build_track2():
    """Neon Cascade - 128 BPM, E minor, driving. 72 s."""
    s = Song(128)
    bars = 64
    for bar in range(bars):
        b0 = bar * 4
        if bar >= 2:
            for b in range(4):
                s.note("kick", 0, b0 + b, 1)
                if b % 2 == 1:
                    s.note("hat", 0, b0 + b + 0.5, 0.5)
                else:
                    s.note("hat", 0, b0 + b, 0.5)
        roots = [40, 40, 43, 45]  # E2 E2 G2 A2
        root = roots[bar % 4]
        if bar >= 4:
            s.note("bass", root, b0 + 0, 0.75)
            s.note("bass", root, b0 + 1, 0.75)
            s.note("bass", root + 7, b0 + 1.75, 0.25)
            s.note("bass", root, b0 + 2, 0.75)
            s.note("bass", root + 12, b0 + 3, 0.75)
        if bar >= 8:
            pad_notes = [midi_hz(root + 12), midi_hz(root + 16), midi_hz(root + 19)]
            if bar % 4 == 0:
                s.note("pad", pad_notes, b0, 4)
        # arpeggio lead
        if bar >= 12 and (bar % 16) < 12:
            arp = [64, 67, 71, 76] if bar % 8 < 4 else [64, 67, 71, 79]
            for k, deg in enumerate(arp):
                s.note("lead", deg, b0 + k, 0.9)
    return s, bars * 4 * s.beat


def build_track3():
    """Drift Theory - 150 BPM, C minor, darker and faster. 66 s."""
    s = Song(150)
    bars = 66
    for bar in range(bars):
        b0 = bar * 4
        if bar >= 1:
            s.note("kick", 0, b0 + 0, 1)
            s.note("kick", 0, b0 + 2.5, 0.5)
            if bar >= 4:
                s.note("hat", 0, b0 + 1, 0.5)
                s.note("hat", 0, b0 + 3, 0.5)
                if bar % 4 == 3:
                    s.note("snare", 0, b0 + 3.5, 0.5)
        roots = [48, 46, 44, 43]  # C3 Bb2 Ab2 G2
        root = roots[bar % 4]
        if bar >= 2:
            s.note("bass", root - 12, b0 + 0, 0.5)
            s.note("bass", root - 12, b0 + 1.5, 0.5)
            s.note("bass", root - 12, b0 + 3, 0.5)
        if bar >= 6 and (bar % 8) < 6:
            mel = [(0, 0.5), (3, 0.5), (5, 0.5), (7, 0.5), (5, 1), (3, 1)]
            scale = [60, 62, 63, 65, 67, 68, 70, 72]
            t = b0
            for step, dur in mel:
                s.note("lead", scale[step % 8], t, dur)
                t += dur
        if bar % 4 == 0 and bar >= 8:
            pad_notes = [midi_hz(root), midi_hz(root + 3), midi_hz(root + 7)]
            s.note("pad", pad_notes, b0, 4)
    return s, bars * 4 * s.beat


# ---------------------------------------------------------------------------


def finish(song, seconds, path):
    buf = song.buf[: int(seconds * RATE)]
    # normalize + soft clip
    peak = max(abs(v) for v in buf) or 1.0
    gain = 0.88 / peak
    out = []
    for v in buf:
        v *= gain
        v = math.tanh(v * 1.1)  # gentle saturation
        out.append(v)
    # tiny fade out at the end
    fade = int(0.8 * RATE)
    for i in range(fade):
        out[len(out) - fade + i] *= i / fade

    with wave.open(path, "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(RATE)
        frames = b"".join(
            struct.pack("<h", max(-32767, min(32767, int(v * 32767)))) for v in out
        )
        w.writeframes(frames)
    digest = hashlib.sha256(open(path, "rb").read()).hexdigest()
    print(f"{path}: {seconds:.1f}s, sha256={digest}")


def main():
    os.makedirs("assets/music", exist_ok=True)
    s1, d1 = build_track1()
    finish(s1, d1, "assets/music/first_pulse.wav")
    s2, d2 = build_track2()
    finish(s2, d2, "assets/music/neon_cascade.wav")
    s3, d3 = build_track3()
    finish(s3, d3, "assets/music/drift_theory.wav")
    print("All bundled tracks generated. Composed for Tempo Drift (CC0, see CREDITS.md).")


if __name__ == "__main__":
    main()
