#!/usr/bin/env python3
"""Reference MIDI event dump for checking src/midi.c (REPAIR_PLAN R2).

Prints the same format as `abc-sdl --midi-dump FILE`: one line per channel
event, "<tick> <time_us> <status> <d1> <d2>", merged over all tracks in time
order, with times from the file's tempo map.  Uses the independent `mido`
library (pip install mido), so the two parsers share no code.

    python3 tools/midi_dump.py FILE.MID
    python3 tools/midi_dump.py --compare BUILD/abc-sdl DIR_WITH_MID_FILES
"""

import argparse
import subprocess
import sys
from pathlib import Path

import mido


def dump(path: str) -> list:
    mid = mido.MidiFile(path)
    tempo = 500000
    tick = 0
    now = 0.0
    lines = []
    for msg in mido.merge_tracks(mid.tracks):
        tick += msg.time
        now += mido.tick2second(msg.time, mid.ticks_per_beat, tempo) * 1e6
        if msg.is_meta:
            if msg.type == "set_tempo":
                tempo = msg.tempo
            continue
        if msg.type == "sysex":
            continue
        b = msg.bytes()
        b += [0] * (3 - len(b))
        lines.append((tick, round(now), b[0], b[1], b[2]))
    return lines


def parse_port(text: str) -> list:
    out = []
    for line in text.splitlines():
        if line.startswith("#") or not line.strip():
            continue
        t, us, st, d1, d2 = line.split()
        out.append((int(t), int(us), int(st, 16), int(d1, 16), int(d2, 16)))
    return out


def compare(binary: str, folder: str) -> int:
    bad = 0
    files = sorted(p for p in Path(folder).iterdir() if p.suffix.lower() == ".mid")
    for p in files:
        ref = dump(str(p))
        got = parse_port(subprocess.run([binary, "--midi-dump", str(p)], check=True,
                                        capture_output=True, text=True).stdout)
        ok = len(ref) == len(got) and all(
            a[0] == b[0] and abs(a[1] - b[1]) <= 1 and a[2:] == b[2:] for a, b in zip(ref, got))
        print(f"{'ok  ' if ok else 'DIFF'} {p.name}: {len(got)} events (mido {len(ref)})")
        if not ok:
            bad += 1
            for i, (a, b) in enumerate(zip(ref, got)):
                if not (a[0] == b[0] and abs(a[1] - b[1]) <= 1 and a[2:] == b[2:]):
                    print(f"     first difference at event {i}: mido {a} port {b}")
                    break
    print(f"{len(files) - bad}/{len(files)} files match")
    return 1 if bad or not files else 0


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--compare", nargs=2, metavar=("BINARY", "DIR"))
    ap.add_argument("file", nargs="?")
    a = ap.parse_args()
    if a.compare:
        return compare(*a.compare)
    if not a.file:
        ap.error("give a MIDI file or --compare")
    for line in dump(a.file):
        print("%d %d %02X %02X %02X" % line)
    return 0


if __name__ == "__main__":
    sys.exit(main())
