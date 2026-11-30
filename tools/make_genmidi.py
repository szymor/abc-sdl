#!/usr/bin/env python3
"""Build src/genmidi_freedoom.h, the FM instrument bank for the music synth.

The bank is Freedoom's GENMIDI (BSD 3-Clause, Contributors to the Freedoom
project): 128 General MIDI melodic instruments and 47 percussion sounds as
2-operator OPL patches, in the DMX "#OPL_II#" GENMIDI layout.

Freedoom builds GENMIDI with its own script (lumps/genmidi/mkgenmidi).  This
tool produces the same bytes without running Freedoom's code: it reads the
instrument table (config.py) with the `ast` module as plain data and the
Creative SBI instrument files as bytes, then encodes them as genmidi.py does.

    git clone --depth 1 --filter=blob:none --sparse https://github.com/freedoom/freedoom
    git -C freedoom sparse-checkout set lumps/genmidi
    python3 tools/make_genmidi.py freedoom/lumps/genmidi
"""

import argparse
import ast
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
NUM_INSTRUMENTS = 175

OCTAVES = {"On5": 0, "On4": 12, "On3": 24, "On2": 36, "On1": 48, "O0": 60,
           "O1": 72, "O2": 84, "O3": 96, "O4": 108, "O5": 120}
NOTES = {"C": 0, "Cs": 1, "Db": 1, "D": 2, "Ds": 3, "Eb": 3, "E": 4, "F": 5,
         "Fs": 6, "Gb": 6, "G": 7, "Gs": 8, "Ab": 8, "A": 9, "As": 10,
         "Bb": 10, "B": 11}

SBI_FIELDS = ["m_am_vibrato_eg", "c_am_vibrato_eg", "m_ksl_volume", "c_ksl_volume",
              "m_attack_decay", "c_attack_decay", "m_sustain_release",
              "c_sustain_release", "m_waveform", "c_waveform", "feedback_fm"]
GENMIDI_FIELDS = ["m_am_vibrato_eg", "m_attack_decay", "m_sustain_release",
                  "m_waveform", "m_ksl", "m_volume", "feedback_fm",
                  "c_am_vibrato_eg", "c_attack_decay", "c_sustain_release",
                  "c_waveform", "c_ksl", "c_volume", "null", "note_offset"]


def read_sbi(path: Path) -> dict:
    data = path.read_bytes()
    if data[:4] != b"SBI\x1a":
        raise SystemExit(f"{path}: not an SBI file")
    voice = {"name": data[4:36].decode("ascii").rstrip("\0").rstrip()}
    for i, field in enumerate(SBI_FIELDS):
        voice[field] = data[36 + i]
    return voice


def value(node):
    """Evaluate the few literal forms config.py uses, without executing it."""
    if isinstance(node, ast.Constant):
        return node.value
    if isinstance(node, ast.UnaryOp) and isinstance(node.op, (ast.USub, ast.UAdd)):
        v = value(node.operand)
        return -v if isinstance(node.op, ast.USub) else v
    if isinstance(node, ast.Attribute) and isinstance(node.value, ast.Name):
        return OCTAVES[node.value.id] + NOTES[node.attr]
    raise SystemExit(f"unsupported expression in config.py: {ast.dump(node)}")


def instruments(config: Path) -> list:
    tree = ast.parse(config.read_text())
    lists = {}
    for stmt in tree.body:
        if isinstance(stmt, ast.Assign) and isinstance(stmt.value, ast.List):
            lists[stmt.targets[0].id] = stmt.value.elts
    out = []
    for node in lists["INSTRUMENTS"] + lists["PERCUSSION"]:
        if isinstance(node, ast.Name) and node.id == "NullInstrument":
            out.append({"files": ["dummy.sbi"], "off1": 0, "off2": 0, "note": None, "tune": 0})
            continue
        if not (isinstance(node, ast.Call) and node.func.id == "Instrument"):
            raise SystemExit(f"unexpected entry in config.py: {ast.dump(node)}")
        spec = {"files": [value(a) for a in node.args], "off1": 0, "off2": 0,
                "note": None, "tune": 0}
        for kw in node.keywords:
            spec[kw.arg] = value(kw.value)
        out.append(spec)
    if len(out) != NUM_INSTRUMENTS:
        raise SystemExit(f"expected {NUM_INSTRUMENTS} instruments, got {len(out)}")
    return out


def encode_voice(voice: dict, offset: int) -> bytes:
    r = dict(voice)
    r["m_ksl"] = voice["m_ksl_volume"] & 0xC0
    r["m_volume"] = voice["m_ksl_volume"] & 0x3F
    r["c_ksl"] = voice["c_ksl_volume"] & 0xC0
    r["c_volume"] = voice["c_ksl_volume"] & 0x3F
    r["null"] = 0
    r["note_offset"] = offset
    return struct.pack("<BBBBBBBBBBBBBBh", *(r[k] for k in GENMIDI_FIELDS))


def build(src: Path) -> bytes:
    specs = instruments(src / "config.py")
    inst = src / "instruments"
    dummy = read_sbi(inst / "dummy.sbi")
    body, names = [], []
    for spec in specs:
        v1 = read_sbi(inst / spec["files"][0])
        flags = 0
        if len(spec["files"]) > 1:
            flags |= 0x0004
            v2, off2 = read_sbi(inst / spec["files"][1]), spec["off2"]
        else:
            v2, off2 = dummy, 0
        fixed = 0
        if spec["note"] is not None:
            flags |= 0x0001
            fixed = spec["note"]
        body.append(struct.pack("<hBB", flags, 128 + spec["tune"], fixed)
                    + encode_voice(v1, spec["off1"]) + encode_voice(v2, off2))
        names.append(struct.pack("32s", v1["name"].encode("ascii")))
    return b"#OPL_II#" + b"".join(body) + b"".join(names)


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("genmidi_dir", help="Freedoom lumps/genmidi directory")
    ap.add_argument("--out", default=str(ROOT / "src" / "genmidi_freedoom.h"))
    ap.add_argument("--commit", default="", help="Freedoom commit id, recorded in the header")
    a = ap.parse_args()
    data = build(Path(a.genmidi_dir))
    lines = [
        "/* Generated by tools/make_genmidi.py -- do not edit.",
        " *",
        " * Freedoom GENMIDI instrument bank (DMX \"#OPL_II#\" format, "
        f"{len(data)} bytes).",
        " * Copyright (c) 2001-2024 Contributors to the Freedoom project.",
        " * BSD 3-Clause licence; see third_party/LICENSES.md.",
        f" * Source: https://github.com/freedoom/freedoom lumps/genmidi{(' @ ' + a.commit) if a.commit else ''}",
        " */",
        "static const unsigned char genmidi_freedoom[] = {",
    ]
    for i in range(0, len(data), 16):
        lines.append("    " + ", ".join(f"0x{b:02x}" for b in data[i:i + 16]) + ",")
    lines.append("};")
    Path(a.out).write_text("\n".join(lines) + "\n")
    print(f"wrote {a.out} ({len(data)} bytes of bank data)")


if __name__ == "__main__":
    main()
