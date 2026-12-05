#!/usr/bin/env python3
"""Max Payne 3 KEX: the bots' nav data for one level (bot rework, milestone M1), built from level surveys.

Reads one or more surveys of a level (plugins\\traces\\survey-<date>-<time>-L<level>.txt, format in survey.h; a survey that a
match cut short goes on in the next, and a level surveyed again fills in what the game had not loaded the first time, so a
level can have several) and writes plugins\\nav\\level<N>.nav for the logic library
(nav.h reads it):

  - cells: every surveyed surface with room for a crouching body (1.0 m); neighbours on the same floor (survey.cpp
    kSameFloor) with nothing on the 0.4, 0.9 and 1.5 m lines between them are walked between; a waist-high wall or a
    low obstacle between them is vaulted over, and so is a wall top of one or two cells that stands 0.4 to 1.3 m over a
    floor that goes on behind it;
  - the parts of the level fighters really reach: the pieces that hold the walk map's points (the 1.2.0 bots' trail)
    or a recorded fighter's place, and what joins them;
  - points: on a grid of 2 m, one point for each piece of floor of a square (where it has the most room around it), plus
    cover spots by waist-high walls; links between the points of neighbouring squares (walk or vault, with the place a
    vault crosses), costed by length, and links fighters were seen to walk (the walk map's, and moves in the traces no
    faster than a sprint) that the survey cannot tell; a walk link whose straight line meets a wall goes through an
    extra point that both its points see;
  - links through places where bots on their way stood stuck twice or more in the traces (a prop the survey cannot see)
    are left out where there is a way round;
  - for each point and 16 directions, how far a standing (eyes 1.6 m) and a crouching (1.0 m) body there sees and is seen:
    the Killzone sight table, read in a fight instead of the game's costly sight tests.

Usage:  nav_build.py <survey>... --walk <walk map> [--trace <trace>]... --out <level<N>.nav> [--report]
        nav_build.py --selftest
"""
from __future__ import annotations

import argparse
import heapq
import itertools
import math
import os
import struct
import sys
from collections import Counter, deque

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import survey_map  # (same folder)
import trace_score  # (same folder: the trace's words for what a bot does)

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
WALKED_ROOM = 2.0         # headroom of a floor fighters walked on that the survey did not meet (they stood there)
WALKED_STRIDE = 2.0       # m: the longest move between two of a fighter's places that a floor is filled in along
WALKED_LEAST = 12         # cells a piece of such floor needs on its own (a crate a fighter stood on is no walkway)
STALL_STILL_MS = 2500      # a bot on its way that stood this long within STALL_ROOM m before it tried a climb was stuck
STALL_ROOM = 0.15
STALL_DOINGS = {trace_score.DOING.index(d) for d in ("exploring", "following a learned route", "after a goal of its mode")}  # on its way
STALL_AHEAD = 0.5          # m: what stopped it is this far ahead of its place (along its heading)
STALL_SAME = 1.0           # m: stalls this near each other are at one spot; a spot needs STALL_LEAST of them
STALL_LEAST = 2
STALL_NEAR = 0.4           # m: links whose line passes this near a spot are left out (when there is a way round)
ROUND_LONGER, ROUND_MORE = 3.0, 8.0  # a way round a crooked link no longer than this many times it, or this many metres more
MOVE_GAP_MS = 600         # two of a fighter's places this close in time are one move (a doorway the survey sees shut, a
MOVE_FARTHEST = 4.0       # sliding door, is crossed within one), no longer than this (m)...
MOVE_SPEED = 5.0          # ... and no faster (m/s, with MOVE_SLACK m for the samples' timing): a sprint is 3.6 m/s. A
MOVE_SLACK = 0.5          # faster one is a body set elsewhere (a wedged bot hopped to a walk map point, the lab player
                          # moved along), no way at all; taken for one it made links into walls that bots stalled at.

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
LINK = struct.Struct("<IBBH3f")            # to kind room length(cm) via x y z (room: nav_room.py, 0 not known)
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
            # A column two surveys measured is taken from the one that met more surfaces there (the game had more of
            # the level loaded around it then: a room it had not loaded is missing, never one too many), the later on
            # a tie.
            for key, heights in s.columns.items():
                if len(heights) >= len(cols.get(key, ())):
                    cols[key] = heights
                    extra[key] = s.extra.get(key, [])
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

        self.walked = set()    # cells added by add_walked

    def add_walked(self, stretches):
        """Floors fighters walked on that the survey's ground probe did not meet (a walkway or a bridge the game keeps
        as a prop, a floor it had not loaded): a surface under the places along each stretch (a fighter's move between
        two of its places, a body's place being 1.0 m over its floor) where the survey has none on that floor within a
        cell, open toward its neighbours on that floor. Returns how many surfaces it added."""
        new = {}  # (ix, iy) -> [floor z]
        for a, b in stretches:
            for f, ix, iy in self.along(a, b):
                z = a[2] + (b[2] - a[2]) * f - 1.0
                if self.same_floor(ix, iy, z) >= 0:
                    continue
                floors = new.setdefault((ix, iy), [])
                if all(abs(z - other) > SAME_FLOOR for other in floors):
                    floors.append(z)
        for (ix, iy), floors in new.items():
            for z in floors:
                c = len(self.cells)
                self.cells.append((ix, iy, z, WALKED_ROOM, -1, -1))
                self.walked.add(c)
                ids = self.at.setdefault((ix, iy), [])
                ids.append(c)
                ids.sort(key=lambda i: -self.cells[i][2])
                self.cols[(ix, iy)] = [self.cells[i][2] for i in ids]
        # Open toward the neighbours on its floor (and they toward it, where the survey met nothing on that floor).
        for c in sorted(self.walked):
            ix, iy, z = self.cells[c][:3]
            for left_side, other in ((True, (ix - 1, iy)), (False, (ix, iy - 1)), (True, (ix + 1, iy)), (False, (ix, iy + 1))):
                d = self.same_floor(other[0], other[1], z)
                if d < 0:
                    continue
                # (The bits sit at the cell further along +x or +y.)
                further = c if other[0] < ix or other[1] < iy else d
                cell = list(self.cells[further])
                k = 4 if left_side else 5
                if cell[k] < 0:
                    cell[k] = 0
                    self.cells[further] = tuple(cell)
        return sum(len(f) for f in new.values())

    def xy(self, c):
        ix, iy = self.cells[c][0], self.cells[c][1]
        return self.x0 + ix * self.step, self.y0 + iy * self.step

    def cell_at(self, x, y):
        """The column (ix, iy) a place is in."""
        return round((x - self.x0) / self.step), round((y - self.y0) / self.step)

    def along(self, a, b):
        """Every half cell along the line from place a to place b, both ends included: (f, ix, iy), f being how far
        along it (0 at a, 1 at b)."""
        steps = max(1, math.ceil(math.dist(a[:2], b[:2]) / (self.step / 2)))
        for k in range(steps + 1):
            f = k / steps
            yield (f, *self.cell_at(a[0] + (b[0] - a[0]) * f, a[1] + (b[1] - a[1]) * f))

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
    ix, iy = lv.cell_at(x, y)
    best, bd = -1, 9e9
    for dx in range(-within, within + 1):
        for dy in range(-within, within + 1):
            c = lv.same_floor(ix + dx, iy + dy, z_body - 1.0)
            if c >= 0 and kept[c] and point_of[c] >= 0:
                d = dx * dx + dy * dy
                if d < bd:
                    best, bd = point_of[c], d
    return best


def walk_graph(lv: Level):
    """The cells a body fits on (walkable), the walks between neighbouring ones (walk_adj: no wall between) and the
    vaults (a waist-high wall or a low obstacle between: (a, b, x, y, z) over it)."""
    n = len(lv.cells)
    walkable = [lv.cells[c][3] >= CROUCH_ROOM for c in range(n)]
    walk_adj = [[] for _ in range(n)]
    vault_edges = []
    for a, b, bits in lv.neighbours():
        if not (walkable[a] and walkable[b]):
            continue
        if bits == 0:
            walk_adj[a].append(b)
            walk_adj[b].append(a)
        elif not bits & HIGH:
            (ax, ay), (bx, by) = lv.xy(a), lv.xy(b)
            vault_edges.append((a, b, (ax + bx) / 2, (ay + by) / 2, max(lv.cells[a][2], lv.cells[b][2])))
    return walkable, walk_adj, vault_edges


def point_flags(lv: Level, room, c):
    """A point's flags from its cell: room to stand, little room around."""
    return (F_STAND if lv.cells[c][3] >= STAND_ROOM else 0) | (F_EDGE if room[c] <= 1 else 0)


def place_of(lv: Level, points, p):
    """Point p's place (on its floor)."""
    c = points[p][0]
    return (*lv.xy(c), lv.cells[c][2])


def build(lv: Level, walk_points, trace_points, report=print, evidence=(), stalls=()):
    n = len(lv.cells)
    walkable, walk_adj, vault_edges = walk_graph(lv)
    tops = wall_tops(lv, walkable)
    vault_edges += tops
    # The pieces fighters reach: pieces of floor joined by walks and vaults that hold a walk map point or a trace place.
    piece = pieces(n, [(a, b) for a in range(n) for b in walk_adj[a] if a < b] + [(v[0], v[1]) for v in vault_edges])
    # A piece is kept when fighters were there often enough: a few stray places (a fighter thrown onto a roof, a fall
    # caught halfway) do not make a roof part of the level.
    held = {}
    places = walk_points + trace_points
    for (x, y, z) in places:
        ix, iy = lv.cell_at(x, y)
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
    if lv.walked:
        size = Counter(piece)
        surveyed = {piece[c] for c in range(n) if c not in lv.walked}
        wanted = {k for k in wanted if k in surveyed or size[k] >= WALKED_LEAST}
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
            points.append([best, point_flags(lv, room, best)])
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
    # Ways fighters were seen to go that the survey cannot tell (stairs, ramps, drops, ladders, doors): the walk map's
    # walked links and a fighter's moves between neighbouring places of a trace, joining points that are not joined yet.
    # (Each place is the end of one move and the start of the next, and many moves are a fighter standing still: the
    # point of a place is looked up once.)
    seen_links = 0
    point_at = {}
    for (a, b) in evidence:
        if a == b:
            continue
        for place in (a, b):
            if place not in point_at:
                point_at[place] = nearest_point(lv, kept, point_of, *place)
        pa, pb = point_at[a], point_at[b]
        if pa < 0 or pb < 0 or pa == pb:
            continue
        key = (min(pa, pb), max(pa, pb))
        if key in links or key in vaults:
            continue
        links[key] = (K_SEEN, 0)
        seen_links += 1
    report(f"points {len(points)}, walk links {len(links) - seen_links}, vault links {len(vaults)}, links seen walked {seen_links}")
    bent = straighten(lv, walkable, walk_adj, room, points, links, vaults, point_of, report)
    unblock(lv, points, links, vaults, stalls, bent, report)
    return points, links, vaults, point_of


class WaysRound:
    """The points' links as a graph, to leave a link out only where its points stay joined another way that is not
    much longer."""

    def __init__(self, lv: Level, points, links, vaults):
        self.links = links
        self.near = {}
        for a, b in list(links) + list(vaults):
            pa, pb = place_of(lv, points, a), place_of(lv, points, b)
            length = math.dist(pa, pb)
            self.near.setdefault(a, {})[b] = length
            self.near.setdefault(b, {})[a] = length

    def leave_out(self, key, bounded=True) -> bool:
        """Takes the link (a key of `links`) out when there is a way round, not much longer when `bounded`; whether it
        did."""
        pa, pb = key
        direct = self.near[pa].pop(pb)
        self.near[pb].pop(pa)
        most = max(ROUND_LONGER * direct, direct + ROUND_MORE) if bounded else math.inf
        best, todo = {pa: 0.0}, [(0.0, pa)]
        while todo:
            d, a = heapq.heappop(todo)
            if a == pb:
                break
            if d > best[a]:
                continue
            for b, length in self.near[a].items():
                if d + length <= most and d + length < best.get(b, math.inf):
                    best[b] = d + length
                    heapq.heappush(todo, (d + length, b))
        if pb in best:
            del self.links[key]
            return True
        self.near[pa][pb] = self.near[pb][pa] = direct
        return False


def straight(lv: Level, walkable, walk_adj, a, b):
    """Whether a body walks from cell a to cell b in a straight line: every half cell along it (at the height between
    the two) lies on a walkable cell joined to the one before with no wall between (diagonally: through a cell beside
    both)."""
    za, zb = lv.cells[a][2], lv.cells[b][2]
    prev = a
    for f, ix, iy in itertools.islice(lv.along(lv.xy(a), lv.xy(b)), 1, None):
        c = lv.same_floor(ix, iy, za + (zb - za) * f)
        if c < 0 or not walkable[c]:
            return False
        if c != prev and c not in walk_adj[prev]:
            px, py, pz = lv.cells[prev][:3]
            beside = (lv.same_floor(ix, py, pz), lv.same_floor(px, iy, pz))
            if not any(m >= 0 and m in walk_adj[prev] and c in walk_adj[m] for m in beside):
                return False
        prev = c
    return True


def straighten(lv: Level, walkable, walk_adj, room, points, links, vaults, point_of, report=print):
    """Walk links that a body cannot walk in a straight line from point to point: the two pieces of floor join round a
    corner or through a gap off that line, and the bots' straight walk met the wall (on map 52 nearly half the stalls
    were on such links, which are 8% of them). Such a link goes through a new point at a place that both of its points
    see straight; one without such a place is left out when the points are joined another way not much longer, else
    kept. Returns the ends (places) of the bent links it put right or left out: the bend explains the stalls on them. A
    bent link kept as it was still stops bots, so stalls on it count (unblock may leave it out like any other)."""
    cells_of = {}
    for c, p in enumerate(point_of):
        if p >= 0:
            cells_of.setdefault(p, []).append(c)
    crooked = [key for key, (kind, _w) in links.items()
               if kind == K_WALK and not straight(lv, walkable, walk_adj, points[key[0]][0], points[key[1]][0])]
    bent = [(place_of(lv, points, a), place_of(lv, points, b)) for a, b in crooked]
    via_point = {}  # cell -> its new point
    hard = []
    for pa, pb in crooked:
        ca, cb = points[pa][0], points[pb][0]
        (ax, ay), (bx, by) = lv.xy(ca), lv.xy(cb)
        best = None
        for v in cells_of[pa] + cells_of[pb]:
            if v in (ca, cb) or not (straight(lv, walkable, walk_adj, ca, v) and straight(lv, walkable, walk_adj, v, cb)):
                continue
            vx, vy = lv.xy(v)
            score = (room[v], -math.hypot(vx - (ax + bx) / 2, vy - (ay + by) / 2))
            if best is None or score > best[0]:
                best = (score, v)
        if best is None:
            hard.append((pa, pb))
            continue
        v = best[1]
        w = links.pop((pa, pb))[1]
        if v not in via_point:
            via_point[v] = len(points)
            points.append([v, point_flags(lv, room, v)])
        pv = via_point[v]
        for p in (pa, pb):
            key = (min(p, pv), max(p, pv))
            links[key] = (K_WALK, max(links.get(key, (K_WALK, 0))[1], min(w, room[v])))
    # The rest: left out where a way round is not much longer.
    rounds = WaysRound(lv, points, links, vaults)
    kept = {key for key in hard if not rounds.leave_out(key)}
    report(f"walk links round a corner: {len(crooked)}; {len(crooked) - len(hard)} through {len(via_point)} new point(s), "
           f"{len(hard) - len(kept)} left out (a way round), {len(kept)} kept")
    return [ends for key, ends in zip(crooked, bent) if key not in kept]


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


def read_trace_tracks(path):
    """Each fighter's places, one a sample (about 0.14 s apart): lists of (t, x, y, z), None while it was off its feet."""
    tracks = {}
    with open(path) as f:
        for line in f:
            if not line.startswith("S "):
                continue
            p = line.split()
            track = tracks.setdefault(int(p[2]), [])
            flags = int(p[8], 16)
            if flags & (0x4 | 0x8 | 0x1000 | 0x40 | 0x8000 | 0x4000):  # in the air, ragdoll, down, diving, vaulting, rolling
                track.append(None)
                continue
            track.append((int(p[1]), float(p[3]), float(p[4]), float(p[5])))
    return list(tracks.values())


def trace_moves(tracks):
    """Fighters' moves in the traces: pairs of neighbouring places that a fighter walked between."""
    moves = []
    for tr in tracks:
        for q0, q1 in itertools.pairwise(tr):
            if not (q0 and q1) or q1[0] - q0[0] > MOVE_GAP_MS:
                continue
            far = math.dist(q0[1:], q1[1:])
            if far <= MOVE_FARTHEST and far <= MOVE_SLACK + MOVE_SPEED * max(0, q1[0] - q0[0]) / 1000.0:
                moves.append((q0[1:], q1[1:]))
    return moves


def passes(at, a, b, within):
    """Whether the line from place a to place b (floors) passes within `within` m of a body's place `at` on its floor."""
    (x, y, z), (ax, ay, az), (bx, by, bz) = at, a, b
    dx, dy = bx - ax, by - ay
    length2 = dx * dx + dy * dy
    t = min(1.0, max(0.0, ((x - ax) * dx + (y - ay) * dy) / length2)) if length2 > 1e-9 else 0.0
    return math.hypot(ax + t * dx - x, ay + t * dy - y) <= within and abs(az + t * (bz - az) + 1.0 - z) <= SAME_FLOOR


def unblock(lv: Level, points, links, vaults, stalls, explained=(), report=print):
    """Something the survey cannot see (a prop: a table, a crate, a railing) or a link that a body set elsewhere made
    look walked: bots on their way stood stuck at the same place in the lab again and again. Links (walked or seen;
    vaults have their own way) whose line passes such a spot on its floor are left out wherever there is a way round,
    however long (on map 52 bots stood 17 times at a link through a wall with a way round of 60 m). A stall on a link
    that went round a corner and was put right or left out (`explained`: straighten's) is left aside."""
    spots = []  # [x, y, z, count]
    bent = 0
    for x, y, z in stalls:
        if any(passes((x, y, z), a, b, STALL_NEAR) for a, b in explained):
            bent += 1
            continue
        for s in spots:
            if math.hypot(s[0] - x, s[1] - y) <= STALL_SAME and abs(s[2] - z) <= SAME_FLOOR:
                s[3] += 1
                break
        else:
            spots.append([x, y, z, 1])
    spots = [s for s in spots if s[3] >= STALL_LEAST]
    near, dropped = set(), 0
    if spots:
        rounds = WaysRound(lv, points, links, vaults)
        for key in list(links):
            a, b = place_of(lv, points, key[0]), place_of(lv, points, key[1])
            if any(passes((x, y, z), a, b, STALL_NEAR) for x, y, z, _n in spots):
                near.add(key)
        for key in sorted(near):
            dropped += rounds.leave_out(key, bounded=False)
    report(f"stalls in the traces: {len(stalls)} ({bent} on a link that went round a corner); spots with {STALL_LEAST} or more: "
           f"{len(spots)}; links that pass them: {len(near)}, {dropped} left out, {len(near) - dropped} kept (no way round)")


def trace_stalls(paths):
    """Where bots on their way stood stuck in the traces: the place just ahead of each body that stood still before it
    tried a climb (the bots' first try to get free), at the height of a body's place."""
    out = []
    for path in paths:
        recent = {}  # slot -> the last samples (t, x, y, z, heading, doing)
        with open(path, errors="replace") as f:
            for line in f:
                p = line.split()
                if len(p) < 4 or p[0] not in ("S", "O") or p[2] == "0":
                    continue
                if p[0] == "S" and len(p) >= 11:
                    recent.setdefault(p[2], deque(maxlen=40)).append((int(p[1]), float(p[3]), float(p[4]), float(p[5]), float(p[6]), int(p[10])))
                elif p[0] == "O" and p[3] == "climb" and recent.get(p[2]):
                    samples = recent[p[2]]
                    _t, x, y, z, heading, doing = samples[-1]
                    if doing not in STALL_DOINGS:
                        continue
                    still = samples[-1][0]
                    for q in reversed(samples):
                        if math.hypot(q[1] - x, q[2] - y) > STALL_ROOM:
                            break
                        still = q[0]
                    if int(p[1]) - still >= STALL_STILL_MS:
                        a = math.radians(heading)  # (the game's heading: 0 is +y, 90 is -x)
                        out.append((x - STALL_AHEAD * math.sin(a), y + STALL_AHEAD * math.cos(a), z))
    return out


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
    trace = [(x, y, z) for tr in tracks for q in tr[4::5] if q for (_t, x, y, z) in [q]]  # (every fifth place: 0.7 s apart)
    evidence = [(walk_all[i], walk_all[j]) for i, j in walk_links if walk_all[i] and walk_all[j]] + trace_moves(tracks)
    added = lv.add_walked([(p, q) for p, q in evidence if math.dist(p[:2], q[:2]) <= WALKED_STRIDE and abs(p[2] - q[2]) <= SAME_FLOOR] +
                          [(p, p) for p in walk])
    print(f"walked floor: {added} surface(s) under fighters' places where the survey met none")
    points, links, vaults, _point_of = build(lv, walk, trace, evidence=evidence, stalls=trace_stalls(a.trace))
    report_reach(points, links, vaults)
    stand, crouch = sight_table(lv, [p[0] for p in points])
    for i, p in enumerate(points):
        # A cover spot: a waist-high wall within reach that hides a crouching body but not a standing one.
        for d in range(DIRECTIONS):
            if crouch[i][d] <= 5 and stand[i][d] >= 12:
                p[1] |= F_COVER
                break
    total = write(a.out, lv, points, links, vaults, stand, crouch)
    # The room a body has along each link (nav_room.py; the plugin keeps tight stretches as route points).
    import nav_room  # (same folder; it uses this module)
    data, _level, nav_points, links_at = nav_room.read_nav(a.out)
    nav_room.apply(data, lv, nav_points, links_at)
    with open(a.out, "wb") as f:
        f.write(data)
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
    # The same floor without a wall but with a gap the survey met no surface in (x 4.0 and 4.5): fighters walked across
    # it along y 1, so there is floor there after all, and it joins the two halves.
    lines = ["# mp3kex-survey 2", "# level 99", "# box 0 0 5.5 2.5 step 0.50 top 5 bottom -1 columns 12 x 6"]
    for iy in range(6):
        for ix in range(12):
            if ix in (8, 9):
                continue
            x, y = ix * 0.5, iy * 0.5
            lines += [f"{x:.2f} {y:.2f} 0.00", f"E {x:.2f} {y:.2f} 3.0 {-1 if ix in (0, 10) else 0} {-1 if iy == 0 else 0}"]
    lv = Level([survey_map.parse(lines)])
    assert lv.add_walked([((3.0, 1.0, 1.0), (3.8, 1.0, 1.0)), ((3.8, 1.0, 1.0), (4.6, 1.0, 1.0)), ((4.6, 1.0, 1.0), (5.4, 1.0, 1.0))]) == 2
    walked = [(0.5 + 0.6 * i, 1.0, 1.0) for i in range(MIN_PLACES + 1)]
    pts, links, vaults, point_of = build(lv, walked, [], report=lambda *_: None)
    assert point_of[lv.at[(0, 0)][0]] >= 0 and point_of[lv.at[(11, 5)][0]] >= 0, "both halves are kept"
    assert len(set(pieces(len(pts), list(links) + list(vaults)))) == 1, "... and the walked floor joins them"
    # Two squares side by side (8 x 4 cells) with a full wall between them but for a gap at the top row: the straight
    # line between their points meets the wall, so the link goes through a new point both see straight.
    lines = ["# mp3kex-survey 2", "# level 99", "# box 0 0 3.5 1.5 step 0.50 top 5 bottom -1 columns 8 x 4"]
    for iy in range(4):
        for ix in range(8):
            x, y = ix * 0.5, iy * 0.5
            left = -1 if ix == 0 else (7 if ix == 4 and iy < 3 else 0)
            lines += [f"{x:.2f} {y:.2f} 0.00", f"E {x:.2f} {y:.2f} 3.0 {left} {-1 if iy == 0 else 0}"]
    lv = Level([survey_map.parse(lines)])
    walked = [(0.5 + 0.3 * i, 1.5, 1.0) for i in range(MIN_PLACES + 1)]
    seen_report = []
    pts, links, vaults, point_of = build(lv, walked, [], report=seen_report.append, evidence=())
    walkable, walk_adj, _vaults = walk_graph(lv)
    assert len(pts) == 3, (pts, seen_report)
    assert all(straight(lv, walkable, walk_adj, pts[a][0], pts[b][0]) for (a, b), (kind, _w) in links.items() if kind == K_WALK), links
    assert len(set(pieces(len(pts), list(links) + list(vaults)))) == 1, "the new point joins the two squares"
    # An open floor of 3 x 2 squares where bots stood stuck twice in the middle of the link between the first two
    # squares (a prop the survey cannot see): that link goes, the squares stay joined round it. One stall is not enough.
    lines = ["# mp3kex-survey 2", "# level 99", "# box 0 0 5.5 3.5 step 0.50 top 5 bottom -1 columns 12 x 8"]
    for iy in range(8):
        for ix in range(12):
            x, y = ix * 0.5, iy * 0.5
            lines += [f"{x:.2f} {y:.2f} 0.00", f"E {x:.2f} {y:.2f} 3.0 {-1 if ix == 0 else 0} {-1 if iy == 0 else 0}"]
    walked = [(0.5 + 0.4 * i, 1.0, 1.0) for i in range(MIN_PLACES + 1)]
    pts, links, vaults, point_of = build(Level([survey_map.parse(lines)]), walked, [], report=lambda *_: None)
    lv = Level([survey_map.parse(lines)])
    a, b = point_of[lv.at[(0, 0)][0]], point_of[lv.at[(4, 0)][0]]
    assert (min(a, b), max(a, b)) in links
    (ax, ay), (bx, by) = lv.xy(pts[a][0]), lv.xy(pts[b][0])
    mid = ((ax + bx) / 2, (ay + by) / 2, 1.0)
    pts, links, vaults, point_of = build(lv, walked, [], report=lambda *_: None, stalls=[mid])
    assert (min(a, b), max(a, b)) in links, "one stall is not enough"
    pts, links, vaults, point_of = build(Level([survey_map.parse(lines)]), walked, [], report=lambda *_: None, stalls=[mid, mid])
    assert (min(a, b), max(a, b)) not in links, "the link through the stall spot is left out"
    assert len(set(pieces(len(pts), list(links) + list(vaults)))) == 1, "... and the squares stay joined"
    print("selftest passed")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
