#!/usr/bin/env python3
"""Cross-check the C format readers against independent Python ones (R6).

For every scene file on the disc:
  * DFM: `abc-tool dump-scene` must equal the same canonical dump produced
    from docs/abc-re/tools/dfm.py (the RE project's own parser).
  * BMP: `abc-tool dump-bmp` must equal what Pillow decodes from the same
    blobs: size, depth, palette and pixel indices (as CRC-32 checksums).

    python3 tools/check_formats.py build/abc-tool DATA_DIR

Needs Pillow.  Exit status 1 on any difference.
"""

import io
import struct
import subprocess
import sys
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "docs" / "abc-re" / "tools"))
import dfm  # noqa: E402  (abc-re's parser)
from PIL import Image  # noqa: E402


def esc(b: bytes) -> str:
    return "".join(chr(c) if 0x20 <= c <= 0x7E and c not in (0x22, 0x5C) else "\\x%02x" % c
                   for c in b)


def value(v) -> str:
    if v is None:
        return "null"
    if isinstance(v, bool):
        return "true" if v else "false"
    if isinstance(v, int):
        return "int %d" % v
    if isinstance(v, float):
        return "float %.17g" % v
    if isinstance(v, bytes):
        return 'str "%s"' % esc(v)
    if isinstance(v, list):
        return "list [%s]" % ", ".join(value(x) for x in v)
    if isinstance(v, tuple) and v[0] == "bin":
        return "bin %d %08x" % (len(v[1]), zlib.crc32(v[1]))
    if isinstance(v, tuple) and v[0] == "set":
        return "set [%s]" % ", ".join(esc(x) for x in v[1])
    raise ValueError("value type not in Delphi 1 data: %r" % (v,))


def component(o, depth, out):
    out.append("%sobject %s %s" % ("  " * depth, esc(o["class"].encode("cp1250")),
                                   esc(o["name"].encode("cp1250"))))
    for k, v in o["props"].items():
        out.append("%s%s = %s" % ("  " * (depth + 1), esc(k.encode("cp1250")), value(v)))
    for c in o["children"]:
        component(c, depth + 1, out)


def scene_dump(path: Path) -> str:
    out = []
    for i, rec in enumerate(dfm.parse_records(path.read_bytes())):
        out.append("record %d" % i)
        component(rec, 0, out)
    return "\n".join(out) + "\n"


def unwrap(b: bytes):
    if b[:2] == b"BM":
        return b
    if b[:8] == b"\x07TBitmap":
        return b[12:]
    if b[4:6] == b"BM":
        return b[4:]
    return None


def bitmap_lines(path: Path) -> str:
    out = []
    for i, rec in enumerate(dfm.parse_records(path.read_bytes())):
        for o in dfm.walk(rec):
            for k, v in o["props"].items():
                if not (isinstance(v, tuple) and v[0] == "bin"):
                    continue
                bm = unwrap(v[1])
                if bm is None:
                    continue
                where = "%d/%s.%s" % (i, o["name"], k)
                bpp = struct.unpack("<H", bm[28:30])[0]
                clr_used = struct.unpack("<I", bm[46:50])[0]
                im = Image.open(io.BytesIO(bm))
                im.load()
                w, h = im.size
                if bpp <= 8:
                    ncol = clr_used or (1 << bpp)
                    if im.mode == "1":
                        idx = bytes(1 if p else 0 for p in im.convert("L").tobytes())
                    else:
                        idx = im.tobytes()
                    pal = bytes(im.getpalette()[: ncol * 3]) if im.mode == "P" else \
                        bytes(c for k_ in range(ncol) for c in ((0, 0, 0), (255, 255, 255))[k_])
                    pix, pcrc = zlib.crc32(idx), zlib.crc32(pal)
                else:
                    ncol, pix, pcrc = 0, zlib.crc32(im.convert("RGB").tobytes()), 0
                out.append("%s %dx%d bpp %d colors %d pixels %08x palette %08x"
                           % (where, w, h, bpp, ncol, pix, pcrc))
    return "\n".join(out) + ("\n" if out else "")


def main() -> int:
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    tool, data = sys.argv[1], Path(sys.argv[2])
    frm = next(p for p in data.iterdir() if p.name.lower() == "frm")
    files = sorted(p for p in frm.iterdir() if p.suffix.lower() == ".frm")
    bad = {"DFM": 0, "BMP": 0}
    for p in files:
        for kind, cmd, ref in (("DFM", "dump-scene", scene_dump), ("BMP", "dump-bmp", bitmap_lines)):
            got = subprocess.run([tool, cmd, str(p)], capture_output=True, text=True,
                                 encoding="latin-1").stdout
            want = ref(p)
            if got != want:
                bad[kind] += 1
                g, w = got.splitlines(), want.splitlines()
                n = next((i for i, (a, b) in enumerate(zip(g, w)) if a != b), min(len(g), len(w)))
                print("%s %s differs at line %d:\n  C:      %s\n  Python: %s" % (
                    kind, p.name, n + 1, g[n] if n < len(g) else "<end>",
                    w[n] if n < len(w) else "<end>"))
    for kind in bad:
        print("%s: %d/%d scene files match" % (kind, len(files) - bad[kind], len(files)))
    return 1 if any(bad.values()) else 0


if __name__ == "__main__":
    sys.exit(main())
