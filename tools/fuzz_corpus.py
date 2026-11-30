#!/usr/bin/env python3
"""Seed inputs for the fuzz targets (tests/fuzz), taken from the user's disc.

Writes into OUT (a build folder; never commit it: the files are disc data):
  dfm/   the 12 smallest scene files
  bmp/   up to 16 embedded bitmap blobs from them
  wav/   up to 12 embedded WAV blobs from them
  midi/  all MIDI files
  ne/    ABC.EXE

    python3 tools/fuzz_corpus.py DATA_DIR OUT_DIR
"""

import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "docs" / "abc-re" / "tools"))
import dfm  # noqa: E402


def child(folder: Path, name: str) -> Path:
    return next(p for p in folder.iterdir() if p.name.lower() == name.lower())


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    data, out = Path(sys.argv[1]), Path(sys.argv[2])
    for sub in ("dfm", "bmp", "wav", "midi", "ne"):
        (out / sub).mkdir(parents=True, exist_ok=True)
    frm = child(data, "FRM")
    scenes = sorted((p for p in frm.iterdir() if p.suffix.lower() == ".frm"),
                    key=lambda p: p.stat().st_size)[:12]
    nb = nw = 0
    for p in scenes:
        b = p.read_bytes()
        (out / "dfm" / p.name).write_bytes(b)
        for rec in dfm.parse_records(b):
            for o in dfm.walk(rec):
                for v in o["props"].values():
                    if not (isinstance(v, tuple) and v[0] == "bin"):
                        continue
                    d = v[1]
                    if d[:4] == b"RIFF" and nw < 12 and len(d) < 60000:
                        (out / "wav" / f"{nw}.wav").write_bytes(d)
                        nw += 1
                    elif (d[4:6] == b"BM" or d[:8] == b"\x07TBitmap") and nb < 16 and len(d) < 40000:
                        (out / "bmp" / f"{nb}.bin").write_bytes(d)
                        nb += 1
    for p in child(data, "MIDI").iterdir():
        if p.suffix.lower() == ".mid":
            shutil.copy(p, out / "midi" / p.name)
    shutil.copy(child(data, "ABC.EXE"), out / "ne" / "ABC.EXE")
    print(f"corpus: {len(scenes)} scenes, {nb} bitmaps, {nw} WAVs, MIDI, ABC.EXE -> {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
