// Max Payne 3 KEX, squad.cpp: a bot's grenade seen in flight (ToolkitFlightTick).
// Included inside squad.cpp's own namespace, after dive.inc.
//
// The live grenade is made by the mode script's own command (SPAWN_GRENADE) where the throw comes down, so that it is
// the game's own grenade: its warning, its blast, its owner. Before that nothing was in the air. Now, as the arm comes
// down in the players' throw animation, an object of the grenade's own model (the game names it for each grenade kind)
// leaves the bot's hand on the arc of a real throw, at the speed the story's throwers use, and bounces off what it
// hits. Where it is when the flight is over, the live grenade takes its place with the fuse a real throw leaves. A
// throw that hits a wall therefore falls short, as a player's does.
// Judged on the first throws of a match: when two thrown objects did not move, objects are given up for the match and
// the grenade only appears where it lands, as before. Lab words: noflight (never), flightlog (each throw).

const uint32_t kGetWeapontypeModel = 0x44E1C269, kRequestModel = 0xFFF1B500, kHasModelLoaded = 0x62BFDB37;
const uint32_t kCreateObject = 0x2F7AA05C, kDeleteObject = 0xD6EF9DA7, kSetObjectDynamic = 0xD73719EF, kSetObjectInitialVelocity = 0xE20C80E4;
const uint32_t kGetObjectCoords = 0x7CA0C8FB, kGetObjectSpeed = 0xA059FF6B, kDoesObjectExist = 0xB2A3021E;
const float kGravity = 9.8f, kHandUp = 0.55f, kHandOut = 0.55f, kFlightLeastS = 0.35f, kStillSpeed = 1.5f;
const unsigned long kFlightTickMs = 60, kFlightLookMs = 250, kFlightLongestMs = 600;  // (a flight still moving fast may run on this much)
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
    const float t = std::max(kFlightLeastS, (float)(member.grenadeLandsAt > now ? member.grenadeLandsAt - now : 0) / 1000.0f);
    const CommandResult made = Call(thread, kCreateObject, model, from.x, from.y, from.z, 0, 0);
    const uint32_t prop = made.ok ? (uint32_t)made.Int() : 0;
    if (!prop) {
        if (!tk.flightSaidNone) tk.flightSaidNone = true, Log("squad: the game made no object of the %s's model; grenades only appear where they land", GrenadeName(kind));
        return;
    }
    Call(thread, kSetObjectDynamic, prop, 1);
    Call(thread, kSetObjectInitialVelocity, prop, (to.x - from.x) / t, (to.y - from.y) / t, (to.z - from.z) / t + 0.5f * kGravity * t);
    member.grenadeProp = prop;
    member.grenadeKind = kind;
    member.grenadeFlightFuse = member.grenadeFuse;
    member.grenadeFlightEnds = now + (unsigned long)(t * 1000.0f);
    member.grenadeFlightLookAt = now + kFlightLookMs;
    member.grenadeLandsAt = 0;  // (it lands here, not in Think)
    ++tk.flights;
    if (LabOption("flightlog")) Log("squad: %s's %s leaves the hand, %.1f s in the air, %.0f m", member.name, GrenadeName(kind), t, flat);
}

// The flight is over: the live grenade where the object is (or where it was thrown at, when the object is gone).
void Land(void* thread, Member& member, unsigned long now) {
    const uint32_t prop = member.grenadeProp;
    member.grenadeProp = 0;
    member.grenadeFlightEnds = member.grenadeFlightLookAt = 0;
    Spot at = member.grenadePlace;
    if (Call(thread, kDoesObjectExist, prop).Bool()) {
        const CommandResult where = Call(thread, kGetObjectCoords, prop);
        const Spot seen{where.Float(0), where.Float(1), where.Float(2)};
        if (where.ok && Between(seen, member.grenadePlace) < 40.0f) at = seen;
        DeleteProp(thread, prop);
    }
    const float off = Between(at, member.grenadePlace);
    g.tk.flightMetres += off;
    ++g.tk.flightsLanded;
    if (LabOption("flightlog")) Log("squad: %s's %s comes down %.1f m from where it was thrown at", member.name, GrenadeName(member.grenadeKind), off);
    GrenadeLands(thread, member, BridgeSlotHandle(member.slot), member.grenadeKind, at, member.grenadeFlightFuse, now);
}

void ToolkitFlightTick(void* thread, unsigned long now) {
    KitMatch& tk = g.tk;
    if (now - tk.lastFlightTick < kFlightTickMs) return;
    tk.lastFlightTick = now;
    for (int i = 0; i < g.count; ++i) {
        Member& member = g.members[i];
        if (member.grenadeReleaseAt && now >= member.grenadeReleaseAt) Release(thread, member, now);
        if (!member.grenadeProp) continue;
        if (member.grenadeFlightLookAt && now >= member.grenadeFlightLookAt) {
            // Is it flying? Two that did not move on the first throws: no objects in this match.
            member.grenadeFlightLookAt = 0;
            const bool flies = Call(thread, kGetObjectSpeed, member.grenadeProp).Float() >= kStillSpeed;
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
    Log("squad: grenades seen in flight in that match: %d thrown, %d of %d looked at flew, %d came down %.1f m on average from where they were aimed%s",
        tk.flights, tk.flightsFlew, tk.flightsJudged, tk.flightsLanded, tk.flightsLanded ? tk.flightMetres / (float)tk.flightsLanded : 0.0f,
        tk.flightOff ? "; given up" : "");
}
