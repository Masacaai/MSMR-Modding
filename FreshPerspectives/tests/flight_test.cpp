// Offline checks of the flight math (no game): ends exact, camera basis orthonormal everywhere, no jumps, flourishes finish upright. Also writes the height curves as CSV.
#include "../src/flight.h"
#include "../src/idlecam.h"

#include <cmath>
#include <cstdio>

using namespace flight;

static int g_fail = 0, g_checks = 0;
#define CHECK(c, ...) do { ++g_checks; if (!(c)) { if (++g_fail <= 40) { printf("FAIL: " __VA_ARGS__); printf("\n"); } } } while (0)

static float Len(V a) { return std::sqrt(Dot(a, a)); }
static float Dist(V a, V b) { return Len(a - b); }

static View MakeView(float yaw, float pitch, float roll) {
    const float y = yaw * 0.0174533f, p = pitch * 0.0174533f, r = roll * 0.0174533f;
    const V f{ std::cos(p) * std::sin(y), std::sin(p), std::cos(p) * std::cos(y) };
    const V right0 = Norm(Cross({ 0, 1, 0 }, f));
    const V up0 = Norm(Cross(f, right0));
    return { right0 * std::cos(r) + up0 * std::sin(r), up0 * std::cos(r) - right0 * std::sin(r), f };
}

int main(int argc, char** argv) {
    const View views[] = { MakeView(0, 0, 0), MakeView(174, -31, 0), MakeView(-135, -5, 2), MakeView(90, 25, -3), MakeView(-20, -70, 0) };
    const V at{ 120, 40, -300 };
    const float tops[] = { -89, -82, -55, -24 };
    const float dists[] = { 35, 90, 220, 400, 750 };
    const int turns[] = { 0, 1, 2, -1 };
    const float arcs[] = { 0, -35, 90 };
    for (int style = 0; style < kStyleCount; ++style)
        for (int landing = 0; landing < kLandingCount; ++landing)
            for (int roll = 0; roll < kRollCount; ++roll)
                for (int rising = 0; rising < 2; ++rising) {
                    Params p;
                    p.style = style; p.landing = landing; p.roll = roll;
                    CHECK(std::fabs(Height(p, 0, rising)) < 1e-5f, "height(0) style %d landing %d", style, landing);
                    CHECK(std::fabs(Height(p, 1, rising) - 1) < 1e-5f, "height(1) style %d landing %d", style, landing);
                    float prev = 0;
                    for (int i = 0; i <= 2000; ++i) {
                        const float t = i / 2000.0f, h = Height(p, t, rising);
                        CHECK(h > -0.2f && h < 1.2f, "height out of range %f style %d landing %d t %f", h, style, landing, t);
                        if (i) CHECK(std::fabs(h - prev) < 0.02f, "height jump %f style %d landing %d rising %d t %f", h - prev, style, landing, rising, t);
                        prev = h;
                    }
                    for (const View& v : views)
                        for (int variant = 0; variant < 4 * 3; ++variant) {
                            p.turns = turns[variant % 4];
                            p.arc_degrees = arcs[variant % 3];
                            p.top_pitch = tops[(variant + style) % 4];
                            p.top_distance = dists[(variant + landing) % 5];
                            p.wind = 0;
                            const Pose a = Evaluate(p, v, at, 0, rising, 0, 3.0f);
                            CHECK(Dist(a.position, at) < 1e-4f && Dist(a.view.forward, v.forward) < 1e-4f && Dist(a.view.right, v.right) < 1e-4f && Dist(a.view.up, v.up) < 1e-4f, "t=0 is not the saved view");
                            const Pose z = Evaluate(p, v, at, 1e-5f, rising, 0, 3.0f);
                            CHECK(Dist(z.view.forward, v.forward) < 0.01f && Dist(z.view.right, v.right) < 0.01f && Dist(z.view.up, v.up) < 0.01f && Dist(z.position, at) < 0.05f, "start not continuous style %d landing %d roll %d", style, landing, roll);
                            const Pose top = Evaluate(p, v, at, 1, rising, 0, 3.0f);
                            const V pivot = at + v.forward * kPivotDistance;
                            const bool sw = style == kSwitch;       // looks straight down from the top and ends turned by the swing
                            CHECK(std::fabs(Dist(top.position, pivot) - p.top_distance) < 0.01f * p.top_distance, "top distance %f want %f", Dist(top.position, pivot), p.top_distance);
                            CHECK(std::fabs(std::asin(top.view.forward.y) * 57.29578f - (sw ? -89 : p.top_pitch)) < 0.05f, "top pitch");
                            // whole turns, arcs and barrel rolls end where they began: heading kept, picture level
                            const float yaw0 = std::atan2(v.forward.x, v.forward.z), yaw1 = std::atan2(top.view.forward.x, top.view.forward.z);
                            CHECK(std::fabs(std::remainder(yaw1 - yaw0 - (sw ? kSwitchSpin * 0.0174533f : 0), 6.2831853f)) < 0.01f, "heading at the top differs");
                            CHECK(std::fabs(top.view.right.y) < 0.01f, "not level at the top (right.y %f) style %d roll %d", top.view.right.y, style, roll);
                            Pose last = a;
                            for (int i = 0; i <= 400; ++i) {
                                const float t = i / 400.0f;
                                const Pose q = Evaluate(p, v, at, t, rising, 12.0f, i * 0.016f);
                                CHECK(std::fabs(Len(q.view.right) - 1) < 1e-3f && std::fabs(Len(q.view.up) - 1) < 1e-3f && std::fabs(Len(q.view.forward) - 1) < 1e-3f, "not unit");
                                CHECK(std::fabs(Dot(q.view.right, q.view.up)) < 1e-3f && std::fabs(Dot(q.view.right, q.view.forward)) < 1e-3f && std::fabs(Dot(q.view.up, q.view.forward)) < 1e-3f, "not orthogonal");
                                CHECK(std::isfinite(q.position.x) && std::isfinite(q.position.y) && std::isfinite(q.position.z), "nan");
                                if (i > 1) CHECK(Dist(q.view.right, last.view.right) < 0.2f, "view jump %f style %d landing %d roll %d turns %d t %f", Dist(q.view.right, last.view.right), style, landing, roll, p.turns, t);
                                last = q;
                            }
                        }
                }
    // the SWITCH path: the camera only ever moves outward, in small steps except for exactly one jump at each cut
    for (const float top : dists) {
        Params p; p.style = kSwitch; p.top_distance = top; p.rise_seconds = 1.9f; p.land_seconds = 1.9f;
        const View v = views[1];
        const V pivot = at + v.forward * kPivotDistance;
        float prev = kPivotDistance;
        int jumps = 0;
        for (int i = 1; i <= 4000; ++i) {
            const float t = i / 4000.0f, d = Dist(Evaluate(p, v, at, t, true, 0, 0).position, pivot);
            bool cut = false;
            for (const float c : kSwitchCuts) cut = cut || (t >= c && (i - 1) / 4000.0f < c);
            CHECK(d >= prev - 0.001f, "switch moves inward at t %f (top %f)", t, top);
            if (cut) { CHECK(d > prev * 1.1f, "no jump at the cut t %f (top %f): %f -> %f", t, top, prev, d); ++jumps; }
            else CHECK(d - prev < 0.004f * top + 0.05f, "jump away from a cut at t %f: %f", t, d - prev);
            prev = d;
        }
        CHECK(jumps == kSwitchCutCount, "jumps %d", jumps);
        for (int rising = 0; rising < 2; ++rising) {
            CHECK(Effect(p, 0, rising).blur == 0 && Effect(p, 0, rising).flash == 0, "effect at home");
            CHECK(Effect(p, 1, rising).blur == 0 && Effect(p, 1, rising).flash == 0, "effect at the top");
            Fx last{ 0, 0 };
            for (int i = 0; i <= 4000; ++i) {
                const Fx e = Effect(p, i / 4000.0f, rising);
                CHECK(e.blur >= 0 && e.blur <= 1 && e.flash >= 0 && e.flash <= 1, "effect out of range");
                if (i) CHECK(std::fabs(e.blur - last.blur) < 0.05f && std::fabs(e.flash - last.flash) < 0.05f, "effect jumps at %d", i);
                last = e;
            }
            for (const float c : kSwitchCuts) CHECK(Effect(p, c, rising).flash > 0.98f && Effect(p, c, rising).blur > 0.98f, "no flash at the cut");
        }
    }
    for (int style = 0; style < kSwitch; ++style) { Params p; p.style = style; CHECK(Effect(p, 0.6f, true).blur == 0 && Effect(p, 0.6f, true).flash == 0, "effect on style %d", style); }

    // wind and orbit stay finite and vanish at home
    Params w; w.wind = 1;
    const Pose h = Evaluate(w, views[1], at, 0, true, 170, 9.0f);
    CHECK(Dist(h.position, at) < 1e-4f && Dist(h.view.right, views[1].right) < 1e-4f, "wind or orbit at home");
    // the idle camera: home exactly at both ends, no jumps while out, upright to its surface, never through the wall, every shot visited
    for (int place = 0; place < idlecam::kPlaceCount; ++place)
        for (int mode = 0; mode < idlecam::kModeCount; ++mode)
            for (const View& v : views) {
                const V surface = place == idlecam::kWall ? V{ 1, 0, 0 } : V{ 0, 1, 0 };
                const V pivot = at + v.forward * kPivotDistance;
                const float hand = Dot(Cross(v.up, v.forward), v.right) >= 0 ? 1.0f : -1.0f;
                idlecam::Director d;
                d.Start(v, surface, idlecam::Place(place), mode, 8.0f);
                const Pose first = d.Step(at, pivot, 0, 1 / 60.0f, false);
                CHECK(Dist(first.position, at) < 1e-4f && Dist(first.view.forward, v.forward) < 1e-4f && Dist(first.view.right, v.right) < 1e-4f, "idle does not start at home");
                float h = 0;
                Pose last = first;
                bool seen[idlecam::kShotCount] = {};
                for (int i = 0; i < 60 * 75; ++i) {
                    h = std::fmin(1.0f, h + 1 / (60 * 3.5f));
                    const Pose now = d.Step(at, pivot, h, 1 / 60.0f, false);
                    seen[d.Shown()] = true;
                    const float far_off = Dist(now.position, pivot);
                    CHECK(Dist(now.position, last.position) < 0.06f * far_off + 0.2f, "idle jumps (place %d mode %d frame %d): %f", place, mode, i, Dist(now.position, last.position));
                    CHECK(std::fabs(Dot(now.view.forward, now.view.forward) - 1) < 1e-3f && std::fabs(Dot(now.view.up, now.view.up) - 1) < 1e-3f
                          && std::fabs(Dot(now.view.forward, now.view.up)) < 1e-3f && std::fabs(Dot(now.view.forward, now.view.right)) < 1e-3f, "idle basis (place %d mode %d)", place, mode);
                    CHECK(Dot(Cross(now.view.up, now.view.forward), now.view.right) * hand > 0.99f, "idle handedness (place %d mode %d)", place, mode);
                    CHECK(far_off > 1.5f, "idle too close (place %d mode %d): %f", place, mode, far_off);
                    if (h >= 1) {
                        CHECK(Dot(now.view.up, surface) > 0.1f, "idle rolled off its surface (place %d mode %d)", place, mode);
                        CHECK(Dot(now.view.forward, Norm(pivot - now.position)) > 0.999f, "idle looks away (place %d mode %d)", place, mode);
                        if (place == idlecam::kWall) CHECK(Dot(now.position - pivot, surface) > 0.5f, "idle in the wall (mode %d frame %d)", mode, i);
                    }
                    last = now;
                }
                for (int n = 0; n < idlecam::kShotCount; ++n) CHECK(seen[n] == (mode == idlecam::kVariety || n == mode - idlecam::kOrbit), "idle shots visited (mode %d shot %d)", mode, n);
                const float far_out = Dist(last.position, pivot);
                while (h > 0) {
                    h = std::fmax(0.0f, h - 1 / (60 * 0.45f));
                    const Pose now = d.Step(at, pivot, h, 1 / 60.0f, true);
                    CHECK(Dist(now.position, last.position) < 0.25f * far_out + 1.0f, "idle jumps going home (place %d mode %d): %f of %f", place, mode, Dist(now.position, last.position), far_out);
                    last = now;
                }
                CHECK(Dist(last.position, at) < 1e-4f && Dist(last.view.forward, v.forward) < 1e-4f && Dist(last.view.up, v.up) < 1e-4f, "idle does not end at home");
            }
    if (argc > 1) {
        FILE* f = fopen(argv[1], "w");
        for (int rising = 1; rising >= 0; --rising)
            for (int k = 0; k < (rising ? (int)kStyleCount : (int)kLandingCount); ++k) {
                Params p; if (rising) p.style = k; else p.landing = k;
                fprintf(f, "%d,%d", rising, k);
                for (int i = 0; i <= 200; ++i) fprintf(f, ",%f", rising ? Height(p, i / 200.0f, true) : Height(p, 1 - i / 200.0f, false));
                fprintf(f, "\n");
            }
        fclose(f);
    }
    printf("%d checks, %d failures\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
