// tilt.cpp: the body lies along the line of a web zip, through the pull and the flight after it.
//
// Rotation only, on its way into the hero's transform through the game's two writers (exe+191c340 the whole matrix, exe+191c1d0 the rotation): the
// movement and the camera stay the game's [verified 2026-12-22]. Taking over the movement as well was tried and left the camera behind.
#include "util.h"

#include "quat.h"

#include <atomic>

namespace aimed::tilt {
    namespace {
        constexpr float kIn = 0.12f, kOut = 0.35f;         // seconds to turn onto the line, and back to the game's pose
        constexpr float kMaxPitch = 80.0f;                 // degrees; steeper than this the heading is lost
        constexpr double kPull = 0.35;                     // seconds held from the start; the pull lasts about 0.23 s, then Hold extends it

        using Writer = void (*)(void*, const float*);
        Writer g_matrix = nullptr, g_rotation = nullptr;
        std::atomic<uintptr_t> g_transform{ 0 };           // the transform to turn; 0 = nothing to do
        SRWLOCK g_lock = SRWLOCK_INIT;                     // guards g_pose
        // A zip that follows another goes on from the pose of that moment (line and share), so there is no snap between them.
        struct Pose { double began = 0, end = 0; float line[3]{}, from_line[3]{}, from_share = 0; } g_pose;

        float Smooth(float t) { t = std::fmax(0.0f, std::fmin(1.0f, t)); return t * t * t * (t * (t * 6 - 15) + 10); }

        // g_lock held. How much of the line's pose applies now, and the line itself.
        float Now(double t, float line[3]) {
            const Pose& p = g_pose;
            if (p.began <= 0) return 0;
            const float in = Smooth(float(t - p.began) / kIn);
            for (int i = 0; i < 3; ++i) line[i] = p.from_share > 0 ? p.from_line[i] + (p.line[i] - p.from_line[i]) * in : p.line[i];
            const float length = Length(line);
            if (!(length > 1e-3f)) std::memcpy(line, p.line, 12);
            else for (int i = 0; i < 3; ++i) line[i] /= length;
            const float share = p.from_share + (1 - p.from_share) * in;
            return t < p.end ? share : share * (1 - Smooth(float(t - p.end) / kOut));
        }

        // rows: the game's basis about to be written (right, up, forward). true: changed.
        bool Turn(float* rows) {
            float f[3], share;
            const double t = Seconds();
            AcquireSRWLockExclusive(&g_lock);
            share = Now(t, f);
            if (g_pose.began > 0 && t > g_pose.end + kOut) { g_pose = {}; g_transform = 0; }
            ReleaseSRWLockExclusive(&g_lock);
            if (!(share > 0.001f)) return false;
            static const float kCap = std::sin(kMaxPitch / 57.2957795f), kFlat = std::cos(kMaxPitch / 57.2957795f);
            if (std::fabs(f[1]) > kCap) {
                const float flat = std::sqrt(f[0] * f[0] + f[2] * f[2]);
                if (!(flat > 1e-3f)) return false;
                f[0] = f[0] / flat * kFlat; f[2] = f[2] / flat * kFlat; f[1] = f[1] > 0 ? kCap : -kCap;
            }
            float up[3] = { -f[1] * f[0], 1 - f[1] * f[1], -f[1] * f[2] };   // world up without its part along the line
            const float length = Length(up);
            if (!(length > 1e-3f)) return false;
            for (float& v : up) v /= length;
            const float target[9] = { up[1] * f[2] - up[2] * f[1], up[2] * f[0] - up[0] * f[2], up[0] * f[1] - up[1] * f[0], up[0], up[1], up[2], f[0], f[1], f[2] };
            return quat::Toward(rows, target, share);
        }

        // The climb's turn first, then a web zip's (climb.cpp shares these hooks: MinHook takes one per function and DLL).
        bool TurnAny(uintptr_t transform, uintptr_t ours, float* rows) {
            const bool climbing = climb::Turn(transform, rows), zipping = transform == ours && Turn(rows);
            return climbing || zipping;
        }

        void MatrixHook(void* transform, const float* matrix) {
            const uintptr_t ours = g_transform.load(std::memory_order_relaxed);
            alignas(16) float m[16];
            const uintptr_t at = reinterpret_cast<uintptr_t>(transform);
            if ((ours == at || climb::Wants(at)) && at && memory::SafeRead(reinterpret_cast<uintptr_t>(matrix), m, sizeof(m))) {
                float r[9] = { m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10] };
                if (TurnAny(at, ours, r)) {
                    for (int row = 0; row < 3; ++row) std::memcpy(m + 4 * row, r + 3 * row, 12);
                    g_matrix(transform, m);
                    return;
                }
            }
            g_matrix(transform, matrix);
        }

        void RotationHook(void* transform, const float* rows) {
            const uintptr_t ours = g_transform.load(std::memory_order_relaxed);
            float r[9];
            const uintptr_t at = reinterpret_cast<uintptr_t>(transform);
            if ((ours == at || climb::Wants(at)) && at && memory::SafeRead(reinterpret_cast<uintptr_t>(rows), r, sizeof(r)) && TurnAny(at, ours, r)) {
                alignas(16) const float out[12] = { r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7], r[8], 0, 0, 0 };
                g_rotation(transform, out);
                return;
            }
            g_rotation(transform, rows);
        }
    }

    void Begin(const float line[3]) {
        if (!g_matrix || !g_rotation) return;
        const double t = Seconds();
        AcquireSRWLockExclusive(&g_lock);
        Pose next;
        next.from_share = Now(t, next.from_line);
        next.began = t; next.end = t + kPull;
        std::memcpy(next.line, line, 12);
        g_pose = next;
        g_transform = HeroTransform();
        ReleaseSRWLockExclusive(&g_lock);
    }

    void Hold(double seconds) {
        AcquireSRWLockExclusive(&g_lock);
        if (g_pose.began > 0) g_pose.end = Seconds() + seconds;
        ReleaseSRWLockExclusive(&g_lock);
    }

    void End() {
        if (!g_transform.load(std::memory_order_relaxed)) return;
        const double t = Seconds();
        AcquireSRWLockExclusive(&g_lock);
        if (g_pose.began > 0 && t > g_pose.began + kPull && t < g_pose.end) g_pose.end = t;   // not during the pull itself
        ReleaseSRWLockExclusive(&g_lock);
    }

    bool Install() {
        constexpr unsigned char kMatrixBytes[] = { 0x48, 0x8b, 0xc4, 0x53, 0x48, 0x81, 0xec, 0x20, 0x01 };
        constexpr unsigned char kRotationBytes[] = { 0x40, 0x53, 0x48, 0x81, 0xec, 0x80, 0x00, 0x00, 0x00 };
        const bool a = Hook(0x191c340, kMatrixBytes, &MatrixHook, &g_matrix, "the transform writer");
        const bool b = Hook(0x191c1d0, kRotationBytes, &RotationHook, &g_rotation, "the rotation writer");
        return a && b;
    }
}
