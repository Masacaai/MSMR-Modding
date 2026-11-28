// idlecam.h: the idle camera's shots, as pure math (no game access), checked by tests/flight_test.cpp.
// The camera circles a point on Spider-Man in a frame of the surface underneath (the ground, or a wall): how far, how high above that surface, and how fast it
// goes round. With the variety on, it moves on to the next shot every so often, gliding from one to the other. h (0..1) is how far the camera has left the game's own
// view: at 0 the result is exactly that view, so leaving and coming back never ends crooked.
#pragma once

#include "flight.h"

namespace idlecam {
    using flight::V;

    enum Place { kGround, kPerch, kWall, kPlaceCount };
    enum Mode { kVariety, kOrbit, kLow, kWide, kClose, kModeCount };

    struct Shot {
        const char* name;
        float distance;      // metres from the point circled
        float elevation;     // degrees above the surface's plane (negative: looking up from below it)
        float orbit;         // degrees per second round the surface's up
        float ahead;         // degrees round from directly behind the player's view at takeoff, where the shot begins
    };
    constexpr int kShotCount = 4;
    constexpr float kGlideSeconds = 4.0f;    // from one shot to the next

    const Shot& ShotOf(Place place, int index);

    class Director {
    public:
        // `saved` = the player's view; `up` = the surface's up (unit); `shot_seconds` = how long each shot lasts with the variety on.
        void Start(const flight::View& saved, V up, Place place, int mode, float shot_seconds);
        // `game_position` = the game's own camera now; `pivot` = the point circled now; `h` = how far out (0..1); `leaving` = on the way home (the shots hold still).
        flight::Pose Step(V game_position, V pivot, float h, float dt, bool leaving);
        int Shown() const { return shot_; }

    private:
        flight::View saved_{};
        V up_{ 0, 1, 0 }, back_{ 0, 0, -1 }, side_{ 1, 0, 0 };
        Place place_ = kGround;
        int mode_ = kVariety, shot_ = 0, previous_ = 0;
        float shot_seconds_ = 12, since_ = 0, orbit_ = 0, turn_ = 0, hand_ = 1;
        bool turned_ = false, left_ = false;
    };
}
