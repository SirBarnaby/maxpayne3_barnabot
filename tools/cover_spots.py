#!/usr/bin/env python3
"""Max Payne 3 KEX: places to crouch behind waist-high cover, from a level survey (bot rework, milestone M0 lab aid).

A survey (survey_map.py reads it) marks the border between two neighbouring cells as waist-high cover when the 0.4 m and
0.9 m level lines meet something and the 1.5 m line does not, on level floor: it hides a crouching body, and a
standing one shoots or vaults over it. This lists the cells beside such borders that a bot can reach (a walk-map point
stands over the same floor within a metre), grouped into runs of the same cover facing the same way, longest first,
with the heading a body would face to look over it (the game's headings: 0 is +y, 90 is -x).

Usage:  cover_spots.py <survey file> <walk file> [--count 25] [--near x y [radius]]
"""
from __future__ import annotations

import argparse
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import survey_map as sm  # noqa: E402

RUN = 2.0  # m: spots this close on the same floor facing the same way are one run of cover


def reachable_floors(points):
    cells = {}
    for x, y, z in points:
        cells.setdefault((round(x), round(y)), []).append(z - 1.0)
    return cells


def near_walk(cells, x, y, z):
    return any(abs(fz - z) < 0.5 for dx in (-1, 0, 1) for dy in (-1, 0, 1) for fz in cells.get((round(x) + dx, round(y) + dy), []))


def spots(s: sm.Survey, walk_points):
    """(x, y, floor z, toward x, toward y): a cell beside waist-high cover, and the way to the cover."""
    cells = reachable_floors(walk_points)
    out = []
    for e in sm.edges(s):
        if not e.waist_cover:
            continue
        (ia, ja, ka), (ib, jb, _) = e.a, e.b
        za = s.columns[(ia, ja)][ka]
        xa, ya = s.x0 + ia * s.step, s.y0 + ja * s.step
        xb, yb = s.x0 + ib * s.step, s.y0 + jb * s.step
        for x, y, z, fx, fy in ((xa, ya, za, xb - xa, yb - ya), (xb, yb, za + e.rise, xa - xb, ya - yb)):
            if near_walk(cells, x, y, z):
                out.append((x, y, z, fx, fy))
    return out


def runs(found):
    groups = []
    for sp in found:
        for g in groups:
            first = g[0]
            if abs(first[2] - sp[2]) < 0.5 and math.hypot(first[0] - sp[0], first[1] - sp[1]) < RUN and first[3] * sp[3] + first[4] * sp[4] > 0:
                g.append(sp)
                break
        else:
            groups.append([sp])
    groups.sort(key=lambda g: -len(g))
    return groups


def heading(fx, fy):
    return (math.degrees(math.atan2(-fx, fy)) + 360) % 360


def main(argv) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("survey")
    ap.add_argument("walk")
    ap.add_argument("--count", type=int, default=25)
    ap.add_argument("--near", type=float, nargs="+", help="x y [radius]: only runs within radius m (default 15)")
    a = ap.parse_args(argv[1:])
    with open(a.survey, encoding="latin-1") as f:
        s = sm.parse(f)
    points, _ = sm.read_walk(a.walk)
    found = spots(s, points)
    groups = runs(found)
    if a.near:
        nx, ny = a.near[0], a.near[1]
        radius = a.near[2] if len(a.near) > 2 else 15.0
        groups = [g for g in groups if math.hypot(g[0][0] - nx, g[0][1] - ny) <= radius]
    print(f"{len(found)} cell(s) beside waist-high cover a bot can reach, {len(groups)} run(s)")
    for g in groups[:a.count]:
        x = sum(p[0] for p in g) / len(g)
        y = sum(p[1] for p in g) / len(g)
        z = sum(p[2] for p in g) / len(g)
        print(f"{x:8.2f} {y:8.2f} {z:7.2f}  {len(g):3d} cell(s)  cover at heading {heading(g[0][3], g[0][4]):3.0f}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
