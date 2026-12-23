// pointzip.cpp: the zip-to-point (perch, wall and ground alike): faster the farther it goes, and the dodge press lets go of it
// (docs/internals/web-moves-and-afterimages.md 12.1) [verified 2026-12-22, wall zips]. With the run held, it ends in a run [verified 2026-12-22].
#include "util.h"
#include "settings.h"

#include "actions.h"

namespace aimed {
    // The average speed of a flight of `metres`, web zips and zips to a point alike.
    float FlightSpeed(float metres) { return std::fmin(26.0f + 0.35f * metres, kMaxFlightSpeed); }
}

namespace aimed::pointzip {
    namespace {
        const char* Name(uintptr_t object, uintptr_t perch, uintptr_t ground, uintptr_t wall) {
            return HasVtable(object, perch) ? "perch" : HasVtable(object, ground) ? "ground" : HasVtable(object, wall) ? "wall" : nullptr;
        }

        // ---- Speed. exe+b14dd0(state) sets it once per zip (+0x2c8 = done): +0x234 m/s, +0x238 lost per second, +0x23c the slowest. A zip along a spline
        // (+0x1bc = 1) or of a fixed time (+0x2dc) does not use them and stays the game's.
        using TravelFn = void(__fastcall*)(uintptr_t);
        TravelFn g_travel = nullptr;
        void __fastcall TravelDetour(uintptr_t state) {
            uint8_t done = 1;
            const bool first = memory::Read(state + 0x2c8, done) && !done;
            g_travel(state);
            const char* const name = first ? Name(state, 0x38d5b68, 0x38d5c90, 0x38d64c8) : nullptr;
            const settings::S s = settings::Get();
            if (!name) return;
            tilt::End();
            if (!s.marker || !s.distance_speed) return;
            __try {
                alignas(16) float target[16]{};            // slot 20: the target's matrix, position at +0x30
                float from[3], speed = 0;
                uint32_t spline = 0; uint8_t timed = 0;
                uintptr_t vt = 0, fn = 0;
                if (!memory::Read(state, vt) || !memory::Read(vt + 0xa0, fn) || fn != scan::FromRva(0xb118f0) || !HeroPosition(from)) return;
                reinterpret_cast<float*(__fastcall*)(uintptr_t, float*, bool)>(fn)(state, target, false);
                memory::Read(state + 0x234, speed); memory::Read(state + 0x1bc, spline); memory::Read(state + 0x2dc, timed);
                const float to[3] = { target[12] - from[0], target[13] - from[1], target[14] - from[2] };
                const float d = Length(to), want = FlightSpeed(d);
                if (spline || timed || !(speed > 1) || !(want > speed) || !(d < 400)) {
                    LOG("zip to a point (%s): %.1f m, the game's %.0f m/s kept%s", name, d, speed, spline ? " (spline)" : timed ? " (fixed time)" : "");
                    return;
                }
                const float burst = std::fmin(0.3f, want / speed - 1);   // starts this much above the average, ends as much below
                const float start = want * (1 + burst), slowest = want * (1 - burst), loss = (start - slowest) / (d / want);
                memory::SafeWrite(state + 0x234, &start, 4); memory::SafeWrite(state + 0x238, &loss, 4); memory::SafeWrite(state + 0x23c, &slowest, 4);
                LOG("zip to a point (%s): %.1f m, %.0f m/s down to %.0f (the game's: %.0f)", name, d, start, slowest, speed);
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }

        // ---- Letting go. The player's side of the state asks each frame (slot 12) whether the zip should end. The game lets go from there itself when a
        // zip loses its target: HeroTransitionManager slot 20 (exe+96e580) = start falling with a velocity. The dodge press takes that way.
        constexpr float kKeep = 0.7f, kMaxKept = 35.0f;    // of the zip's speed, carried into the fall
        // `arrive`: the last velocity of the flight itself; `vel` is near zero once the zip has landed.
        struct Flight { uintptr_t state = 0; double at = 0, asked = 0; float pos[3]{}, vel[3]{}, arrive[3]{}, slowest = 0; bool down = true, pressed = false, told = false; } g_flight;   // game thread only
        // `slowest`: the least speed the zip may have (state+0x23c), 0 when it does not go by that (a spline, a fixed time).
        bool Flying(uintptr_t local, float& slowest) {
            __try {
                const uintptr_t state = reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t)>(scan::FromRva(0x16798f0))(local + 0x198);
                uint32_t phase = 0, flying = 0;
                if (!state || !memory::Read(state + 0x260, phase) || !memory::Read(state + 0x280, flying) || !flying || phase != flying) return false;
                uint32_t spline = 1; uint8_t timed = 1;
                if (!memory::Read(state + 0x1bc, spline) || spline || !memory::Read(state + 0x2dc, timed) || timed || !memory::Read(state + 0x23c, slowest) || !(slowest > 0 && slowest < 100)) slowest = 0;
                return true;
            } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
        }
        bool LetGo(uintptr_t local) {
            const char* const name = Name(local, 0x38d5dd0, 0x38d5ea0, 0x38d6608);
            const settings::S s = settings::Get();
            float pos[3];
            if (!name || !s.marker || !HeroPosition(pos)) return false;
            const double now = Seconds();
            const bool down = actions::Down(actions::kRoll);
            Flight& f = g_flight;
            if (f.state != local || now - f.asked > 0.25) {   // a new zip; a dodge already held does not count
                f = {}; f.state = local; f.at = f.asked = now; f.down = down;
                std::memcpy(f.pos, pos, 12);
                return false;
            }
            f.asked = now;
            if (const double dt = now - f.at; dt > 0.004) {
                for (int i = 0; i < 3; ++i) { f.vel[i] = float((pos[i] - f.pos[i]) / dt); f.pos[i] = pos[i]; }
                f.at = now;
                // The step onto the surface can be a short one: a sudden drop is the landing, not the zip slowing down.
                if (Flying(local, f.slowest) && Length(f.vel) > 0.6f * Length(f.arrive)) std::memcpy(f.arrive, f.vel, 12);
            }
            if (down && !f.down) f.pressed = true;           // before the flight has begun: lets go as it begins
            f.down = down;
            if (!f.pressed) return false;
            __try {
                const uintptr_t state = reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t)>(scan::FromRva(0x16798f0))(local + 0x198);
                uint32_t phase = 0, flying = 0; uintptr_t manager = 0, vt = 0, fall = 0;
                if (!state || !memory::Read(state + 0x260, phase) || !memory::Read(state + 0x280, flying) || !flying || phase != flying) return false;
                if (!memory::Read(local + 0x108, manager) || !manager || !memory::Read(manager, vt) || !memory::Read(vt + 0xa0, fall) || fall != scan::FromRva(0x96e580)) return false;
                const float speed = Length(f.vel), k = speed > 1 ? std::fmin(kKeep, kMaxKept / speed) : 0;
                const float vel[3] = { f.vel[0] * k, f.vel[1] * k, f.vel[2] * k };
                const bool ok = reinterpret_cast<bool(__fastcall*)(uintptr_t, const float*, bool, uintptr_t)>(fall)(manager, vel, true, 0);
                if (ok || !f.told) LOG("zip to a point (%s): dodge at %.0f m/s; %s", name, speed, ok ? "let go" : "the game refused to fall (still trying)");
                f.told = true;
                if (ok) f = {};
                return ok;
            } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
        }

        // ---- Running on (2.0.0, maintainer 2026-12-22): with the run held, a zip ends in a run at once. The game's own wall zip lands in a crawl, waits for
        // its animation, then goes through the crawl-to-run state (HeroTransitionManager slot 124 with flag 0x200); a swing into a wall uses the same
        // function without that flag and runs directly. A ground zip always ends in the roll (exe+b10940). Whatever the game refuses ends its own way [verified].
        constexpr uintptr_t kSprintHeld = 0x199, kWallRunHeld = 0x19a;   // bytes of the manager: the actions' state this frame (exe+991c97)
        uintptr_t Slot(uintptr_t manager, uintptr_t offset, uintptr_t expected) {
            uintptr_t vt = 0, fn = 0;
            return memory::Read(manager, vt) && memory::Read(vt + offset, fn) && fn == scan::FromRva(expected) ? fn : 0;
        }

        // ---- The zip's speed goes on into the run (maintainer 2026-12-22: without it, running on was a stop and a start). A share of it, along the run:
        // a zip straight at a wall runs up at that speed. Both runs then slow to their own speed.
        constexpr float kCarried = 0.6f, kMaxCarried = 30.0f;   // share of the zip's last speed; m/s
        constexpr float kGroundLoss = 20.0f;                    // m/s lost per second on the ground; on a wall the game has its own (exe+b6b3a0)
        struct Carry {
            float speed = 0, from = 0, dir[3]{}; double at = 0, asked = 0;
            int frames = 0, raised = 0; uint8_t kind = 0; float own = 1e9f, real = 1e9f;   // for the log: the slowest step of the game's, the slowest measured
        } g_to_wall, g_to_ground;   // game thread only
        Carry Carried() {
            Carry c;
            const float v = Length(g_flight.arrive);
            if (!(v > 1) || !(v < 400)) return c;
            // The last step can be cut short by the surface: 23 m/s measured in a zip that never goes below 41 (log, 2026-12-22).
            c.from = std::fmax(v, g_flight.slowest);
            c.speed = std::fmin(kCarried * c.from, kMaxCarried);
            for (int i = 0; i < 3; ++i) c.dir[i] = g_flight.arrive[i] / v;
            c.at = c.asked = Seconds();
            return c;
        }

        // The wall run's start (HeroStateWallRunMoveLocal slot 11). Its parameters: normal +0x30, heading +0x3c, speed +0x4c (-1: from Spider-Man's own
        // speed, which is nothing after a landing). Above the run's top speed (+0x1ac) the game holds the speed for a moment, then brakes [verified].
        using WallStartFn = void(__fastcall*)(uintptr_t, uintptr_t);
        WallStartFn g_wall_start = nullptr;
        void __fastcall WallStartDetour(uintptr_t local, uintptr_t params) {
            const Carry c = g_to_wall;
            g_to_wall = {};
            const bool ours = c.speed > 0 && Seconds() - c.at < 0.15 && HasVtable(local, 0x38dbd00);
            float heading[3]{};
            if (ours) {
                float n[3], h[3];
                if (memory::SafeRead(params + 0x30, n, 12) && memory::SafeRead(params + 0x3c, h, 12)) {
                    // The part of the flight along the wall turns the heading: all of it for a zip along the wall, none for one straight at it. Never down.
                    const float into = c.dir[0] * n[0] + c.dir[1] * n[1] + c.dir[2] * n[2];
                    float along[3] = { c.dir[0] - into * n[0], c.dir[1] - into * n[1], c.dir[2] - into * n[2] };
                    if (along[1] < 0) along[1] = 0;
                    const float share = std::fmin(Length(along), 1.0f);
                    for (int i = 0; i < 3; ++i) heading[i] = along[i] + h[i] * (1 - share);
                    const float off = heading[0] * n[0] + heading[1] * n[1] + heading[2] * n[2];
                    for (int i = 0; i < 3; ++i) heading[i] -= off * n[i];
                    const float l = Length(heading);
                    if (l > 0.2f && l < 4) {
                        for (float& x : heading) x /= l;
                        memory::SafeWrite(params + 0x3c, heading, 12);
                    } else std::memcpy(heading, h, 12);
                }
                memory::SafeWrite(params + 0x4c, &c.speed, 4);
            }
            g_wall_start(local, params);
            if (!ours) return;
            float speed = 0, top = 0;
            memory::Read(local + 0x1a8, speed); memory::Read(local + 0x1ac, top);
            LOG("wall run from a zip: starts at %.1f m/s (its own top speed %.1f), heading %.2f %.2f %.2f", speed, top, heading[0], heading[1], heading[2]);
        }

        // The ground run's step for one frame, in metres (HeroStateRunLocal slot 20, called from exe+aa05e2). While the run's start animation plays it is the
        // animation's own movement, whatever the speed was. It is made as long as the carried speed asks, never shorter; the game steers and collides it.
        // Once the carried speed has faded to the run's own, that own speed is kept up until the start animation is over: it is slower than either [verified].
        using RunStepFn = float*(__fastcall*)(uintptr_t, float*, const float*, float, uintptr_t, float, float, float);
        RunStepFn g_run_step = nullptr;
        float* __fastcall RunStepDetour(uintptr_t local, float* out, const float* dir, float a, uintptr_t b, float speed, float target, float dt) {
            float want[3]{};
            if (g_to_ground.speed > 0) memory::SafeRead(reinterpret_cast<uintptr_t>(dir), want, 12);   // before the call: `out` may be the same memory
            float* const result = g_run_step(local, out, dir, a, b, speed, target, dt);
            Carry& c = g_to_ground;
            if (!(c.speed > 0) || !HasVtable(local, 0x38cac10)) return result;
            const double now = Seconds();
            const bool stale = now - c.asked > 0.25;                       // the run ended, or never began
            c.asked = now;
            const float carried = c.speed - kGroundLoss * float(now - c.at);
            uint8_t kind = 0; float stick = 0, step[3]; uintptr_t manager = 0;
            memory::Read(local + 0x124, kind);                             // 2, 3: moving by an animation (exe+a9b267)
            if (memory::Read(local + 0x108, manager) && manager) memory::Read(manager + 0x168, stick);
            const bool animated = kind == 2 || kind == 3;
            const float floor = std::fmax(carried, std::fmin(c.speed, target));
            if (c.frames > 1) c.real = std::fmin(c.real, speed);           // measured from the movement of the frame before
            uint8_t still = 1, held = 1;                                   // the two cases in which the game wants no movement at all
            const char* const over = stale ? "the run did not follow" : !(stick > 0.1f) ? "stick let go" : !(carried > target) && !animated && now - c.at > 0.25 ? "at the run's speed" : now - c.at > 2 ? "2 s" : nullptr;
            if (over) {
                LOG("run from a zip: %.0f m/s carried, over after %.2f s (%s): %d frames, %d raised; the game's slowest step %.1f m/s, slowest measured %.1f; run speed %.1f, kind %u then %u",
                    c.speed, now - c.at, over, c.frames, c.raised, c.own < 1e8f ? c.own : 0, c.real < 1e8f ? c.real : 0, target, c.kind, kind);
                c = {};
                return result;
            }
            if (!(dt > 0) || !(dt < 0.1f)) return result;
            if (!c.frames++) c.kind = kind;
            if (!memory::Read(local + 0x317, still) || still || !memory::Read(local + 0x130, held) || (held & 1)) return result;
            if (!memory::SafeRead(reinterpret_cast<uintptr_t>(out), step, 12)) return result;
            float l = Length(step);
            c.own = std::fmin(c.own, l / dt);
            if (l >= floor * dt) return result;
            // Turning round on the spot is left alone.
            if (l > 0.1f * floor * dt && step[0] * want[0] + step[1] * want[1] + step[2] * want[2] < 0) return result;
            if (l < 0.1f * floor * dt) { std::memcpy(step, want, 12); l = Length(step); }   // the animation has not moved yet: along the run
            if (!(l > 1e-4f)) return result;
            for (float& x : step) x *= floor * dt / l;
            ++c.raised;
            memory::SafeWrite(reinterpret_cast<uintptr_t>(out), step, 12);
            return result;
        }

        bool RunOn(uintptr_t local, bool wall) {
            if (!HasVtable(local, wall ? 0x38d6608 : 0x38d5ea0) || !settings::Get().marker) return false;
            __try {
                const uintptr_t state = reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t)>(scan::FromRva(0x16798f0))(local + 0x198);
                uintptr_t manager = 0; uint8_t held = 0;
                if (!state || !memory::Read(local + 0x108, manager) || !manager || !memory::Read(manager + (wall ? kWallRunHeld : kSprintHeld), held) || !held) return false;
                static uintptr_t waits_for = 0; static double since = 0;   // game thread only; asked every frame while it is refused
                const Carry carry = Carried();
                bool ok = false;
                if (wall) {
                    uint32_t phase = 0, landed = 0; float n[3];
                    if (!memory::Read(state + 0x260, phase) || !memory::Read(state + 0x2a4, landed) || !landed || phase != landed || !memory::SafeRead(local + 0x278, n, 12)) return false;
                    const uintptr_t fn = Slot(manager, 0x3e0, 0x983600);
                    const float into[3] = { -n[0], -n[1], -n[2] };
                    g_to_wall = carry;
                    ok = fn && reinterpret_cast<bool(__fastcall*)(uintptr_t, uint32_t, const float*, uint32_t)>(fn)(manager, 1, into, 0);   // 1: no speed or angle tests
                    if (!ok) g_to_wall = {};
                } else {
                    uint8_t landed = 0; float jump = 0;
                    if (!memory::Read(state + 0x31c, landed) || !landed || !memory::Read(local + 0x250, jump) || jump < 1e29f) return false;   // as exe+b10954
                    // Slot 14 = HeroStateRun, with the values every caller in the game passes; 5: already moving. It wants the stick pushed.
                    const uintptr_t fn = Slot(manager, 0x70, 0x96dea0);
                    ok = fn && reinterpret_cast<bool(__fastcall*)(uintptr_t, uint32_t, uint32_t, bool, bool, uint32_t, uint32_t, uint32_t, float, bool)>(fn)(
                        manager, 5, 0, false, false, 0xccf0abb4, 0xbc424c14, 0x6c5e4010, 0.0f, false);
                    if (ok) g_to_ground = carry;
                }
                const double now = Seconds();
                const bool first = waits_for != local || now - since > 2;
                if (first) { waits_for = local; since = now; }
                if (ok) LOG("zip to a point (%s): run held on landing; running after %.0f ms, %.0f m/s of the zip's %.0f", wall ? "wall" : "ground", (now - since) * 1000, carry.speed, carry.from);
                if (ok) waits_for = 0;
                return ok;
            } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
        }

        using ExitFn = bool(__fastcall*)(uintptr_t);
        ExitFn g_perch = nullptr, g_ground = nullptr, g_wall = nullptr;
        bool __fastcall PerchDetour(uintptr_t s) { return LetGo(s) || g_perch(s); }
        bool __fastcall GroundDetour(uintptr_t s) { return LetGo(s) || RunOn(s, false) || g_ground(s); }
        bool __fastcall WallDetour(uintptr_t s) { return LetGo(s) || RunOn(s, true) || g_wall(s); }
    }

    bool Install() {
        constexpr unsigned char kTravelBytes[] = { 0x40, 0x53, 0x48, 0x81, 0xec, 0x50, 0x01, 0x00, 0x00, 0x80, 0xb9, 0xc8, 0x02, 0x00, 0x00, 0x00 };
        constexpr unsigned char kPerchBytes[] = { 0x48, 0x8b, 0xc4, 0x55, 0x56, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8d, 0xa8, 0xd8, 0xfe, 0xff, 0xff };
        constexpr unsigned char kGroundBytes[] = { 0x40, 0x53, 0x48, 0x81, 0xec, 0xb0, 0x00, 0x00, 0x00, 0xf3, 0x0f, 0x10, 0x05 };
        constexpr unsigned char kWallBytes[] = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x40 };
        constexpr unsigned char kWallStartBytes[] = { 0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x10, 0x48, 0x89, 0x70, 0x18, 0x48, 0x89, 0x78, 0x20, 0x55 };
        constexpr unsigned char kRunStepBytes[] = { 0x40, 0x55, 0x53, 0x57, 0x41, 0x57, 0x48, 0x8d, 0xac, 0x24, 0x68, 0xff, 0xff, 0xff, 0x48, 0x81 };
        // Without these two, running on still works; it starts from nothing.
        Hook(0xb69350, kWallStartBytes, &WallStartDetour, &g_wall_start, "a zip's speed into the wall run");
        Hook(0xa9b1c0, kRunStepBytes, &RunStepDetour, &g_run_step, "a zip's speed into the run");
        bool ok = Hook(0xb14dd0, kTravelBytes, &TravelDetour, &g_travel, "zip-to-point speed");
        ok = Hook(0xb19fb0, kPerchBytes, &PerchDetour, &g_perch, "letting go of a perch zip") && ok;
        ok = Hook(0xb10940, kGroundBytes, &GroundDetour, &g_ground, "letting go of a ground zip") && ok;
        return Hook(0xb21dc0, kWallBytes, &WallDetour, &g_wall, "letting go of a wall zip") && ok;
    }
}
