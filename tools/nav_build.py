#!/usr/bin/env python3
"""Max Payne 3 KEX: the bots' nav data for one level (bot rework, milestone M1), built from level surveys.

Reads one or more surveys of a level (plugins\\traces\\survey-<date>-<time>-L<level>.txt, format in survey.h; a survey that a
match cut short goes on in the next, so a level can have several) and writes plugins\\nav\\level<N>.nav for the logic library
(nav.h reads it):

  - cells: every surveyed surface with room for a crouching body (1.0 m); neighbours on the same floor (survey.cpp
    kSameFloor) with nothing on the 0.4, 0.9 and 1.5 m lines between them are walked between; a waist-high wall or a
    low obstacle between them is vaulted over, and so is a wall top of one or two cells that stands 0.4 to 1.3 m over a
    floor that goes on behind it;
  - the parts of the level fighters really reach: the pieces that hold the walk map's points (the 1.2.0 bots' trail)
    or a recorded fighter's place, and what joins them;
  - points: on a grid of 2 m, one point for each piece of floor of a square (where it has the most room around it), plus
    cover spots by waist-high walls; links between the points of neighbouring squares (walk or vault, with the place a
    vault crosses), costed by length;
  - for each point and 16 directions, how far a standing (eyes 1.6 m) and a crouching (1.0 m) body there sees and is seen:
    the Killzone sight table, read in a fight instead of the game's costly sight tests.

Usage:  nav_build.py <survey>... --walk <walk map> [--trace <trace>]... --out <level<N>.nav> [--report]
        nav_build.py --selftest
"""
from __future__ import annotations

import argparse
import itertools
import math
import os
import struct
import sys
from collections import Counter, deque

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import survey_map  # (same folder)

CROUCH_ROOM = 1.0
STAND_ROOM = 1.8
SAME_FLOOR = 0.6
LOW, MID, HIGH = 1, 2, 4
BLOCK = 4                 # cells a side of a point's square (2 m at 0.5 m)
DIRECTIONS = 16
SIGHT_MOST = 63.75        # m (a byte of quarter metres)
EYE_STAND, EYE_CROUCH = 1.6, 1.0
WALL_TOP_LOW, WALL_TOP_HIGH = 0.4, 1.3
MIN_PLACES, MIN_SHARE = 8, 0.01    # a piece of floor fighters reach holds this many of their places at least

# Point flags (nav.h)
F_STAND = 0x1        # room to stand
F_COVER = 0x2        # a cover spot (by a waist-high wall)
F_VAULT = 0x4        # one end of a vault
F_EDGE = 0x8         # by a wall or a drop (little room around)
# Link kinds (nav.h)
K_WALK, K_VAULT, K_SEEN = 0, 1, 2   # K_SEEN: a way fighters went that the survey cannot tell (walked straight)

MAGIC = b"KXNV"
VERSION = 1
POINT = struct.Struct("<3fH16s16sIHH")    # x y z flags stand[16] crouch[16] firstLink linkCount piece
LINK = struct.Struct("<IBBH3f")            # to kind pad length(cm) via x y z
HEADER = struct.Struct("<4sIiIIf")         # magic version level points links cell


class Level:
    """The surveyed surfaces of a level as cells, with their neighbours."""

    def __init__(self, surveys):
        base = surveys[0]
        self.level, self.step = base.level, base.step
        self.x0, self.y0 = base.x0, base.y0
        cols = {}
        extra = {}
        for s in surveys:
            if abs(s.step - base.step) > 1e-6 or abs(s.x0 - base.x0) > 1e-3 or abs(s.y0 - base.y0) > 1e-3:
                raise SystemExit("surveys of one level must share their box")
            cols.update(s.columns)
            extra.update(s.extra)
        self.cols = cols
        self.cells = []        # (ix, iy, z, headroom, left bits, back bits)
        self.at = {}           # (ix, iy) -> [cell ids], top down
        for (ix, iy), heights in cols.items():
            ex = extra.get((ix, iy), [])
            ids = []
            for i, z in enumerate(heights):
                room, left, back = ex[i] if i < len(ex) else (3.0, -1, -1)
                ids.append(len(self.cells))
                self.cells.append((ix, iy, z, room, left, back))
            self.at[(ix, iy)] = ids

    def xy(self, c):
        ix, iy = self.cells[c][0], self.cells[c][1]
        return self.x0 + ix * self.step, self.y0 + iy * self.step

    def same_floor(self, ix, iy, z):
        best, bd = -1, SAME_FLOOR + 1e-6
        for c in self.at.get((ix, iy), ()):
            d = abs(self.cells[c][2] - z)
            if d <= bd:
                best, bd = c, d
        return best

    def neighbours(self):
        """(a, b, bits) for every measured pair of same-floor neighbours."""
        out = []
        for c, (ix, iy, z, _room, left, back) in enumerate(self.cells):
            for bits, other in ((left, (ix - 1, iy)), (back, (ix, iy - 1))):
                if bits < 0:
                    continue
                d = self.same_floor(other[0], other[1], z)
                if d >= 0:
                    out.append((c, d, bits))
        return out


def wall_tops(lv: Level, walkable):
    """Vaults over a wall top of one or two cells: (a, b, crossing x, y, z)."""
    out = []
    for c, (ix, iy, z, _room, _l, _b) in enumerate(lv.cells):
        if not walkable[c]:
            continue
        for dx, dy in ((1, 0), (0, 1), (-1, 0), (0, -1)):
            for thick in (1, 2):
                tops = []
                for k in range(1, thick + 1):
                    top = -1
                    for t in lv.at.get((ix + dx * k, iy + dy * k), ()):
                        rise = lv.cells[t][2] - z
                        if WALL_TOP_LOW <= rise <= WALL_TOP_HIGH and lv.cells[t][3] >= 0.9:
                            top = t
                    tops.append(top)
                if min(tops) < 0:
                    continue
                far = lv.same_floor(ix + dx * (thick + 1), iy + dy * (thick + 1), z)
                if far < 0 or not walkable[far]:
                    continue
                # Nothing at the same floor in between (else it is no wall).
                if any(lv.same_floor(ix + dx * k, iy + dy * k, z) >= 0 for k in range(1, thick + 1)):
                    continue
                if (dx, dy) in ((1, 0), (0, 1)):  # each wall once (from its lower side in x or y)
                    mx = lv.x0 + (ix + dx * (thick + 1) / 2) * lv.step
                    my = lv.y0 + (iy + dy * (thick + 1) / 2) * lv.step
                    out.append((c, far, mx, my, max(lv.cells[t][2] for t in tops)))
                break
    return out


def pieces(n, links):
    parent = list(range(n))

    def find(a):
        while parent[a] != a:
            parent[a] = parent[parent[a]]
            a = parent[a]
        return a

    for a, b in links:
        ra, rb = find(a), find(b)
        if ra != rb:
            parent[ra] = rb
    return [find(i) for i in range(n)]


def nearest_point(lv: Level, kept, point_of, x, y, z_body, within=2):
    """The point whose floor holds a body standing at (x, y, z_body), or -1."""
    ix, iy = round((x - lv.x0) / lv.step), round((y - lv.y0) / lv.step)
    best, bd = -1, 9e9
    for dx in range(-within, within + 1):
        for dy in range(-within, within + 1):
            c = lv.same_floor(ix + dx, iy + dy, z_body - 1.0)
            if c >= 0 and kept[c] and point_of[c] >= 0:
                d = dx * dx + dy * dy
                if d < bd:
                    best, bd = point_of[c], d
    return best


def build(lv: Level, walk_points, trace_points, report=print, evidence=()):
    n = len(lv.cells)
    walkable = [lv.cells[c][3] >= CROUCH_ROOM for c in range(n)]
    walk_adj = [[] for _ in range(n)]
    vault_edges = []   # (a, b, x, y, z)
    for a, b, bits in lv.neighbours():
        if not (walkable[a] and walkable[b]):
            continue
        if bits == 0:
            walk_adj[a].append(b)
            walk_adj[b].append(a)
        elif not bits & HIGH:  # a waist-high wall or a low obstacle: vaulted over
            (ax, ay), (bx, by) = lv.xy(a), lv.xy(b)
            vault_edges.append((a, b, (ax + bx) / 2, (ay + by) / 2, max(lv.cells[a][2], lv.cells[b][2])))
    tops = wall_tops(lv, walkable)
    vault_edges += tops
    # The pieces fighters reach: pieces of floor joined by walks and vaults that hold a walk map point or a trace place.
    piece = pieces(n, [(a, b) for a in range(n) for b in walk_adj[a] if a < b] + [(v[0], v[1]) for v in vault_edges])
    # A piece is kept when fighters were there often enough: a few stray places (a fighter thrown onto a roof, a fall
    # caught halfway) do not make a roof part of the level.
    held = {}
    places = walk_points + trace_points
    for (x, y, z) in places:
        ix, iy = round((x - lv.x0) / lv.step), round((y - lv.y0) / lv.step)
        c = -1
        for dx, dy in ((0, 0), (1, 0), (-1, 0), (0, 1), (0, -1)):
            c = lv.same_floor(ix + dx, iy + dy, z - 1.0)
            if c >= 0 and walkable[c]:
                break
            c = -1
        if c >= 0:
            held[piece[c]] = held.get(piece[c], 0) + 1
    least = max(MIN_PLACES, int(len(places) * MIN_SHARE))
    wanted = {k for k, v in held.items() if v >= least}
    hits = sum(v for k, v in held.items() if k in wanted)
    kept = [walkable[c] and piece[c] in wanted for c in range(n)]
    report(f"cells {n}, walkable {sum(walkable)}, kept {sum(kept)} in {len(wanted)} piece(s) "
           f"({len(held) - len(wanted)} with fewer than {least} places left out); "
           f"{hits} of {len(places)} walk/trace places on a kept floor; "
           f"vaults {len(vault_edges)} ({len(tops)} over wall tops)")
    # Room around each cell: steps (cells) to the nearest cell that cannot be walked on in all four directions.
    room = [0] * n
    q = deque()
    for c in range(n):
        if kept[c] and len(walk_adj[c]) < 4:
            room[c] = 1
            q.append(c)
    while q:
        c = q.popleft()
        for d in walk_adj[c]:
            if kept[d] and room[d] == 0:
                room[d] = room[c] + 1
                q.append(d)
    # Points: one per piece of floor of each 2 m square, where it has the most room.
    square = {}
    for c in range(n):
        if kept[c]:
            ix, iy = lv.cells[c][0], lv.cells[c][1]
            square.setdefault((ix // BLOCK, iy // BLOCK), []).append(c)
    point_of = [-1] * n
    points = []   # [cell, flags]
    for key, cells in square.items():
        inside = set(cells)
        seen = set()
        for c in cells:
            if c in seen:
                continue
            group, q = [], deque([c])
            seen.add(c)
            while q:
                a = q.popleft()
                group.append(a)
                for b in walk_adj[a]:
                    if b in inside and b not in seen:
                        seen.add(b)
                        q.append(b)
            gx = sum(lv.xy(a)[0] for a in group) / len(group)
            gy = sum(lv.xy(a)[1] for a in group) / len(group)
            best = max(group, key=lambda a: (room[a], -math.hypot(lv.xy(a)[0] - gx, lv.xy(a)[1] - gy)))
            p = len(points)
            flags = (F_STAND if lv.cells[best][3] >= STAND_ROOM else 0) | (F_EDGE if room[best] <= 1 else 0)
            points.append([best, flags])
            for a in group:
                point_of[a] = p
    # Links between the points of neighbouring squares (and of pieces of one square joined round a corner).
    links = {}
    for a in range(n):
        if not kept[a]:
            continue
        for b in walk_adj[a]:
            pa, pb = point_of[a], point_of[b]
            if pa != pb and pa >= 0 and pb >= 0:
                key = (min(pa, pb), max(pa, pb))
                w = min(room[a], room[b])
                if key not in links or links[key][1] < w:
                    links[key] = (K_WALK, w)
    vaults = {}
    for a, b, x, y, z in vault_edges:
        if not (kept[a] and kept[b]):
            continue
        pa, pb = point_of[a], point_of[b]
        if pa < 0 or pb < 0 or pa == pb:
            continue
        key = (min(pa, pb), max(pa, pb))
        if key in links:
            continue  # walked round anyway
        w = min(room[a], room[b])
        if key not in vaults or vaults[key][0] < w:
            vaults[key] = (w, x, y, z)
    # Ways fighters were seen to go that the survey cannot tell (stairs, ramps, drops, ladders): the walk map's walked
    # links and a fighter's moves between half-second places of a trace, joining points that are not joined yet.
    seen_links = 0
    for (a, b) in evidence:
        pa = nearest_point(lv, kept, point_of, *a)
        pb = nearest_point(lv, kept, point_of, *b)
        if pa < 0 or pb < 0 or pa == pb:
            continue
        key = (min(pa, pb), max(pa, pb))
        if key in links or key in vaults:
            continue
        links[key] = (K_SEEN, 0)
        seen_links += 1
    report(f"points {len(points)}, walk links {len(links) - seen_links}, vault links {len(vaults)}, links seen walked {seen_links}")
    return points, links, vaults, point_of


def sight_table(lv: Level, cells):
    """For each cell (a point's), 16 directions: how far a standing and a crouching body's eyes see (quarter metres)."""
    if not cells:
        return np.zeros((0, DIRECTIONS), np.uint8), np.zeros((0, DIRECTIONS), np.uint8)
    xs = [c[0] for c in lv.cols]
    ys = [c[1] for c in lv.cols]
    nx, ny = max(xs) + 2, max(ys) + 2
    K = max(len(v) for v in lv.at.values())
    surf = np.full((nx, ny, K), np.nan, np.float32)
    room = np.zeros((nx, ny, K), np.float32)
    left = np.full((nx, ny, K), -1, np.int8)
    back = np.full((nx, ny, K), -1, np.int8)
    for (ix, iy), ids in lv.at.items():
        if ix < 0 or iy < 0:
            continue
        for k, c in enumerate(ids):
            _, _, z, r, l, b = lv.cells[c]
            surf[ix, iy, k], room[ix, iy, k], left[ix, iy, k], back[ix, iy, k] = z, r, l, b
    out = []
    for eye in (EYE_STAND, EYE_CROUCH):
        m = len(cells) * DIRECTIONS
        ang = np.tile(np.arange(DIRECTIONS) * (2 * math.pi / DIRECTIONS), len(cells))
        # Heading as the game counts it: 0 is +y, 90 is -x.
        dxs, dys = -np.sin(ang), np.cos(ang)
        cx = np.repeat(np.array([lv.cells[c][0] for c in cells], np.int32), DIRECTIONS)
        cy = np.repeat(np.array([lv.cells[c][1] for c in cells], np.int32), DIRECTIONS)
        h = np.repeat(np.array([lv.cells[c][2] for c in cells], np.float32), DIRECTIONS) + eye
        px, py = cx.astype(np.float64) + 0.0, cy.astype(np.float64) + 0.0
        dist = np.zeros(m, np.float32)
        alive = np.ones(m, bool)
        stepm = 0.25
        for _ in range(int(SIGHT_MOST / stepm)):
            idx = np.nonzero(alive)[0]
            if not len(idx):
                break
            nxp = px[idx] + dxs[idx] * stepm / lv.step
            nyp = py[idx] + dys[idx] * stepm / lv.step
            ox, oy = cx[idx], cy[idx]
            jx, jy = np.rint(nxp).astype(np.int32), np.rint(nyp).astype(np.int32)
            px[idx], py[idx] = nxp, nyp
            dist[idx] += stepm
            moved = (jx != ox) | (jy != oy)
            if not moved.any():
                continue
            sel = idx[moved]
            jx, jy, ox, oy = jx[moved], jy[moved], ox[moved], oy[moved]
            hh = h[sel]
            out_of = (jx < 0) | (jy < 0) | (jx >= nx) | (jy >= ny)
            jxc, jyc = np.clip(jx, 0, nx - 1), np.clip(jy, 0, ny - 1)
            s = surf[jxc, jyc]            # (k, K)
            r = room[jxc, jyc]
            below = s <= (hh[:, None] + 0.05)
            any_surface = ~np.all(np.isnan(s), axis=1)
            # the highest surface at or under the eyes
            sb = np.where(below, s, -np.inf)
            kb = np.argmax(sb, axis=1)
            top = sb[np.arange(len(sel)), kb]
            has_under = np.isfinite(top)
            rb = r[np.arange(len(sel)), kb]
            ceiling = has_under & (rb < 2.95) & (top + rb < hh - 0.05)
            # walls between same-floor neighbours, at the eyes' height over that floor
            rel = hh - top
            bit = np.where(rel < 0.65, LOW, np.where(rel < 1.2, MID, np.where(rel < 1.75, HIGH, 0)))
            # The wall bits of the crossing, kept at the cell further along +x (as its "left") or +y (as its "back"),
            # with the surface of that cell on the floor under the eyes.
            wbits = np.zeros(len(sel), np.int16)
            for along_x in (True, False):
                at = (jx != ox) if along_x else (jy != oy)
                if not at.any():
                    continue
                ax = np.maximum(jx, ox)[at] if along_x else jx[at]
                ay = jy[at] if along_x else np.maximum(jy, oy)[at]
                ax, ay = np.clip(ax, 0, nx - 1), np.clip(ay, 0, ny - 1)
                d = np.abs(surf[ax, ay] - top[at][:, None])
                d = np.where(np.isnan(d), 9e9, d)
                kk = np.argmin(d, axis=1)
                ok = d[np.arange(len(kk)), kk] <= SAME_FLOOR
                b = (left if along_x else back)[ax, ay, kk].astype(np.int16)
                wbits[at] |= np.where(ok & (b > 0), b, 0).astype(np.int16)
            blocked = out_of | ~any_surface | ~has_under | ceiling | ((wbits & bit) != 0)
            gone = sel[blocked]
            alive[gone] = False
            keep = ~blocked
            cx[sel[keep]], cy[sel[keep]] = jx[keep], jy[keep]
        dist = np.minimum(dist, SIGHT_MOST)
        out.append(np.round(dist / 0.25).astype(np.uint8).reshape(len(cells), DIRECTIONS))
    return out[0], out[1]


def write(path, lv: Level, points, links, vaults, stand, crouch):
    adj = [[] for _ in points]
    for (a, b), (kind, _w) in links.items():
        (xa, ya), (xb, yb) = lv.xy(points[a][0]), lv.xy(points[b][0])
        length = math.hypot(xa - xb, ya - yb) + abs(lv.cells[points[a][0]][2] - lv.cells[points[b][0]][2])
        adj[a].append((b, kind, length, (math.nan, math.nan, math.nan)))
        adj[b].append((a, kind, length, (math.nan, math.nan, math.nan)))
    for (a, b), (_w, x, y, z) in vaults.items():
        (xa, ya), (xb, yb) = lv.xy(points[a][0]), lv.xy(points[b][0])
        length = math.hypot(xa - x, ya - y) + math.hypot(xb - x, yb - y)
        adj[a].append((b, K_VAULT, length, (x, y, z)))
        adj[b].append((a, K_VAULT, length, (x, y, z)))
        points[a][1] |= F_VAULT
        points[b][1] |= F_VAULT
    total = sum(len(v) for v in adj)
    with open(path, "wb") as f:
        f.write(HEADER.pack(MAGIC, VERSION, lv.level, len(points), total, lv.step))
        first = 0
        for i, (c, flags) in enumerate(points):
            x, y = lv.xy(c)
            z = lv.cells[c][2]
            f.write(POINT.pack(x, y, z, flags, bytes(stand[i]), bytes(crouch[i]), first, len(adj[i]), 0))
            first += len(adj[i])
        for i in range(len(points)):
            for to, kind, length, via in adj[i]:
                f.write(LINK.pack(to, kind, 0, min(65535, round(length * 100)), *via))
    return total


def read_walk(path):
    """The walk map's points (a body's place: 1.0 m over its floor) and its walked links (index pairs)."""
    with open(path) as f:
        lines = f.read().split("\n")
    count = int(lines[0].split()[3])
    points, links = [], []
    for i, line in enumerate(lines[1:1 + count]):
        p = line.split()
        x, y, z = float(p[0]), float(p[1]), float(p[2])
        points.append(None if abs(x) < 0.01 and abs(y) < 0.01 else (x, y, z))
        for v in p[4:4 + int(p[3])]:
            to = int(v)
            if to >= 0 and i < to:  # (minus: only seen, never walked)
                links.append((i, to))
    return points, [(a, b) for a, b in links if b < count]


def read_trace_tracks(path, every=5):
    """Each fighter's places, every `every` samples (half a second), while on its feet: lists of (t, x, y, z)."""
    tracks = {}
    count = {}
    with open(path) as f:
        for line in f:
            if not line.startswith("S "):
                continue
            p = line.split()
            slot = int(p[2])
            count[slot] = count.get(slot, 0) + 1
            if count[slot] % every:
                continue
            flags = int(p[8], 16)
            if flags & (0x4 | 0x8 | 0x1000 | 0x40 | 0x8000 | 0x4000):  # in the air, ragdoll, down, diving, vaulting, rolling
                tracks.setdefault(slot, []).append(None)
                continue
            tracks.setdefault(slot, []).append((int(p[1]), float(p[3]), float(p[4]), float(p[5])))
    return list(tracks.values())


def report_reach(points, links, vaults):
    """How much of the level the biggest joined part of the points holds (the rest: islands no route reaches)."""
    parts = sorted(Counter(pieces(len(points), list(links) + list(vaults))).values(), reverse=True)
    print(f"joined parts of the points: {parts[:6]}{' ...' if len(parts) > 6 else ''}; the biggest holds {parts[0] / max(1, len(points)):.1%}")


def main(argv) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("surveys", nargs="*")
    ap.add_argument("--walk")
    ap.add_argument("--trace", action="append", default=[])
    ap.add_argument("--out")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args(argv)
    if a.selftest:
        return selftest()
    surveys = []
    for path in a.surveys:
        with open(path) as f:
            surveys.append(survey_map.parse(f))
    lv = Level(surveys)
    walk_all, walk_links = read_walk(a.walk) if a.walk else ([], [])
    walk = [p for p in walk_all if p]
    tracks = [tr for t in a.trace for tr in read_trace_tracks(t)]
    trace = [(x, y, z) for tr in tracks for q in tr if q for (_t, x, y, z) in [q]]
    evidence = [(walk_all[i], walk_all[j]) for i, j in walk_links if walk_all[i] and walk_all[j]]
    for tr in tracks:
        for q0, q1 in itertools.pairwise(tr):
            if q0 and q1 and q1[0] - q0[0] <= 600 and math.dist(q0[1:], q1[1:]) <= 4.0:
                evidence.append((q0[1:], q1[1:]))
    points, links, vaults, _point_of = build(lv, walk, trace, evidence=evidence)
    report_reach(points, links, vaults)
    stand, crouch = sight_table(lv, [p[0] for p in points])
    for i, p in enumerate(points):
        # A cover spot: a waist-high wall within reach that hides a crouching body but not a standing one.
        for d in range(DIRECTIONS):
            if crouch[i][d] <= 5 and stand[i][d] >= 12:
                p[1] |= F_COVER
                break
    total = write(a.out, lv, points, links, vaults, stand, crouch)
    open_share = float(np.mean(stand.astype(np.float32) * 0.25 >= 20.0)) if len(points) else 0.0
    print(f"level {lv.level}: {len(points)} points, {total} link ends, {sum(1 for p in points if p[1] & F_COVER)} cover spots; "
          f"sight: median {np.median(stand) * 0.25:.1f} m standing, {np.median(crouch) * 0.25:.1f} m crouching; {open_share:.0%} of looks reach 20 m"
          f" -> {a.out} ({os.path.getsize(a.out)} bytes)")
    return 0


def selftest() -> int:
    # A 12 x 6 floor at z 0 with a waist-high wall across x = 6 (between columns 5 and 6) and a full wall from y 0 to 3 at x = 3.
    lines = ["# mp3kex-survey 2", "# level 99", "# box 0 0 5.5 2.5 step 0.50 top 5 bottom -1 columns 12 x 6"]
    for iy in range(6):
        for ix in range(12):
            x, y = ix * 0.5, iy * 0.5
            lines.append(f"{x:.2f} {y:.2f} 0.00")
            left = -1 if ix == 0 else (3 if ix == 6 else (7 if ix == 3 and iy < 3 else 0))
            backv = -1 if iy == 0 else 0
            lines.append(f"E {x:.2f} {y:.2f} 3.0 {left} {backv}")
    s = survey_map.parse(lines)
    lv = Level([s])
    walked = [(0.5 + 0.5 * i, 1.0, 1.0) for i in range(MIN_PLACES)]  # (enough fighters' places for the floor to be kept)
    pts, _links, vaults, point_of = build(lv, walked, [], report=lambda *_: None)
    assert len(pts) >= 4, pts
    assert vaults, "the waist-high wall is a vault"
    _stand, crouch = sight_table(lv, [p[0] for p in pts])
    # From the point of the square at the origin, looking along +x (heading 270): the crouching eyes meet the full wall at x 1.5.
    p0 = point_of[lv.at[(0, 0)][0]]
    assert crouch[p0][12] * 0.25 <= 2.0, crouch[p0]
    print("selftest passed")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
