#include "flight.h"

#include <algorithm>
#include <cmath>

namespace flight {
    V operator+(V a, V b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
    V operator-(V a, V b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
    V operator*(V a, float s) { return { a.x * s, a.y * s, a.z * s }; }
    float Dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    V Cross(V a, V b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
    V Norm(V a) { const float l = std::sqrt(Dot(a, a)); return l > 1e-5f ? a * (1 / l) : a; }

    namespace {
        constexpr float kPi = 3.14159265f, kRad = kPi / 180;

        float Clamp01(float x) { return std::clamp(x, 0.0f, 1.0f); }
        float Smooth(float t) { return t * t * (3 - 2 * t); }
        float Smoother(float t) { return t * t * t * (t * (t * 6 - 15) + 10); }

        // Falls to the target, then bounces twice, smaller each time.
        float Bounce(float t) {
            const float n = 7.5625f, d = 2.75f;
            if (t < 1 / d) return n * t * t;
            if (t < 2 / d) { t -= 1.5f / d; return n * t * t + 0.75f; }
            if (t < 2.5f / d) { t -= 2.25f / d; return n * t * t + 0.9375f; }
            t -= 2.625f / d; return n * t * t + 0.984375f;
        }

        // The takeoff curves: 0 -> 1.
        float Takeoff(int style, float t) {
            switch (style) {
            case kLinear: return t;
            case kSlingshot: {                       // pulls in toward Spider-Man first, then lets fly
                const float s = 1.9f;
                return t * t * ((s + 1) * t - s);
            }
            case kRubberBand: {                      // flies past the top and settles back
                const float s = 2.2f, u = t - 1;
                return u * u * ((s + 1) * u + s) + 1;
            }
            case kBungee: return Bounce(t);
            case kWarp: return t >= 1 ? 1.0f : (std::pow(2.0f, 9 * t) - 1) / (std::pow(2.0f, 9.0f) - 1);
            case kSatellite: {                       // four quick zoom steps with a hold on each, like imagery loading in
                const float x = t * 4;
                const float i = std::min(std::floor(x), 3.0f);
                return (i + Smooth(Clamp01((x - i) / 0.45f))) / 4;
            }
            case kLaunchArc: return Smooth(t);
            default: return Smooth(t);
            }
        }

        // The camera basis for a heading change, pitch and extra roll, relative to the remembered view; `h` (0..1) fades the remembered view's own roll out.
        View Basis(const View& saved, float yaw_delta, float pitch, float extra_roll, float h) {
            const float yaw = std::atan2(saved.forward.x, saved.forward.z) + yaw_delta;
            const V f{ std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw) };
            // A level "right" for the saved heading, turned along with the heading.
            V level0 = Norm(Cross({ 0, 1, 0 }, saved.forward));
            if (Dot(level0, saved.right) < 0) level0 = level0 * -1.0f;
            const float c = std::cos(yaw_delta), s = std::sin(yaw_delta);
            V r{ level0.x * c + level0.z * s, 0, -level0.x * s + level0.z * c };
            r = Norm(r - f * Dot(r, f));
            const float hand = Dot(Cross(saved.forward, saved.right), saved.up) >= 0 ? 1.0f : -1.0f;
            const V u = Norm(Cross(f, r)) * hand;
            const V up_level0 = Norm(Cross(saved.forward, level0)) * hand;
            const float roll0 = std::atan2(Dot(saved.right, up_level0), Dot(saved.right, level0));
            const float roll = roll0 * (1 - Clamp01(h)) + extra_roll;
            return { r * std::cos(roll) + u * std::sin(roll), u * std::cos(roll) - r * std::sin(roll), f };
        }

        // The SWITCH path. Swing: from the player's view to kSwitchNear straight overhead. Then four viewpoints, each farther out, each drifting outward a little;
        // the last one arrives exactly at the top distance.
        Pose Switch(const Params& p, const View& saved, V pivot, float t, float orbit) {
            const float lift = Smoother(Clamp01(t / kSwitchLiftEnd));
            const float top = std::max(p.top_distance, kSwitchNear * 2);
            float distance;
            if (t < kSwitchLiftEnd) {
                distance = kPivotDistance * std::pow(kSwitchNear / kPivotDistance, lift);
            } else {
                int level = 0;
                while (level < kSwitchCutCount && t >= kSwitchCuts[level]) ++level;
                const float from = level == 0 ? kSwitchLiftEnd : kSwitchCuts[level - 1];
                const float to = level == kSwitchCutCount ? 1.0f : kSwitchCuts[level];
                const float u = Clamp01((t - from) / (to - from));
                const float base = kSwitchNear * std::pow(top / kSwitchNear, float(level) / kSwitchCutCount);
                distance = level == kSwitchCutCount ? top * (0.87f + 0.13f * Smooth(u)) : base * (1 + 0.15f * Smooth(u));
            }
            const float pitch0 = std::asin(std::clamp(saved.forward.y, -1.0f, 1.0f));
            const float pitch = pitch0 + (-89.0f * kRad - pitch0) * lift;
            const View view = Basis(saved, (kSwitchSpin * lift + orbit * lift) * kRad, pitch, 0, lift);
            return { view, pivot - view.forward * distance };
        }
    }

    Fx Effect(const Params& p, float t, bool rising) {
        if (p.style != kSwitch) return { 0, 0 };
        t = Clamp01(t);
        const float seconds = std::max(0.05f, rising ? p.rise_seconds : p.land_seconds);
        float flash = 0, kick = 0;
        for (const float cut : kSwitchCuts) {
            const float since = (rising ? t - cut : cut - t) * seconds;     // seconds since this jump (negative: still to come)
            // an eased build-up before the jump, brightest as the new viewpoint appears, then easing away
            const float f = since < 0 ? Clamp01(1 + since / 0.28f) : Clamp01(1 - since / 0.50f);
            flash = std::max(flash, Smooth(f));
            const float k = since < 0 ? Clamp01(1 + since / 0.42f) : Clamp01(1 - since / 0.75f);
            kick = std::max(kick, Smooth(k));
        }
        // a steady blur while the switch is under way, none at either end
        const float envelope = Smooth(Clamp01((t - 0.10f) / 0.18f)) * Smooth(Clamp01((1.0f - t) / 0.10f));
        return { std::max(0.7f * envelope, kick * Smooth(Clamp01((1.0f - t) / 0.06f)) * Smooth(Clamp01(t / 0.10f))), flash * Smooth(Clamp01((1.0f - t) / 0.04f)) };
    }

    float Height(const Params& p, float t, bool rising) {
        t = Clamp01(t);
        if (t <= 0) return 0;
        if (t >= 1) return 1;
        if (p.style == kSwitch) return Smooth(t);
        if (rising) return Takeoff(p.style, t);
        const float u = 1 - t;                       // how far into the landing
        switch (p.landing) {
        case kGentle: return 1 - Smoother(u);
        case kDiveBomb: return 1 - u * u * u;        // hangs, then drops faster and faster
        case kFeather: return t * t * t;             // drops quickly, then floats the last stretch
        case kLandingBounce: return 1 - Bounce(u);
        default: return Takeoff(p.style, t);         // mirror: the takeoff played backwards
        }
    }

    Pose Evaluate(const Params& p, const View& saved, V game_position, float t, bool rising, float orbit, float clock) {
        t = Clamp01(t);
        const V pivot = game_position + saved.forward * kPivotDistance;
        if (t <= 0) return { saved, game_position };

        if (p.style == kSwitch) return Switch(p, saved, pivot, t, orbit);

        const float h = Height(p, t, rising);
        // The launch arc climbs before it tips over: the tilt lags behind the height.
        const float tilt = (p.style == kLaunchArc && (rising || p.landing == kMirror)) ? Clamp01(h * h) : Clamp01(h);
        const float swing = Smooth(t);

        const float pitch0 = std::asin(std::clamp(saved.forward.y, -1.0f, 1.0f));
        const float yaw_delta = (p.turns * 360.0f * swing + p.arc_degrees * std::sin(kPi * t) + orbit * Clamp01(h)) * kRad;
        const float pitch = std::clamp(pitch0 + (p.top_pitch * kRad - pitch0) * tilt, -89.0f * kRad, 89.0f * kRad);

        float roll = 0;
        if (p.roll == kBank) roll += 28 * kRad * std::sin(kPi * t);
        else if (p.roll == kBarrel) roll += 2 * kPi * Smooth(t);
        if (p.wind > 0) {                            // gusts: two uneven oscillations, stronger the higher the camera is
            const float amp = p.wind * Clamp01(h);
            roll += amp * 1.6f * kRad * (std::sin(clock * 2.3f) + 0.6f * std::sin(clock * 5.1f + 1.3f));
        }
        const View view = Basis(saved, yaw_delta, pitch, roll, h);
        const V f = view.forward, right = view.right, up = view.up;

        // Even zoom speed on a logarithmic scale; an overshoot below 0 pulls the camera closer than it started.
        const float distance = std::max(1.8f, kPivotDistance * std::pow(p.top_distance / kPivotDistance, h));
        V position = pivot - f * distance;
        if (p.wind > 0) {
            const float amp = p.wind * Clamp01(h) * distance * 0.006f;
            position = position + right * (amp * std::sin(clock * 1.7f + 0.4f)) + up * (amp * 0.7f * std::sin(clock * 2.9f));
        }
        return { { right, up, f }, position };
    }
}
