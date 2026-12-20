#!/usr/bin/env python3
"""Max Payne 3 KEX: a bot fights the way a player's body can (a check of the logic library's code).

On 2026-12-04 the owner saw bots "firing with their backs, instantly flicking" and rolling "a bit too often". The causes:
the plugin's bullets left from a point on the line to the opponent whatever way the body faced; run and gun had learned
to sprint (a sprinting body faces the way it runs); five fight moves set the body's heading outright, a turn in no time;
and bots rolled on a dice as well as when hit. Since then (gun.inc):

  - every bullet of the plugin's own leaves through GunShot, which fires only while the body faces the place within
    kGunCone, from a muzzle in front of the body. The body's place and heading reach GunShot only in a GunAim, which
    only GunOn makes (from the game's own heading of the body), so no caller can hand it a heading of its own;
  - nothing sets a body's heading outright except where a body is placed (made, put back at its spawn point) or the
    lab's watch moves the human's own fighter: a fight turns a body with the game's own tasks;
  - the aiming and moving tasks and the shooting and moving task are given a pace below the sprint, by a number or a
    named constant (never a value the check cannot read);
  - a roll, a dive and a throw go only from a body that faces the right way already (FacesFor, kFaceCone; a climb asks
    FacingOff itself), and rolls come only after a hit, at most kRollMost in a hundred and kRollEveryLeastMs apart.

The owner also saw the bots' bullets "move very slowly, very easy to dodge": the game's fire sends the bullet of a body
that is not a player's along at its gun's own speed times a factor the body carries (1 for every body), 20 to 26 m/s
in the lab's bullet clock, while a bullet of the human's body arrived within the frame. Since then every bot body is
armed with kBotBulletFactor (squad.cpp MatchBulletSpeed, called from Arm), at least BOT_BULLET_FACTOR_LEAST, so that
its bullets arrive at once as a player's do; a bot's factor is set nowhere else but for one shot of the lab's bullet
clock, and the game's instant fire, which would change the human's own bullets too, is forced only around one such
shot and set off right after it. The clock's bullet of the human's body (ClockHumanShot) is the one bullet allowed
outside GunShot, and its owner is the human. The human's factor (for the log) is read by the event id the mode script
gives their body (BridgeSlotHandle(0)): the handle GET_PLAYER_PED gives (g.player) is a place in the game's pool of
bodies, which the plugin does not look up (bridge.cpp PedOfHandle turns such a handle away before the game's lookup,
whose way for it goes through the code the game protects).

This reads the code and fails when any of that is broken.

Usage:  gun_rules_test.py   (from anywhere; exit status 0 when all is well)
"""
from __future__ import annotations

import re
import sys

from code_reading import all_sources, body_of, calls, constants, function_at, functions, joaat, number

# Where a heading may be set outright: (file, function) and why.
HEADING_ALLOWED = {
    ("body.cpp", "Create"): "the human's own fighter as it is made",
    ("bridge.cpp", "ResurrectHandler"): "a living bot's body put at the spawn point the mode script chose",
    ("squad.cpp", "Watch"): "the lab's watch, which moves the human's fighter (lab games only)",
    ("cover.inc", "ShowFrom"): "the lab's showcase pictures, which move the human's fighter beside a bot (lab games only)",
    ("drill.inc", "DrillCoverTick"): "the lab's drill sets the subject down at a cover place facing the mark (lab games only)",
    ("squad.cpp", "ClearNow"): "the heading the body had, put back after the game's clear turned it to one of its own in no time",
    ("squad.cpp", "PlaceBody"): "the heading the body had, put back after the game's move by hand turned it to one of its own in no time",
    ("mind.inc", "TurnLimit"): "a fighting body held to its turn of the frame before plus at most TURN_MOST degrees a second (the game's tasks swung it round in no time)",
    ("mind.inc", "TurnStep"): "a bot hit from behind turns toward the shooter at most FAST_TURN_MOST degrees a second, never in no time",
}
FAST_TURN_MOST = 540.0       # degrees a second: a quick mouse turn (180 in a third of a second), not a turn in no time
# Bullets fired outside GunShot: (file, function), the owner they must have, and why.
BULLET_ALLOWED = {("mind.inc", "ClockHumanShot"): ("g.player", "the lab clock's bullet of the human's body, the yardstick for the bots'")}
# Where a body's bullet speed factor may be set, and where the game's instant fire may be forced.
SPEED_ALLOWED = {("squad.cpp", "MatchBulletSpeed"), ("mind.inc", "ClockShot")}
INSTANT_ALLOWED = {("mind.inc", "ClockShot")}
# A bot body's bullet speed factor: a gun's bullet flies at about 11 m/s for a body that is not a player's (the lab's
# clock at twice the game's pace: 20 to 26 m/s), so under this it is slower than about a kilometre a second.
BOT_BULLET_FACTOR_LEAST = 100
# The tasks that move a body while it aims or shoots, and where their pace is among a call's arguments (thread and
# command first).
FIGHT_MOVES = {"kTaskGoToCoordWhileAimingAtPed": 7, "kTaskGoToCoordWhileShooting": 6}
GUN_CONE_MOST = 45.0         # degrees: the gun rule may not be loosened beyond this
FACE_CONE_MOST = 45.0
ROLL_MOST = 25               # in a hundred, for the strongest bot
ROLL_EVERY_LEAST_MS = 8000
FACING_MOVES = {"toolkit.inc": ["RollFrom", "ToolkitKillRoll"], "dive.inc": ["ToolkitDive"], "squad.cpp": ["ThrowGrenade"]}
# Rolls start only here: just after a hit by the opponent, or just after a kill (never unprompted).
ROLL_STARTERS = {"ToolkitRoll", "ToolkitKillRoll"}


def pace_below_sprint(arg: str, texts: dict[str, str], sprint: float) -> bool:
    """Whether a task's pace argument is a number, or a constant given one, below the sprint."""
    if re.fullmatch(r"\d+", arg):
        return float(arg) < sprint
    values = [v for v in (number(t, arg) for t in texts.values()) if v is not None] if re.fullmatch(r"k\w+", arg) else []
    return bool(values) and all(v < sprint for v in values)


def named(texts: dict[str, str], command: str) -> set[str]:
    """The names the code gives this script command's hash."""
    return set().union(*(constants(t, joaat(command)) for t in texts.values()))


def check_calls(texts: dict[str, str], sprint: float) -> list[str]:
    problems: list[str] = []
    shoot_names, heading_names = named(texts, "SHOOT_SINGLE_BULLET_BETWEEN_COORDS"), named(texts, "SET_PED_HEADING")
    speed_names, instant_names = named(texts, "SET_BULLET_VELOCITY_MODIFIER"), named(texts, "SET_INSTANT_FIRE_FORCED")
    for name, text in texts.items():
        funcs = functions(text)
        for line, args in calls(text):
            if len(args) < 2:
                continue
            where, func = f"{name}:{line + 1}", function_at(funcs, line)
            allowed = BULLET_ALLOWED.get((name, func))
            if args[1] in shoot_names and allowed and args[-1] != allowed[0]:
                problems.append(f"{where}: {func} fires a bullet owned by {args[-1]} (only {allowed[0]}: {allowed[1]})")
            elif args[1] in shoot_names and not allowed:
                if not (name == "gun.inc" and func == "GunShot"):
                    problems.append(f"{where}: a bullet fired in {func or 'code'} outside gun.inc's GunShot (its rule: the gun on the place)")
                elif args[2:5] != ["muzzle.x", "muzzle.y", "muzzle.z"]:
                    problems.append(f"{where}: GunShot fires from {', '.join(args[2:5])}, not from the gun's muzzle")
            if args[1] in speed_names and (name, func) not in SPEED_ALLOWED:
                problems.append(f"{where}: a body's bullet speed factor set in {func or 'code'} (only MatchBulletSpeed, and one clock shot)")
            if args[1] in instant_names and (name, func) not in INSTANT_ALLOWED:
                problems.append(f"{where}: the game's instant fire forced in {func or 'code'} (only around one clock shot: it changes the human's bullets too)")
            if args[1] in heading_names and (name, func) not in HEADING_ALLOWED:
                problems.append(f"{where}: a body's heading set outright in {func or 'code'} (a turn in no time); turn it with the game's tasks")
            at = FIGHT_MOVES.get(args[1])
            if at is not None and (len(args) <= at or not pace_below_sprint(args[at], texts, sprint)):
                pace = args[at] if len(args) > at else "nothing"
                problems.append(f"{where}: {args[1]} in {func} given the pace {pace} (only a number or constant below the sprint)")
    return problems


def check_gun(gun: str) -> list[str]:
    problems: list[str] = []
    shot = body_of(gun, "bool GunShot(")
    params = re.match(r"bool GunShot\(([^)]*)\)", shot)
    if not params or "const GunAim& gun" not in params.group(1) or re.search(r"\b(heading|from|muzzle)\b", params.group(1)):
        problems.append("gun.inc: GunShot takes the body's place or heading from its caller (only a GunAim from GunOn)")
    if "MindOff(gun.heading, HeadingTo(gun.from, aims[0])) <= kGunCone" not in shot:
        problems.append("gun.inc: GunShot lost its rule (no shot unless the body's heading is within kGunCone of the place)")
    if "LookPoint(gun.heading, gun.from.x, gun.from.y, &muzzle.x, &muzzle.y, kGunAhead)" not in shot:
        problems.append("gun.inc: GunShot's muzzle is not in front of the body the way it faces")
    if "FacingOff(thread, handle, from, to, &gun.heading)" not in body_of(gun, "GunAim GunOn("):
        problems.append("gun.inc: GunOn does not take the body's heading from the game (FacingOff)")
    aim = re.search(r"^class GunAim \{\n(.*?)^\};", gun, re.S | re.M)
    if not aim:
        return problems + ["gun.inc: the class GunAim is gone (the body's place and heading, made only by GunOn)"]
    sections = re.split(r"^(public|protected|private):\n", aim.group(1), flags=re.M)
    public = "".join(sections[i + 1] for i in range(1, len(sections) - 1, 2) if sections[i] != "private")
    if re.search(r"\bGunAim\(|\b(heading|from|handle)\b", public):
        problems.append("gun.inc: GunAim can be made, or its place or heading read, by other code than GunOn and GunShot")
    friends = set(re.findall(r"friend\s+[\w:<>&* ]+?\b(\w+)\(", aim.group(1)))
    if friends != {"GunOn", "GunShot"}:
        problems.append(f"gun.inc: GunAim's friends are {sorted(friends)} (only GunOn and GunShot)")
    cone, face = number(gun, "kGunCone"), number(gun, "kFaceCone")
    if cone is None or cone > GUN_CONE_MOST:
        problems.append(f"gun.inc: kGunCone is {cone} degrees (at most {GUN_CONE_MOST})")
    if face is None or face > FACE_CONE_MOST:
        problems.append(f"gun.inc: kFaceCone is {face} degrees (at most {FACE_CONE_MOST})")
    faces = body_of(gun, "bool FacesFor(")
    if "FacingOff(" not in faces or "<= kFaceCone" not in faces:
        problems.append("gun.inc: FacesFor no longer asks the game how the body faces against kFaceCone")
    return problems


def check_bullet_speed(texts: dict[str, str]) -> list[str]:
    problems: list[str] = []
    squad = texts.get("squad.cpp", "")
    if "MatchBulletSpeed(thread, handle);" not in body_of(squad, "void Arm("):
        problems.append("squad.cpp: Arm no longer gives a bot's new body the human's bullet speed (MatchBulletSpeed)")
    match = body_of(squad, "void MatchBulletSpeed(")
    if "Call(thread, kSetBulletVelocityModifier, handle, kBotBulletFactor)" not in match:
        problems.append("squad.cpp: MatchBulletSpeed no longer sets a bot body's factor to kBotBulletFactor")
    factor = number(squad, "kBotBulletFactor")
    if factor is None or factor < BOT_BULLET_FACTOR_LEAST:
        problems.append(f"squad.cpp: kBotBulletFactor is {factor} (at least {BOT_BULLET_FACTOR_LEAST}: a bot's bullets would fly slowly)")
    if "BridgeBulletSpeedFactor(BridgeSlotHandle(0))" not in match:
        problems.append("squad.cpp: MatchBulletSpeed does not read the human's factor by their body's event id (BridgeSlotHandle(0))")
    for name, text in texts.items():
        if re.search(r"BridgeBulletSpeedFactor\(\s*(g\.)?player\s*\)", text):
            problems.append(f"{name}: a bullet speed factor read by GET_PLAYER_PED's handle, which the plugin does not look up")
    ped = body_of(texts.get("bridge.cpp", ""), "uint8_t* PedOfHandle(")
    refuse, lookup = ped.find("if (!(handle & 0x80000000u)) return nullptr;"), ped.find("CheckedCode(kPedOfHandle")
    if refuse < 0 or lookup < 0 or refuse > lookup:
        problems.append("bridge.cpp: PedOfHandle hands the game's lookup a handle without an event id (its way goes through the protected code)")
    shot = body_of(texts.get("mind.inc", ""), "bool ClockShot(")
    on, off = shot.find("Call(thread, kSetInstantFireForced, 1)"), shot.find("Call(thread, kSetInstantFireForced, 0)")
    if on >= 0 and (off < 0 or off < on or shot.find("GunShot(", on) > off or shot.find("GunShot(", on) < 0):
        problems.append("mind.inc: ClockShot forces the game's instant fire without setting it off right after its shot")
    return problems


def check_moves(texts: dict[str, str]) -> list[str]:
    problems: list[str] = []
    for name, moves in FACING_MOVES.items():
        for move in moves:
            body = re.search(r"^\w[\w ]*\b" + move + r"\([^;{]*\)\s*\{\n.*?^\}", texts.get(name, ""), re.S | re.M)
            if not body or "FacesFor(" not in body.group(0):
                problems.append(f"{name}: {move} does not wait for a body that faces the right way (FacesFor)")
    climb = body_of(texts.get("squad.cpp", ""), "bool TurnsToClimb(")
    if "FacingOff(" not in climb or "kFaceCone" not in climb:
        problems.append("squad.cpp: TurnsToClimb does not wait for a body that faces the ledge (FacingOff, kFaceCone)")
    toolkit = texts.get("toolkit.inc", "")
    chances = re.search(r"kRollChance\[\]\s*=\s*\{([^}]*)\}", toolkit)
    if not chances or any(int(x) > ROLL_MOST for x in re.findall(r"\d+", chances.group(1))):
        problems.append(f"toolkit.inc: kRollChance holds a chance over {ROLL_MOST} in a hundred")
    every = number(toolkit, "kRollEveryMs")
    if every is None or every < ROLL_EVERY_LEAST_MS:
        problems.append(f"toolkit.inc: kRollEveryMs is {every} (at least {ROLL_EVERY_LEAST_MS})")
    if "mi.whoHit" not in body_of(toolkit, "bool ToolkitRoll("):
        problems.append("toolkit.inc: ToolkitRoll rolls without being hit by its opponent (mi.whoHit)")
    if "killRollDue" not in body_of(toolkit, "bool ToolkitKillRoll("):
        problems.append("toolkit.inc: ToolkitKillRoll rolls without a kill owing it (killRollDue)")
    for name, text in texts.items():
        for start in re.finditer(r"\bRollFrom\(", text):
            if re.match(r"[^;{]*\)\s*[;{]", text[start.end():]) and re.search(r"\bbool\s+$", text[max(0, start.start() - 8):start.start()]):
                continue  # (its own declaration and definition)
            owner = [m.group(1) for m in re.finditer(r"^\w[\w ]*?\b(\w+)\([^;{]*\)\s*\{\n", text[:start.start()], re.M)]
            if not owner or owner[-1] not in ROLL_STARTERS:
                problems.append(f"{name}: RollFrom is called from {owner[-1] if owner else '?'}, not only after a hit or a kill ({', '.join(sorted(ROLL_STARTERS))})")
    if re.search(r"\bMindIdleRoll\b|\bkIdleRollPerMille\b", "\n".join(texts.values())):
        problems.append("the unprompted roll (MindIdleRoll) is back")
    return problems


# Cover in a fight (owner, 2026-12-06: "I dont see them taking cover or blindfiring"): a reload or a hit from afar
# sends a healthy bot to cover now and then, and its health then does not end its wait there.
COVER_MUST_HOLD = [
    ("bool GoesToHide(", "now < mi.coverOwedUntil", "a bot owed cover in its fight is not sent there"),
    ("bool GoesToHide(", "if (!unseen && !fightCover &&", "the health rule turns a bot sent to cover in a fight away"),
    ("bool GoesToHide(", "member.hideEvades = unseen || fightCover;", "a healthy bot in cover for a fight leaves at once (its health ends the wait)"),
]
COVER_PCT_MOST = 80  # in a hundred: never every reload


def check_cover(texts: dict[str, str]) -> list[str]:
    squad = texts.get("squad.cpp", "")
    problems = [f"squad.cpp: {broken}" for head, holds, broken in COVER_MUST_HOLD if holds not in body_of(squad, head)]
    mind = texts.get("mind.inc", "")
    if mind.count("OweCover(member, ") < 2:
        problems.append("mind.inc: a reload or a hit no longer rolls the dice for cover in a fight (OweCover)")
    for name in ("kReloadCoverPct", "kHitCoverPct"):
        found = re.search(name + r"\[\]\s*=\s*\{([^}]*)\}", squad)
        values = [int(x) for x in re.findall(r"\d+", found.group(1))] if found else []
        if not values or max(values) == 0 or max(values) > COVER_PCT_MOST:
            problems.append(f"squad.cpp: {name} is {values} (some chance, at most {COVER_PCT_MOST} in a hundred)")
    # (r375c: bots took the cover pose in the open, short of the wall that hid them; the pose is taken only at a wall.)
    arrive = body_of(texts.get("cover.inc", ""), "bool CoverArrive(")
    if "WallAhead(" not in arrive or "kWallNone" not in arrive or "if (CoverArrive(thread, member, handle, targetHandle, here, now)) return true;" not in squad:
        problems.append("cover.inc/squad.cpp: the cover pose no longer waits for the bot to stand at its wall (CoverArrive, WallAhead)")
    # (r377c: most hiding places were metres from any wall; GoesToHide takes the place at its wall.)
    hide = body_of(squad, "bool GoesToHide(")
    if "WallAhead(place, " not in hide or "closer = hidden;" not in hide or "kHideWallLooks" not in hide:
        problems.append("squad.cpp: GoesToHide no longer takes its hiding place right at the wall (WallAhead)")
    # (Owner 2026-12-06: cover "towards a dead wall"; the cover map and the dead-wall rule.)
    if "CoverSpotFits(thread, targetHandle, there, apart, place, kind, &sights)" not in hide or "CoverMapAt(" not in hide:
        problems.append("squad.cpp: GoesToHide no longer looks for cover spots of the cover map (CoverMapAt, CoverSpotFits)")
    if "CoverProbe(here, heading)" not in arrive or "if (!CoverMapFiresFrom(kind))" not in arrive:
        problems.append("cover.inc: CoverArrive takes a pose at a dead wall again (CoverProbe, CoverMapFiresFrom)")
    # (r382c: the opponent's sight lines called every wall dead; the wall's own shape decides, also when hiding.)
    if "kHasPedClearLosToSphere" in arrive:
        problems.append("cover.inc: CoverArrive judges the wall by the opponent's sight again (r382c: 24 dead walls, 0 poses)")
    if "CoverMapFiresFrom(CoverProbe(atWall, heading))" not in hide:
        problems.append("squad.cpp: GoesToHide prefers a wall without asking whether a player fires from it (CoverProbe)")
    # (r373c: the game's pause menu stood over every showcase picture; the showcase shuts it and takes none meanwhile.)
    if "if (ShowcaseMenuUp(thread, now))" not in body_of(texts.get("cover.inc", ""), "void ShowcaseTick("):
        problems.append("cover.inc: ShowcaseTick no longer shuts the pause menu before its pictures (ShowcaseMenuUp)")
    # (r382c: vault pictures showed the inside of a wall; the camera's side is checked with the level probe each time.)
    if "ShowSideClear(thread, bot, g_show.sideX, g_show.sideY)" not in body_of(texts.get("cover.inc", ""), "void ShowcaseTick("):
        problems.append("cover.inc: ShowcaseTick no longer keeps the camera on a side clear of walls (ShowSideClear)")
    # (r384c: a bot took low cover facing up a flight of stairs; rising ground is no low cover.)
    if "Rising(at, way, low, probes)" not in body_of(texts.get("covermap.cpp", ""), "CoverKind Classify("):
        problems.append("covermap.cpp: stairs count as low cover again (Rising)")
    return problems


def check() -> list[str]:
    texts = {path.name: path.read_text() for path in all_sources()}
    mind = texts.get("mind.inc", "")
    run, sprint = number(mind, "kRunGunPace"), number(mind, "kSprintPace")
    problems = [] if run is not None and sprint is not None and run < sprint else [f"mind.inc: kRunGunPace ({run}) is not below the sprint ({sprint})"]
    fast, step = number(mind, "kFastTurnDegPerS"), body_of(mind, "void TurnStep(")
    if fast is None or fast > FAST_TURN_MOST:
        problems.append(f"mind.inc: kFastTurnDegPerS is {fast} (at most {FAST_TURN_MOST} degrees a second)")
    if "kFastTurnDegPerS * (float)since / 1000.0f" not in step or "std::max(-most, std::min(most, turn))" not in step:
        problems.append("mind.inc: TurnStep no longer limits each step to kFastTurnDegPerS (a turn in no time)")
    return problems + check_calls(texts, sprint if sprint is not None else 4.0) + check_gun(texts.get("gun.inc", "")) + check_moves(texts) + check_bullet_speed(texts) + check_cover(texts)


def main() -> int:
    problems = check()
    for problem in problems:
        print("gun_rules_test:", problem)
    print(f"gun_rules_test: {'FAILED' if problems else 'ok'}: {len(problems)} problem(s)")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
