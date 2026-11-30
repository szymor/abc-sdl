#!/usr/bin/env python3
"""Build addon/IGLO/igloo.bmp from the Wikimedia Commons photo.

Source: "Un igloo ma non siamo in alaska ma nei pressi della Pala di Santa"
by Maurizio Ceol, CC BY 3.0,
https://commons.wikimedia.org/wiki/File:Un_igloo_ma_non_siamo_in_alaska_ma_nei_pressi_della_Pala_di_Santa_-_panoramio.jpg

Change made: the 4000x3000 original is box-filtered down to 320x240 (the size
of the disc's photo stills) and saved as a 24-bit BMP, which SDL loads on
every platform.  The TV border is added at run time from the user's disc
(src/recipes.c); it is never part of this file.

    python3 tools/make_iglo_photo.py                 # download from Commons
    python3 tools/make_iglo_photo.py --src photo.jpg # use a local copy
"""

import argparse
import hashlib
import io
import urllib.request
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
URL = ("https://upload.wikimedia.org/wikipedia/commons/6/64/"
       "Un_igloo_ma_non_siamo_in_alaska_ma_nei_pressi_della_Pala_di_Santa_-_panoramio.jpg")
SHA256 = "89ea1f3bce5cc96043232115a9e71f5a47520a22a6e6c621f5d366083459468e"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--src", help="local copy of the Commons JPEG")
    ap.add_argument("--out", default=str(ROOT / "addon" / "IGLO" / "igloo.bmp"))
    a = ap.parse_args()
    if a.src:
        data = Path(a.src).read_bytes()
    else:
        req = urllib.request.Request(URL, headers={"User-Agent": "abc-sdl-tools/1.0"})
        data = urllib.request.urlopen(req).read()
    digest = hashlib.sha256(data).hexdigest()
    if digest != SHA256:
        raise SystemExit(f"unexpected source file (sha256 {digest})")
    img = Image.open(io.BytesIO(data)).convert("RGB")
    img = img.resize((320, 240), Image.BOX)
    out = Path(a.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    img.save(out, format="BMP")
    print(f"wrote {out}")


if __name__ == "__main__":
    main()
