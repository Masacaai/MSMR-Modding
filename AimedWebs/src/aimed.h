// aimed.h: what the parts of Aimed Webs share.
//
// Aimed Webs does what its name says and nothing else; it runs on its own or beside a swing mod such as saltyb's Definitive Swinging, which keeps the
// triggers, the web hold and the hand animations. It does:
//   - marker: the game's zip-to-point marker on the wall target (internals 8.1c) [verified], or on a perch point or a ray hit from the camera past the
//             wall test's 40 m,
//   - web zip: the web zip (jump in the air) is a boost toward the marker, up and down too; it does not arrive there (webzip.cpp, tilt.cpp),
//   - webs:   in the air, the swing's candidate is the marker point [verified 2026-12-19],
//   - climb:  the jump press held in a swing climbs the web with an animation the game never plays (climb.cpp) [verified 2026-12-23],
//   - zip:    the game's own zip-to-point press (L2+R2; L1+R2 under Definitive Swinging) zips to the marker through the zip-to-wall move (forced
//             slot 90) [verified with L2+R2], and any zip-to-point is faster the farther it goes, ends on a dodge, and runs
//             on with some of its speed while the run is held (pointzip.cpp) [verified]. Nothing depends on another mod.
// Builds before 0.9.0 also owned the triggers, two webs, the hand animations and a swing physics simulation; all removed.
#pragma once

#include <atomic>
#include <cstdint>
#include <sstream>

namespace aimed {
    // Spider-Man's components, found by vtable on the sampler thread; 0 when not in the world.
    extern std::atomic<uintptr_t> g_tt;              // Hero::HeroTraversalTargeting (vtable exe+38b4fb8)
    extern std::atomic<uintptr_t> g_mover_manager;   // Hero::HeroMoverManager (vtable exe+38b2c98)
    extern std::atomic<uint32_t> g_hero_handle;

    // Written on the game thread each traversal update (marker.cpp).
    extern std::atomic<bool> g_airborne;             // the mover's airborne byte (+0x6ee)
    extern std::atomic<bool> g_marker;               // the marker shows a point of ours
    extern std::atomic<unsigned long long> g_marker_at;   // ... when that was last decided (GetTickCount64); old = not in play
    extern std::atomic<bool> g_marker_zip;           // ... and it is the wall target, so a zip can go there

    bool WallPoint(uintptr_t tt, float pos[3]);      // the wall target, 0.15 m off the surface
    bool MarkerPoint(float pos[3]);                  // the point the marker shows now (wall target or ray hit)
    bool WebTarget(float pos[3]);                    // where a web goes: the marker point
    // Where each hand's web goes in a two-handed zip to `aim`: what the camera sees a little to each side of the marker, else just beside it.
    void HandPoints(const float aim[3], float left[3], float right[3]);
    bool ReadAirborne();

    namespace marker { bool Install(); void Tick(); }
    namespace swing { bool Install(); }
    namespace webzip { bool Install(); }
    namespace pointzip { bool Install(); }
    // The body along a web zip's line: from Begin, `seconds` more from Hold; End lets go early (a landing, a zip to a point), never during the pull. Not on a
    // swing: SwingPointSubmit also says yes to webs that change nothing about the flight (log of 2026-12-22: in 61 of 67 zips).
    namespace tilt { bool Install(); void Begin(const float line[3]); void Hold(double seconds); void End(); }

    // Hold the jump press in a swing: Spider-Man climbs the web. Turn lays the body along the web in the basis about to be written (right, up, forward);
    // tilt.cpp's transform hooks call it. body: those hooks are in.
    namespace climb { bool Install(bool body); bool Wants(uintptr_t transform); bool Turn(uintptr_t transform, float* rows); }

    constexpr float kMaxFlightSpeed = 75.0f;         // m/s, zips
    float FlightSpeed(float metres);                 // the average speed for a zip that far (pointzip.cpp)
}
