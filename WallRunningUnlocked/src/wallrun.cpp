#include "wallrun.h"

#include "clips.h"
#include "slide.h"
#include "entity.h"
#include "log.h"
#include "memory.h"
#include "natives.h"
#include "scan.h"

#include <MinHook.h>
#include <Windows.h>
#include <intrin.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

// Wall running in every direction. All of it read from the exe and measured in game for this mod, 2026-11-27 (docs/internals/web-moves-and-afterimages.md).
//   - the climbing wall-run clip plays for every direction (clips.cpp swaps it in memory);
//   - the body is turned so its head leads along the run (the game's two transform writers, for Spider-Man's transform only);
//   - the stick is read against the camera on the wall's plane, and the run turns toward it, downward included.
// One switch for all of it: off leaves the game's own wall running.
namespace wallrun {
    namespace {
        constexpr uintptr_t kUpdateRva = 0xb69f00, kVtableRva = 0x38dbd00, kSolveRva = 0xb6e610;
        constexpr unsigned kDirectionY = 0x1a0, kDirection = 0x19c, kWallNormal = 0x258;
        constexpr uintptr_t kWriteRva = 0x191c340;           // the game's transform writer (transform, const float[16])

        std::atomic<bool> g_wanted_free{ false };       // the setting
        std::atomic<bool> g_slide{ false };             // a wall slide is under way (slide.cpp): a wall run heading down, in a pose of its own
        constexpr float kSlideSpeed = 7;                // metres a second (the game's run: 10 to 16)
        // The game turns the body to whichever side the heading leans and mirrors the animation to match, a moment later: every change of side showed a slide on thin
        // air first (play test and recording, 2026-11-28). So a slide's heading is straight down with a slight lean that never changes sides, the body is held facing
        // that side, and the stick moves Spider-Man across the wall instead. The side: from the crawl always the same one; half way into a run the one the run was
        // leaning to, so that the game has nothing to change (pictures of 2026-11-28: sliding out of a run that leaned the other way showed the pose flipped for
        // about 0.35 s, five times of five; runs leaning under 0.014 did not).
        constexpr float kRunLeans = 0.03f;                        // a run leaning less than this keeps the side it had
        // The game takes a while to change the pose over after the lean has changed sides (the flipped pose above lasted about 0.35 s). A slide that starts
        // before that takes the old side: given the new one at once, it showed the old side's pose first (play test and recording, 2026-11-28: left slide,
        // run, right slide, each about 0.3 s after the lean crossed).
        constexpr ULONGLONG kSideTakes = 380;                     // ms
        std::atomic<float> g_run_side{ 1 };
        float SlideSide() { return slide::FromRun() ? g_run_side.load() : 1.0f; }
        constexpr float kSlideLean = 0.06f, kSlideSteer = 4;      // the fixed lean; metres a second across at full stick
        float g_slide_normal[3]{};
        // The jump out of a slide is the game's ordinary wall jump, made stronger: a push away from the wall and upward that fades out over its first moments (added to
        // the position, as the slide's steering is).
        constexpr float kBoostSeconds = 0.7f;
        constexpr float kBoostOut = 10, kBoostUp = 8;      // metres a second at the start

        // The push for the time since the last call, added to a position. false: no push now.
        bool Boost(float* p) {
            const ULONGLONG at = slide::JumpedAt();
            if (!at) return false;
            const float since = float(GetTickCount64() - at) / 1000;
            if (since >= kBoostSeconds) return false;
            static LARGE_INTEGER last{};
            static ULONGLONG jump = 0;
            LARGE_INTEGER now, frequency;
            QueryPerformanceCounter(&now);
            QueryPerformanceFrequency(&frequency);
            const float dt = jump == at ? std::fmin(float(now.QuadPart - last.QuadPart) / float(frequency.QuadPart), 0.05f) : 0.008f;
            last = now;
            jump = at;
            float n[3] = { g_slide_normal[0], 0, g_slide_normal[2] };
            const float length = std::sqrt(n[0] * n[0] + n[2] * n[2]);
            if (!(length > 0.5f)) return false;
            const float fade = 1 - since / kBoostSeconds, out = kBoostOut * fade * dt / length, up = kBoostUp * fade * dt;
            p[0] += n[0] * out;
            p[1] += up;
            p[2] += n[2] * out;
            return true;
        }
        // The charged jump's push (charge.cpp): like the boost above, with its own direction and strength.
        struct Shove { ULONGLONG at = 0; float n[3]{}, out = 0, up = 0, seconds = 0.7f; };
        Shove g_shove;                                            // game thread
        std::atomic<float> g_shoved{ 0 };

        bool Shoved(float* p) {
            const ULONGLONG at = g_shove.at;
            const ULONGLONG tick = GetTickCount64();
            if (!at || tick < at) return false;
            const float since = float(tick - at) / 1000;
            if (since >= g_shove.seconds) return false;
            static LARGE_INTEGER last{};
            static ULONGLONG push = 0;
            LARGE_INTEGER now, frequency;
            QueryPerformanceCounter(&now);
            QueryPerformanceFrequency(&frequency);
            const float dt = push == at ? std::fmin(float(now.QuadPart - last.QuadPart) / float(frequency.QuadPart), 0.05f) : 0.008f;
            last = now;
            push = at;
            const float fade = 1 - since / g_shove.seconds, out = g_shove.out * fade * dt, up = g_shove.up * fade * dt;
            p[0] += g_shove.n[0] * out;
            p[1] += up;
            p[2] += g_shove.n[2] * out;
            g_shoved = g_shoved + std::sqrt(out * out + up * up);
            return true;
        }
        // The slide's speed down the wall: each downward step of a position on its way into Spider-Man's transform is scaled.
        std::atomic<float> g_slide_rate{ 1 };
        bool Paced(uintptr_t transform, float& height) {
            const float rate = g_slide_rate;
            float now = 0;
            if (!g_slide || !slide::Posing() || rate == 1 || !memory::SafeRead(transform + 0x34, &now, sizeof(now))) return false;
            const float step = height - now;
            if (!(step < 0 && step > -3)) return false;           // upward, or not a step at all
            height = now + step * rate;
            return true;
        }
        std::atomic<float> g_slide_stick{ 0 };
        std::atomic<ULONGLONG> g_slide_stick_at{ 0 };
        std::atomic<bool> g_free{ false };              // in force: asked for, and the climbing animation is swapped in. Everything below does nothing without it.
        using Update = uintptr_t (*)(void*, void*, void*, void*);
        using Solve = void (*)(void*, float);
        Update g_update = nullptr;
        Solve g_solve = nullptr;
        std::atomic<uintptr_t> g_wall_state{ 0 };
        std::atomic<ULONGLONG> g_wall_seen{ 0 };
        float g_head[3]{}, g_wall[3]{};                           // eased head direction and the last wall normal
        float g_blend = 0;

        bool IsMoveState(uintptr_t state);

        uintptr_t HeroTransform() {
            uint32_t handle = 0;
            uintptr_t transform = 0;
            if (!memory::Read(scan::FromRva(natives::kHeroSystemRva) + 0x1C, handle) || !handle) return 0;
            const uintptr_t hero = entity::FromHandle(handle);
            return hero && memory::Read(hero, transform) ? transform : 0;
        }

        float Dot3(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
        void Cross3(const float* a, const float* b, float* r) {
            const float x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];
            r[0] = x; r[1] = y; r[2] = z;
        }
        bool Normalize(float* v) {
            const float l = std::sqrt(Dot3(v, v));
            if (!(l > 0.05f)) return false;
            for (int i = 0; i < 3; ++i) v[i] /= l;
            return true;
        }
        void Flatten(float* v, const float* axis) {               // the part of v at right angles to the (unit) axis
            const float d = Dot3(v, axis);
            for (int i = 0; i < 3; ++i) v[i] -= axis[i] * d;
        }

        // ---- the body set at the source: the matrix handed to the game's writer is replaced for a wall-running Spider-Man ----
        // (2026-11-27: after an override following the solver, the stored transform still had its up forced to level with the facing kept, so something writes later.)
        using Writer = void (*)(void*, const float*);
        Writer g_writer = nullptr;
        std::atomic<uintptr_t> g_hero_transform{ 0 };
        LARGE_INTEGER g_written_at{};

        // Coming onto a wall from the air: leave the game's pose for a moment (the wall's normal and the animation settle), then turn gently.
        constexpr float g_wait = 0.45f, g_turn_in = 0.12f;           // the sideways intro plays, then the turn; 0.7 left a gap in the climb pose (play test, 2026-11-27)
        ULONGLONG g_run_since = 0, g_run_seen = 0, g_posed_at = 0;

        // A run that starts downward from a crawl (recording of 2026-11-27, four starts): the game's transition state (WallCrawlToWallRun, about 0.38 s) swings the body
        // upright, head to the sky, from 0.1 s to 0.3 s, whatever the stick says, and the camera went round after it. Turning the body down only once the run was under
        // way showed as a flip. So for such a start the transition is the mod's: from the crawl pose straight into the head-down run pose, on the same timing.
        std::atomic<ULONGLONG> g_down_at{ 0 };                    // when the transition began (0 = none under way)
        std::atomic<ULONGLONG> g_down_began{ 0 };                 // the same, kept for StartingDown after the run is under way
        float g_down_normal[3]{}, g_down_from[3]{}, g_down_to[3]{};   // the wall's normal, the crawl's heading, the wanted heading
        constexpr ULONGLONG kDownHold = 80, kDownTurn = 220, kDownGiveUp = 700;   // ms
        // The transition's own movement still went into the wall in the turned body (recording of 2026-11-28: about 0.9 m for a tenth of a second at every such start,
        // with either clip). So while it lasts Spider-Man is kept at least where the crawl was, easing out toward the run's distance from the wall.
        float g_down_at_pos[3]{};                                  // where the crawling body was as the transition began
        constexpr float kRunOff = 0.45f, kNear = 3.0f;

        float TurnShare(ULONGLONG age) {
            const float p = age <= kDownHold ? 0.0f : std::fmin(float(age - kDownHold) / float(kDownTurn), 1.0f);
            return p * p * (3 - 2 * p);
        }
        bool KeepOut(float* p, ULONGLONG age) {
            float from[3], away = 0, off = 0;
            for (int i = 0; i < 3; ++i) { from[i] = p[i] - g_down_at_pos[i]; away += from[i] * from[i]; off += from[i] * g_down_normal[i]; }
            const float least = kRunOff * TurnShare(age);
            if (!(away < kNear * kNear) || !(off < least)) return false;           // not near the start (or not a position at all): leave it
            for (int i = 0; i < 3; ++i) p[i] += g_down_normal[i] * (least - off);
            return true;
        }

        // Is a wall run really coming? Other moves may read the stick the same way; they are let go while the pose is still the crawl's own.
        bool RunComing() {
            uint32_t handle = 0;
            if (!memory::Read(scan::FromRva(natives::kHeroSystemRva) + 0x1C, handle) || !handle) return false;
            const uintptr_t hero = entity::FromHandle(handle);
            bool coming = false;
            if (hero) entity::ForEachComponent(hero, [&](const std::string& n, uintptr_t) {
                coming = coming || n.rfind("HeroStateWallCrawlToWallRun", 0) == 0 || n.rfind("HeroStateWallRun", 0) == 0;
            });
            return coming;
        }

        bool Transition(float* m, ULONGLONG age) {
            const float p = TurnShare(age);
            const float* n = g_down_normal;
            float head[3], up[3], forward[3], right[3];
            for (int i = 0; i < 3; ++i) head[i] = g_down_from[i] + (g_down_to[i] - g_down_from[i]) * p;
            Flatten(head, n);
            if (!Normalize(head)) std::memcpy(head, g_down_to, sizeof(head));
            // a crawling body has its head along "forward", a running one along "up": a quarter turn between the two keeps the head where it is
            const float c = std::cos(p * 1.5707963f), s = std::sin(p * 1.5707963f);
            for (int i = 0; i < 3; ++i) { up[i] = n[i] * c + head[i] * s; forward[i] = head[i] * c - n[i] * s; }
            Cross3(up, forward, right);
            std::memcpy(m, right, sizeof(right));
            std::memcpy(m + 4, up, sizeof(up));
            std::memcpy(m + 8, forward, sizeof(forward));
            KeepOut(m + 12, age);                                   // (the rotation-only writer hands in no position: too far from the start to be touched)
            return true;
        }

        bool Basis(float* m) {
            if (slide::Posing()) {
                // upright on the wall, facing the side the heading leans to
                float n[3] = { g_slide_normal[0], g_slide_normal[1], g_slide_normal[2] };
                const float sky[3] = { 0, 1, 0 };
                float up[3] = { 0, 1, 0 }, forward[3], right[3];
                if (!Normalize(n)) return false;
                Flatten(up, n);
                Cross3(sky, n, forward);
                for (float& f : forward) f *= SlideSide();
                if (!Normalize(up) || !Normalize(forward)) return false;
                Flatten(forward, up);
                if (!Normalize(forward)) return false;
                Cross3(up, forward, right);
                std::memcpy(m, right, sizeof(right));
                std::memcpy(m + 4, up, sizeof(up));
                std::memcpy(m + 8, forward, sizeof(forward));
                g_posed_at = GetTickCount64();
                g_down_at = 0;
                g_down_began = 0;
                return true;
            }
            if (!g_free || g_slide) { g_blend = 0; return false; }      // the game's own pose, untouched
            const uintptr_t state = g_wall_state;
            const ULONGLONG down_at = g_down_at;
            if (down_at) {
                const ULONGLONG now = GetTickCount64();
                if (g_wall_seen > down_at && IsMoveState(state)) {         // the run is under way: carry on head-down, no landing wait
                    std::memcpy(g_head, g_down_to, sizeof(g_head));
                    g_blend = 1;
                    QueryPerformanceCounter(&g_written_at);             // the heading eases on from here, no jump
                    g_run_since = now - 1000;
                    g_run_seen = now;
                    g_down_at = 0;
                } else if (now - down_at < kDownGiveUp && (now - down_at <= kDownHold || RunComing())) return Transition(m, now - down_at);
                else { g_down_at = 0; g_down_began = 0; }                  // the run never came
            }
            float n[3]{}, d[3]{};
            if (!(GetTickCount64() - g_wall_seen < 100 && IsMoveState(state) && memory::SafeRead(state + kWallNormal, n, sizeof(n))
                    && memory::SafeRead(state + kDirection, d, sizeof(d)) && std::fabs(Dot3(n, n) - 1) < 0.1f && Normalize(n))) { g_blend = 0; return false; }
            const ULONGLONG tick = GetTickCount64();
            if (tick - g_run_seen > 250) { g_run_since = tick; g_blend = 0; }
            // a run that carries on after a slide: its animation is back at once, so the body is along the run at once too (no landing wait: 0.45 s of running on air,
            // recording of 2026-11-28)
            if (tick - g_posed_at < 400) {
                float along[3] = { d[0], d[1], d[2] };
                Flatten(along, n);
                if (Normalize(along)) { std::memcpy(g_head, along, sizeof(along)); g_blend = 1; g_run_since = tick - 1000; g_posed_at = 0; }
            }
            g_run_seen = tick;
            const float on_wall = float(tick - g_run_since) / 1000;
            if (on_wall < g_wait) return false;
            LARGE_INTEGER now, frequency;
            QueryPerformanceCounter(&now);
            QueryPerformanceFrequency(&frequency);
            const float dt = std::fmin(g_written_at.QuadPart ? float(now.QuadPart - g_written_at.QuadPart) / float(frequency.QuadPart) : 0, 0.1f);
            g_written_at = now;
            std::memcpy(g_wall, n, sizeof(n));
            Flatten(d, n);
            if (Normalize(d)) {
                if (g_blend == 0) std::memcpy(g_head, d, sizeof(d));
                float side[3];
                Cross3(n, g_head, side);
                const float angle = std::atan2(Dot3(d, side), Dot3(d, g_head)), step = angle * (1 - std::exp(-dt / 0.08f));
                for (int i = 0; i < 3; ++i) g_head[i] = g_head[i] * std::cos(step) + side[i] * std::sin(step);
            }
            const float ease = on_wall < 0.6f ? g_turn_in : 0.07f;
            g_blend += (1 - g_blend) * (1 - std::exp(-std::fmin(std::fmax(dt, 0.004f), 0.02f) / ease));
            float up[3], forward[3], right[3];
            std::memcpy(up, g_head, sizeof(up));
            Flatten(up, g_wall);
            if (!Normalize(up)) return false;
            for (int i = 0; i < 3; ++i) {
                up[i] = m[4 + i] + (up[i] - m[4 + i]) * g_blend;
                forward[i] = m[8 + i] + (-g_wall[i] - m[8 + i]) * g_blend;
            }
            if (!Normalize(up)) return false;
            Flatten(forward, up);
            if (!Normalize(forward)) return false;
            Cross3(up, forward, right);
            std::memcpy(m, right, sizeof(right));
            std::memcpy(m + 4, up, sizeof(up));
            std::memcpy(m + 8, forward, sizeof(forward));
            return true;
        }

        // The second writer (watchpoint, 2026-11-27): exe+191c1d0(transform, const float[9]) stores a rotation only, called by the hero's mover (MoverStandard) in turn with
        // the first, and it keeps the body upright.
        constexpr uintptr_t kRotateRva = 0x191c1d0;
        Writer g_rotate = nullptr;

        void RotateHook(void* transform, const float* rows) {
            if (reinterpret_cast<uintptr_t>(transform) == g_hero_transform) {
                float r[9];
                if (memory::SafeRead(reinterpret_cast<uintptr_t>(rows), r, sizeof(r))) {
                    float m[16] = { r[0], r[1], r[2], 0, r[3], r[4], r[5], 0, r[6], r[7], r[8], 0, 0, 0, 0, 1 };
                    if (Basis(m)) {
                        alignas(16) float out[12] = { m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10], 0, 0, 0 };
                        g_rotate(transform, out);
                        return;
                    }
                }
            }
            g_rotate(transform, rows);
        }

        // The position setter (exe+191c590(transform, const float4)), the other way a position gets in.
        constexpr uintptr_t kPositionRva = 0x191c590;
        Writer g_position = nullptr;

        void PositionHook(void* transform, const float* position) {
            if (reinterpret_cast<uintptr_t>(transform) == g_hero_transform) {
                alignas(16) float p[4];
                const bool read = memory::SafeRead(reinterpret_cast<uintptr_t>(position), p, sizeof(p));
                const bool boosted = read && Boost(p), shoved = read && Shoved(p);
                if (boosted || shoved) {
                    g_position(transform, p);
                    return;
                }
            }
            // steering a slide: the stick moves Spider-Man across the wall
            if (g_slide && slide::Posing() && reinterpret_cast<uintptr_t>(transform) == g_hero_transform) {
                static LARGE_INTEGER last{};
                LARGE_INTEGER now, frequency;
                QueryPerformanceCounter(&now);
                QueryPerformanceFrequency(&frequency);
                // several calls come in a frame: each takes the step for the time since the one before
                const float dt = last.QuadPart ? std::fmin(float(now.QuadPart - last.QuadPart) / float(frequency.QuadPart), 0.05f) : 0;
                const float stick = g_slide_stick;
                alignas(16) float p[4];
                float n[3] = { g_slide_normal[0], g_slide_normal[1], g_slide_normal[2] }, across[3];
                const float sky[3] = { 0, 1, 0 };
                Cross3(sky, n, across);
                if (memory::SafeRead(reinterpret_cast<uintptr_t>(position), p, sizeof(p))) {
                    bool changed = Paced(reinterpret_cast<uintptr_t>(transform), p[1]);
                    if (GetTickCount64() - g_slide_stick_at < 200 && Normalize(across)) {
                        last = now;
                        for (int i = 0; i < 3; ++i) p[i] += across[i] * stick * kSlideSteer * dt;
                        changed = true;
                    }
                    if (changed) { g_position(transform, p); return; }
                }
            }
            const ULONGLONG down_at = g_down_at;
            if (down_at && reinterpret_cast<uintptr_t>(transform) == g_hero_transform) {
                alignas(16) float p[4];
                const ULONGLONG age = GetTickCount64() - down_at;
                if (age < kDownGiveUp && memory::SafeRead(reinterpret_cast<uintptr_t>(position), p, sizeof(p)) && KeepOut(p, age)) {
                    g_position(transform, p);
                    return;
                }
            }
            g_position(transform, position);
        }

        void WriterHook(void* transform, const float* matrix) {
            if (reinterpret_cast<uintptr_t>(transform) == g_hero_transform) {
                alignas(16) float m[16];
                if (memory::SafeRead(reinterpret_cast<uintptr_t>(matrix), m, sizeof(m)) && Basis(m)) {
                    Paced(reinterpret_cast<uintptr_t>(transform), m[13]);
                    g_writer(transform, m);
                    return;
                }
            }
            g_writer(transform, matrix);
        }

        // ---- steering ----
        // exe+b7e920 turns the stick into a world direction relative to the camera, on the plane at right angles to an "up" it is given (8th argument). The wall run
        // (call site exe+b6f83e) gives none, so it gets the camera's level heading, and reads "into the wall" as up and "along the wall" as sideways. Here it is given
        // the wall's normal as up, and the answer (a direction on the wall) is put back into the form the wall run expects.
        constexpr uintptr_t kStickRva = 0xb7e920, kStickReturnRva = 0xb6f843;
        // The states that START a wall run (from a crawl, an animation entry) read the stick through the same function (exe+b608e2, shared by the wall run's entry states,
        // result kept at state+0x120): without the wall's normal, forward on a downward crawl started a run toward the sky (play test, 2026-11-27).
        constexpr uintptr_t kEntryReturnRva = 0xb608e7;
        float g_hold_normal[3]{};                  // the last wall normal seen on the body (a crawling body's up is the wall's normal)
        ULONGLONG g_hold_normal_at = 0;
        using Stick = float* (*)(float*, void*, void*, void*, uint64_t, uint64_t, uint64_t, const float*, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
        Stick g_stick = nullptr;

        float g_wanted[3]{};                       // where the stick points on the wall (the solver's thread)
        std::atomic<ULONGLONG> g_wanted_at{ 0 };

        float* StickHook(float* out, void* hero, void* a3, void* a4, uint64_t a5, uint64_t a6, uint64_t a7, const float* up, uint64_t a9, uint64_t a10, uint64_t a11,
            uint64_t a12, uint64_t a13) {
            const uintptr_t state = g_wall_state;
            const uintptr_t from = scan::Rva(reinterpret_cast<uintptr_t>(_ReturnAddress()));
            float n[3]{};
            bool mine = (g_free || g_slide) && from == kStickReturnRva && !up && GetTickCount64() - g_wall_seen < 200
                && IsMoveState(state) && memory::SafeRead(state + kWallNormal, n, sizeof(n)) && std::fabs(Dot3(n, n) - 1) < 0.1f && Normalize(n);
            bool crawling = false;
            if ((g_free || g_slide) && from == kEntryReturnRva && !up) {
                // mid-transition the body is between poses: only a clearly sideways up counts, otherwise the last one from the moments before
                float body[3]{};
                const uintptr_t transform = HeroTransform();
                if (transform && memory::SafeRead(transform + 0x10, body, sizeof(body)) && std::fabs(body[1]) < 0.35f && Normalize(body)) {
                    std::memcpy(g_hold_normal, body, sizeof(body));
                    g_hold_normal_at = GetTickCount64();
                    crawling = true;
                }
                if (g_hold_normal_at && GetTickCount64() - g_hold_normal_at < 1500) { std::memcpy(n, g_hold_normal, sizeof(n)); mine = true; }
            }
            float level[3] = { n[0], 0, n[2] };
            if (!mine || !Normalize(level)) return g_stick(out, hero, a3, a4, a5, a6, a7, up, a9, a10, a11, a12, a13);
            alignas(16) float wall_up[4] = { n[0], n[1], n[2], 0 };
            float* result = g_stick(out, hero, a3, a4, a5, a6, a7, wall_up, a9, a10, a11, a12, a13);
            float d[3];
            if (!memory::SafeRead(reinterpret_cast<uintptr_t>(out), d, sizeof(d)) || !std::isfinite(d[0] + d[1] + d[2])) return result;
            float flat[3] = { d[0], d[1], d[2] };
            Flatten(flat, n);
            if (g_slide) {
                // the heading: straight down with the fixed lean; the stick's side goes to the position (PositionHook)
                const float world[3] = { 0, 1, 0 };
                float across[3];
                Cross3(world, level, across);
                if (!Normalize(across)) return result;
                // the mod's own pull downward (no input from the player) is read against the camera too: it must not steer
                g_slide_stick = slide::StickSupplied() ? 0.0f : std::fmax(-1.0f, std::fmin(1.0f, Dot3(d, across)));
                g_slide_stick_at = GetTickCount64();
                std::memcpy(g_slide_normal, n, sizeof(n));
                g_hero_transform = HeroTransform();
                const float lean = kSlideLean * SlideSide();
                float down[3] = { across[0] * lean, -1, across[2] * lean };
                Flatten(down, n);
                if (!Normalize(down)) return result;
                std::memcpy(g_wanted, down, sizeof(down));
                g_wanted_at = GetTickCount64();
                const float into[3] = { across[0] * lean + level[0], 0, across[2] * lean + level[2] };
                memory::SafeWrite(reinterpret_cast<uintptr_t>(out), into, sizeof(into));
                return result;
            }
            if (Normalize(flat)) {
                std::memcpy(g_wanted, flat, sizeof(flat));
                g_wanted_at = GetTickCount64();
                // The transition out of a crawl reads the stick once as it begins: a downward wish makes it the mod's (Basis). So does an upward one from a crawl
                // that faces down (pulling back): its turn animation is the swapped one too, and left to the game the body stayed facing down while the run was
                // meant to go up - running on air and then forced down again (play test, 2026-11-28).
                const uintptr_t transform = crawling && !g_down_at ? HeroTransform() : 0;
                float heading[3]{};
                if (transform && memory::SafeRead(transform + 0x20, heading, sizeof(heading)) && (flat[1] < -0.3f || (flat[1] > 0.3f && heading[1] < -0.5f))) {
                    Flatten(heading, n);
                    if (!Normalize(heading) || Dot3(heading, flat) < -0.5f) std::memcpy(heading, flat, sizeof(heading));
                    std::memcpy(g_down_normal, n, sizeof(g_down_normal));
                    std::memcpy(g_down_from, heading, sizeof(heading));
                    std::memcpy(g_down_to, flat, sizeof(flat));
                    if (!memory::SafeRead(transform + 0x30, g_down_at_pos, sizeof(g_down_at_pos))) g_down_at_pos[0] = 1e9f;
                    g_hero_transform = transform;
                    g_down_at = GetTickCount64();
                    g_down_began = g_down_at.load();
                }
            } else g_wanted_at = 0;                  // the stick is at rest
            // sideways on the wall, and up the wall
            const float world_up[3] = { 0, 1, 0 };
            float along[3];
            Cross3(world_up, level, along);
            const float side = Dot3(d, along), climb = d[1];
            const float intent[3] = { along[0] * side - level[0] * climb, 0, along[2] * side - level[2] * climb };
            memory::SafeWrite(reinterpret_cast<uintptr_t>(out), intent, sizeof(intent));
            return result;
        }

        // The 180-degree turnaround (in exe+b6f690): while the run is not steeply upward (state+0x1a0 < 0.65) the stick is compared with the run direction laid level; when
        // they oppose for 0.1 s the run brakes and pivots. Heading down, the level part of the direction is next to nothing, so it fired every few seconds (recording
        // of 2026-11-27: nine sudden stops, each ending in the opposite level direction). With the stick camera-relative it also fired on level and
        // climbing headings (second recording, same day: ten more, mode 4), so while steering is on the check is always shown a climb, which it skips.
        constexpr uintptr_t kSteeringRva = 0xb6f690;
        using Steering = void (*)(void*, float);
        Steering g_steering = nullptr;

        void SteeringHook(void* state, float dt) {
            const uintptr_t at = reinterpret_cast<uintptr_t>(state);
            float y = 0;
            if (!((g_free || g_slide) && IsMoveState(at) && memory::Read(at + kDirectionY, y) && y < 0.65f)) { g_steering(state, dt); return; }
            const float shown = 0.9f;
            memory::Write(at + kDirectionY, shown);
            g_steering(state, dt);
            float now = 0;
            if (memory::Read(at + kDirectionY, now) && now == shown) memory::Write(at + kDirectionY, y);
        }

        // The direction the run turns toward is NOT the stick function's answer: exe+b6b670(out, hero, wallNormal, stickAngle, indoor), called from the turning step
        // (exe+b6ae81), picks it from the camera and the stick's angle among up, level and down on the wall. While steering is on its answer is replaced with the
        // camera-relative one. The turning step also refuses a turn of nearly 180 degrees that would head lower (it waits for the pivot, which is off), so such a wish
        // is handed over as 100 degrees off the present heading, and the run comes round.
        constexpr uintptr_t kWantedRva = 0xb6b670, kWantedReturnRva = 0xb6ae81;
        using Wanted = float* (*)(float*, void*, const float*, float, uint64_t);
        Wanted g_choose = nullptr;

        float* WantedHook(float* out, void* hero, const float* normal, float angle, uint64_t indoor) {
            float* result = g_choose(out, hero, normal, angle, indoor);
            const uintptr_t state = g_wall_state;
            float n[3]{}, heading[3]{};
            if (!((g_free || g_slide) && scan::Rva(reinterpret_cast<uintptr_t>(_ReturnAddress())) == kWantedReturnRva && GetTickCount64() - g_wanted_at < 100 && IsMoveState(state)
                    && memory::SafeRead(reinterpret_cast<uintptr_t>(normal), n, sizeof(n)) && Normalize(n) && memory::SafeRead(state + kDirection, heading, sizeof(heading))))
                return result;
            float w[3] = { g_wanted[0], g_wanted[1], g_wanted[2] };
            Flatten(heading, n);
            if (!Normalize(heading)) return result;
            if (Dot3(w, heading) < -0.17f) {
                float side[3];
                Cross3(n, heading, side);
                const float turn = Dot3(w, side) >= 0 ? 1.0f : -1.0f;
                for (int i = 0; i < 3; ++i) w[i] = heading[i] * -0.17f + side[i] * 0.985f * turn;
            }
            memory::SafeWrite(reinterpret_cast<uintptr_t>(out), w, sizeof(w));
            return result;
        }

        // The push toward level: below a heading of 0.71 the turning step bends the run level by how little room the wall-run steering assistant reports; for a downward
        // heading that value comes from exe+88c0f0. A large answer leaves the heading alone.
        constexpr uintptr_t kRoomRva = 0x88c0f0, kRoomReturnRva = 0xb6b12b;
        using Room = float (*)(void*);
        Room g_room = nullptr;

        float RoomHook(void* assistant) {
            const float room = g_room(assistant);
            if (!(g_free || g_slide) || scan::Rva(reinterpret_cast<uintptr_t>(_ReturnAddress())) != kRoomReturnRva) return room;
            return 100.0f;
        }

        // A run that starts downward: the move state is entered heading up whatever the stick said (recording of 2026-11-27, seven starts from a downward crawl, all
        // straight up), and turning right round takes longer than the run lasts. So for its first moments a new run is headed where the stick points, if that is down.
        ULONGLONG g_entry_since = 0, g_entry_seen = 0;

        void HeadStart(uintptr_t state) {
            if (!(g_free || g_slide) || !IsMoveState(state)) return;
            const ULONGLONG now = GetTickCount64();
            if (now - g_entry_seen > 200) g_entry_since = now;
            g_entry_seen = now;
            if (now - g_entry_since > 120 || now - g_wanted_at > 600) return;
            float n[3]{}, w[3] = { g_wanted[0], g_wanted[1], g_wanted[2] };
            if (!memory::SafeRead(state + kWallNormal, n, sizeof(n)) || !Normalize(n)) return;
            Flatten(w, n);
            // downward always; upward only for a start the mod has taken over (pulling back from a crawl that faces down)
            const ULONGLONG began = g_down_began;
            if (!Normalize(w) || !(w[1] < -0.3f || (w[1] > 0.3f && began && now - began < kDownGiveUp))) return;
            memory::SafeWrite(state + kDirection, w, sizeof(w));
        }

        // A slide goes straight down from its first moment, whatever the run under it was doing (a slide may begin half way into a run, heading anywhere).
        void HeadDown(uintptr_t state) {
            float n[3]{};
            if (!g_slide || !slide::Posing() || !IsMoveState(state) || !memory::SafeRead(state + kWallNormal, n, sizeof(n)) || !Normalize(n)) return;
            float level[3] = { n[0], 0, n[2] }, across[3];
            const float sky[3] = { 0, 1, 0 };
            if (!Normalize(level)) return;
            Cross3(sky, level, across);
            if (!Normalize(across)) return;
            const float lean = kSlideLean * SlideSide();
            float down[3] = { across[0] * lean, -1, across[2] * lean };
            Flatten(down, n);
            if (!Normalize(down)) return;
            std::memcpy(g_slide_normal, n, sizeof(n));
            memory::SafeWrite(state + kDirection, down, sizeof(down));
        }

        void SolveHook(void* state, float dt) {
            HeadStart(reinterpret_cast<uintptr_t>(state));
            HeadDown(reinterpret_cast<uintptr_t>(state));
            g_solve(state, dt);
        }

        bool IsMoveState(uintptr_t state) {
            uintptr_t v = 0;
            return memory::Read(state, v) && v == scan::FromRva(kVtableRva);
        }

        // ---- a slide's animation: a run opens on one of several animation states (mode 1), picked from the way in, and some play the slide mirrored.
        // The game's own switch to the looping run (mode 2) is taken at once, so every slide plays the same one.
        constexpr uintptr_t kLoopRva = 0xb6dc30;
        constexpr unsigned kMode = 0x138, kAnim = 0x144;
        using LoopFn = void (*)(void*);
        LoopFn g_loop = nullptr;                                  // null: the function is not as expected

        void LoopAtOnce(void* state) {
            const uintptr_t at = reinterpret_cast<uintptr_t>(state);
            uint8_t mode = 0;
            uint32_t opening = 0;
            if (!g_loop || !slide::Posing() || !IsMoveState(at) || !memory::Read(at + kMode, mode) || mode != 1) return;
            memory::Read(at + kAnim, opening);
            g_loop(state);
            LOG("wall slide: opening animation %08x skipped", opening);
        }

        void WatchSide(uintptr_t state) {
            static ULONGLONG seen = 0, since = 0;
            static float coming = 0;                              // the other side, while the lean has not been there long enough
            const ULONGLONG now = GetTickCount64();
            const bool fresh = now - seen > 250;                  // a new run: its pose starts on its own side, nothing to change over
            seen = now;
            if (slide::Running()) {                               // the pose is the slide's side (from the crawl: always the same one)
                if (!slide::FromRun()) g_run_side = 1.0f;
                coming = 0;
                return;
            }
            float n[3]{}, d[3]{};
            if (!memory::SafeRead(state + kWallNormal, n, sizeof(n)) || !memory::SafeRead(state + kDirection, d, sizeof(d))) return;
            float level[3] = { n[0], 0, n[2] }, across[3];
            const float sky[3] = { 0, 1, 0 };
            if (!Normalize(level)) return;
            Cross3(sky, level, across);
            const float lean = Dot3(d, across);
            if (!(std::fabs(lean) > kRunLeans && std::fabs(lean) <= 1.01f)) { coming = 0; return; }
            const float side = lean > 0 ? 1.0f : -1.0f;
            if (side == g_run_side) { coming = 0; return; }
            if (fresh) { g_run_side = side; coming = 0; return; }
            if (coming != side) { coming = side; since = now; return; }
            if (now - since >= kSideTakes) { g_run_side = side; coming = 0; }
        }

        uintptr_t UpdateHook(void* state, void* b, void* c, void* d) {
            // jumping off in the middle of a slide: the state is left, and the update answers as the game's own does then
            if (slide::JumpMidSlide(reinterpret_cast<uintptr_t>(state))) return 1;
            LoopAtOnce(state);
            const uintptr_t result = g_update(state, b, c, d);
            const uintptr_t at = reinterpret_cast<uintptr_t>(state);
            if (IsMoveState(at)) { WatchSide(at); g_wall_state = at; g_wall_seen = GetTickCount64(); g_hero_transform = HeroTransform(); }
            return result;
        }

        // ---- the downward limit: HeroWallRunConfig.SteeringData.TurnMaxDown (stock 12 degrees outdoors, 30 indoors) raised to 90 while free running is on ----
        constexpr uintptr_t kConfigVtableRva = 0x3aad188, kSteeringVtableRva = 0x3aacd28;
        constexpr unsigned kSteeringAt = 0x30, kHeightAt = 0xf8, kDownAt[2] = { 0x58, 0xa0 };
        struct Config { uintptr_t at; float stock[2]; bool raised; float speed[2]; bool slowed; };
        std::vector<Config> g_configs;                            // the limits thread only

        bool ConfigThere(uintptr_t c) {
            uintptr_t outer = 0, steering = 0;
            float down = 0, height = 0;
            return memory::Read(c, outer) && outer == scan::FromRva(kConfigVtableRva) && memory::Read(c + kSteeringAt, steering) && steering == scan::FromRva(kSteeringVtableRva)
                && memory::Read(c + kDownAt[0], down) && down >= 0 && down <= 90 && memory::Read(c + kHeightAt, height) && height > 0 && height < 1000;
        }

        // found by the two type tables, so that a mod's changed wall-run values do not hide the config
        void FindConfigs() {
            static std::vector<unsigned char> buffer(1 << 20);
            const uintptr_t table = scan::FromRva(kConfigVtableRva);
            MEMORY_BASIC_INFORMATION info{}, own{};
            VirtualQuery(buffer.data(), &own, sizeof(own));
            for (uintptr_t at = 0x10000; VirtualQuery(reinterpret_cast<void*>(at), &info, sizeof(info)) == sizeof(info); at = uintptr_t(info.BaseAddress) + info.RegionSize) {
                if (info.State != MEM_COMMIT || info.Type != MEM_PRIVATE || info.Protect != PAGE_READWRITE || info.AllocationBase == own.AllocationBase) continue;
                const uintptr_t from = uintptr_t(info.BaseAddress);
                for (size_t done = 0; done < info.RegionSize; done += buffer.size() - 64) {
                    const size_t n = std::min(buffer.size(), size_t(info.RegionSize - done));
                    if (memory::SafeRead(from + done, buffer.data(), n))
                        for (size_t i = 0; i + sizeof(table) <= n; i += 8) {
                            if (std::memcmp(buffer.data() + i, &table, sizeof(table)) != 0) continue;
                            const uintptr_t c = from + done + i;
                            bool known = false;
                            for (const Config& k : g_configs) known = known || k.at == c;
                            if (!known && ConfigThere(c)) { g_configs.push_back({ c, {}, false, {}, false }); LOG("wall run: config at %llx", (unsigned long long)c); }
                        }
                    if (n < buffer.size()) break;
                }
            }
        }

        DWORD WINAPI Limits(void*) {
            ULONGLONG searched = 0;
            for (;;) {
                Sleep(10);                  // often: a slide's animation has to be in place before its run starts
                const bool asked = slide::Update(), sliding = slide::Running();
                // the animation first: a turned body or a downward run without it looks wrong, so they start after it and stop before it
                if ((!g_wanted_free || sliding) && g_free.exchange(false)) { g_down_at = 0; g_down_began = 0; Sleep(sliding ? 0 : 100); }
                // the animations and the wall-run settings load with the hero: no memory searches without one (the main menu, loading screens)
                const bool hero = HeroTransform() != 0;
                const bool swapped = clips::Update(sliding ? clips::kSlide : g_wanted_free ? clips::kClimb : clips::kStock, hero);
                // The slide's steering outlasts the button for as long as the pose does: with every steering off in between, the game bent the downward run level
                // and Spider-Man shot sideways (about 17 m/s for 0.15 s, recording of 2026-11-28).
                g_slide = (asked || slide::Posing()) && swapped;
                slide::Armed(asked && swapped);
                {   // how fast each slide really went, for the speed setting
                    static ULONGLONG began = 0;
                    static float from = 0;
                    float height = 0;
                    const uintptr_t transform = HeroTransform();
                    if (transform && memory::SafeRead(transform + 0x34, &height, sizeof(height))) {
                        if (g_slide && !began) { began = GetTickCount64(); from = height; }
                        else if (!g_slide && began) {
                            const float seconds = float(GetTickCount64() - began) / 1000;
                            if (seconds > 0.5f) LOG("wall slide: %.1f m/s down over %.1f s (speed setting x%.2f)", (from - height) / seconds, seconds, g_slide_rate.load());
                            began = 0;
                        }
                    }
                }
                const bool free_now = swapped && !sliding;
                if (g_free.exchange(free_now) != free_now) LOG("wall run: every-direction running %s", free_now ? "on" : "off");
                const bool want = free_now || g_slide, slow = g_slide;
                for (size_t i = g_configs.size(); i-- > 0;)
                    if (!ConfigThere(g_configs[i].at)) g_configs.erase(g_configs.begin() + i);      // unloaded: its memory is someone else's now
                // the config loads with the hero; look until it turns up
                if (want && hero && g_configs.empty() && (!searched || GetTickCount64() - searched >= 10000)) { FindConfigs(); searched = GetTickCount64(); }
                for (Config& c : g_configs) {
                    // the run's two speeds (+0x50, +0x54), lowered while sliding
                    if (slow && !c.slowed && memory::Read(c.at + 0x50, c.speed[0]) && memory::Read(c.at + 0x54, c.speed[1])) {
                        for (int n = 0; n < 2; ++n) memory::Write(c.at + 0x50 + 4 * n, kSlideSpeed);
                        c.slowed = true;
                    } else if (!slow && c.slowed) {
                        for (int n = 0; n < 2; ++n) memory::Write(c.at + 0x50 + 4 * n, c.speed[n]);
                        c.slowed = false;
                    }
                    if (want && !c.raised) {
                        if (!memory::Read(c.at + kDownAt[0], c.stock[0]) || !memory::Read(c.at + kDownAt[1], c.stock[1])) continue;
                        for (unsigned o : kDownAt) memory::Write(c.at + o, 90.0f);
                        c.raised = true;
                        LOG("wall run: downward limit raised (was %.0f / %.0f degrees)", c.stock[0], c.stock[1]);
                    } else if (!want && c.raised) {
                        for (int n = 0; n < 2; ++n) memory::Write(c.at + kDownAt[n], c.stock[n]);
                        c.raised = false;
                        LOG("wall run: downward limit back to the game's");
                    }
                }
            }
        }

        bool Hook(uintptr_t rva, const unsigned char* bytes, size_t size, void* detour, void** original) {
            unsigned char actual[16]{};
            void* at = reinterpret_cast<void*>(scan::FromRva(rva));
            if (!memory::SafeRead(scan::FromRva(rva), actual, size) || std::memcmp(actual, bytes, size) != 0) { LOG("wall run: unexpected code at exe+%llx", (unsigned long long)rva); return false; }
            return MH_CreateHook(at, detour, original) == MH_OK && MH_EnableHook(at) == MH_OK;
        }
    }

    bool WallInfo(float normal[3], bool& climbing) {
        float n[3]{}, d[3]{};
        climbing = false;
        const uintptr_t state = g_wall_state;
        if (GetTickCount64() - g_wall_seen < 150 && IsMoveState(state) && memory::SafeRead(state + kWallNormal, n, sizeof(n)) && Normalize(n)) {
            climbing = memory::SafeRead(state + kDirection, d, sizeof(d)) && d[1] > 0.5f;
        } else {
            // crawling, the body's up is the wall's normal; perched on the wall (or standing on it) the body is upright and "forward" points out of it
            const uintptr_t transform = HeroTransform();
            if (!transform || !memory::SafeRead(transform + 0x10, n, sizeof(n))) return false;
            if (std::fabs(n[1]) > 0.5f && (!memory::SafeRead(transform + 0x20, n, sizeof(n)) || std::fabs(n[1]) > 0.5f)) return false;
            if (!Normalize(n)) return false;
        }
        std::memcpy(normal, n, sizeof(n));
        return true;
    }

    bool PushTimes(unsigned long long& begins, float& seconds) {
        begins = g_shove.at;
        seconds = g_shove.seconds;
        return begins != 0;
    }

    void SetSlideRate(float rate) { g_slide_rate = rate; }

    void Push(const float normal[3], float out, float up, float seconds, float delay) {
        float n[3] = { normal[0], 0, normal[2] };
        if (!Normalize(n)) return;
        g_hero_transform = HeroTransform();
        std::memcpy(g_shove.n, n, sizeof(n));
        g_shove.out = out;
        g_shove.up = up;
        g_shove.seconds = seconds;
        g_shoved = 0;
        g_shove.at = GetTickCount64() + ULONGLONG(delay * 1000);
    }

    float Pushed() { return g_shoved; }

    // The stick function is hooked apart from the rest, once Spider-Man is in the world, and on top of another script's hook if there is one. Web Throw
    // (LasVo's script, "WebUpSelection") hooks it at start-up and installs nothing if it finds the function changed; hooked here at start-up, one of the
    // two mods always lost (user report, 2026-11-29). Its hook looks only at the arguments, which are all passed through.
    bool InstallStick() {
        const unsigned char stick[] = { 0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7c, 0x24, 0x20, 0x55 };
        const uintptr_t address = scan::FromRva(kStickRva);
        unsigned char actual[sizeof(stick)]{};
        if (!memory::SafeRead(address, actual, sizeof(actual))) return false;
        const bool chained = actual[0] == 0xe9;                     // a jump another script's hook put there
        if (!chained && std::memcmp(actual, stick, sizeof(stick)) != 0) return false;
        void* at = reinterpret_cast<void*>(address);
        if (MH_CreateHook(at, reinterpret_cast<void*>(&StickHook), reinterpret_cast<void**>(&g_stick)) != MH_OK || MH_EnableHook(at) != MH_OK) return false;
        if (chained) LOG("wall run: the stick function carries another script's hook; chained on top");
        return true;
    }

    bool Install() {
        const unsigned char update[] = { 0x48, 0x8b, 0xc4, 0x55, 0x53, 0x56, 0x57, 0x41, 0x55 };
        const unsigned char solve[] = { 0x48, 0x8b, 0xc4, 0xf3, 0x0f, 0x11, 0x48, 0x10, 0x55, 0x53, 0x56, 0x48, 0x8d, 0xa8 };
        const unsigned char writer[] = { 0x48, 0x8b, 0xc4, 0x53, 0x48, 0x81, 0xec, 0x20, 0x01, 0x00, 0x00 };
        const unsigned char rotate[] = { 0x40, 0x53, 0x48, 0x81, 0xec, 0x80, 0x00, 0x00, 0x00, 0xf3, 0x0f };
        const unsigned char steering[] = { 0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x08, 0x48, 0x89, 0x70, 0x10, 0x48, 0x89, 0x78, 0x18, 0x4c };
        const unsigned char wanted[] = { 0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x08, 0x48, 0x89, 0x70, 0x10, 0x48, 0x89, 0x78, 0x18, 0x4c };
        const unsigned char room[] = { 0xf3, 0x0f, 0x10, 0x81, 0x70, 0x03, 0x00, 0x00, 0xc3 };
        const unsigned char position[] = { 0x0f, 0x10, 0x51, 0x30, 0x4c, 0x8b, 0xc1, 0x8b, 0x02 };
        // check everything first: a body turned without the rest, or the other way round, is worse than stock
        struct Site { uintptr_t rva; const unsigned char* bytes; size_t size; void* detour; void** original; };
        const Site sites[] = {
            { kWriteRva, writer, sizeof(writer), reinterpret_cast<void*>(&WriterHook), reinterpret_cast<void**>(&g_writer) },
            { kRotateRva, rotate, sizeof(rotate), reinterpret_cast<void*>(&RotateHook), reinterpret_cast<void**>(&g_rotate) },
            { kUpdateRva, update, sizeof(update), reinterpret_cast<void*>(&UpdateHook), reinterpret_cast<void**>(&g_update) },
            { kSolveRva, solve, sizeof(solve), reinterpret_cast<void*>(&SolveHook), reinterpret_cast<void**>(&g_solve) },
            { kSteeringRva, steering, sizeof(steering), reinterpret_cast<void*>(&SteeringHook), reinterpret_cast<void**>(&g_steering) },
            { kWantedRva, wanted, sizeof(wanted), reinterpret_cast<void*>(&WantedHook), reinterpret_cast<void**>(&g_choose) },
            { kRoomRva, room, sizeof(room), reinterpret_cast<void*>(&RoomHook), reinterpret_cast<void**>(&g_room) },
            { kPositionRva, position, sizeof(position), reinterpret_cast<void*>(&PositionHook), reinterpret_cast<void**>(&g_position) },
        };
        for (const Site& s : sites) {
            unsigned char actual[16]{};
            if (!memory::SafeRead(scan::FromRva(s.rva), actual, s.size) || std::memcmp(actual, s.bytes, s.size) != 0) { LOG("wall run: unexpected code at exe+%llx", (unsigned long long)s.rva); return false; }
        }
        for (const Site& s : sites)
            if (!Hook(s.rva, s.bytes, s.size, s.detour, s.original)) return false;
        const unsigned char loop[] = { 0xc6, 0x81, 0x74, 0x01, 0x00, 0x00, 0x01, 0xb2, 0x02 };
        unsigned char found[sizeof(loop)]{};
        if (memory::SafeRead(scan::FromRva(kLoopRva), found, sizeof(found)) && std::memcmp(found, loop, sizeof(loop)) == 0)
            g_loop = reinterpret_cast<LoopFn>(scan::FromRva(kLoopRva));
        else
            LOG("wall run: unexpected code at exe+%llx, slides keep their opening animation", (unsigned long long)kLoopRva);
        CloseHandle(CreateThread(nullptr, 0, &Limits, nullptr, 0, nullptr));
        return true;
    }

    void SetFree(bool on) {
        g_wanted_free = on;
    }

    bool StartingDown() {
        const ULONGLONG began = g_down_began;
        return began && GetTickCount64() - began < 1200;
    }
}
