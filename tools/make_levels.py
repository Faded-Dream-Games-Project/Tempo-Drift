#!/usr/bin/env python3
"""Tempo Drift — campaign level generator.

Builds the bundled levels/campaign/*.json files. Every level is pure JSON
data (never code), objects are placed on musical beats of their bundled
track, and every level is verified completable by the test suite's
auto-jump bot (tests/test_levels.c) before it ships.

Usage: python3 tools/make_levels.py
"""

import hashlib
import json
import os

# world constants (must match src/core/td.h)
TILE = 48.0
BASE_SPEED = 300.0
TILES_PER_SEC = BASE_SPEED / TILE  # 6.25


def sha256_of(path):
    return hashlib.sha256(open(path, "rb").read()).hexdigest()


class LevelBuilder:
    def __init__(self, name, author, difficulty, track_path, title, artist):
        self.name = name
        self.author = author
        self.difficulty = difficulty
        self.objs = []
        self.speed_zones = [(0, 1.0)]
        # beat grid
        self.bpm = None
        self.track = track_path
        self.title = title
        self.artist = artist
        self.duration = None

    def set_bpm(self, bpm):
        self.bpm = bpm
        self.tpb = TILES_PER_SEC * 60.0 / bpm  # tiles per beat

    def load_duration(self, path):
        import wave

        with wave.open(path) as w:
            self.duration = w.getnframes() / w.getframerate()

    def x(self, beat):
        """x position (tiles) of a beat, honoring speed zones."""
        x = 0.0
        t = 0.0  # beats elapsed in current zone
        for i, (zx, mult) in enumerate(self.speed_zones):
            # zone starts at tile zx = beat-time? zones defined in beats here,
            # converted to tiles lazily; we track beats per zone instead
            pass
        # simpler: walk zones defined as (beat, mult)
        bx = 0.0
        cur_mult = 1.0
        prev_beat = 0.0
        for zb, mult in self.speed_zones:
            if zb >= beat:
                break
            x += self.tpb * cur_mult * (zb - prev_beat)
            prev_beat = zb
            cur_mult = mult
        x += self.tpb * cur_mult * (beat - prev_beat)
        return x

    def obj(self, type_, beat, y=0, **props):
        o = {"type": type_, "x": round(self.x(beat), 3), "y": y}
        if props:
            o["props"] = props
        self.objs.append(o)

    def speed_portal(self, beat, mult):
        # speed zones are stored as portals; also update the grid mapping
        self.speed_zones.append((beat, mult))
        o = {"type": "speed", "x": round(self.x(beat), 3), "y": 0,
             "props": {"speed": mult}}
        self.objs.append(o)

    def mult_at(self, beat):
        m = 1.0
        for zb, mult in self.speed_zones:
            if beat >= zb:
                m = mult
        return m

    def to_json(self):
        objs = sorted(self.objs, key=lambda o: (o["x"], o["y"]))
        # de-duplicate identical positions is unnecessary; the validator
        # tolerates everything we emit here
        return {
            "version": 1,
            "meta": {
                "name": self.name,
                "author": self.author,
                "description": self.description,
                "difficulty": self.difficulty,
            },
            "music": {
                "title": self.title,
                "artist": self.artist,
                "file": os.path.basename(self.track),
                "duration": round(self.duration, 3),
                "sha256": sha256_of(self.track),
            },
            "objects": objs,
        }

    description = ""


def safe_density_gaps(mult):
    """Minimum beat gap between hazards so a jump always fits between them."""
    # a jump covers 4.19*mult tiles and needs ~2.3*mult tiles of floor after
    # landing to react; in beats this is (4.19 + 2.3)*mult / tpb
    return (4.19 + 2.3) * mult  # tiles


def build_first_steps(lb):
    """Level 1: gentle on-beat singles, one checkpoint, no speedups."""
    lb.description = "Learn the beat. Jump the pulses, mind the gaps."
    lb.set_bpm(100)  # 3.75 tiles/beat
    # intro: first spike on beat 8
    beats = range(8, 96, 2)  # every 2 beats
    for i, b in enumerate(beats):
        if i % 4 == 3:
            lb.obj("pit", b, 0, w=2)
        elif i % 8 in (1, 6):
            lb.obj("spike", b)
            lb.obj("spike", b + 1.0 / lb.tpb)  # double (offset in beats)
        else:
            lb.obj("spike", b)
    lb.obj("checkpoint", 52)
    lb.obj("finish", 98)
    lb.description += " 100 BPM warm-up."


def build_neon_cascade(lb):
    """Level 2: block hops, wider pits, a 1.25x speed portal mid-run."""
    lb.description = "The city speeds up halfway. Keep your feet."
    lb.set_bpm(128)  # 2.93 tiles/beat
    b = 10
    i = 0
    while b < 150:
        m = lb.mult_at(b)
        if i % 7 == 6:
            lb.obj("pit", b, 0, w=2)
            b += 2.5
        elif i % 7 == 3:
            # block step with a spike after it
            lb.obj("block", b, 0, w=3, h=1)
            lb.obj("spike", b + 5.0 / lb.tpb)
            b += 3.0
        elif i % 7 in (4,):
            lb.obj("spike", b)
            lb.obj("spike", b + 1.0 / lb.tpb)
            b += 2.5
        else:
            lb.obj("spike", b)
            b += 2.0
        if abs(b - 78) < 1 and m == 1.0:
            lb.speed_portal(b, 1.25)
        i += 1
    lb.obj("checkpoint", 60)
    lb.obj("checkpoint", 110)
    lb.obj("finish", 152)


def build_drift_theory(lb):
    """Level 3: denser, a 1.5x portal and pad launches."""
    lb.description = "Fast theory: pads, platforms, 150 BPM."
    lb.set_bpm(150)  # 2.5 tiles/beat
    b = 8
    i = 0
    while b < 170:
        m = lb.mult_at(b)
        if i % 9 == 8:
            lb.obj("pad", b, 0, power=1.35)
            lb.obj("block", b + 3.0 / lb.tpb, 0, w=5, h=3)
            b += 8
        elif i % 9 in (4, 5):
            lb.obj("spike", b)
            lb.obj("spike", b + 1.0 / lb.tpb)
            b += 2.2
        elif i % 9 == 6:
            lb.obj("pit", b, 0, w=3)
            b += 3.0
        else:
            lb.obj("spike", b)
            b += 1.8
        if abs(b - 60) < 1 and m == 1.0:
            lb.speed_portal(b, 1.5)
        i += 1
    lb.obj("checkpoint", 55)
    lb.obj("checkpoint", 100)
    lb.obj("checkpoint", 145)
    lb.obj("finish", 172)


def build_encore_rush(lb):
    """Level 4: encore on the first track's beat grid, 1.5x throughout."""
    lb.description = "First Pulse again - at 1.5x. All beats, all spikes."
    lb.set_bpm(100)
    lb.speed_portal(4, 1.5)
    b = 10
    while b < 92:
        lb.obj("spike", b)
        lb.obj("spike", b + 1.0 / lb.tpb)
        b += 1.9
        if int(b) % 17 == 0:
            lb.obj("pit", b, 0, w=4)
            b += 3.2
    lb.obj("checkpoint", 40)
    lb.obj("checkpoint", 70)
    lb.obj("finish", 94)


def main():
    os.makedirs("levels/campaign", exist_ok=True)
    levels = [
        ("levels/campaign/01_first_steps.json", build_first_steps,
         "First Steps", 1, "assets/music/first_pulse.wav", "First Pulse",
         "Tempo Drift"),
        ("levels/campaign/02_neon_cascade.json", build_neon_cascade,
         "Neon Cascade", 2, "assets/music/neon_cascade.wav", "Neon Cascade",
         "Tempo Drift"),
        ("levels/campaign/03_drift_theory.json", build_drift_theory,
         "Drift Theory", 3, "assets/music/drift_theory.wav", "Drift Theory",
         "Tempo Drift"),
        ("levels/campaign/04_encore_rush.json", build_encore_rush,
         "Encore Rush", 4, "assets/music/first_pulse.wav", "First Pulse",
         "Tempo Drift"),
    ]
    for path, fn, name, diff, track, title, artist in levels:
        lb = LevelBuilder(name, "Tempo Drift", diff, track, title, artist)
        lb.load_duration(track)
        fn(lb)
        data = lb.to_json()
        with open(path, "w") as f:
            json.dump(data, f, indent=2)
            f.write("\n")
        print(f"{path}: {len(data['objects'])} objects, ends at "
              f"{data['objects'][-1]['x']:.0f} tiles")


if __name__ == "__main__":
    main()
