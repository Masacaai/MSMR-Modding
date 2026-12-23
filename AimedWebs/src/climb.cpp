// climb.cpp: hold the jump press in a swing and Spider-Man climbs the web, hand over hand (docs/internals/web-moves-and-afterimages.md 10.2). The animation
// is one the game ships and never plays (Web_Scramble). Worked out with a local test over four builds; everything here has run in game (2026-12-23).
//
// - Animation: exe+ab8d00(HeroStateSwing, dt, animation driver) runs each tick and plays the hash its phase (+0xf0) picks whenever it differs from the one
//   playing (+0x194). While climbing it is called with the phase set to the swinging loop and the loop (+0x1a0) set to Web_Scramble; both are put back
//   right after the call, so the swing's own choice is never changed and comes back by itself when the climb ends.
// - Movement: after the swing step exe+abdb30(HeroStateSwingLocal, out, dt) the displacement (out) gets a pull toward the pivot (+0x438). The swing keeps
//   no rope length, so this shortens the web.
// - The jump press: one that starts during a swing is hidden from the game until it is let go, so there is no jump off the web (maintainer 2026-12-23:
//   there is nothing there to push off from).
// - Body: the animation is made for a web straight above. The swing keeps the body upright whatever the web does and leans only the pose, through inputs
//   exe+ab5e60(HeroStateSwing, dt, driver) sets from the web's angle. While climbing those go to their middle (0.5: a web straight above) and the whole
//   body turns so that its up axis lies along the web (Turn, called by tilt.cpp's transform hooks). The web stays on the hand it was shot from.
// - Facing: the swing faces the way it moves, so when the web swings up past level the game turns Spider-Man around, which would roll a body along the web
//   from back to the ground to back to the air. While the web is low the facing is held against the web instead.
#include "util.h"
#include "settings.h"

#include "actions.h"

#include <atomic>

namespace aimed::climb {
    namespace {
        constexpr float kClimbSpeed = 6.0f;          // metres a second up the web (the climb of Aimed Webs' early builds: 8)
        constexpr float kShortest = 3.0f;            // the climb stops here, metres from the web's end
        constexpr float kRampSeconds = 0.25f;        // to full speed
        constexpr ULONGLONG kSwingFreshMs = 100;     // a swing step this recent: swinging

        constexpr uintptr_t kPickRva = 0xab8d00, kStepRva = 0xabdb30, kSetBoolRva = 0x15c2b20;
        const unsigned char kPickBytes[] = { 0x40, 0x53, 0x56, 0x48, 0x83, 0xec, 0x48, 0x0f, 0xbe, 0x81, 0xf0, 0x00, 0x00, 0x00 };
        const unsigned char kStepBytes[] = { 0x48, 0x8b, 0xc4, 0xf3, 0x0f, 0x11, 0x50, 0x18, 0x48, 0x89, 0x50, 0x10 };

        constexpr uintptr_t kWebHandle = 0xfc;                                                 // HeroStateSwing: the web, index | generation << 16
        constexpr uintptr_t kPoseRva = 0xab5e60, kSetFloatRva = 0x15c2c00;
        const unsigned char kPoseBytes[] = { 0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x10, 0x48, 0x89, 0x70, 0x18, 0x48, 0x89, 0x78, 0x20, 0x55 };
        // Lean, one minus Lean, Swing_Angle2, the swing angle under another name (not resolved), Pitch_Offset
        constexpr uint32_t kLean = 0xf8d44865, kLeanBack = 0x46434591, kAngle2 = 0x5f118c92, kAngle = 0xe47da57f, kPitch = 0x14330330;
        constexpr uintptr_t kWebAngle = 0x1b8, kLeanNow = 0x238, kPitchNow = 0x250;             // HeroStateSwing: degrees (90 = web straight above); the last inputs, 0..1
        constexpr float kNeutral = 0.5f;
        constexpr float kTurnIn = 0.25f, kTurnOut = 0.3f;                                       // seconds onto the web, and back upright
        // The swing takes its heading from the body's forward axis, which has no heading once the body lies flat. A web lower than this is followed this far.
        constexpr float kLowest = 0.087f;                                                       // sine of 5 degrees above the horizon

        constexpr uint32_t kScramble = 0x44332782, kMirror = 0x84e6d5a7;        // Web_Scramble, WebScramble_Mirror
        constexpr uintptr_t kPhase = 0xf0, kPlaying = 0x194, kLoop = 0x1a0, kLeft = 0x281;     // HeroStateSwing
        constexpr uint8_t kIntro = 1, kSwinging = 3, kSpecial = 7;
        constexpr uintptr_t kPosition = 0x3c8, kPivot = 0x438, kVelocity = 0x4b8;              // HeroStateSwingLocal

        using PickFn = void(__fastcall*)(uintptr_t, float, uintptr_t);
        using StepFn = void(__fastcall*)(uintptr_t, float*, float);
        using SetBoolFn = bool(__fastcall*)(uintptr_t, uint32_t, uint32_t);   // the game stores all 32 bits
        using PoseFn = void(__fastcall*)(uintptr_t, float, uintptr_t);
        using SetFloatFn = bool(__fastcall*)(uintptr_t, uint32_t, float);
        PoseFn g_pose = nullptr;
        SetFloatFn g_set_float = nullptr;
        PickFn g_pick = nullptr;
        StepFn g_step = nullptr;
        SetBoolFn g_set_bool = nullptr;

        std::atomic<ULONGLONG> g_last_step{ 0 };
        std::atomic<bool> g_jump{ false };           // a jump press that began in a swing is still down
        std::atomic<bool> g_moving{ false };         // the climb is pulling this frame (not yet at the top)
        std::atomic<bool> g_was_down{ false };
        std::atomic<bool> g_climb_pose{ false };     // the climb animation is what the swing plays now

        // One climb (game thread).
        struct Climb { bool on = false, played = false, top = false; ULONGLONG at = 0; float from = 0, rope = 0, climbed = 0, ramp = 0; } g_climb;

        float Dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
        bool Unit(float v[3]) {
            const float n = std::sqrt(Dot(v, v));
            if (!(n > 1e-4f) || !std::isfinite(n)) return false;
            for (int i = 0; i < 3; ++i) v[i] /= n;
            return true;
        }

        // The body under the web: how far it is turned (0 upright .. 1 along the web) and the web's direction.
        struct Turned { float share = 0, line[3]{ 0, 1, 0 }; double at = 0; } g_turned;
        SRWLOCK g_turn_lock = SRWLOCK_INIT;
        std::atomic<uintptr_t> g_transform{ 0 };     // the hero's transform while there is something to turn

        bool Swinging() { const ULONGLONG at = g_last_step.load(); return at && GetTickCount64() - at < kSwingFreshMs; }

        // How far the body is turned now, eased; moves on with the clock, so it does not matter how often it is asked.
        float Share(float line[3]) {
            const bool climbing = g_climb_pose.load() && Swinging();
            const double now = Seconds();
            AcquireSRWLockExclusive(&g_turn_lock);
            Turned& t = g_turned;
            const double gap = now - t.at;
            const float step = gap > 0.1 ? 0.016f : float(gap);          // the first question after a while: one frame, not a jump
            t.at = now;
            t.share = climbing ? std::fmin(1.0f, t.share + step / kTurnIn) : std::fmax(0.0f, t.share - step / kTurnOut);
            const float s = t.share;
            if (line) std::memcpy(line, t.line, 12);
            ReleaseSRWLockExclusive(&g_turn_lock);
            return s * s * (3 - 2 * s);
        }

        // The heading the turned body uses: the game's, except while the web is low, when it keeps its angle to the web.
        constexpr float kHoldBelow = 0.64f, kFreeAbove = 0.77f;      // the web's height (sine): held from 50 degrees off straight up, free again at 40
        constexpr float kTurnBack = 9.4f;                            // radians a second back to the game's heading (180 degrees in a third of a second)
        struct Facing { bool own = false, held = false; float now = 0, to_web = 0; double at = 0; } g_facing;   // g_turn_lock

        float Wrap(float a) { return std::remainder(a, 6.2831853f); }

        // f: the game's level heading, replaced by the one to use. u: the web, from the body.
        void Face(float f[3], const float u[3], bool climbing) {
            const float game = std::atan2(f[0], f[2]), web = std::atan2(u[0], u[2]);
            const double now = Seconds();
            AcquireSRWLockExclusive(&g_turn_lock);
            Facing& h = g_facing;
            const float step = float(std::fmin(now - h.at, 0.05));
            h.at = now;
            if (!h.own) h.now = game;
            if (!climbing || u[1] > kFreeAbove) h.held = false;
            else if (!h.held && u[1] < kHoldBelow) { h.held = h.own = true; h.to_web = Wrap(h.now - web); }
            if (h.held) h.now = Wrap(web + h.to_web);
            else if (h.own) {
                const float left = Wrap(game - h.now), most = kTurnBack * step;
                if (std::fabs(left) <= most) { h.now = game; h.own = false; }
                else h.now = Wrap(h.now + (left > 0 ? most : -most));
            }
            const float used = h.now;
            ReleaseSRWLockExclusive(&g_turn_lock);
            f[0] = std::sin(used); f[1] = 0; f[2] = std::cos(used);
        }

        // rows: the basis the game is about to write (right, up, forward), turned in place. The heading stays the one of Face: only pitch and roll change.
        bool TurnRows(float* rows) {
            float u[3];
            const float share = Share(u);
            if (!(share > 0.001f)) {
                if (!g_climb_pose.load()) g_transform = 0;
                AcquireSRWLockExclusive(&g_turn_lock); g_facing.own = g_facing.held = false; ReleaseSRWLockExclusive(&g_turn_lock);
                return false;
            }
            float b[3] = { 0, 1, 0 }, f[3] = { rows[6], rows[7], rows[8] };
            if (Swinging()) f[1] = 0;                                    // the swing writes an upright body
            else std::memcpy(b, rows + 3, 12);                           // after it: ease into whatever comes next (a wall, a dive)
            if (u[1] < kLowest) {
                const float flat = std::sqrt(u[0] * u[0] + u[2] * u[2]), to = std::sqrt(1 - kLowest * kLowest);
                if (!(flat > 1e-3f)) return false;
                u[0] *= to / flat; u[2] *= to / flat; u[1] = kLowest;
            }
            if (Swinging() || (g_facing.own && b[1] > 0.9f)) Face(f, u, g_climb_pose.load() && Swinging());
            float up[3], forward[3];
            for (int i = 0; i < 3; ++i) up[i] = b[i] + (u[i] - b[i]) * share;
            if (!Unit(f) || !Unit(up)) return false;
            const float rise = Dot(up, b), ahead = Dot(up, f);
            if (!(rise > 0.02f)) return false;
            for (int i = 0; i < 3; ++i) forward[i] = f[i] * rise - b[i] * ahead;     // square to up, in the plane of the old forward and up
            if (!Unit(forward)) return false;
            const float out[9] = { up[1] * forward[2] - up[2] * forward[1], up[2] * forward[0] - up[0] * forward[2], up[0] * forward[1] - up[1] * forward[0],
                up[0], up[1], up[2], forward[0], forward[1], forward[2] };
            std::memcpy(rows, out, sizeof(out));
            return true;
        }

        // The pose's own lean goes as the body's comes: the inputs move from the game's values to the middle and back.
        void __fastcall PoseDetour(uintptr_t state, float dt, uintptr_t driver) {
            g_pose(state, dt, driver);
            const float share = driver && Swinging() ? Share(nullptr) : 0;
            float angle = 0, lean = 0, pitch = 0;
            uint8_t phase = 0;
            if (!(share > 0.001f) || !memory::Read(state + kWebAngle, angle) || !memory::Read(state + kLeanNow, lean) || !memory::Read(state + kPitchNow, pitch) ||
                !memory::Read(state + kPhase, phase)) return;
            angle = 1 - std::fmax(0.0f, std::fmin(1.0f, angle / 180));
            if (phase == 3) angle = std::fmin(angle, 0.499f);            // the game's own limits
            if (phase == 5) angle = std::fmax(angle, 0.501f);
            const auto middle = [&](float game) { return game + (kNeutral - game) * share; };
            g_set_float(driver, kLean, middle(lean));
            g_set_float(driver, kLeanBack, 1 - middle(lean));
            g_set_float(driver, kAngle2, middle(angle));
            g_set_float(driver, kAngle, middle(angle));
            g_set_float(driver, kPitch, middle(pitch));
        }

        void End(const char* why, ULONGLONG at) {
            if (!g_climb.on) return;
            LOG("web climb: end (%s) after %.2f s, rope %.1f -> %.1f m, climbed %.1f m, animation %s", why, (at - g_climb.at) / 1000.0, g_climb.from,
                g_climb.rope, g_climb.climbed, g_climb.played ? "asked for" : "NEVER asked for");
            g_climb = Climb{};
            g_moving = false;
        }

        // Game thread, once per question about an action.
        uint64_t Filter(uint64_t controller, uint32_t hash, uint64_t result) {
            if (hash != actions::kJump) return result;
            const bool down = result && actions::StateValue(controller, result) > 0.5f;
            if (!down) { if (result) { g_jump = false; g_was_down = false; } return result; }
            if (!g_was_down.exchange(true) && Swinging() && settings::Get().web_climb) g_jump = true;
            return g_jump.load() ? 0 : result;
        }

        void __fastcall StepDetour(uintptr_t state, float* out, float dt) {
            const ULONGLONG now = GetTickCount64(), last = g_last_step.exchange(now);
            if (now - last > kSwingFreshMs) End("the swing ended", last);
            g_step(state, out, dt);
            const bool jump = g_jump.load();
            if (!jump) End("the press let go", now);
            if (!jump && !g_transform.load()) return;
            float pos[3], pivot[3], v[3]{};
            if (!out || !(dt > 0) || !memory::SafeRead(state + kPosition, pos, 12) || !memory::SafeRead(state + kPivot, pivot, 12)) return;
            // from where this frame's own step ends to the web's end
            const float d[3] = { pivot[0] - pos[0] - out[0], pivot[1] - pos[1] - out[1], pivot[2] - pos[2] - out[2] };
            const float rope = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            if (!std::isfinite(rope) || rope < 0.1f) return;
            AcquireSRWLockExclusive(&g_turn_lock);
            for (int i = 0; i < 3; ++i) g_turned.line[i] = d[i] / rope;
            ReleaseSRWLockExclusive(&g_turn_lock);
            if (!jump) return;                       // the climb is over, the body is still on its way back
            if (!g_climb.on) {
                memory::SafeRead(state + kVelocity, v, 12);
                g_climb = Climb{};
                g_climb.on = true; g_climb.at = now; g_climb.from = rope;
                LOG("web climb: start, rope %.1f m, web end %.1f m above, swing speed %.1f m/s", rope, d[1], std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]));
            }
            g_climb.rope = rope;
            g_climb.ramp = std::fmin(g_climb.ramp + dt / kRampSeconds, 1.0f);
            const float pull = std::fmin(kClimbSpeed * g_climb.ramp * dt, rope - kShortest);
            g_moving = pull > 0;
            if (pull <= 0) {
                if (!g_climb.top) { g_climb.top = true; LOG("web climb: at the top (%.1f m from the web's end)", rope); }
                return;
            }
            for (int i = 0; i < 3; ++i) out[i] += d[i] / rope * pull;
            g_climb.climbed += pull;
            g_climb.rope = rope - pull;
        }

        void __fastcall PickDetour(uintptr_t state, float dt, uintptr_t driver) {
            uint8_t phase = 0, left = 0;
            uint32_t loop = 0;
            const bool climb = g_moving.load() && g_jump.load() && Swinging() && driver && memory::Read(state + kPhase, phase) && memory::Read(state + kLoop, loop) &&
                               memory::Read(state + kLeft, left) && phase > kIntro && phase < kSpecial;
            if (!climb) { g_climb_pose = false; g_pick(state, dt, driver); return; }
            g_set_bool(driver, kMirror, left ? 1u : 0u);
            memory::Write(state + kPhase, kSwinging);
            memory::Write(state + kLoop, kScramble);
            g_pick(state, dt, driver);
            memory::Write(state + kLoop, loop);
            memory::Write(state + kPhase, phase);
            uint32_t playing = 0;
            memory::Read(state + kPlaying, playing);
            uint32_t web = 0;
            memory::Read(state + kWebHandle, web);
            const bool pose = playing == kScramble && web;
            if (pose) g_transform = HeroTransform();
            g_climb_pose = pose;
            if (g_climb.on && !g_climb.played) {
                g_climb.played = playing == kScramble;
                LOG("web climb: animation %s (phase %d, was %08x, %s hand)", g_climb.played ? "asked for" : "NOT taken", int(phase), loop, left ? "left" : "right");
            }
        }

    }

    bool Wants(uintptr_t transform) { return transform && transform == g_transform.load(std::memory_order_relaxed); }
    bool Turn(uintptr_t transform, float* rows) {
        return Wants(transform) && TurnRows(rows);
    }

    bool Install(bool body) {
        constexpr unsigned char kSetBoolBytes[] = { 0x40, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xec, 0x30, 0x48, 0x8b, 0x41, 0x08 };
        constexpr unsigned char kSetFloatBytes[] = { 0x40, 0x55, 0x41, 0x56, 0x48, 0x83, 0xec, 0x38, 0x48, 0x8b, 0x41, 0x08 };
        // Called, not hooked. Another mod's jump at the start is fine.
        const auto expected = [](uintptr_t rva, const unsigned char* bytes, size_t n) {
            unsigned char b[16]{};
            if (memory::SafeRead(scan::FromRva(rva), b, n) && (std::memcmp(b, bytes, n) == 0 || b[0] == 0xe9)) return true;
            LOG("exe+%llx is not the expected code", (unsigned long long)rva);
            return false;
        };
        // Without the jump press nothing starts, and without the body the hands miss the web.
        if (!body || !actions::Installed() || !expected(kSetBoolRva, kSetBoolBytes, sizeof(kSetBoolBytes)) ||
            !expected(kSetFloatRva, kSetFloatBytes, sizeof(kSetFloatBytes))) return false;
        g_set_bool = reinterpret_cast<SetBoolFn>(scan::FromRva(kSetBoolRva));
        g_set_float = reinterpret_cast<SetFloatFn>(scan::FromRva(kSetFloatRva));
        // The press last: until it is taken the rest does nothing.
        if (!Hook(kPickRva, kPickBytes, &PickDetour, &g_pick, "the swing's animation choice") ||
            !Hook(kPoseRva, kPoseBytes, &PoseDetour, &g_pose, "the swing's lean") ||
            !Hook(kStepRva, kStepBytes, &StepDetour, &g_step, "the swing step")) return false;
        actions::SetFilter(&Filter);
        return true;
    }
}
