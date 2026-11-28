#include "settings.h"

#include "log.h"

#include <Windows.h>
#include <ShlObj.h>
#include <algorithm>
#include <cstdio>
#include <mutex>
#include <string>

namespace settings {
    namespace {
        const char* const kOffOn[] = { "OFF", "ON" };
        const char* const kVibes[] = { "CUSTOM", "CLASSIC", "THE SWITCH", "SNAP", "CINEMATIC", "ACROBAT", "ROLLERCOASTER", "SPY PLANE", "LAZY DAY", "SURPRISE ME" };
        const char* const kSpeeds[] = { "BLINK", "SNAPPY", "SMOOTH", "CINEMATIC", "GLACIAL" };
        const float kSpeedV[] = { 0.18f, 0.45f, 0.8f, 1.4f, 2.6f };
        const char* const kLandSpeeds[] = { "SAME AS TAKEOFF", "BLINK", "SNAPPY", "SMOOTH", "CINEMATIC", "GLACIAL" };
        const char* const kAltitudes[] = { "ROOFTOP", "WATER TOWER", "SKYLINE", "HELICOPTER", "SATELLITE" };
        const float kAltitudeV[] = { 35.0f, 90.0f, 220.0f, 400.0f, 750.0f };
        const char* const kAngles[] = { "STRAIGHT DOWN", "TOP-DOWN", "ISOMETRIC", "OVER THE HORIZON" };
        const float kAngleV[] = { -89.0f, -82.0f, -55.0f, -24.0f };
        const char* const kStyles[] = { "SMOOTH", "STEADY", "SLINGSHOT", "RUBBER BAND", "BUNGEE", "WARP", "SATELLITE STEPS", "LAUNCH ARC", "THE SWITCH" };
        const char* const kLandings[] = { "REWIND", "GENTLE", "DIVE BOMB", "FEATHER", "BOUNCE" };
        const char* const kHangs[] = { "NONE", "ONE BEAT", "TAKE IT IN" };
        const float kHangV[] = { 0.0f, 0.3f, 1.0f };
        const char* const kCorkscrews[] = { "OFF", "ONE TURN", "TWO TURNS", "ONE TURN REVERSED" };
        const int kCorkscrewV[] = { 0, 1, 2, -1 };
        const char* const kRolls[] = { "OFF", "BANK", "BARREL ROLL" };
        const char* const kArcs[] = { "STRAIGHT UP", "SWING LEFT", "SWING RIGHT", "WIDE LEFT", "WIDE RIGHT" };
        const float kArcV[] = { 0.0f, -35.0f, 35.0f, -90.0f, 90.0f };
        const char* const kWinds[] = { "CALM", "BREEZY", "GUSTY", "STORM" };
        const float kWindV[] = { 0.0f, 0.25f, 0.55f, 1.0f };
        const char* const kDelays[] = { "10 SECONDS", "20 SECONDS", "30 SECONDS", "1 MINUTE", "2 MINUTES", "5 MINUTES" };
        const unsigned kDelayMs[] = { 10000, 20000, 30000, 60000, 120000, 300000 };
        const char* const kIdleHuds[] = { "KEEP", "FADE OUT" };
        const char* const kDwells[] = { "NONE", "0.3 SECONDS", "0.6 SECONDS", "1 SECOND", "1.5 SECONDS" };
        const float kDwellV[] = { 0.0f, 0.3f, 0.6f, 1.0f, 1.5f };
        const char* const kShots[] = { "VARIETY", "ORBIT", "LOW ANGLE", "WIDE", "CLOSE UP" };
        const char* const kShotLengths[] = { "8 SECONDS", "12 SECONDS", "20 SECONDS", "30 SECONDS" };
        const float kShotLengthV[] = { 8, 12, 20, 30 };
        const char* const kBars[] = { "OFF", "SLIM", "CINEMA" };
        const float kBarV[] = { 0.0f, 2.0f, 2.39f };
        template <size_t N> constexpr int Count(const char* const (&)[N]) { return (int)N; }

        const RowDef kRows[kRowCount] = {
            { "enabled", "MAP FLIGHT", "Pressing the map button lifts the camera above Spider-Man before the map appears, and closing the map brings it back down.", kOffOn, 2, 1 },
            { "vibe", "PRESET", "A ready-made personality for the camera: picking one sets every flight and flair row below. CUSTOM is your own mix, kept while you try the presets; changing a row by hand makes the current settings your CUSTOM mix. SURPRISE ME rolls a new style for every flight.", kVibes, Count(kVibes), kClassic },
            { "", "FLIGHT", nullptr, nullptr, 0, 0 },
            { "takeoff_speed", "TAKEOFF SPEED", "How long the climb takes before the map opens.", kSpeeds, Count(kSpeeds), 2 },
            { "landing_speed", "LANDING SPEED", "How long the camera takes to come home after the map closes.", kLandSpeeds, Count(kLandSpeeds), 0 },
            { "altitude", "ALTITUDE", "How far above Spider-Man the camera climbs. SATELLITE may show the city loading in.", kAltitudes, Count(kAltitudes), 2 },
            { "angle", "VIEW AT THE TOP", "Which way the camera looks when it gets there.", kAngles, Count(kAngles), 1 },
            { "style", "TAKEOFF STYLE", "SLINGSHOT pulls in first and then lets fly. RUBBER BAND overshoots. BUNGEE bounces. WARP creeps, then slams upward. SATELLITE STEPS zooms in jumps. LAUNCH ARC climbs before it tips over. THE SWITCH swings overhead, then jumps to higher and higher views with a blur and a flash, and lands the same way.", kStyles, Count(kStyles), 0 },
            { "landing", "LANDING STYLE", "REWIND plays the takeoff backwards. DIVE BOMB hangs and then drops. FEATHER floats the last stretch. BOUNCE lands more than once.", kLandings, Count(kLandings), 0 },
            { "hang", "HANG TIME", "A pause at the top to look at the city before the map opens.", kHangs, Count(kHangs), 0 },
            { "map_fade", "MAP FADE", "A short fade to black as the map opens at the top of the climb, and back in. Leaving the map fades in too.", kOffOn, 2, 1 },
            { "", "FLAIR", nullptr, nullptr, 0, 0 },
            { "corkscrew", "CORKSCREW", "The camera spins around Spider-Man on the way up and unwinds on the way down.", kCorkscrews, Count(kCorkscrews), 0 },
            { "roll", "CAMERA ROLL", "BANK leans into the climb. BARREL ROLL turns the whole picture over once.", kRolls, Count(kRolls), 0 },
            { "arc", "SWING ARC", "The camera swings out to one side during the flight, like the top of a web swing.", kArcs, Count(kArcs), 0 },
            { "wind", "HIGH WINDS", "Buffets the camera, more the higher it is.", kWinds, Count(kWinds), 0 },
            { "", "WHILE IDLE", nullptr, nullptr, 0, 0 },
            { "idle", "IDLE CAMERA", "After a while without input the camera pulls back to an isometric view and circles Spider-Man. Any input brings it straight back.", kOffOn, 2, 1 },
            { "idle_delay", "IDLE DELAY", "How long without input before the idle camera starts.", kDelays, Count(kDelays), 2 },
            { "idle_hud", "IDLE HUD", "FADE OUT clears the map, health and the rest of the HUD while the idle camera runs, and brings them back with it.", kIdleHuds, 2, 1 },
            { "idle_shots", "IDLE SHOTS", "VARIETY moves from one view to the next: a circling view, a low angle, a wide view and a close up. Or keep just one of them.", kShots, Count(kShots), 0 },
            { "shot_length", "SHOT LENGTH", "How long each view lasts before the camera glides on to the next.", kShotLengths, Count(kShotLengths), 1 },
            { "idle_places", "PERCH AND WALL SHOTS", "Perched, the camera frames the city around the perch; on a wall it circles with the wall as the floor.", kOffOn, 2, 1 },
            { "idle_bars", "LETTERBOX", "Black bars ease in with the idle camera. SLIM cuts the picture to 2:1, CINEMA to 2.39:1.", kBars, Count(kBars), 2 },
            { "", "ON WALLS", nullptr, nullptr, 0, 0 },
            { "wall_camera", "SURFACE CAMERA", "The wall Spider-Man crawls or runs on becomes the camera's floor.", kOffOn, 2, 1 },
            { "wall_dwell", "TILT DELAY", "How long Spider-Man has to be on a wall before the camera tilts. A delay keeps quick hops between buildings from swinging the view.", kDwells, Count(kDwells), 2 },
        };

        struct VibeDef { int takeoff, landing_speed, altitude, angle, style, landing, hang, corkscrew, roll, arc, wind; };
        const VibeDef kVibeDefs[kVibeCount] = {
            { 0 },                                                    // custom
            { 2, 0, 2, 1, flight::kSmooth, flight::kMirror, 0, 0, 0, 0, 0 },          // classic: the first version
            { 2, 0, 3, 0, flight::kSwitch, flight::kMirror, 1, 0, 0, 0, 0 },          // the switch
            { 0, 0, 1, 1, flight::kWarp, flight::kFeather, 0, 0, 0, 0, 0 },           // snap
            { 3, 4, 3, 2, flight::kLaunchArc, flight::kGentle, 1, 0, 0, 2, 1 },       // cinematic
            { 2, 2, 2, 1, flight::kSlingshot, flight::kDiveBomb, 0, 1, 1, 0, 0 },     // acrobat
            { 2, 2, 3, 1, flight::kBungee, flight::kLandingBounce, 0, 2, 2, 1, 2 },   // rollercoaster
            { 2, 2, 4, 0, flight::kSatellite, flight::kMirror, 1, 0, 0, 0, 0 },       // spy plane
            { 4, 5, 2, 3, flight::kSmooth, flight::kFeather, 2, 0, 1, 3, 1 },         // lazy day
            { 2, 0, 2, 1, flight::kSmooth, flight::kMirror, 0, 0, 0, 0, 0 },          // surprise me (rolled per flight)
        };

        int g_choice[kRowCount];
        int g_custom[kRowCount];        // the player's own mix, kept while a preset is in use (ini section [custom])
        bool g_has_custom = false;
        bool g_init = false;
        std::mutex g_lock;

        void Init() {
            if (g_init) return;
            g_init = true;
            for (int i = 0; i < kRowCount; i++) g_choice[i] = kRows[i].def;
        }

        std::string IniPath() {
            char docs[MAX_PATH] = {};
            if (!SUCCEEDED(SHGetFolderPathA(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, docs)) || !docs[0]) return "";
            return std::string(docs) + "\\Marvel's Spider-Man Remastered\\FreshPerspectives\\FreshPerspectives.ini";
        }

        // the rows a preset sets, and CUSTOM remembers
        bool Mixed(int row) { return row >= kTakeoffSpeed && row <= kWind && row != kMapFade && kRows[row].labels; }

        void Save(int row) {
            const std::string path = IniPath();
            if (path.empty()) return;
            CreateDirectoryA(path.substr(0, path.find_last_of('\\')).c_str(), nullptr);
            char v[16];
            snprintf(v, sizeof(v), "%d", g_choice[row]);
            WritePrivateProfileStringA("menu", kRows[row].key, v, path.c_str());
        }

        void VibeRows(const VibeDef& v, int* out) {
            out[kTakeoffSpeed] = v.takeoff; out[kLandingSpeed] = v.landing_speed; out[kAltitude] = v.altitude; out[kAngle] = v.angle; out[kStyle] = v.style;
            out[kLanding] = v.landing; out[kHang] = v.hang; out[kCorkscrew] = v.corkscrew; out[kRoll] = v.roll; out[kArc] = v.arc; out[kWind] = v.wind;
        }

        // the current rows become the CUSTOM mix
        void KeepCustom() {
            g_has_custom = true;
            const std::string path = IniPath();
            for (int i = 0; i < kRowCount; i++) {
                if (!Mixed(i)) continue;
                g_custom[i] = g_choice[i];
                if (path.empty()) continue;
                char v[16];
                snprintf(v, sizeof(v), "%d", g_custom[i]);
                WritePrivateProfileStringA("custom", kRows[i].key, v, path.c_str());
            }
        }

        bool Matches(int vibe) {
            int want[kRowCount];
            for (int i = 0; i < kRowCount; i++) want[i] = g_choice[i];
            VibeRows(kVibeDefs[vibe], want);
            for (int i = 0; i < kRowCount; i++) if (want[i] != g_choice[i]) return false;
            return true;
        }

        flight::Params FromChoices(const int* c) {
            flight::Params p;
            p.rise_seconds = kSpeedV[c[kTakeoffSpeed]];
            p.land_seconds = c[kLandingSpeed] == 0 ? p.rise_seconds : kSpeedV[c[kLandingSpeed] - 1];
            p.hang_seconds = kHangV[c[kHang]];
            p.top_distance = kAltitudeV[c[kAltitude]];
            p.top_pitch = kAngleV[c[kAngle]];
            p.style = c[kStyle];
            p.landing = c[kLanding];
            p.turns = kCorkscrewV[c[kCorkscrew]];
            p.roll = c[kRoll];
            p.arc_degrees = kArcV[c[kArc]];
            p.wind = kWindV[c[kWind]];
            if (p.style == flight::kSwitch) {         // four viewpoints need time to be read: stretch the flight
                p.rise_seconds = std::max(3.2f, p.rise_seconds * 4.0f);
                p.land_seconds = std::max(3.2f, p.land_seconds * 4.0f);
            }
            return p;
        }
    }

    const RowDef& Def(int row) { std::lock_guard<std::mutex> g(g_lock); Init(); return kRows[row]; }
    int Choice(int row) { std::lock_guard<std::mutex> g(g_lock); Init(); return g_choice[row]; }

    int ShownVibe() {
        std::lock_guard<std::mutex> g(g_lock);
        Init();
        const int chosen = g_choice[kVibe];
        // a vibe stays shown while its rows are untouched; once one is changed by hand the mix is the player's own
        if (chosen == kCustom || chosen == kSurprise) return chosen;
        return Matches(chosen) ? chosen : kCustom;
    }

    void SetChoice(int row, int choice) {
        std::lock_guard<std::mutex> g(g_lock);
        Init();
        if (row < 0 || row >= kRowCount || !kRows[row].labels || choice < 0 || choice >= kRows[row].count) return;
        const bool changed = g_choice[row] != choice;
        g_choice[row] = choice;
        Save(row);
        if (row == kVibe && choice != kSurprise) {
            if (choice != kCustom) VibeRows(kVibeDefs[choice], g_choice);
            else if (g_has_custom) for (int i = 0; i < kRowCount; i++) { if (Mixed(i)) g_choice[i] = g_custom[i]; }
            for (int i = 0; i < kRowCount; i++) if (Mixed(i)) Save(i);   // rows a preset does not set are saved unchanged
        } else if (Mixed(row) && changed) {          // a flight row changed by hand: from here on this is the CUSTOM mix
            if (g_choice[kVibe] != kCustom) { g_choice[kVibe] = kCustom; Save(kVibe); }
            KeepCustom();
        }
        LOG("settings: %s -> %s", kRows[row].title, kRows[row].labels[choice]);
    }

    void Load() {
        std::lock_guard<std::mutex> g(g_lock);
        Init();
        const std::string path = IniPath();
        if (path.empty() || GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES) return;
        for (int i = 0; i < kRowCount; i++) {
            if (!kRows[i].labels) continue;
            const int v = (int)GetPrivateProfileIntA("menu", kRows[i].key, kRows[i].def, path.c_str());
            g_choice[i] = (v >= 0 && v < kRows[i].count) ? v : kRows[i].def;
            if (!Mixed(i)) continue;
            const int own = (int)GetPrivateProfileIntA("custom", kRows[i].key, -1, path.c_str());
            if (own >= 0 && own < kRows[i].count) { g_custom[i] = own; g_has_custom = true; }
            else g_custom[i] = g_choice[i];
        }
        // an older ini can hold a preset with rows changed by hand: that is a custom mix
        if (g_choice[kVibe] != kSurprise && (g_choice[kVibe] == kCustom || !Matches(g_choice[kVibe]))) {
            if (g_choice[kVibe] != kCustom) { g_choice[kVibe] = kCustom; Save(kVibe); }
            if (!g_has_custom) KeepCustom();
        }
    }

    S Get() {
        std::lock_guard<std::mutex> g(g_lock);
        Init();
        S s;
        s.enabled = g_choice[kEnabled] != 0;
        s.idle = g_choice[kIdle] != 0;
        s.idle_ms = kDelayMs[g_choice[kIdleDelay]];
        s.flight = FromChoices(g_choice);
        s.map_fade = g_choice[kMapFade] != 0;
        s.idle_hides_hud = g_choice[kIdleHud] != 0;
        s.idle_shots = g_choice[kIdleShots];
        s.shot_seconds = kShotLengthV[g_choice[kShotLength]];
        s.idle_places = g_choice[kIdlePlaces] != 0;
        s.bars_aspect = kBarV[g_choice[kIdleBars]];
        s.wall_camera = g_choice[kWallCam] != 0;
        s.wall_dwell = kDwellV[g_choice[kWallDwell]];
        return s;
    }

    flight::Params Flight(unsigned seed) {
        std::lock_guard<std::mutex> g(g_lock);
        Init();
        int c[kRowCount];
        for (int i = 0; i < kRowCount; i++) c[i] = g_choice[i];
        if (c[kVibe] == kSurprise) {
            auto roll = [&seed](int n) { seed = seed * 1664525u + 1013904223u; return int((seed >> 16) % unsigned(n)); };
            c[kTakeoffSpeed] = 1 + roll(3);                 // never a blink or a crawl
            c[kLandingSpeed] = 0;
            c[kAltitude] = 1 + roll(3);
            c[kAngle] = roll(3);
            c[kStyle] = roll(flight::kStyleCount);
            c[kLanding] = roll(flight::kLandingCount);
            c[kHang] = 0;
            c[kCorkscrew] = roll(2) ? 0 : 1 + roll(3);
            c[kRoll] = roll(3) ? 0 : 1 + roll(2);
            c[kArc] = roll(2) ? 0 : 1 + roll(4);
            c[kWind] = roll(3) ? 0 : 1;
            LOG("surprise flight: style %d, landing %d, altitude %d, corkscrew %d, roll %d, arc %d", c[kStyle], c[kLanding], c[kAltitude], c[kCorkscrew], c[kRoll], c[kArc]);
        }
        return FromChoices(c);
    }
}
