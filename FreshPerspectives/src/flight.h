// flight.h: the camera flight itself, as pure math (no game access), so it can be tested offline (tests/flight_test.cpp).
// A flight has a progress t from 0 (the player's own view) to 1 (fully up); Evaluate() turns t into a camera basis and position. At t = 0 it returns exactly the remembered view,
// and every flourish (turns, rolls, arcs) is zero or a whole number of turns at both ends, so leaving and coming back never ends crooked.
//
// The SWITCH style is different in kind: the camera swings up to directly above Spider-Man (turning as it goes), then jumps to higher and higher viewpoints, drifting on each;
// landing runs the same path backwards and ends by swinging round behind Spider-Man. Effect() says how much screen blur and flash of light belong to each moment of it.
#pragma once

namespace flight {
    struct V { float x, y, z; };
    V operator+(V a, V b);
    V operator-(V a, V b);
    V operator*(V a, float s);
    float Dot(V a, V b);
    V Cross(V a, V b);
    V Norm(V a);

    enum Style { kSmooth, kLinear, kSlingshot, kRubberBand, kBungee, kWarp, kSatellite, kLaunchArc, kSwitch, kStyleCount };
    enum Landing { kMirror, kGentle, kDiveBomb, kFeather, kLandingBounce, kLandingCount };
    enum Roll { kNoRoll, kBank, kBarrel, kRollCount };

    struct Params {
        float rise_seconds = 0.8f, land_seconds = 0.8f, hang_seconds = 0.0f;
        float top_distance = 220.0f;         // metres from Spider-Man when fully up
        float top_pitch = -82.0f;            // degrees
        int style = kSmooth, landing = kMirror;
        int turns = 0;                       // whole corkscrew turns during a flight (negative = the other way)
        int roll = kNoRoll;
        float arc_degrees = 0.0f;            // sideways swing, largest half way, zero at both ends
        float wind = 0.0f;                   // 0..1 camera buffeting
    };

    struct View { V right, up, forward; };   // the rows of the camera transform
    struct Pose { View view; V position; };

    constexpr float kPivotDistance = 5.0f;   // the point the camera turns about: this far along the player's own view (about where Spider-Man is)

    // The SWITCH path: progress t where the first swing ends and where the camera jumps, how close the first overhead view is, and how far the swing turns.
    constexpr float kSwitchLiftEnd = 0.28f;
    constexpr int kSwitchCutCount = 3;
    constexpr float kSwitchCuts[kSwitchCutCount] = { 0.40f, 0.60f, 0.80f };
    constexpr float kSwitchNear = 9.0f;      // metres
    constexpr float kSwitchSpin = 150.0f;    // degrees

    // How far up the camera is (0 = the player's view, 1 = the top) at progress t, on the way up or down. May overshoot a little (-0.15 .. 1.15); exactly 0 at t = 0 and 1 at t = 1.
    float Height(const Params& p, float t, bool rising);

    // `game_position` = where the game's own camera is this frame; `orbit` = extra heading in degrees (the idle orbit, scaled by the height); `clock` = seconds, for the wind.
    // The SWITCH style ignores top_pitch, turns, roll, arc, wind and the landing style: it looks straight down from every viewpoint.
    Pose Evaluate(const Params& p, const View& saved, V game_position, float t, bool rising, float orbit, float clock);

    struct Fx { float blur, flash; };        // 0..1 each
    // Screen effect for this moment of a flight: nothing outside the SWITCH style, and nothing at either end.
    Fx Effect(const Params& p, float t, bool rising);
}
