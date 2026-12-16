#!/usr/bin/env python3
"""Generate the bundled artwork: soft abstract "paintings", made from a seed.

Standard library only. Writes PNGs to Assets/Art/. Every image is generated
here, so the plug-in ships with no third-party artwork.

    python3 Tools/make_art.py            # 7 images, seeds 1..7
    python3 Tools/make_art.py --count 12 --seed 40
"""
import argparse, math, random, struct, zlib
from pathlib import Path

W, H = 480, 640

PALETTES = [
    [(18, 22, 38), (232, 93, 63), (245, 200, 120), (60, 110, 160)],
    [(12, 30, 28), (90, 170, 140), (240, 225, 190), (200, 80, 90)],
    [(30, 18, 40), (150, 90, 200), (250, 180, 150), (40, 160, 190)],
    [(240, 232, 215), (30, 60, 110), (220, 120, 60), (120, 150, 90)],
    [(20, 20, 20), (210, 60, 50), (230, 220, 200), (90, 90, 120)],
    [(25, 40, 60), (240, 170, 60), (120, 200, 210), (230, 110, 140)],
    [(235, 225, 205), (60, 90, 70), (190, 70, 50), (40, 50, 90)],
]


def png(path, w, h, rows):
    raw = b"".join(b"\x00" + bytes(r) for r in rows)
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                     + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def painting(seed):
    rnd = random.Random(seed)
    pal = PALETTES[seed % len(PALETTES)]
    ground = pal[0]
    blobs = []
    for _ in range(rnd.randint(4, 7)):
        blobs.append((rnd.uniform(0, W), rnd.uniform(0, H), rnd.uniform(60, 220), rnd.uniform(0.35, 0.85),
                      rnd.choice(pal[1:]), rnd.uniform(0.6, 1.6)))
    bands = [(rnd.uniform(0, math.tau), rnd.uniform(0.004, 0.012), rnd.uniform(0.04, 0.10), rnd.choice(pal[1:]))
             for _ in range(2)]
    rows = []
    for y in range(H):
        row = bytearray()
        for x in range(W):
            r, g, b = ground
            for ang, freq, amt, col in bands:  # broad diagonal washes
                t = (math.sin((x * math.cos(ang) + y * math.sin(ang)) * freq) + 1) * 0.5 * amt
                r, g, b = r + (col[0] - r) * t, g + (col[1] - g) * t, b + (col[2] - b) * t
            for bx, by, rad, alpha, col, squash in blobs:  # soft-edged shapes
                d = math.hypot((x - bx) / squash, (y - by) * squash) / rad
                if d < 1.25:
                    a = alpha * max(0.0, min(1.0, (1.25 - d) * 2.2))
                    r, g, b = r + (col[0] - r) * a, g + (col[1] - g) * a, b + (col[2] - b) * a
            n = rnd.uniform(-6, 6)  # canvas grain
            row += bytes((max(0, min(255, int(r + n))), max(0, min(255, int(g + n))), max(0, min(255, int(b + n)))))
        rows.append(row)
    return rows


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--count", type=int, default=7)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--out", default=str(Path(__file__).resolve().parent.parent / "Assets" / "Art"))
    a = ap.parse_args()
    out = Path(a.out); out.mkdir(parents=True, exist_ok=True)
    for i in range(a.count):
        p = out / f"painting-{a.seed + i:02d}.png"
        png(p, W, H, painting(a.seed + i))
        print("wrote", p.name)


if __name__ == "__main__":
    main()
