// quat.h: blending between two orientations. A basis is three rows of three (right, up, forward), as the game's transforms hold it; a quaternion is w, x, y, z.
// From Wall Slingshot's flight (verified in game, 2026-11-30); shared since Aimed Webs 2.0.0.
#pragma once

#include <cmath>
#include <cstring>

namespace quat {
    inline void FromRows(const float* r, float* q) {
        const float trace = r[0] + r[4] + r[8];
        if (trace > 0) {
            const float s = std::sqrt(trace + 1) * 2;
            q[0] = s / 4; q[1] = (r[7] - r[5]) / s; q[2] = (r[2] - r[6]) / s; q[3] = (r[3] - r[1]) / s;
            return;
        }
        const int i = r[0] > r[4] ? (r[0] > r[8] ? 0 : 2) : (r[4] > r[8] ? 1 : 2), j = (i + 1) % 3, k = (i + 2) % 3;
        const float s = std::sqrt(std::fmax(1 + r[4 * i] - r[4 * j] - r[4 * k], 1e-8f)) * 2;
        q[0] = (r[3 * k + j] - r[3 * j + k]) / s;
        q[1 + i] = s / 4;
        q[1 + j] = (r[3 * j + i] + r[3 * i + j]) / s;
        q[1 + k] = (r[3 * k + i] + r[3 * i + k]) / s;
    }

    inline void ToRows(const float* q, float* r) {
        const float w = q[0], x = q[1], y = q[2], z = q[3];
        const float out[9] = { 1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y), 2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x),
            2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y) };
        std::memcpy(r, out, sizeof(out));
    }

    // rows turned `share` (0..1) of the way to `target`, along the shortest arc. false: not usable, rows untouched.
    inline bool Toward(float* rows, const float* target, float share) {
        float a[4], b[4];
        FromRows(rows, a);
        FromRows(target, b);
        float dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
        if (dot < 0) { dot = -dot; for (float& v : b) v = -v; }
        float from = 1 - share, to = share;
        if (dot < 0.9995f) {
            const float angle = std::acos(dot), s = std::sin(angle);
            from = std::sin((1 - share) * angle) / s;
            to = std::sin(share * angle) / s;
        }
        float q[4], length = 0;
        for (int i = 0; i < 4; ++i) { q[i] = a[i] * from + b[i] * to; length += q[i] * q[i]; }
        if (!(length > 0.01f)) return false;
        for (float& v : q) v /= std::sqrt(length);
        ToRows(q, rows);
        return true;
    }
}
