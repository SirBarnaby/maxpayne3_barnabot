#!/usr/bin/env python3
"""Body room for the links of a level's nav data (batch 2 of the 2026-12-05 rework).

The bots walked into walls and wedged on corners: a route between two nav points was walked as a straight line, and
the plugin also joined straight-looking stretches of a route into one, with no idea how close that line runs to a
wall. The survey knows (its 0.5 m columns and the walls between them), so each link gets the room a body has along it:
the fewest steps (survey columns) from any column on the straight line between its points to the nearest one a body
cannot stand on or walk on from. It is written into the link's spare byte (nav.h: NavLinkRoom), so the plugin keeps
tight stretches as separate route points and its routes pay for running along walls. 0 = not known (a link fighters
were seen to walk that the survey cannot tell, or nav data built before this).

    nav_room.py <level.nav> <surveys...> [--out <file>]   (in place without --out)
    nav_room.py --selftest

The same room is written by nav_build.py for nav data built from now on (link_room below).
"""
from __future__ import annotations

import argparse
import math
import struct
import sys
from collections import deque

import nav_build  # (same folder)
import survey_map  # (same folder)

LINK = nav_build.LINK
POINT = nav_build.POINT
HEADER = nav_build.HEADER


def cell_room(lv: nav_build.Level):
    """Steps to the nearest column a body cannot stand on or walk on from, for every walkable cell (0: not walkable).
    A cell with fewer than four open neighbours is 1 (a wall or a drop beside it)."""
    walkable, walk_adj, _vaults = nav_build.walk_graph(lv)
    room = [0] * len(lv.cells)
    q = deque()
    for c in range(len(lv.cells)):
        if walkable[c] and len(walk_adj[c]) < 4:
            room[c] = 1
            q.append(c)
    while q:
        c = q.popleft()
        for d in walk_adj[c]:
            if walkable[d] and room[d] == 0:
                room[d] = room[c] + 1
                q.append(d)
    return room


def link_room(lv: nav_build.Level, room, a, b):
    """The least room on the straight line from place a to place b (floors: z), 0 when a column on it has no surface on
    that floor (the survey cannot tell)."""
    least = 255
    for f, ix, iy in lv.along(a, b):
        c = lv.same_floor(ix, iy, a[2] + (b[2] - a[2]) * f)
        if c < 0 or room[c] == 0:
            return 0
        least = min(least, room[c])
    return least


def read_nav(path):
    with open(path, "rb") as f:
        data = bytearray(f.read())
    magic, version, level, count, links, cell = HEADER.unpack_from(data, 0)
    if magic != nav_build.MAGIC or version != nav_build.VERSION:
        raise SystemExit(f"{path}: not nav data of version {nav_build.VERSION}")
    points = []
    at = HEADER.size
    for _ in range(count):
        x, y, z, flags, _s, _c, first, n, _piece = POINT.unpack_from(data, at)
        points.append((x, y, z, first, n))
        at += POINT.size
    return data, level, points, at


def apply(data, lv, points, links_at, report=print):
    room = cell_room(lv)
    known = tight = 0
    hist = {}
    for p, (x, y, z, first, n) in enumerate(points):
        for k in range(first, first + n):
            off = links_at + k * LINK.size
            to, kind, _pad, length, vx, vy, vz = LINK.unpack_from(data, off)
            q = points[to]
            if kind == nav_build.K_VAULT:
                r = min(link_room(lv, room, (x, y, z), (vx, vy, z)) or 255, link_room(lv, room, (q[0], q[1], q[2]), (vx, vy, q[2])) or 255)
                r = 0 if r == 255 else r
            elif kind == nav_build.K_WALK:
                r = link_room(lv, room, (x, y, z), (q[0], q[1], q[2]))
            else:
                r = 0
            LINK.pack_into(data, off, to, kind, min(255, r), length, vx, vy, vz)
            if r:
                known += 1
                tight += r <= 1
                hist[min(r, 4)] = hist.get(min(r, 4), 0) + 1
    total = sum(n for *_x, n in points)
    report(f"link room: {known} of {total} link ends known; by steps of {lv.step:.2f} m: " +
           ", ".join(f"{'4+' if k == 4 else k}: {v}" for k, v in sorted(hist.items())) + f"; {tight} run beside a wall")
    return known


def main(argv) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("nav", nargs="?")
    ap.add_argument("surveys", nargs="*")
    ap.add_argument("--out")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args(argv)
    if a.selftest:
        return selftest()
    if not a.nav or not a.surveys:
        ap.error("a nav file and its level's surveys")
    data, level, points, links_at = read_nav(a.nav)
    surveys = []
    for path in a.surveys:
        with open(path) as f:
            s = survey_map.parse(f)
        if s.level != level:
            raise SystemExit(f"{path} is a survey of level {s.level}, the nav data is of level {level}")
        surveys.append(s)
    # (A level surveyed again in a new box: each box's surveys are tried, and the one that knows the room of most links
    # is kept: the box the nav data was built in.)
    boxes = {}
    for s in surveys:
        boxes.setdefault((round(s.step, 3), round(s.x0, 2), round(s.y0, 2)), []).append(s)
    best = None
    for group in boxes.values():
        trial = bytearray(data)
        known = apply(trial, nav_build.Level(group), points, links_at, report=lambda _t: None)
        if best is None or known > best[0]:
            best = (known, group)
    print(f"level {level}" + (f" ({len(surveys) - len(best[1])} survey(s) in another box left out)" if len(boxes) > 1 else "") + ": ", end="")
    apply(data, nav_build.Level(best[1]), points, links_at)
    with open(a.out or a.nav, "wb") as f:
        f.write(data)
    return 0


def selftest() -> int:
    # A 6 x 3 m corridor of 0.5 m columns, open inside, walled round: the middle row has the most room, the rows by the
    # walls 1; a link down the middle has more room than one along a wall.
    lines = ["# mp3kex-survey 2", "# level 7", "# box 0.00 0.00 6.00 3.00 step 0.50 top 5.00 bottom -5.00 columns 13 x 7"]
    for iy in range(7):
        for ix in range(13):
            x, y = ix * 0.5, iy * 0.5
            lines.append(f"{x:.2f} {y:.2f} 0.00")
            left = -1 if ix == 0 else 0
            back = -1 if iy == 0 else 0
            lines.append(f"E {x:.2f} {y:.2f} 3.0 {left} {back}")
    lv = nav_build.Level([survey_map.parse(lines)])
    room = cell_room(lv)
    middle = link_room(lv, room, (2.0, 1.5, 0.0), (4.0, 1.5, 0.0))
    side = link_room(lv, room, (2.0, 0.0, 0.0), (4.0, 0.0, 0.0))
    off = link_room(lv, room, (0.5, 1.5, 0.0), (9.0, 1.5, 0.0))
    ok = middle == 4 and side == 1 and off == 0
    print(f"nav_room: selftest {'passed' if ok else 'FAILED'} (middle {middle}, side {side}, off the floor {off})")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
