// Max Payne 3 KEX, squad.cpp: where a bot's own bullets come from, and the rule they follow (included right after
// squad.cpp's declarations, so that every fighting part can use it, the grenade throw too).
//
// A bot's gun fires the plugin's own bullets in run and gun, standing bursts, sprays and shootdodges (the game's fire
// command fires nothing for a running body: mind.inc). Every one of them leaves through GunShot, and only:
//   - when the body faces the place it fires at, within kGunCone: the gun points the way the body faces. On
//     2026-12-04 the owner saw bots "firing with their backs": the bullets left from a point on the line to the
//     opponent whatever the body did, and run and gun had learned to sprint (a sprinting body faces the way it runs,
//     not its opponent). A shot held back is tried again a moment later, once the body has turned.
//   - from the gun: a little in front of the body the way it faces, at the height a gun is held (lower in a crouch).
// Nothing a bot does in a fight turns its body at once either (the game's turn, never a heading set outright: rolls,
// dives and throws wait until the body faces the right way), and run and gun never sprints. test/gun_rules_test.py
// fails when a bullet is fired anywhere else, when GunShot loses its rule, when a fight sets a heading, or when a fight
// leg is given the sprint.

const uint32_t kShootSingleBullet = 0xCB7415AC;  // SHOOT_SINGLE_BULLET_BETWEEN_COORDS (x1, y1, z1, x2, y2, z2, damage, 1, weapon, owner)
const float kGunCone = 30.0f;          // degrees: the gun is on a place this near the way the body faces
const float kFaceCone = 35.0f;         // ... and a roll, a dive or a throw goes only from a body facing this near its way
const float kGunAhead = 0.5f;          // the muzzle this far in front of the body's place, the way it faces
const float kGunUp = 0.45f, kGunUpCrouched = 0.15f;  // ... and this high over it
const int kPellets = 6;                // a shotgun's pellets in one shot

float MindOff(float a, float b);  // (mind.inc: degrees between two headings, 0 to 180)

// How many degrees the body's facing is off the way from `from` to `to` (180 when the game does not say). `heading`
// gets the body's heading.
float FacingOff(void* thread, uint32_t handle, const Spot& from, const Spot& to, float* heading = nullptr) {
    const CommandResult facing = Call(thread, kGetPedHeading, handle);
    if (!facing.ok || !std::isfinite(facing.Float())) return 180.0f;
    if (heading) *heading = facing.Float();
    return MindOff(facing.Float(), HeadingTo(from, to));
}

// Whether the bot's gun is on the place `to` now: its body at `from` faces it within kGunCone. Every shot asks this
// first (counted for the match's summary, by how far off the body faced); `heading` gets the body's heading for GunShot.
bool GunOn(void* thread, uint32_t handle, const Spot& from, const Spot& to, float* heading) {
    const float off = FacingOff(thread, handle, from, to, heading);
    ++g.mi.gunLooks[off <= 30.0f ? 0 : off <= 60.0f ? 1 : off <= 90.0f ? 2 : 3];
    if (off <= kGunCone) return true;
    ++g.mi.gunHeld;
    return false;
}

// Fires `count` bullets (a shotgun's pellets) from the gun of the bot's body, which stands at `from` with the heading
// GunOn gave, to the places `aims` and on past them, `height` over the body's place (0: the height its stance holds
// the gun). False, and nothing fired, when the gun is not on the first place.
bool GunShot(void* thread, Member& member, uint32_t handle, const Spot& from, float heading, const Spot* aims, int count, int damage, float height = 0) {
    if (count <= 0 || !member.weapon || !(MindOff(heading, HeadingTo(from, aims[0])) <= kGunCone)) return false;
    const float r = heading * 0.01745329f;
    const float up = height > 0 ? height : member.tk.crouched ? kGunUpCrouched : kGunUp;
    const Spot muzzle{from.x - std::sin(r) * kGunAhead, from.y + std::cos(r) * kGunAhead, from.z + up};
    for (int i = 0; i < count; ++i) {
        // (On past the place aimed at, along the same line: the game's bullet ends where it is told.)
        const Spot& aim = aims[i];
        const float dx = aim.x - muzzle.x, dy = aim.y - muzzle.y, dz = aim.z - muzzle.z;
        const float past = kBulletPast / std::max(0.5f, Between(muzzle, aim));
        Call(thread, kShootSingleBullet, muzzle.x, muzzle.y, muzzle.z, aim.x + dx * past, aim.y + dy * past, aim.z + dz * past, damage, 1, member.weapon->hash,
             handle);
    }
    ++g.mi.gunFired;
    return true;
}
