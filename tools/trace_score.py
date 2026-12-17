#!/usr/bin/env python3
"""Max Payne 3 KEX: the scorecard of a match trace (bot rework, milestone M0).

Reads a trace that the logic library writes with the lab word "trace" or the file MP3Kex.trace
(plugins\\traces\\trace-<date>-<time>-L<level>.txt, format in squad.cpp's trace.inc) and prints, for every bot and for
the human, the numbers the rework plan's scorecard asks for:

  - the owner's three complaints as numbers: seconds a bot moved toward the human it could see without firing,
    how fast a bot fired at the human after the human came into its view, who fired first, standing still in fights
    (all of it, the part while in danger, and the part that is meant), deaths while reloading. "Could see" is the
    trace's `sees`: the human ahead of the bot (within 60 degrees of where it faces), within 90 m, and the line
    between them clear;
  - how each fighter moves: sprint, crouch, cover, prone, dives and rolls a minute, moving while shooting;
  - fight distances, kills and deaths, and for bots what they said they were doing.

Usage:  trace_score.py <trace file> [--json]
        trace_score.py --selftest
"""
from __future__ import annotations

import itertools
import json
import math
import re
import statistics
import sys
from dataclasses import dataclass, field

DUCKING, COVER, AIR, RAGDOLL, GETTING_UP, MELEE = 0x1, 0x2, 0x4, 0x8, 0x10, 0x20
DIVING, BULLET_TIME, PRONE, RELOADING, SPRINTING = 0x40, 0x80, 0x100, 0x200, 0x400
AIMING, DOWN, SHOOTING, ROLLING, VAULTING, AIMED_AT = 0x800, 0x1000, 0x2000, 0x4000, 0x8000, 0x10000
HIDING = 0x20000         # a bot on its way out of its opponent's sight, or waiting there (traces from 2026-12-03 afternoon)
NOTICED = 0x40000        # a bot that counts itself aimed at by the human, as the plugin's AimsAtMe has it (trace version 2 on)
STEADY_LEG = 5           # the leg field's number for aimed shots at an opponent that has not noticed the bot (situation 2)

DOING = ["idle", "exploring", "closing in", "walking up", "following a learned route", "walking straight at them",
         "shooting", "striking", "after a goal of its mode", "running from a stunner", "going down"]
SHOOTING_DOING = DOING.index("shooting")

MAX_STEP_S = 0.35        # samples further apart than this are not joined (a pause, a respawn)
MAX_SPEED = 15.0         # m/s; faster is a respawn or a teleport, not a move
STILL_SPEED = 0.3        # m/s; slower counts as standing still
MOVING_SPEED = 1.0       # m/s; faster counts as moving
SPRINT_SPEED = 3.2       # m/s; faster counts as sprinting (bots: run 2.4-2.8, sprint 3.4-3.6; the game has no sprint question)
CLOSING_SPEED = 0.5      # m/s toward the human: "running at me"
FIRE_WINDOW_S = 0.5      # a shot this close in time counts as firing
FIGHT_AFTER_SHOT_S = 1.5  # a fight lasts this long after the last shot or sight
REACTION_LIMIT_S = 5.0   # a first shot later than this after sight is not a reaction
HIT_ALERTS_S = 3.0       # a bot hit this long ago is still in danger (the plugin's kHitAlertsMs)
HUMAN_AIM_DEG = 12.0     # traces before version 2: the human shooting within this angle of a bot aims at it (as the
HUMAN_AIMS_S = 3.0       # plugin's HumanLook), and the bot counts as aimed at for this long after (kHumanAimsMs)
HEADER = re.compile(r"level (?P<level>-?\d+) game mode (?P<mode>-?\d+) deathmatch (?P<deathmatch>\d) payne killer (?P<payne_killer>\d) "
                    r"bots wanted (?P<wanted>-?\d+) skill (?P<skill>\S+)")
HUMAN_VIEW_DEG = 35.0    # the bot is "in the human's view" within this angle of the camera's (or body's) facing


@dataclass
class Sample:
    t: float
    x: float
    y: float
    z: float
    heading: float
    health: int
    flags: int
    target: int
    doing: int
    sees: int
    shots: int
    lof: int = -1          # bots: whether the line to the opponent it fights was clear, as its brain had it
    leg: int = -1          # bots: the fight leg under way (0 none; STEADY_LEG: situation 2's standing leg)
    speed: float = 0.0     # m/s since the previous joined sample (0 for the first)
    joined: bool = False   # the previous sample is close enough in time to measure a move


@dataclass
class Trace:
    header: dict = field(default_factory=dict)
    samples: dict = field(default_factory=dict)   # slot -> [Sample]
    camera: list = field(default_factory=list)    # (t, pitch, roll, yaw)
    kills: list = field(default_factory=list)     # (t, killer, victim)
    words: list = field(default_factory=list)     # (t, slot, text)
    orders: list = field(default_factory=list)    # (t, slot, order, x, y, z)
    end: str = ""


def parse(lines) -> Trace:
    trace = Trace()
    for raw in lines:
        line = raw.rstrip("\r\n")
        if not line:
            continue
        if line.startswith("#"):
            text = line[1:].strip()
            if text.startswith("level "):
                match = HEADER.match(text)
                if match:
                    trace.header.update(match.groupdict())
            elif text.startswith("commands:"):
                trace.header["commands"] = text[len("commands:"):].strip()
            elif text.startswith("end"):
                trace.end = text
            elif text.startswith("mp3kex-trace"):
                trace.header["version"] = text.split()[1]
            continue
        parts = line.split(" ")
        kind = parts[0]
        try:
            if kind == "S" and len(parts) >= 16:
                slot = int(parts[2])
                trace.samples.setdefault(slot, []).append(Sample(
                    t=int(parts[1]) / 1000.0, x=float(parts[3]), y=float(parts[4]), z=float(parts[5]),
                    heading=float(parts[6]), health=int(parts[7]), flags=int(parts[8], 16), target=int(parts[9]),
                    doing=int(parts[10]), sees=int(parts[14]), shots=int(parts[15]), lof=int(parts[13]), leg=int(parts[11])))
            elif kind == "C" and len(parts) >= 5:
                trace.camera.append((int(parts[1]) / 1000.0, float(parts[2]), float(parts[3]), float(parts[4])))
            elif kind == "K" and len(parts) >= 4:
                trace.kills.append((int(parts[1]) / 1000.0, int(parts[2]), int(parts[3])))
            elif kind == "D" and len(parts) >= 4:
                trace.words.append((int(parts[1]) / 1000.0, int(parts[2]), " ".join(parts[3:])))
            elif kind == "O" and len(parts) >= 7:
                # (An order's name can be more than one word: "move aiming". The place is the last three fields.)
                trace.orders.append((int(parts[1]) / 1000.0, int(parts[2]), " ".join(parts[3:-3]), float(parts[-3]), float(parts[-2]), float(parts[-1])))
        except ValueError:
            continue  # a line cut short (the game was closed mid-write)
    for samples in trace.samples.values():
        samples.sort(key=lambda s: s.t)
        for before, now in zip(samples, samples[1:], strict=False):
            dt = now.t - before.t
            if 0 < dt <= MAX_STEP_S and not (before.flags & DOWN) and not (now.flags & DOWN):
                speed = math.dist((before.x, before.y), (now.x, now.y)) / dt
                if speed <= MAX_SPEED:
                    now.speed, now.joined = speed, True
    return trace


def step_of(samples, i) -> float:
    """Seconds this sample stands for (the time to the next one, at most MAX_STEP_S)."""
    if i + 1 < len(samples):
        dt = samples[i + 1].t - samples[i].t
        return dt if 0 < dt <= MAX_STEP_S else 0.1
    return 0.1


def at_time(samples, t):
    """The sample of a fighter nearest to time t (binary search), or None when none is within MAX_STEP_S."""
    lo, hi = 0, len(samples)
    while lo < hi:
        mid = (lo + hi) // 2
        if samples[mid].t < t:
            lo = mid + 1
        else:
            hi = mid
    best = None
    for j in (lo - 1, lo):
        if 0 <= j < len(samples) and (best is None or abs(samples[j].t - t) < abs(best.t - t)):
            best = samples[j]
    return best if best is not None and abs(best.t - t) <= MAX_STEP_S else None


def fired_near(samples, i, window=FIRE_WINDOW_S) -> bool:
    t = samples[i].t
    j = i
    while j >= 0 and t - samples[j].t <= window:
        if samples[j].flags & SHOOTING:
            return True
        j -= 1
    j = i + 1
    while j < len(samples) and samples[j].t - t <= window:
        if samples[j].flags & SHOOTING:
            return True
        j += 1
    return False


def rises(samples, flag) -> int:
    count, was = 0, False
    for s in samples:
        on = bool(s.flags & flag) and not (s.flags & DOWN)
        if on and not was:
            count += 1
        was = on
    return count


def angle_diff(a, b) -> float:
    return abs((a - b + 180.0) % 360.0 - 180.0)


def bearing(from_x, from_y, to_x, to_y) -> float:
    # The game's heading: 0 = north (+y), counted toward west (+90 = -x), as GET_ENTITY_HEADING gives it.
    return math.degrees(math.atan2(-(to_x - from_x), to_y - from_y)) % 360.0


def human_facing(trace, human, t):
    """The human's facing at t: the camera's yaw when the trace has it, else the body's heading."""
    if trace.camera:
        lo, hi = 0, len(trace.camera)
        while lo < hi:
            mid = (lo + hi) // 2
            if trace.camera[mid][0] < t:
                lo = mid + 1
            else:
                hi = mid
        for j in (lo, lo - 1):
            if 0 <= j < len(trace.camera) and abs(trace.camera[j][0] - t) <= MAX_STEP_S:
                return trace.camera[j][3] % 360.0
    s = at_time(human, t)
    return s.heading % 360.0 if s else None


def median_or_none(values):
    return round(statistics.median(values), 3) if values else None


def median_of(rows, key):
    """The median of one number over rows (dicts) that have it (not None)."""
    return median_or_none([r[key] for r in rows if r[key] is not None])


def fighter_numbers(trace, slot) -> dict:
    samples = trace.samples[slot]
    alive = [i for i, s in enumerate(samples) if not (s.flags & DOWN)]
    alive_s = sum(step_of(samples, i) for i in alive)
    minutes = alive_s / 60.0 if alive_s > 0 else 0.0

    def share(test) -> float:
        if alive_s <= 0:
            return 0.0
        return round(sum(step_of(samples, i) for i in alive if test(samples[i])) / alive_s, 3)

    shooting = [i for i in alive if samples[i].flags & SHOOTING and samples[i].joined]
    numbers = {
        "slot": slot,
        "alive_s": round(alive_s, 1),
        "kills": sum(1 for _, killer, victim in trace.kills if killer == slot and victim != slot),
        "deaths": sum(1 for _, _, victim in trace.kills if victim == slot),
        "share_sprinting": share(lambda s: s.flags & SPRINTING or (s.joined and s.speed > SPRINT_SPEED)),
        "share_moving": share(lambda s: s.joined and s.speed > MOVING_SPEED),
        "share_still": share(lambda s: s.joined and s.speed < STILL_SPEED),
        "share_crouched": share(lambda s: s.flags & DUCKING),
        "share_cover": share(lambda s: s.flags & COVER),
        "share_prone": share(lambda s: s.flags & PRONE),
        "share_shooting": share(lambda s: s.flags & SHOOTING),
        "dives_per_min": round(rises(samples, DIVING) / minutes, 2) if minutes else 0.0,
        "rolls_per_min": round(rises(samples, ROLLING) / minutes, 2) if minutes else 0.0,
        "vaults_per_min": round(rises(samples, VAULTING) / minutes, 2) if minutes else 0.0,
        "share_aiming": share(lambda s: s.flags & AIMING),
        "share_aimed_at": share(lambda s: s.flags & AIMED_AT),
        "moving_while_shooting": round(sum(1 for i in shooting if samples[i].speed > MOVING_SPEED) / len(shooting), 3) if shooting else None,
        "median_speed": median_or_none([samples[i].speed for i in alive if samples[i].joined]),
    }
    if slot != 0:
        doing = {}
        for i in alive:
            word = DOING[samples[i].doing] if 0 <= samples[i].doing < len(DOING) else str(samples[i].doing)
            doing[word] = doing.get(word, 0.0) + step_of(samples, i)
        numbers["doing"] = {k: round(v / alive_s, 3) for k, v in sorted(doing.items(), key=lambda kv: -kv[1])} if alive_s else {}
    # deaths while reloading: the victim's last living sample before the kill
    reload_deaths = 0
    for t, _, victim in trace.kills:
        if victim != slot:
            continue
        before = [s for s in samples if s.t <= t + 0.05 and not (s.flags & DOWN)]
        if before and before[-1].flags & RELOADING:
            reload_deaths += 1
    numbers["deaths_while_reloading"] = reload_deaths
    return numbers


class Fight:
    """One bot's complaint numbers against an opponent it can see, sample by sample: time in a fight (from a sight or a
    shot until FIGHT_AFTER_SHOT_S after it) and the part of it standing still; of the fight, the time in danger (the
    opponent aims its way, or it was hit lately: the rework's situations 3 to 5) and the part of that standing still;
    standing still that is meant (aimed shots from a crouch at an opponent that has not noticed it, or waiting out of
    sight to heal); time closing in on a seen opponent without firing (reloading excepted); how long after a sight
    onset its first shot came."""

    def __init__(self, bot):
        self.bot = bot
        self.fight_s = self.still_s = self.closing_blind_s = 0.0
        self.danger_s = self.still_danger_s = self.still_meant_s = 0.0
        self.reactions = []
        self.last_engaged = self.hit_t = -1e9

    def add(self, i, dt, sees, foe_samples, foe, aimed_at):
        s = self.bot[i]
        if s.joined and s.health < self.bot[i - 1].health:
            self.hit_t = s.t
        if sees or s.flags & SHOOTING:
            self.last_engaged = s.t
        if s.t - self.last_engaged <= FIGHT_AFTER_SHOT_S:
            self.fight_s += dt
            danger = aimed_at or s.t - self.hit_t <= HIT_ALERTS_S
            if danger:
                self.danger_s += dt
            if s.joined and s.speed < STILL_SPEED:
                self.still_s += dt
                if danger:
                    self.still_danger_s += dt
                if s.leg == STEADY_LEG or s.flags & HIDING:
                    self.still_meant_s += dt
        if sees and s.joined and i > 0 and not fired_near(self.bot, i) and not (s.flags & RELOADING):
            p = self.bot[i - 1]
            fp = at_time(foe_samples, p.t) or foe
            before = math.dist((p.x, p.y, p.z), (fp.x, fp.y, fp.z))
            if (before - math.dist((s.x, s.y, s.z), (foe.x, foe.y, foe.z))) / max(s.t - p.t, 1e-3) > CLOSING_SPEED:
                self.closing_blind_s += dt

    def onset(self, i, at, shot):
        """A sight onset at time `at`: the first sample from `i` on within REACTION_LIMIT_S of it for which `shot` holds."""
        for b in itertools.islice(self.bot, i, None):  # (in time order: none after the limit)
            if b.t - at > REACTION_LIMIT_S:
                break
            if shot(b):
                self.reactions.append(b.t - at)
                return b.t
        return None

    def numbers(self) -> dict:
        return {
            "closing_without_firing_s": round(self.closing_blind_s, 1),
            "fight_s": round(self.fight_s, 1),
            "still_in_fight_share": round(self.still_s / self.fight_s, 3) if self.fight_s else None,
            "danger_s": round(self.danger_s, 1),
            "still_in_danger_share": round(self.still_danger_s / self.danger_s, 3) if self.danger_s else None,
            "still_meant_s": round(self.still_meant_s, 1),
            "reaction_median_s": median_or_none(self.reactions),
            "reactions": len(self.reactions),
        }


def bot_against_human(trace, slot) -> dict:
    """The complaint numbers of one bot against the human (slot 0)."""
    bot, human = trace.samples[slot], trace.samples.get(0, [])
    fight = Fight(bot)
    fight_distances = []
    first_shots = {"bot": 0, "human": 0, "none": 0}
    seen_before = False
    # Aimed at by the human: the bot's own sense of it, written down since trace version 2. In older traces it is told
    # from the human's lock and its shots the bot's way (the camera's facing, not the body's: near the plugin's rule).
    own_sense = int(trace.header.get("version", "1")) >= 2
    aimed_until = -1e9
    for i, s in enumerate(bot):
        if s.flags & DOWN:
            seen_before = False
            continue
        h = at_time(human, s.t)
        if h is None or h.flags & DOWN:
            seen_before = False
            continue
        sees = s.sees == 1
        if not own_sense and h.flags & SHOOTING:
            facing = human_facing(trace, human, s.t)
            if facing is not None and angle_diff(facing, bearing(h.x, h.y, s.x, s.y)) <= HUMAN_AIM_DEG:
                aimed_until = s.t + HUMAN_AIMS_S
        aimed_at = bool(s.flags & NOTICED) if own_sense else bool(s.flags & AIMED_AT) or s.t <= aimed_until
        fight.add(i, step_of(bot, i), sees, human, h, aimed_at)
        if s.flags & SHOOTING and s.target == 0:
            fight_distances.append(math.dist((s.x, s.y, s.z), (h.x, h.y, h.z)))
        # a sight onset: the bot did not see the human, now it does
        if sees and not seen_before:
            onset = s.t
            shot_at = fight.onset(i, onset, lambda b: b.flags & SHOOTING and b.target == 0)
            facing = human_facing(trace, human, onset)
            if facing is not None and angle_diff(facing, bearing(h.x, h.y, s.x, s.y)) <= HUMAN_VIEW_DEG:
                human_shot = next((x.t for x in human if 0 <= x.t - onset <= REACTION_LIMIT_S and x.flags & SHOOTING), None)
                if shot_at is None and human_shot is None:
                    first_shots["none"] += 1
                elif human_shot is None or (shot_at is not None and shot_at < human_shot):
                    first_shots["bot"] += 1
                else:
                    first_shots["human"] += 1
        if s.sees in (0, 1):
            seen_before = sees
    return {**fight.numbers(), "first_shot_when_both_see": first_shots, "fight_distance_median_m": median_or_none(fight_distances)}


def bot_against_bots(trace, slot) -> dict:
    """The complaint numbers of one bot against whichever opponent it fights (bots too): what a lab match with an idle
    human can show. "Sees" is the bot's own clear line to its opponent (lof), as its brain had it."""
    bot = trace.samples[slot]
    fight = Fight(bot)
    onset_of = None  # the opponent the bot has had a clear line to since its last sample
    for i, s in enumerate(bot):
        if s.flags & DOWN:
            onset_of = None
            continue
        target = s.target if s.target != slot and s.target in trace.samples else None
        foe = at_time(trace.samples[target], s.t) if target is not None else None
        if foe is not None and foe.flags & DOWN:
            foe = None
        sees = foe is not None and s.lof == 1
        aimed_at = foe is not None and foe.target == slot and foe.lof == 1 and foe.doing == SHOOTING_DOING  # (the plugin's AimsAtMe)
        fight.add(i, step_of(bot, i), sees, trace.samples[target] if sees else None, foe, aimed_at)
        if sees and onset_of != target:
            fight.onset(i, s.t, lambda b: b.flags & SHOOTING)
        onset_of = target if sees else None
    return fight.numbers()


def human_numbers(trace) -> dict:
    human = trace.samples.get(0, [])
    bots = [slot for slot in trace.samples if slot != 0]
    distances = []
    for h in human:
        if not (h.flags & SHOOTING) or h.flags & DOWN:
            continue
        facing = human_facing(trace, human, h.t)
        best = None
        for slot in bots:
            b = at_time(trace.samples[slot], h.t)
            if b is None or b.flags & DOWN:
                continue
            if facing is not None and angle_diff(facing, bearing(h.x, h.y, b.x, b.y)) > HUMAN_VIEW_DEG:
                continue
            d = math.dist((h.x, h.y, h.z), (b.x, b.y, b.z))
            best = d if best is None else min(best, d)
        if best is not None:
            distances.append(best)
    return {"shooting_distance_median_m": median_or_none(distances), "shots_measured": len(distances)}


def score(trace) -> dict:
    result = {"header": trace.header, "end": trace.end, "fighters": []}
    for slot in sorted(trace.samples):
        numbers = fighter_numbers(trace, slot)
        if slot != 0 and 0 in trace.samples:
            numbers["against_human"] = bot_against_human(trace, slot)
        if slot != 0:
            numbers["against_all"] = bot_against_bots(trace, slot)
        result["fighters"].append(numbers)
    if 0 in trace.samples:
        result["human"] = human_numbers(trace)
    bots = [f for f in result["fighters"] if f["slot"] != 0 and "against_human" in f]
    if bots:
        h = [f["against_human"] for f in bots]
        result["complaints"] = {
            "closing_without_firing_s_total": round(sum(x["closing_without_firing_s"] for x in h), 1),
            "reaction_median_s": median_of(h, "reaction_median_s"),
            "still_in_fight_share_median": median_of(h, "still_in_fight_share"),
            "still_in_danger_share_median": median_of(h, "still_in_danger_share"),
            "still_meant_s_total": round(sum(x["still_meant_s"] for x in h), 1),
            "bot_fired_first": sum(x["first_shot_when_both_see"]["bot"] for x in h),
            "human_fired_first": sum(x["first_shot_when_both_see"]["human"] for x in h),
            "deaths_while_reloading": sum(f["deaths_while_reloading"] for f in bots),
        }
    fighting = [f for f in result["fighters"] if f["slot"] != 0]
    if fighting:
        alive_s = sum(f["alive_s"] for f in fighting)
        a = [f["against_all"] for f in fighting]
        fight_s = sum(x["fight_s"] for x in a)

        def per_alive(total, digits):  # (a total over the bots' time alive: a rate, or a share of that time)
            return round(total / alive_s, digits) if alive_s else None

        result["complaints_all"] = {
            "closing_without_firing_s_per_bot_min": per_alive(60.0 * sum(x["closing_without_firing_s"] for x in a), 2),
            "reaction_median_s": median_of(a, "reaction_median_s"),
            "still_in_fight_share_median": median_of(a, "still_in_fight_share"),
            "still_in_danger_share_median": median_of(a, "still_in_danger_share"),
            "still_meant_share": round(sum(x["still_meant_s"] for x in a) / fight_s, 3) if fight_s else None,
            "fight_share": per_alive(fight_s, 3),
            "rolls_per_min": per_alive(sum(f["rolls_per_min"] * f["alive_s"] for f in fighting), 2),
            "dives_per_min": per_alive(sum(f["dives_per_min"] * f["alive_s"] for f in fighting), 2),
            "vaults_per_min": per_alive(sum(f["vaults_per_min"] * f["alive_s"] for f in fighting), 2),
            "crouched_share": per_alive(sum(f["share_crouched"] * f["alive_s"] for f in fighting), 3),
            "deaths_while_reloading": sum(f["deaths_while_reloading"] for f in fighting),
        }
    return result


def report(result) -> str:
    out = []
    h = result["header"]
    out.append(f"Trace: level {h.get('level', '?')}, game mode {h.get('mode', '?')}, skill {h.get('skill', '?')}, "
               f"bots wanted {h.get('wanted', '?')}; commands: {h.get('commands', '?')}")
    if result.get("end"):
        out.append(result["end"])
    c = result.get("complaints")
    if c:
        out.append("")
        out.append("Complaints as numbers (all bots against you):")
        out.append(f"  moved toward you while seeing you, not firing: {c['closing_without_firing_s_total']} s (target 0)")
        out.append(f"  first shot after you came into view, median: {c['reaction_median_s']} s")
        out.append(f"  who fired first when both could see: bots {c['bot_fired_first']}, you {c['human_fired_first']}")
        out.append(f"  standing still in fights, median share: {c['still_in_fight_share_median']} (target under 0.10); "
                   f"while in danger {c['still_in_danger_share_median']}; meant (aimed shots unnoticed, hiding) {c['still_meant_s_total']} s")
        out.append(f"  bot deaths while reloading: {c['deaths_while_reloading']}")
    c = result.get("complaints_all")
    if c:
        out.append("")
        out.append("Complaints as numbers (every bot against whoever it fights, bots too):")
        out.append(f"  moved toward its opponent while having a clear line, not firing: {c['closing_without_firing_s_per_bot_min']} s a bot-minute (target 0)")
        out.append(f"  first shot after a clear line opened, median: {c['reaction_median_s']} s")
        out.append(f"  standing still in fights, median share: {c['still_in_fight_share_median']} (target under 0.10); in fights {c['fight_share']} of the time")
        out.append(f"  standing still while in danger, median share of that time: {c['still_in_danger_share_median']}; meant (aimed shots unnoticed, "
                   f"hiding): {c['still_meant_share']} of fight time")
        out.append(f"  rolls {c['rolls_per_min']}, dives {c['dives_per_min']}, vaults {c['vaults_per_min']} a minute; crouched {c['crouched_share']} of the time; "
                   f"deaths while reloading {c['deaths_while_reloading']}")
    out.append("")
    out.append("slot  alive s  K  D  sprint move still crouch cover prone  dives/min rolls/min vaults/min  move+shoot  speed  aimed-at")
    for f in result["fighters"]:
        out.append(f"{f['slot']:>4} {f['alive_s']:>8} {f['kills']:>2} {f['deaths']:>2}  {f['share_sprinting']:>6} {f['share_moving']:>4} "
                   f"{f['share_still']:>5} {f['share_crouched']:>6} {f['share_cover']:>5} {f['share_prone']:>5}  {f['dives_per_min']:>9} "
                   f"{f['rolls_per_min']:>9} {f['vaults_per_min']:>10}  {str(f['moving_while_shooting']):>10}  {f['median_speed']}  {f['share_aimed_at']}")
    for f in result["fighters"]:
        a = f.get("against_human")
        if not a:
            continue
        doing = ", ".join(f"{k} {v}" for k, v in list(f.get("doing", {}).items())[:4])
        out.append(f"bot {f['slot']}: closing blind {a['closing_without_firing_s']} s, fight {a['fight_s']} s, still {a['still_in_fight_share']} "
                   f"(in danger {a['still_in_danger_share']} of {a['danger_s']} s, meant {a['still_meant_s']} s), "
                   f"reaction {a['reaction_median_s']} s over {a['reactions']}, first shots {a['first_shot_when_both_see']}, "
                   f"fight distance {a['fight_distance_median_m']} m; doing: {doing}")
    if "human" in result:
        out.append(f"you: shooting distance median {result['human']['shooting_distance_median_m']} m over {result['human']['shots_measured']} shots")
    return "\n".join(out)


def selftest() -> None:
    """A bot walks at a still human from 20 m for 3 s without firing, then stands and fires; the human fires back later."""
    lines = ["# mp3kex-trace 1", "# level 52 game mode 0 deathmatch 1 payne killer 0 bots wanted 1 skill newyorkminute",
             "# commands: camera 1 prone 1 reloading 1 sprinting 1 free aim 1"]
    for k in range(0, 80):
        t = k * 100
        bot_y = 20.0 - min(k, 30) * 0.2           # 2 m/s toward the human for 3 s, then still at 14 m
        bot_shoot = k >= 32 and k % 3 == 0
        human_shoot = k >= 40 and k % 4 == 0
        lines.append(f"S {t} 0 0.00 0.00 1.00 0 200 {SHOOTING if human_shoot else 0:x} -1 -1 -1 -1 -1 -1 {1 if human_shoot else 0}")
        lines.append(f"C {t} 0.0 0.0 0.0")
        leg = STEADY_LEG if 30 <= k < 40 else 0  # (aimed shots at a human that has not noticed it, until it shoots back)
        lines.append(f"S {t} 1 0.00 {bot_y:.2f} 1.00 180 200 {SHOOTING if bot_shoot else 0:x} 0 2 {leg} 0 1 1 {1 if bot_shoot else 0}")
    lines.append("O 3000 1 move aiming 0.50 14.00 1.00")
    lines.append("K 7900 1 0")
    lines.append("# end (match over) after 8000 ms, 160 sample(s)")
    parsed = parse(lines)
    assert parsed.orders == [(3.0, 1, "move aiming", 0.5, 14.0, 1.0)], parsed.orders
    result = score(parsed)
    a = result["fighters"][1]["against_human"]
    assert 2.4 <= a["closing_without_firing_s"] <= 3.1, a
    assert a["reaction_median_s"] is not None and abs(a["reaction_median_s"] - 3.2) < 0.15, a
    assert a["first_shot_when_both_see"]["bot"] == 1, a
    assert result["fighters"][1]["kills"] == 1 and result["fighters"][0]["deaths"] == 1
    assert 13.5 <= a["fight_distance_median_m"] <= 14.5, a
    assert 3.6 <= a["danger_s"] <= 4.1 and math.isclose(a["still_in_danger_share"], 1.0) and 0.8 <= a["still_meant_s"] <= 1.1, a
    b = result["fighters"][1]["against_all"]  # (its opponent is the human here, and its line to them is clear)
    assert abs(b["closing_without_firing_s"] - a["closing_without_firing_s"]) <= 0.2 and abs(b["reaction_median_s"] - 3.2) < 0.15, b
    # From trace version 2 on, the bot's own sense of being aimed at counts (here for 2 s), not the human's shots.
    v2 = ["# mp3kex-trace 2"] + lines[1:]
    for n, line in enumerate(v2):
        p = line.split(" ")
        if p[0] == "S" and p[2] == "1" and 4000 <= int(p[1]) < 6000:
            p[8] = f"{int(p[8], 16) | NOTICED:x}"
            v2[n] = " ".join(p)
    a2 = score(parse(v2))["fighters"][1]["against_human"]
    assert 1.9 <= a2["danger_s"] <= 2.1, a2
    print("selftest passed")
    print(report(result))


def main(argv) -> int:
    if len(argv) >= 2 and argv[1] == "--selftest":
        selftest()
        return 0
    if len(argv) < 2:
        print(__doc__)
        return 2
    with open(argv[1], encoding="utf-8", errors="replace") as handle:
        result = score(parse(handle))
    print(json.dumps(result, indent=1) if "--json" in argv else report(result))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
