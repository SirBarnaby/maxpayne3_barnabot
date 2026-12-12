// Max Payne 3 KEX, squad.cpp: a bot's grenade seen in flight (ToolkitFlightTick).
// Included inside squad.cpp's own namespace, after dive.inc.
//
// The live grenade is made by the mode script's own command (SPAWN_GRENADE) where the throw comes down, so that it is
// the game's own grenade: its warning, its blast, its owner. Before that nothing was in the air. Now, as the arm comes
// down in the players' throw animation, an object of the grenade's own model (the game names it for each grenade kind)
// leaves the bot's hand above its head, lobbed over the cover in front of it, and bounces off what it hits (the game's
// physics: SET_OBJECT_INITIAL_VELOCITY is kept by an object made dynamic, proven on the PC 12-01). Where it is when the
// flight is over, the live grenade takes its place, going off when the throw's fuse says. A throw that hits a wall
// falls short, as a player's does; one that comes down right in front of the thrower goes off where it was aimed.
// Judged on the first throws of a match: when two thrown objects did not move, objects are given up for the match and
// the grenade only appears where it lands, as before. Lab words: noflight (never), flightlog (each throw).

const uint32_t kGetWeapontypeModel = 0x44E1C269, kRequestModel = 0xFFF1B500, kHasModelLoaded = 0x62BFDB37;
const uint32_t kCreateObject = 0x2F7AA05C, kDeleteObject = 0xD6EF9DA7, kSetObjectDynamic = 0xD73719EF, kSetObjectInitialVelocity = 0xE20C80E4;
const uint32_t kGetObjectCoords = 0x7CA0C8FB, kGetObjectSpeed = 0xA059FF6B, kDoesObjectExist = 0xB2A3021E;
// The grenade leaves the hand above the head (a bot crouched behind cover throws over it) and is lobbed: the top of its
// arc is this much over the higher end, by distance, so that it clears the cover the thrower stands behind.
const float kGravity = 9.8f, kHandUp = 0.8f, kHandOut = 0.3f, kLobLeast = 1.2f, kLobPerMetre = 0.15f, kLobBase = 0.5f, kStillSpeed = 1.5f;
const float kNearThrower = 6.0f;  // a grenade that comes down nearer the thrower than this (it hit what was in front) goes off where it was aimed
const unsigned long kFlightTickMs = 60, kFlightLookMs = 250, kFlightLongestMs = 600;  // (a flight still moving fast may run on this much)
const unsigned long kLaunchLongestMs = 800;  // an object that has not taken its speed by then is given up
const int kFlightsToJudge = 2;

// The model of a grenade kind, asked for until the game has it. 0 while it has not.
uint32_t GrenadeModel(void* thread, uint32_t kind) {
    KitMatch::Model* free = nullptr;
    for (KitMatch::Model& one : g.tk.models) {
        if (one.kind == kind) {
            if (!one.ready && one.model) {
                Call(thread, kRequestModel, one.model);
                one.ready = Call(thread, kHasModelLoaded, one.model).Bool();
            }
            return one.ready ? one.model : 0;
        }
        if (!one.kind && !free) free = &one;
    }
    if (!free) return 0;
    free->kind = kind;
    free->model = (uint32_t)Call(thread, kGetWeapontypeModel, kind).Int();
    if (!free->model) {
        Log("squad: the game names no model for the %s; it is not seen in flight", GrenadeName(kind));
        return 0;
    }
    Call(thread, kRequestModel, free->model);
    free->ready = Call(thread, kHasModelLoaded, free->model).Bool();
    return free->ready ? free->model : 0;
}

void DeleteProp(void* thread, uint32_t prop) {
    if (const uint32_t cell = ScriptCell(prop)) Call(thread, kDeleteObject, cell);
}

// The throw from `from` to where the grenade is aimed: a lob over the higher end, by distance. Sets the object's speed
// and returns the time in the air.
float Lob(void* thread, Member& member, uint32_t prop, const Spot& from, unsigned long now, float* topOut = nullptr) {
    const Spot& to = member.grenadePlace;
    const float x = to.x - from.x, y = to.y - from.y, flat = std::sqrt(x * x + y * y);
    const float rise = to.z - from.z;
    const float top = std::max(kLobLeast, kLobBase + kLobPerMetre * flat) + std::max(0.0f, rise);
    const float up = std::sqrt(2.0f * top / kGravity), down = std::sqrt(2.0f * std::max(0.1f, top - rise) / kGravity);
    const float t = up + down;
    const float vx = x / t, vy = y / t, vz = kGravity * up;
    Call(thread, kSetObjectInitialVelocity, prop, vx, vy, vz);
    member.grenadeLaunchSpeed = std::sqrt(vx * vx + vy * vy + vz * vz);
    // (A longer flight than the throw planned takes the difference off the fuse: it goes off when it would have.)
    const float late = (float)(now - member.grenadeReleasedAt) / 1000.0f + t - member.grenadePlanned;
    member.grenadeFlightFuse = std::max(kThrowFuseLeast, member.grenadeFuse - std::max(0.0f, late));
    member.grenadeFlightEnds = now + (unsigned long)(t * 1000.0f);
    if (topOut) *topOut = top;
    return t;
}

// The grenade leaves the hand: the object on its arc, the landing moved from Think to here.
void Release(void* thread, Member& member, unsigned long now) {
    member.grenadeReleaseAt = 0;
    KitMatch& tk = g.tk;
    if (tk.flightOff || LabOption("noflight") || !member.grenadeLandsAt) return;
    const uint32_t kind = member.tk.grenade ? member.tk.grenade : kGrenade;
    const uint32_t model = GrenadeModel(thread, kind);
    const uint32_t handle = BridgeSlotHandle(member.slot);
    if (!model || !handle || !Living(thread, handle)) return;
    const Spot here = Where(thread, handle);
    const Spot& to = member.grenadePlace;
    float x = to.x - here.x, y = to.y - here.y;
    const float flat = std::sqrt(x * x + y * y);
    if (flat < 1.0f) return;
    x /= flat, y /= flat;
    const Spot from{here.x + x * kHandOut, here.y + y * kHandOut, here.z + kHandUp};
    const CommandResult made = Call(thread, kCreateObject, model, from.x, from.y, from.z, 1, 0);
    const uint32_t prop = made.ok ? (uint32_t)made.Int() : 0;
    if (!prop) {
        if (!tk.flightSaidNone) tk.flightSaidNone = true, Log("squad: the game made no object of the %s's model; grenades only appear where they land", GrenadeName(kind));
        return;
    }
    Call(thread, kSetObjectDynamic, prop, 1);
    member.grenadeProp = prop;
    member.grenadeKind = kind;
    member.grenadeReleasedAt = now;
    member.grenadePlanned = (float)(member.grenadeLandsAt > now ? member.grenadeLandsAt - now : 0) / 1000.0f;
    member.grenadeLandsAt = 0;  // (it lands here, not in Think)
    member.grenadeLaunchUntil = now + kLaunchLongestMs;
    member.grenadeFlightLookAt = 0;
    float top = 0;
    const float t = Lob(thread, member, prop, from, now, &top);
    ++tk.flights;
    if (LabOption("flightlog")) Log("squad: %s's %s leaves the hand, %.1f s in the air, %.0f m, %.1f m over the higher end", member.name, GrenadeName(kind), t, flat, top);
}

// Until the object moves, the throw is given again from where it is; given up after kLaunchLongestMs.
void Launching(void* thread, Member& member, unsigned long now) {
    KitMatch& tk = g.tk;
    const float speed = Call(thread, kGetObjectSpeed, member.grenadeProp).Float();
    if (speed >= 0.5f * member.grenadeLaunchSpeed && speed >= kStillSpeed) {
        member.grenadeLaunchUntil = 0;
        member.grenadeFlightLookAt = now + kFlightLookMs;
        if (LabOption("flightlog")) Log("squad: %s's %s flies (%.1f m/s), %lu ms after it was made", member.name, GrenadeName(member.grenadeKind), speed, now - member.grenadeReleasedAt);
        return;
    }
    if (now < member.grenadeLaunchUntil) {
        const CommandResult where = Call(thread, kGetObjectCoords, member.grenadeProp);
        if (where.ok) Lob(thread, member, member.grenadeProp, Spot{where.Float(0), where.Float(1), where.Float(2)}, now);
        return;
    }
    // (It never moved: the grenade appears where it was thrown at, when the flight would be over.)
    if (LabOption("flightlog")) Log("squad: %s's %s did not move (%.1f m/s) in %lu ms", member.name, GrenadeName(member.grenadeKind), speed, kLaunchLongestMs);
    ++tk.flightsJudged;
    if (!tk.flightOff && tk.flightsJudged >= kFlightsToJudge && !tk.flightsFlew) {
        tk.flightOff = true;
        Log("squad: none of %d thrown grenade objects moved; grenades only appear where they land in this match", tk.flightsJudged);
    }
    DeleteProp(thread, member.grenadeProp);
    member.grenadeProp = 0;
    member.grenadeLaunchUntil = 0;
    member.grenadeLandsAt = member.grenadeFlightEnds;
    member.grenadeFlightEnds = 0;
}

// The flight is over: the live grenade where the object is (or where it was thrown at, when the object is gone).
void Land(void* thread, Member& member, unsigned long now) {
    const uint32_t prop = member.grenadeProp;
    member.grenadeProp = 0;
    member.grenadeFlightEnds = member.grenadeFlightLookAt = 0;
    Spot at = member.grenadePlace;
    const uint32_t thrower = BridgeSlotHandle(member.slot);
    bool short_ = false;
    if (Call(thread, kDoesObjectExist, prop).Bool()) {
        const CommandResult where = Call(thread, kGetObjectCoords, prop);
        const Spot seen{where.Float(0), where.Float(1), where.Float(2)};
        short_ = where.ok && thrower && Living(thread, thrower) && Between(seen, Where(thread, thrower)) < kNearThrower;
        if (where.ok && !short_ && Between(seen, member.grenadePlace) < 40.0f) at = seen;
        DeleteProp(thread, prop);
    }
    if (short_) ++g.tk.flightsShort;
    const float off = Between(at, member.grenadePlace);
    g.tk.flightMetres += off;
    ++g.tk.flightsLanded;
    if (LabOption("flightlog"))
        Log("squad: %s's %s comes down %.1f m from where it was thrown at%s", member.name, GrenadeName(member.grenadeKind), off,
            short_ ? " (it hit something right in front of the thrower: it goes off where it was aimed)" : "");
    GrenadeLands(thread, member, thrower, member.grenadeKind, at, member.grenadeFlightFuse, now);
}

void ToolkitFlightTick(void* thread, unsigned long now) {
    KitMatch& tk = g.tk;
    if (now - tk.lastFlightTick < kFlightTickMs) return;
    tk.lastFlightTick = now;
    // The models of the grenades bots carry, asked for until the game has them (also after a new build of this library
    // took over in the middle of a match: its bodies are not new then).
    const bool ask = now - tk.lastModelAsk >= 1000;
    if (ask) tk.lastModelAsk = now;
    for (int i = 0; i < g.count; ++i) {
        Member& member = g.members[i];
        LabBot labBot(member.slot);
        if (ask && member.grenades > 0 && !tk.flightOff) GrenadeModel(thread, member.tk.grenade ? member.tk.grenade : kGrenade);
        if (member.grenadeReleaseAt && now >= member.grenadeReleaseAt) Release(thread, member, now);
        if (!member.grenadeProp) continue;
        if (member.grenadeLaunchUntil) {
            Launching(thread, member, now);
            continue;
        }
        if (member.grenadeFlightLookAt && now >= member.grenadeFlightLookAt) {
            // Is it flying? Two that did not move on the first throws: no objects in this match.
            member.grenadeFlightLookAt = 0;
            const float speed = Call(thread, kGetObjectSpeed, member.grenadeProp).Float();
            const bool flies = speed >= kStillSpeed;
            if (!flies && LabOption("flightlog")) Log("squad: %s's %s stopped (%.1f m/s) a quarter second after it began to fly", member.name, GrenadeName(member.grenadeKind), speed);
            ++tk.flightsJudged;
            if (flies) ++tk.flightsFlew;
            if (!tk.flightOff && tk.flightsJudged >= kFlightsToJudge && !tk.flightsFlew) {
                tk.flightOff = true;
                Log("squad: none of %d thrown grenade objects moved; grenades only appear where they land in this match", tk.flightsJudged);
            }
            if (!flies) {
                // (Not moving: the grenade appears where it was thrown at, at the time the flight would be over.)
                DeleteProp(thread, member.grenadeProp);
                member.grenadeProp = 0;
                member.grenadeLandsAt = member.grenadeFlightEnds;
                member.grenadeFlightEnds = 0;
                continue;
            }
        }
        if (now < member.grenadeFlightEnds) continue;
        // Still moving fast (it bounced): a little longer, as a real one rolls on.
        const bool rolling = now - member.grenadeFlightEnds < kFlightLongestMs && Call(thread, kGetObjectSpeed, member.grenadeProp).Float() >= 4.0f;
        if (!rolling) Land(thread, member, now);
    }
}

void FlightSummary() {
    const KitMatch& tk = g.tk;
    if (!tk.flights) return;
    Log("squad: grenades seen in flight in that match: %d thrown, %d of %d looked at flew, %d came down %.1f m on average from where they were aimed, %d of them right in front of the thrower%s",
        tk.flights, tk.flightsFlew, tk.flightsJudged, tk.flightsLanded, tk.flightsLanded ? tk.flightMetres / (float)tk.flightsLanded : 0.0f, tk.flightsShort,
        tk.flightOff ? "; given up" : "");
}
