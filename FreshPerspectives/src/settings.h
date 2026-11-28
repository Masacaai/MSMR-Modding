// settings.h: Fresh Perspectives' menu rows. Each row is a list of choices; the chosen index is saved to
// <Documents>\Marvel's Spider-Man Remastered\FreshPerspectives\FreshPerspectives.ini, section [menu]. A PRESET (kVibe) sets many rows at once.
#pragma once

#include "flight.h"

namespace settings {
    enum Row {
        kEnabled, kVibe,
        kHeadFlight, kTakeoffSpeed, kLandingSpeed, kAltitude, kAngle, kStyle, kLanding, kHang, kMapFade,
        kHeadFlair, kCorkscrew, kRoll, kArc, kWind,
        kHeadIdle, kIdle, kIdleDelay, kIdleHud, kIdleShots, kShotLength, kIdlePlaces, kIdleBars,
        kHeadWall, kWallCam, kWallDwell,
        kRowCount
    };
    enum Vibe { kCustom, kClassic, kTheSwitch, kSnap, kCinema, kAcrobat, kRollercoaster, kSpyPlane, kLazyDay, kSurprise, kVibeCount };

    struct RowDef {
        const char* key;               // ini key
        const char* title;             // menu title (upper case)
        const char* help;
        const char* const* labels;     // null for a heading
        int count;
        int def;                       // default choice
    };
    const RowDef& Def(int row);
    int Choice(int row);
    void SetChoice(int row, int choice);   // saves the ini; choosing a vibe also sets that vibe's rows
    int ShownVibe();                       // the vibe whose rows all match the current choices, else kCustom (kSurprise is shown as chosen)
    void Load();

    struct S {
        bool enabled = true, idle = true;
        unsigned idle_ms = 30000;      // this long without input starts the idle camera
        flight::Params flight;
        bool map_fade = true;        // a short fade to black where the flight meets the map
        bool idle_hides_hud = true;
        int idle_shots = 0;          // idlecam::Mode
        float shot_seconds = 12;
        bool idle_places = true;     // shots of their own on a perch and on a wall
        float bars_aspect = 2.39f;   // letterbox while idle: the picture's shape (0 = no bars)
        bool wall_camera = true;
        float wall_dwell = 0.6f;     // seconds on a wall before the surface camera tilts
    };
    S Get();                           // thread safe copy
    flight::Params Flight(unsigned seed);   // the parameters of one flight (a random mix when the vibe is SURPRISE ME)
}
