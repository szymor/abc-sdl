#!/usr/bin/env python3
"""Generate the Android launcher icons.

The icon is project-made: three toy letter blocks, A, B and C, drawn
entirely by this script from simple shapes (no font, no game data).  It
replaces an earlier icon made from the game's ABC.EXE, which was disc-derived
(docs/PORTING_GUIDELINES.md rule 2).

Everything is drawn at 8x the target size and downsampled, so the output only
depends on Pillow.  Run from anywhere:

    python3 tools/make_android_icon.py
"""

from pathlib import Path

from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parent.parent
RES = ROOT / "android/app/src/main/res"

LEGACY_SIZES = {"mdpi": 48, "hdpi": 72, "xhdpi": 96, "xxhdpi": 144, "xxxhdpi": 192}
# Adaptive icons are 108x108 dp; launcher masks may clip anything outside the
# central 66 dp circle, so the blocks stay inside it.
ADAPTIVE_SIZES = {"mdpi": 108, "hdpi": 162, "xhdpi": 216, "xxhdpi": 324, "xxxhdpi": 432}
SAFE_CONTENT = 66 / 108

BACKGROUND = (223, 241, 255)  # also android/app/src/main/res/values/colors.xml
OUTLINE = (40, 44, 70)
LETTER = (255, 255, 255)
# (face colour, letter, centre x, centre y) on a 100x100 design grid.
# Drawn in this order: B sits on top of A and C.
BLOCKS = [
    ((228, 64, 60), "A", 28, 66),
    ((60, 130, 220), "C", 72, 66),
    ((250, 190, 40), "B", 50, 31),
]
BLOCK = 40  # block edge on the design grid
SS = 8      # supersampling factor


def draw_letter(d: ImageDraw.ImageDraw, ch: str, cx: float, cy: float, s: float,
                face: tuple) -> None:
    """Draw a bold geometric letter centred at (cx, cy); s = design unit."""
    w = 5.5 * s  # stroke width
    h = 12 * s   # half height
    col = LETTER
    if ch == "A":
        top = (cx, cy - h)
        d.line([(cx - 9 * s, cy + h), top, (cx + 9 * s, cy + h)], fill=col, width=round(w), joint="curve")
        d.line([(cx - 5 * s, cy + 3.5 * s), (cx + 5 * s, cy + 3.5 * s)], fill=col, width=round(w * 0.8))
    elif ch == "B":
        # Two filled bowls (rectangle + right half ellipse) with their
        # counters cut out in the block colour, so all strokes meet cleanly.
        xl, xm = cx - 8 * s, cx + 1 * s
        yt, ym, yb = cy - h - w / 2, cy - 0.5 * s, cy + h + w / 2
        for (ya, yz, grow) in ((yt, ym + w / 2, 0.0), (ym - w / 2, yb, 1.0 * s)):
            r = (yz - ya) / 2
            d.rectangle([xl, ya, xm, yz], fill=col)
            d.pieslice([xm - r - grow, ya, xm + r + grow, yz], -90, 90, fill=col)
            ia, iz = ya + w, yz - w
            ir = (iz - ia) / 2
            d.rectangle([xl + w, ia, xm, iz], fill=face)
            d.pieslice([xm - ir - grow, ia, xm + ir + grow, iz], -90, 90, fill=face)
    elif ch == "C":
        r = h
        d.arc([cx - r + 2 * s, cy - r, cx + r + 2 * s, cy + r], 45, 315, fill=col, width=round(w))


def render(size: int, content: float, background: bool) -> Image.Image:
    big = size * SS
    img = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    if background:
        d.rounded_rectangle([0, 0, big - 1, big - 1], radius=big * 0.22, fill=BACKGROUND + (255,))
    s = big * content / 100.0           # design unit in pixels
    off = (big - 100 * s) / 2
    for face, ch, x, y in BLOCKS:
        cx, cy = off + x * s, off + y * s
        half = BLOCK / 2 * s
        # Shadow, outline and face.
        d.rounded_rectangle([cx - half + 2 * s, cy - half + 3 * s, cx + half + 2 * s, cy + half + 3 * s],
                            radius=6 * s, fill=(0, 0, 0, 60))
        d.rounded_rectangle([cx - half, cy - half, cx + half, cy + half], radius=6 * s,
                            fill=face + (255,), outline=OUTLINE + (255,), width=round(2.2 * s))
        draw_letter(d, ch, cx, cy, s, face + (255,))
    return img.resize((size, size), Image.Resampling.LANCZOS)


def main() -> None:
    for density, size in LEGACY_SIZES.items():
        out = RES / f"mipmap-{density}"
        out.mkdir(parents=True, exist_ok=True)
        render(size, 0.92, True).save(out / "ic_launcher.png")
    for density, size in ADAPTIVE_SIZES.items():
        out = RES / f"mipmap-{density}"
        render(size, SAFE_CONTENT, False).save(out / "ic_launcher_foreground.png")
    print("wrote launcher icons")


if __name__ == "__main__":
    main()
