// Max Payne 3 KEX, squad.cpp: where a bot's own bullets come from, and the rule they follow (included right after
// squad.cpp's declarations, so that every fighting part can use it, the grenade throw too).
//
// A bot's gun fires the plugin's own bullets in run and gun, standing bursts, sprays and shootdodges (the game's fire
// command fires nothing for a running body: mind.inc). Every one of them leaves through GunShot, and only:
//   - when the body faces the place it fires at, within kGunCone: the gun points the way the body faces. On
//     2026-12-04 the owner saw bots "firing with their backs": the bullets left from a point on the line to the
//     opponent whatever the body did, and run and gun had learned to sprint (a sprinting body faces the way it runs,
//     not its opponent). The body's place and heading come from GunOn alone, in a GunAim no other code can make, so no
//     caller can hand GunShot a heading of its own. A shot held back is looked at again once the body could have
//     turned onto the place (GunAim::WaitMs).
//   - from the gun: a little in front of the body the way it faces, at the height a gun is held (lower in a crouch).
// Nothing a bot does in a fight turns its body at once either (the game's turn, never a heading set outright: rolls,
// dives and throws wait until the body faces the right way, FacesFor), and run and gun never sprints.
// test/gun_rules_test.py fails when a bullet is fired anywhere else, when GunShot loses its rule or takes a heading
// from its caller, when a fight sets a heading, when a move does not wait for its body to face its way, or when a
// fight leg is given the sprint.

const uint32_t kShootSingleBullet = 0xCB7415AC;  // SHOOT_SINGLE_BULLET_BETWEEN_COORDS (x1, y1, z1, x2, y2, z2, damage, 1, weapon, owner)
// Real fire trial (lab words realfire, forcefire): the game fires the bot's own gun for a shot instead of the plugin's
// bullet, so the gun's flash, recoil, sound and magazine are its own. Each trial shot is checked a moment later: did
// the gun's rounds go down, did the game say the body was shooting.
const uint32_t kSetPedShootsAtCoord = 0xFD64EAE5, kRealForceFire = 0x7FD3A5E9, kRealAmmoInWeapon = 0x0C755733;  // (FORCE_FIRE, GET_AMMO_IN_PED_WEAPON as dive.inc, toolkit.inc)
const unsigned long kRealFireLookMs = 150;
const float kGunCone = 30.0f;          // degrees: the gun is on a place this near the way the body faces
const float kFaceCone = 35.0f;         // ... and a roll, a dive or a throw goes only from a body facing this near its way
const float kGunAhead = 0.5f;          // the muzzle this far in front of the body's place, the way it faces
const float kGunUp = 0.45f, kGunUpCrouched = 0.15f;  // ... and this high over it
const int kPellets = 6;                // a shotgun's pellets in one shot
const unsigned long kGunNotOnMs = 40;  // a shot held back is looked at again after this at the soonest,
const float kGunTurnMsPerDegree = 1.0f;  // ... and not before the body could have turned the rest of the way (a turn faster than the game's)
const unsigned long kGunShotForgetMs = 2000;  // a shot held back longer than this counts as a new one (the match's summary)

float MindOff(float a, float b);  // (mind.inc: degrees between two headings, 0 to 180)

// The place `far` metres from (x0, y0) along the heading (the game's: 0 is north, +y, and it turns left).
void LookPoint(float heading, float x0, float y0, float* x, float* y, float far) {
    const float r = heading * 0.01745329f;
    *x = x0 - std::sin(r) * far;
    *y = y0 + std::cos(r) * far;
}

// How many degrees the body's facing is off the way from `from` to `to` (180 when the game does not say). `heading`
// gets the body's heading.
float FacingOff(void* thread, uint32_t handle, const Spot& from, const Spot& to, float* heading = nullptr) {
    const CommandResult facing = Call(thread, kGetPedHeading, handle);
    if (!facing.ok || !std::isfinite(facing.Float())) return 180.0f;
    if (heading) *heading = facing.Float();
    return MindOff(facing.Float(), HeadingTo(from, to));
}

// Whether a body faces the place `to` near enough (kFaceCone) for a move that goes the way it faces: the clips of a
// roll, a dive and a throw launch the body or the arm in the body's own frame. When it does not, the move waits for a
// later thought and `notFacing` counts it (a fight never turns a body at once). `heading` gets the body's heading.
bool FacesFor(void* thread, uint32_t handle, const Spot& from, const Spot& to, int& notFacing, float* heading = nullptr) {
    if (FacingOff(thread, handle, from, to, heading) <= kFaceCone) return true;
    ++notFacing;
    return false;
}

class GunAim;
GunAim GunOn(void* thread, Member& member, uint32_t handle, const Spot& from, const Spot& to, unsigned long now);
bool GunShot(void* thread, Member& member, const GunAim& gun, const Spot* aims, int count, int damage, float height, unsigned long now);
float CoverGunSide(const Member& member);  // (cover.inc)
const float kBlindGunAhead = 0.3f;         // a blindfire clip's gun, this far in front of the body (out past its cover's edge)

// A bot's gun as GunOn found it: where the body stands, the way it faces, and how far that is off the place the shot
// is for. Only GunOn makes one, and only GunShot reads the body's place and heading in it.
class GunAim {
public:
    bool On() const { return off <= kGunCone; }
    float Off() const { return off; }  // (how far off it faces, for the log of a quiet gun: Mind::heldOff)
    // The muzzle, as GunOn found it: a little in front of the body the way it faces, `up` over its feet (for the
    // probe of what stands between the gun and the place; GunShot works out its own the same way).
    Spot Muzzle(float up) const { return Spot{ahead.x, ahead.y, ahead.z + up}; }
    // How long a shot held back waits before it is looked at again: until the body could have turned onto the place.
    unsigned long WaitMs() const {
        const float rest = off - kGunCone;
        return std::max(kGunNotOnMs, rest > 0.0f ? (unsigned long)(rest * kGunTurnMsPerDegree) : 0ul);
    }

private:
    GunAim(uint32_t body, const Spot& place) : handle(body), from(place) {}
    uint32_t handle;
    Spot from;
    float heading = 0.0f, off = 180.0f;
    Spot ahead{};  // (the muzzle's ground point: Muzzle)
    friend GunAim GunOn(void* thread, Member& member, uint32_t handle, const Spot& from, const Spot& to, unsigned long now);
    friend bool GunShot(void* thread, Member& member, const GunAim& gun, const Spot* aims, int count, int damage, float height, unsigned long now);
};

// Whether the bot's gun is on the place `to` now: its body at `from` faces it within kGunCone. Every shot asks this
// first. For the match's summary each shot counts once, by how far off the body faced when it was first asked for
// (Mind::gunHeldSince: a shot held back is the same shot when it is looked at again).
GunAim GunOn(void* thread, Member& member, uint32_t handle, const Spot& from, const Spot& to, unsigned long now) {
    GunAim gun(handle, from);
    gun.off = FacingOff(thread, handle, from, to, &gun.heading);
    gun.ahead.z = from.z;
    LookPoint(gun.heading, from.x, from.y, &gun.ahead.x, &gun.ahead.y, kGunAhead);
    Mind& mi = member.mi;
    if (!mi.gunHeldSince || now - mi.gunHeldSince >= kGunShotForgetMs) {
        ++g.mi.gunLooks[gun.off <= kGunCone ? 0 : gun.off <= 60.0f ? 1 : gun.off <= 90.0f ? 2 : 3];
        mi.gunHeldSince = gun.On() ? 0 : now ? now : 1;
    }
    return gun;
}

// Fires `count` bullets (a shotgun's pellets) from the bot's gun as GunOn found it, to the places `aims` and on past
// them, `height` over the body's place (0: the height its stance holds the gun). False, and nothing fired, when the gun
// is not on the first place (the aim's own error can take it off the cone the opponent's place was in).
bool GunShot(void* thread, Member& member, const GunAim& gun, const Spot* aims, int count, int damage, float height, unsigned long now) {
    if (count <= 0 || !member.weapon || !(MindOff(gun.heading, HeadingTo(gun.from, aims[0])) <= kGunCone)) return false;
    Spot muzzle{0.0f, 0.0f, gun.from.z + (height > 0 ? height : member.tk.crouched ? kGunUpCrouched : kGunUp)};
    LookPoint(gun.heading, gun.from.x, gun.from.y, &muzzle.x, &muzzle.y, kGunAhead);
    // (Fired blind from a cover pose: the shots leave from the clip's gun, out past the cover's edge on the pose's side,
    // not from behind the wall. q01-p014a: 4 of 4 blind bursts met the bot's own cover within 2 m, the clip's gun had
    // a clear line.)
    const float side = CoverGunSide(member);
    if (side != 0.0f) {
        const float a = gun.heading * 0.01745329f;
        muzzle.x += std::cos(a) * side + std::sin(a) * (kGunAhead - kBlindGunAhead);
        muzzle.y += std::sin(a) * side - std::cos(a) * (kGunAhead - kBlindGunAhead);
    }
    const bool real = LabOption("realfire") || LabOption("forcefire");
    if (real && !member.mi.realFireAt) {
        Mind& rm = member.mi;
        rm.realAmmo = Call(thread, kRealAmmoInWeapon, gun.handle, member.weapon->hash).Int();
        const CommandResult asked = LabOption("realfire") ? Call(thread, kSetPedShootsAtCoord, gun.handle, aims[0].x, aims[0].y, aims[0].z)
                                                          : Call(thread, kRealForceFire, gun.handle);
        rm.realFireAt = now ? now : 1;
        ++g.mi.realAsked;
        if (!asked.ok) ++g.mi.realRefused;
        ++g.mi.gunFired;
        return true;
    }
    for (int i = 0; i < count; ++i) {
        // (On past the place aimed at, along the same line: the game's bullet ends where it is told.)
        const Spot& aim = aims[i];
        const float dx = aim.x - muzzle.x, dy = aim.y - muzzle.y, dz = aim.z - muzzle.z;
        const float past = kBulletPast / std::max(0.5f, Between(muzzle, aim));
        Call(thread, kShootSingleBullet, muzzle.x, muzzle.y, muzzle.z, aim.x + dx * past, aim.y + dy * past, aim.z + dz * past, damage, 1, member.weapon->hash,
             gun.handle);
    }
    ++g.mi.gunFired;
    Mind& mi = member.mi;
    if (mi.gunHeldSince && now - mi.gunHeldSince < kGunShotForgetMs) ++g.mi.gunWaited, g.mi.gunWaitMs += now - mi.gunHeldSince;
    mi.gunHeldSince = 0;
    return true;
}
