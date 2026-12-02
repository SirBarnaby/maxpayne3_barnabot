#!/usr/bin/env python3
"""Max Payne 3 KEX: pictures and checks of a level survey (bot rework, milestone M0: the shape of a level).

Reads a survey that the logic library writes with the peek line "survey ..." (plugins\\traces\\survey-<date>-<time>-L<level>.txt,
format in survey.h; version 2 adds walls and headroom measured with the game's line probe) and, optionally, the level's walk
map (plugins\\walk\\level<N>.txt, the 1.2.0 bots' learned points and links). It draws one top-down picture per floor band
and prints how well the two agree:

  - floor: every surface with room for a standing body (1.8 m), shaded by height; crouch-only room darker;
  - what stands between neighbouring cells on level floor: red where the 0.9 m and 1.5 m lines meet something (a wall),
    amber where the 0.4 m and 0.9 m lines do and the 1.5 m line is clear (waist-high cover: hides a crouching body,
    a standing one shoots or vaults over it), blue where only the 0.4 m line does (a low obstacle), grey otherwise
    (a rail or an overhang: one line blocked with a clear one under it);
  - the walk map's points (green). Its links are not drawn: they join points tens of metres apart and are not steps.

With --trace, the bots' recorded places (traces\trace-*.txt, a body stands 1.0 m over its floor) are checked against
the floors: the share that stands on a surveyed floor is printed (the walk map's points are checked the same way).

Usage:  survey_map.py <survey file> [--walk <walk file>] [--trace <trace file>]... [--out <folder>] [--bands z0:z1,...]
                      [--scale 6]
        survey_map.py --selftest
"""
from __future__ import annotations

import argparse
import os
import re
import sys
from dataclasses import dataclass, field

STAND = 1.8       # m of room over a floor for a standing body
CROUCH = 1.0      # m for a crouching one
STEP = 0.6        # neighbouring surfaces within this height are the same floor (survey.cpp kSameFloor)
FLAT = 0.25       # a rise under this between neighbours is level floor (a low line hit there is an obstacle, not a step)
LOW, MID, HIGH = 1, 2, 4   # wall bits: the 0.4, 0.9, 1.5 m lines


@dataclass
class Survey:
    level: int = -1
    version: int = 1
    x0: float = 0.0
    y0: float = 0.0
    step: float = 0.5
    nx: int = 0
    ny: int = 0
    columns: dict = field(default_factory=dict)   # (ix, iy) -> [z, ...] from the top down
    extra: dict = field(default_factory=dict)     # (ix, iy) -> [(headroom, left, back), ...] per surface (version 2)


BOX = re.compile(r"# box (?P<x0>\S+) (?P<y0>\S+) (?P<x1>\S+) (?P<y1>\S+) step (?P<step>\S+) top \S+ bottom \S+ columns (?P<nx>\d+) x (?P<ny>\d+)")


def parse(lines) -> Survey:
    s = Survey()
    for line in lines:
        line = line.strip()
        if not line:
            continue
        if line.startswith("#"):
            if line.startswith("# mp3kex-survey"):
                s.version = int(line.split()[2])
            elif line.startswith("# level"):
                s.level = int(line.split()[2])
            else:
                m = BOX.match(line)
                if m:
                    s.x0, s.y0, s.step = float(m["x0"]), float(m["y0"]), float(m["step"])
                    s.nx, s.ny = int(m["nx"]), int(m["ny"])
            continue
        parts = line.split()
        if parts[0] == "E":
            x, y = float(parts[1]), float(parts[2])
            values = parts[3:]
            triples = [(float(values[i]), int(values[i + 1]), int(values[i + 2])) for i in range(0, len(values) - 2, 3)]
            s.extra[cell_of(s, x, y)] = triples
        else:
            x, y = float(parts[0]), float(parts[1])
            s.columns[cell_of(s, x, y)] = [float(v) for v in parts[2:]]
    return s


def cell_of(s: Survey, x: float, y: float) -> tuple:
    return (round((x - s.x0) / s.step), round((y - s.y0) / s.step))


def same_floor(heights, z):
    """Index of the surface in `heights` a body on z would walk onto (nearest in height, within STEP), or -1."""
    best = -1
    for i, h in enumerate(heights):
        if abs(h - z) <= STEP and (best < 0 or abs(h - z) < abs(heights[best] - z)):
            best = i
    return best


@dataclass
class Edge:
    a: tuple      # (ix, iy, surface index)
    b: tuple
    bits: int
    rise: float

    @property
    def level(self) -> bool:
        return abs(self.rise) < FLAT

    @property
    def blocks(self) -> bool:
        """Nobody walks across: the 0.9 m or the 1.5 m line meets something (a step up is not counted)."""
        return bool(self.bits & (MID | HIGH)) and self.level

    @property
    def wall(self) -> bool:
        return self.bits & (MID | HIGH) == MID | HIGH and self.level

    @property
    def waist_cover(self) -> bool:
        return self.bits == LOW | MID and self.level

    @property
    def low_obstacle(self) -> bool:
        return self.bits == LOW and self.level


def edges(s: Survey):
    """Every measured pair of neighbouring surfaces (version 2 surveys)."""
    out = []
    for (ix, iy), heights in s.columns.items():
        extra = s.extra.get((ix, iy))
        if not extra:
            continue
        for i, z in enumerate(heights):
            if i >= len(extra):
                break
            _, left, back = extra[i]
            for bits, other in ((left, (ix - 1, iy)), (back, (ix, iy - 1))):
                if bits < 0 or other not in s.columns:
                    continue
                j = same_floor(s.columns[other], z)
                if j < 0:
                    continue
                out.append(Edge((ix, iy, i), (other[0], other[1], j), bits, s.columns[other][j] - z))
    return out


def headroom(s: Survey, ix, iy, i) -> float:
    extra = s.extra.get((ix, iy))
    if extra and i < len(extra):
        return extra[i][0]
    # Version 1: the gap to the surface over it (none: open sky).
    heights = s.columns[(ix, iy)]
    return heights[i - 1] - heights[i] if i > 0 else 99.0


def read_walk(path):
    """The walk map's points [(x, y, z)] and links [(a, b)] (KEXWALK 5: 'x y z count link... 0' a point; negative links
    are kept as their point number)."""
    points, links = [], []
    with open(path, encoding="latin-1") as f:
        header = f.readline().split()
        if not header or header[0] != "KEXWALK":
            raise ValueError("not a walk map")
        for line in f:
            parts = line.split()
            if len(parts) < 4:
                continue
            points.append((float(parts[0]), float(parts[1]), float(parts[2])))
            count = int(parts[3])
            for v in parts[4:4 + count]:
                links.append((len(points) - 1, abs(int(v))))
    links = [(a, b) for a, b in links if b < len(points) and a < b]
    return points, links


def floor_bands(s: Survey, given):
    if given:
        return [tuple(float(v) for v in band.split(":")) for band in given.split(",")]
    # Automatic: clusters of standable surface heights 2.5 m apart or more.
    zs = sorted(z for (ix, iy), hs in s.columns.items() for i, z in enumerate(hs) if headroom(s, ix, iy, i) >= CROUCH)
    if not zs:
        return []
    bands, start, last = [], zs[0], zs[0]
    for z in zs[1:]:
        if z - last > 2.5:
            bands.append((start - 0.5, last + 0.5))
            start = z
        last = z
    bands.append((start - 0.5, last + 0.5))
    return [b for b in bands if sum(1 for z in zs if b[0] <= z <= b[1]) >= 50]


def draw(s: Survey, band, all_edges, walk, out_path, scale):
    from PIL import Image, ImageDraw
    w, h = s.nx * scale, s.ny * scale
    img = Image.new("RGB", (w, h), (18, 18, 22))
    d = ImageDraw.Draw(img)
    z0, z1 = band

    def px(ix, iy):
        return ix * scale, (s.ny - 1 - iy) * scale   # +y up

    def world(x, y):
        return (x - s.x0) / s.step * scale + scale / 2, (s.ny - 1 - (y - s.y0) / s.step) * scale + scale / 2

    for (ix, iy), heights in s.columns.items():
        for i, z in enumerate(heights):
            if not (z0 <= z <= z1):
                continue
            room = headroom(s, ix, iy, i)
            if room < CROUCH:
                continue
            t = (z - z0) / max(z1 - z0, 0.1)
            g = int(90 + 120 * t) if room >= STAND else int(45 + 60 * t)
            x, y = px(ix, iy)
            d.rectangle([x, y, x + scale - 1, y + scale - 1], fill=(g, g, g + 8))
            break
    for e in all_edges:
        za = s.columns[(e.a[0], e.a[1])][e.a[2]]
        if not (z0 <= za <= z1) or not e.bits or not e.level:
            continue
        ax, ay = e.a[0], e.a[1]
        bx, by = e.b[0], e.b[1]
        # the border between the two cells
        if bx < ax:   # left neighbour: a vertical line on the left side of a
            x, y = px(ax, ay)
            seg = [x, y, x, y + scale - 1]
        else:         # back neighbour (y - 1): a horizontal line under a (on screen: below)
            x, y = px(ax, ay)
            seg = [x, y + scale - 1, x + scale - 1, y + scale - 1]
        colour = (230, 50, 40) if e.wall else (240, 170, 40) if e.waist_cover else (70, 150, 240) if e.low_obstacle else (150, 150, 160)
        d.line(seg, fill=colour, width=max(1, scale // 3))
    if walk:
        for p in walk[0]:
            if z0 <= p[2] - 1.0 <= z1:
                x, y = world(p[0], p[1])
                d.ellipse([x - 1.5, y - 1.5, x + 1.5, y + 1.5], fill=(90, 230, 110))
    img.save(out_path)


def on_floor(s: Survey, points, near=STEP):
    """Of the places [(x, y, z)] of bodies (z 1.0 m over the feet) over a surveyed column: how many, and how many stand
    on one of its floors (within `near` m) with room to crouch."""
    over = good = 0
    for x, y, z in points:
        key = cell_of(s, x, y)
        heights = s.columns.get(key)
        if not heights:
            continue
        over += 1
        i = same_floor(heights, z - 1.0) if near == STEP else next((j for j, h in enumerate(heights) if abs(h - (z - 1.0)) <= near), -1)
        if i >= 0 and headroom(s, key[0], key[1], i) >= CROUCH:
            good += 1
    return over, good


# Trace flags of a body that is not standing on its feet (trace.inc): duck, air, ragdoll, getting up, dive, prone,
# down, roll, vault.
NOT_STANDING = 0x1 | 0x4 | 0x8 | 0x10 | 0x40 | 0x100 | 0x1000 | 0x4000 | 0x8000


def read_trace_places(path):
    """The places of living bodies on their feet in a match trace ('S t slot x y z heading health flags ...')."""
    out = []
    with open(path, encoding="latin-1") as f:
        for line in f:
            parts = line.split()
            if len(parts) < 9 or parts[0] != "S":
                continue
            if int(parts[7]) <= 0 or int(parts[8], 16) & NOT_STANDING:
                continue
            out.append((float(parts[3]), float(parts[4]), float(parts[5])))
    return out


def main(argv) -> int:
    if argv[1:] == ["--selftest"]:
        selftest()
        print("selftest passed")
        return 0
    ap = argparse.ArgumentParser()
    ap.add_argument("survey")
    ap.add_argument("--walk")
    ap.add_argument("--trace", action="append", default=[])
    ap.add_argument("--out", default=".")
    ap.add_argument("--bands")
    ap.add_argument("--scale", type=int, default=6)
    a = ap.parse_args(argv[1:])
    with open(a.survey, encoding="latin-1") as f:
        s = parse(f)
    all_edges = edges(s) if s.version >= 2 else []
    walk = read_walk(a.walk) if a.walk else None
    stand = sum(1 for (ix, iy), hs in s.columns.items() for i, _ in enumerate(hs) if headroom(s, ix, iy, i) >= STAND)
    print(f"level {s.level}, survey version {s.version}: {s.nx} x {s.ny} columns at {s.step} m, {len(s.columns)} with ground, "
          f"{sum(len(h) for h in s.columns.values())} surfaces, {stand} with room to stand")
    if all_edges:
        count = {kind: sum(1 for e in all_edges if getattr(e, kind)) for kind in ("wall", "waist_cover", "low_obstacle", "blocks")}
        print(f"neighbour pairs measured: {len(all_edges)}; walls {count['wall']} ({count['wall'] / len(all_edges):.1%}), "
              f"waist-high cover {count['waist_cover']}, low obstacles {count['low_obstacle']}; no walking across {count['blocks']}")
    if walk:
        over, good = on_floor(s, walk[0])
        print(f"walk map: {len(walk[0])} points, {over} over the survey, {good / max(over, 1):.1%} of those on a surveyed floor")
    for path in a.trace:
        over, good = on_floor(s, read_trace_places(path), near=0.35)
        print(f"trace {os.path.basename(path)}: {over} places on foot over the survey, {good / max(over, 1):.1%} on a surveyed floor")
    os.makedirs(a.out, exist_ok=True)
    for n, band in enumerate(floor_bands(s, a.bands), 1):
        path = os.path.join(a.out, f"survey-L{s.level}-band{n}.png")
        draw(s, band, all_edges, walk, path, a.scale)
        print(f"band {n}: z {band[0]:.1f} to {band[1]:.1f} -> {path}")
    return 0


def selftest():
    # A 4 x 3 floor at z 0 with a wall between columns 1 and 2 (x), a low obstacle between rows 0 and 1 at column 0 and
    # waist-high cover between rows 1 and 2 at column 3.
    lines = ["# mp3kex-survey 2", "# level 99", "# box 0.00 0.00 1.50 1.00 step 0.50 top 5.00 bottom -1.00 columns 4 x 3"]
    for iy in range(3):
        for ix in range(4):
            x, y = ix * 0.5, iy * 0.5
            left = -1 if ix == 0 else (7 if ix == 2 else 0)
            back = -1 if iy == 0 else (1 if (ix == 0 and iy == 1) else 3 if (ix == 3 and iy == 2) else 0)
            lines.append(f"{x:.2f} {y:.2f} 0.00")
            lines.append(f"E {x:.2f} {y:.2f} 3.0 {left} {back}")
    s = parse(lines)
    assert s.version == 2 and s.nx == 4 and s.ny == 3 and len(s.columns) == 12
    es = edges(s)
    assert len(es) == 3 * 3 + 4 * 2, len(es)
    assert sum(e.wall for e in es) == 3 and sum(e.low_obstacle for e in es) == 1 and sum(e.waist_cover for e in es) == 1
    assert sum(e.blocks for e in es) == 4
    assert on_floor(s, [(0.5, 0.5, 1.0), (5.0, 5.0, 1.0), (1.0, 1.0, 3.0)]) == (2, 1)
    assert read_trace_places(__file__) == []
    assert floor_bands(s, None) == []  # (too few surfaces for a band)
    assert floor_bands(s, "-1:1") == [(-1.0, 1.0)]


if __name__ == "__main__":
    sys.exit(main(sys.argv))
