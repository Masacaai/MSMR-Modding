// webzip.cpp: the web zip (the jump press in the air) is a boost toward the marker: direction, webs and speed (docs/internals/web-moves-and-afterimages.md
// section 12). Worked out with a local probe over eleven builds; everything here has run in game (2026-12-22).
// The flight is the game's own swing jump with a launch of ours; nothing moves Spider-Man directly.
// It does not carry Spider-Man to the marker: getting there is the zip to a point's (pointzip.cpp; maintainer 2026-12-22, a web zip that arrived made it useless).
//
//   Target   exe+99abc0   the record a zip starts from; null = no zip. No target of the game's own: a record at the marker. No marker: ZIP FALLBACK.
//   Enter    exe+b065c0   the zip state's request: its target and the hands' web anchors become the marker (flag bits 12 / 13 = left / right web given;
//                         both = the two-handed zip).
//   Pull     exe+b0a080   each frame of the pull (about 0.23 s): the heading.
//   Check    exe+97cf40   each frame in the air: two hands on the web strike press when there is nothing to strike.
//   Launch   exe+b0b540   once, at the end of the pull: the velocity of the flight after it.
#include "util.h"
#include "settings.h"

#include "actions.h"

#include <algorithm>
#include <intrin.h>

namespace aimed::webzip {
    namespace {
        constexpr float kTooClose = 4.0f;                  // metres; nearer than this the zip stays the game's
        constexpr float kBoost = 12.0f, kLeast = 22.0f;    // m/s: added to Spider-Man's speed, which counts as this much at least
        constexpr float kMostSpeed = 60.0f;                // m/s; the boost goes no further, a faster Spider-Man keeps the speed
        constexpr float kClimbShare = 0.5f, kMostClimb = 15.0f;   // one zip climbs this share of the way up to the marker, and this many metres at most
        constexpr float kHardestStop = 45.0f;              // m/s lost per second at the top of a climb (the game's own fall: 18 to 28)
        constexpr uint32_t kLeft = 1u << 12, kRight = 1u << 13, kOnObject = 1u << 2, kWallPose = 1u << 7;

        struct Zip { bool ours = false; float aim[3]{}, line[3]{}; double last = 0; };
        SRWLOCK g_lock = SRWLOCK_INIT;                     // guards g_zip
        Zip g_zip;
        Zip Current() { AcquireSRWLockShared(&g_lock); const Zip z = g_zip; ReleaseSRWLockShared(&g_lock); return z; }

        enum class Aim { Off, None, Close, Marker };       // Off: not ours to decide (settings, or the marker is not being updated)
        Aim ReadAim(const settings::S& s, float aim[3], float from[3]) {
            if (!s.marker || !s.web_zips || GetTickCount64() - g_marker_at.load() > 400) return Aim::Off;
            if (!WebTarget(aim)) return Aim::None;
            if (!HeroPosition(from)) return Aim::Off;
            const float d[3] = { aim[0] - from[0], aim[1] - from[1], aim[2] - from[2] };
            return Length(d) < kTooClose ? Aim::Close : Aim::Marker;
        }

        // The two-handed zip is the web strike press's (below); the jump press always zips with one hand. The entry may come a frame after the check.
        bool g_zip_check = false, g_two_hands = false;     // game thread only
        double g_zip_check_at = 0;

        // ---- Target. The caller (HeroTransitionManager slot 84) reads +0x8c (object handle, 0 = none), +0xb4 (target), +0xcc (direction, negated),
        // +0xe4 / +0xf0 (left / right anchor) and +0x110 / +0x111 (which are given). The record is our own; game memory is not written.
        using TargetFn = uint8_t*(__fastcall*)(uintptr_t, uint32_t*);
        TargetFn g_target = nullptr;
        constexpr uintptr_t kTargetCallerRva = 0x97d346;
        uint8_t* Target(uint8_t* game);
        uint8_t* __fastcall TargetDetour(uintptr_t targeting, uint32_t* count) {
            uint8_t* const game = g_target(targeting, count);
            if (_ReturnAddress() != reinterpret_cast<void*>(scan::FromRva(kTargetCallerRva)) || targeting != g_tt.load()) return game;
            uint8_t* const record = Target(game);
            g_zip_check = record != nullptr;               // the zip that enters next is this one, not one onto a vehicle (slot 91, the same state)
            g_zip_check_at = Seconds();
            return record;
        }
        uint8_t* Target(uint8_t* game) {
            const settings::S s = settings::Get();
            float aim[3], from[3];
            const Aim have = ReadAim(s, aim, from);
            static ULONGLONG said = 0;                     // asked every frame while the press is held
            if (have == Aim::None && !s.native_zip_without_marker) {
                if (GetTickCount64() - said > 1000) { said = GetTickCount64(); LOG("web zip: no marker; no zip"); }
                return nullptr;
            }
            if (game || have != Aim::Marker) return game;
            const float dx = aim[0] - from[0], dz = aim[2] - from[2], h = std::sqrt(dx * dx + dz * dz);
            if (h < 1.5f) return game;
            alignas(16) static uint8_t record[0x120];      // game thread only
            const float back[3] = { -dx / h, 0, -dz / h };
            std::memset(record, 0, sizeof(record));
            std::memcpy(record + 0xb4, aim, 12); std::memcpy(record + 0xcc, back, 12);
            std::memcpy(record + 0xe4, aim, 12); std::memcpy(record + 0xf0, aim, 12);
            record[0x111] = 1;
            if (GetTickCount64() - said > 1000) { said = GetTickCount64(); LOG("web zip: the game had no target; started at the marker"); }
            return record;
        }

        // ---- Enter
        using EnterFn = void(__fastcall*)(uintptr_t, uintptr_t);
        EnterFn g_enter = nullptr;
        void __fastcall EnterDetour(uintptr_t state, uintptr_t request) {
            uint32_t flags = 0;
            if (HasVtable(state, 0x38d3ee8) && request && memory::Read(request + 0x6f, flags)) {   // Hero::HeroStateWebZip
                const settings::S s = settings::Get();
                Zip z;
                float from[3];
                const bool ours = g_zip_check && Seconds() - g_zip_check_at < 0.25, both = g_two_hands;
                g_zip_check = g_two_hands = false;
                if (ours && ReadAim(s, z.aim, from) == Aim::Marker) {
                    z.ours = true; z.last = Seconds();
                    for (int i = 0; i < 3; ++i) z.line[i] = z.aim[i] - from[i];
                    const float d = Length(z.line);
                    for (float& v : z.line) v /= d;
                    float left[3], right[3];
                    std::memcpy(left, z.aim, 12); std::memcpy(right, z.aim, 12);
                    if (both) HandPoints(z.aim, left, right);
                    // With no hand given the game takes the one on the target's side.
                    const uint32_t out = (flags & ~(kLeft | kRight | kOnObject | kWallPose)) | (both ? kLeft | kRight : 0);
                    const uint64_t no_object = 0; const uint32_t no_bone = 0;
                    memory::SafeWrite(request + 0x47, z.aim, 12); memory::SafeWrite(request + 0x2f, left, 12); memory::SafeWrite(request + 0x3b, right, 12);
                    memory::SafeWrite(request + 0x23, &no_object, 8); memory::SafeWrite(request + 0x2b, &no_bone, 4); memory::SafeWrite(request + 0x6f, &out, 4);
                    tilt::Begin(z.line);
                    const float spread[3] = { left[0] - right[0], left[1] - right[1], left[2] - right[2] };
                    if (both) LOG("web zip: %.1f m (%.1f up), two hands, webs %.1f m apart", d, z.aim[1] - from[1], Length(spread));
                    else LOG("web zip: %.1f m (%.1f up), one hand", d, z.aim[1] - from[1]);
                }
                AcquireSRWLockExclusive(&g_lock); g_zip = z; ReleaseSRWLockExclusive(&g_lock);
            }
            g_enter(state, request);
        }

        // ---- Pull
        using PullFn = bool(__fastcall*)(uintptr_t, uintptr_t, uintptr_t, uintptr_t);
        PullFn g_pull = nullptr;
        bool __fastcall PullDetour(uintptr_t state, uintptr_t b, uintptr_t c, uintptr_t d) {
            if (HasVtable(state, 0x38d40b8)) {             // Hero::HeroStateWebZipLocal
                const Zip z = Current();
                const float flat = std::sqrt(z.line[0] * z.line[0] + z.line[2] * z.line[2]);
                if (z.ours && Seconds() - z.last < 1 && flat > 0.05f) {
                    const float dir[3] = { z.line[0] / flat, 0, z.line[2] / flat }, back[3] = { -dir[0], 0, -dir[2] };
                    memory::SafeWrite(state + 0x254, z.aim, 12); memory::SafeWrite(state + 0x260, back, 12);
                    memory::SafeWrite(state + 0x26c, dir, 12); memory::SafeWrite(state + 0x278, dir, 12);
                }
            }
            return g_pull(state, b, c, d);
        }

        // ---- Launch. The flight is a swing jump: across at a constant speed, up with *climb as deceleration, down with *fall (18 to 28) [verified].
        // The launch goes along the line to the marker at Spider-Man's speed plus a boost, whatever the distance. Until 2026-12-22 it was worked out from
        // the marker's distance and height, so it arrived there.
        using LaunchFn = uint64_t(__fastcall*)(uintptr_t, float*, float*, float*, uintptr_t, const uint8_t*, float*);
        LaunchFn g_launch = nullptr;
        constexpr uintptr_t kLaunchCallerRva = 0xb0a246;
        uint64_t __fastcall LaunchDetour(uintptr_t owner, float* velocity, float* climb, float* fall, uintptr_t e, const uint8_t* block, float* time) {
            const uint64_t r = g_launch(owner, velocity, climb, fall, e, block, time);
            if (_ReturnAddress() != reinterpret_cast<void*>(scan::FromRva(kLaunchCallerRva))) return r;
            const Zip z = Current();
            float from[3], v[3];
            if (!z.ours || Seconds() - z.last > 1 || !HeroPosition(from) || !memory::SafeRead(reinterpret_cast<uintptr_t>(velocity), v, 12)) return r;
            const float own = std::sqrt(v[0] * v[0] + v[2] * v[2]), dy = z.aim[1] - from[1];
            const float flat = std::sqrt(z.line[0] * z.line[0] + z.line[2] * z.line[2]);
            if (!(own > 1) || !(own < 400)) return r;
            float in[3]{};                                 // Spider-Man's velocity as the zip began
            memory::SafeRead(reinterpret_cast<uintptr_t>(block) + 0x18, in, 12);
            float along = in[0] * z.line[0] + in[1] * z.line[1] + in[2] * z.line[2];
            if (!(along > 0 && along < 400)) along = 0;
            const float had = std::fmax(std::fmax(own, along), kLeast), speed = std::fmin(had + kBoost, std::fmax(had, kMostSpeed));
            float g = 20;
            if (!memory::SafeRead(reinterpret_cast<uintptr_t>(fall), &g, 4) || !(g > 5 && g < 80)) g = 20;
            // The lift the game gives every zip. It may have added the way to the target's height itself (flag on, 23 degrees up to 30 down): taken out.
            const float dx = z.aim[0] - from[0], dz = z.aim[2] - from[2], h = std::sqrt(dx * dx + dz * dz);
            uint8_t corrected = 0;
            memory::SafeRead(reinterpret_cast<uintptr_t>(block) + 0x2c, &corrected, 1);
            const float pitch = h > 1 ? std::atan2(dy, h) * 57.2957795f : 90;
            const float lift = std::clamp(corrected && pitch > -30 && pitch < 23 ? v[1] - (dy + 1.5f) * own / h : v[1], 4.0f, 20.0f);
            float up, slow = g, rise = 0;
            if (z.line[1] > 0) {
                rise = std::fmax(std::fmin(kClimbShare * dy, kMostClimb), lift * lift / (2 * g));   // never less than the game's own hop
                up = std::fmin(std::fmax(speed * z.line[1], lift), std::sqrt(2 * rise * kHardestStop));
                slow = std::fmax(g, up * up / (2 * rise));
            } else up = lift + speed * z.line[1];
            // Never quite straight up or down: the jump takes its direction from the level part.
            const float across = std::fmax(speed * flat, 3.0f);
            const bool level = flat > 0.05f;
            const float out[3] = { (level ? z.line[0] / flat : v[0] / own) * across, up, (level ? z.line[2] / flat : v[2] / own) * across };
            memory::SafeWrite(reinterpret_cast<uintptr_t>(velocity), out, 12);
            memory::SafeWrite(reinterpret_cast<uintptr_t>(climb), &slow, 4);
            tilt::Hold(0.23 + std::clamp(up > 0 ? up / slow : 0.7f, 0.5f, 1.0f));
            LOG("web zip: boosted to %.0f m/s (had %.0f; %.0f along the line): %.0f across, %.0f up, climbs %.1f of %.1f m (the game's: %.0f and %.0f)",
                speed, had, along, across, up, rise, dy, own, v[1]);
            return r;
        }

        // ---- Two hands: the web strike press in the air, when there is nothing to strike.
        // HeroTransitionManager slot 84 (exe+97cf40) is asked each frame in the air: tunnels, vehicles, vents, perches, then the web zip on the jump press.
        // The air states ask it BEFORE slot 44 (exe+972df0), the web strike (exe+a87341, then a87367), so the order gives a strike no priority: whether
        // there is something to strike is asked here, with slot 44's own questions. If there is, the press is left alone, whether or not the strike comes
        // off. If not, slot 84 runs once more with the zip press answered yes [verified].
        using CheckFn = bool(__fastcall*)(uintptr_t, uint32_t, uint32_t);
        using StrikeFn = bool(__fastcall*)(uintptr_t, uintptr_t, bool);
        using PressedFn = bool(__fastcall*)(uintptr_t, uint32_t, float, bool, bool);   // input, action, within (s), held counts, -
        CheckFn g_check = nullptr;
        StrikeFn g_strike = nullptr;
        PressedFn g_pressed = nullptr;
        bool g_ask_zip = false, g_struck = false;          // game thread only
        double g_target_at = -10;                          // when there was last something to strike
        constexpr double kAfterTarget = 0.5;               // seconds; one press too many as an enemy goes down is not a zip
        constexpr float kPressWindow = 0.2f;               // as slot 44's and slot 84's own

        bool __fastcall PressedDetour(uintptr_t input, uint32_t action, float within, bool held, bool e) {
            return (g_ask_zip && action == actions::kWebZip) || g_pressed(input, action, within, held, e);
        }

        uintptr_t Resolve(uintptr_t handle) { return reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t)>(scan::FromRva(0x16798f0))(handle); }

        // Slot 44's questions: target kinds 6 and 1, a vehicle in reach (kind 7: it refuses, slot 91 takes the press), the target of a chase (kind 2).
        const char* StrikeTarget(uintptr_t manager) {
            const uintptr_t targeting = Resolve(manager + 0x7a4);
            if (!targeting) return "no targeting";
            const auto find = reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t, uint32_t, bool)>(scan::FromRva(0x8ff1a0));
            if (find(targeting, 6, true) || find(targeting, 1, true)) return "a strike target";
            const auto active = [&](uint32_t kind) { uint8_t f = 0; return memory::Read(targeting + 0xbab0 + kind * 0x30, f) && (f & 2); };
            if (active(7)) return "a vehicle";
            if (active(2)) {
                uintptr_t hero = 0; uint16_t more = 0; uint32_t target = 0, chased = 0;
                if (!memory::Read(manager + 8, hero) || !hero || !memory::Read(hero + 0x88, more)) return "no hero";
                const uintptr_t type = scan::FromRva(0x6dab370);   // HeroChaseZip
                const uintptr_t chase = reinterpret_cast<uintptr_t(__fastcall*)(uintptr_t, uintptr_t)>(scan::FromRva(more ? 0x16799a0 : 0x167ab40))(hero + (more ? 0x80 : 0x58), type);
                if (chase && memory::Read(chase + 0x48, chased) && memory::Read(targeting + 0xba84 + 2 * 0x30, target) && chased && chased == target) return "a chase";
            }
            return nullptr;
        }

        bool TwoHanded(uintptr_t manager, uint32_t flags, uint32_t c) {
            const settings::S s = settings::Get();
            if (!s.marker || !s.web_zips || !g_airborne.load()) return false;
            const double now = Seconds();
            __try {
                const char* const taken = StrikeTarget(manager);
                if (taken || g_struck) { g_target_at = now; g_struck = false; }
                uintptr_t input = 0, machine = 0;
                if (!memory::Read(manager + 0x60, input) || !input || !g_pressed(input, actions::kWebStrike, kPressWindow, false, false)) return false;
                static double said = 0;
                const bool quiet = now - said < 0.5;       // the press answers yes for 0.2 s
                if (now - g_target_at < kAfterTarget) {
                    if (!quiet) { said = now; LOG("web strike press: left to the game (%s)", taken ? taken : "something to strike a moment ago"); }
                    return false;
                }
                float aim[3], from[3];
                if (const Aim have = ReadAim(s, aim, from); have != Aim::Marker) {
                    if (!quiet) { said = now; LOG("web strike press: nothing to strike, no zip (%s)", have == Aim::Close ? "marker too close" : "no marker"); }
                    return false;
                }
                g_ask_zip = g_two_hands = true;
                const bool went = g_check(manager, flags, c);
                g_ask_zip = false;
                if (!went) {
                    g_two_hands = false;
                    if (!quiet) { said = now; LOG("web strike press: nothing to strike, but the game refused the zip"); }
                    return false;
                }
                // The press is used up, as slot 44 does it, so it does not also strike or zip again.
                uint8_t keep = 0;
                if (memory::Read(manager + 0x50, machine) && memory::Read(machine + 0xe00, keep) && !keep)
                    reinterpret_cast<void(__fastcall*)(uintptr_t, uint32_t, float)>(scan::FromRva(0x9097c0))(input, actions::kWebStrike, 0.0f);
                return true;
            } __except (EXCEPTION_EXECUTE_HANDLER) { g_ask_zip = g_two_hands = false; return false; }
        }

        bool __fastcall CheckDetour(uintptr_t manager, uint32_t flags, uint32_t c) {
            return g_check(manager, flags, c) || TwoHanded(manager, flags, c);
        }
        bool __fastcall StrikeDetour(uintptr_t manager, uintptr_t b, bool c) {
            const bool struck = g_strike(manager, b, c);
            if (struck) g_struck = true;                   // the wait above starts when Spider-Man is back in the air
            return struck;
        }
    }

    bool Install() {
        constexpr unsigned char kTargetBytes[] = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0xfa, 0x48, 0x8b, 0xd9 };
        constexpr unsigned char kEnterBytes[] = { 0x48, 0x8b, 0xc4, 0x55, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57 };
        constexpr unsigned char kPullBytes[] = { 0x40, 0x55, 0x53, 0x48, 0x8d, 0x6c, 0x24, 0xe8, 0x48, 0x81, 0xec, 0x18, 0x01, 0x00, 0x00 };
        constexpr unsigned char kLaunchBytes[] = { 0x48, 0x8b, 0xc4, 0x4c, 0x89, 0x48, 0x20, 0x4c, 0x89, 0x40, 0x18, 0x48, 0x89, 0x50, 0x10 };
        // Enter last: until it is in, the other three do nothing of their own.
        const bool zips = Hook(0xb0b540, kLaunchBytes, &LaunchDetour, &g_launch, "the web zip's launch") &&
               Hook(0xb0a080, kPullBytes, &PullDetour, &g_pull, "the web zip's pull") &&
               Hook(0xb065c0, kEnterBytes, &EnterDetour, &g_enter, "the web zip's start") &&
               Hook(0x99abc0, kTargetBytes, &TargetDetour, &g_target, "the web zip's target");
        if (!zips) return false;
        constexpr unsigned char kCheckBytes[] = { 0x48, 0x89, 0x5c, 0x24, 0x10, 0x44, 0x89, 0x44, 0x24, 0x18, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55 };
        constexpr unsigned char kStrikeBytes[] = { 0x44, 0x88, 0x44, 0x24, 0x18, 0x48, 0x89, 0x54, 0x24, 0x10, 0x55, 0x53, 0x56, 0x57 };
        constexpr unsigned char kPressedBytes[] = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x30, 0x0f, 0x29, 0x74 };
        // Called, not hooked. Another mod's jump at the start is fine.
        struct { uintptr_t rva; unsigned char bytes[8]; } const called[] = { { 0x8ff1a0, { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c } }, { 0x9097c0, { 0x85, 0xd2, 0x74, 0x6b, 0x53, 0x48, 0x83, 0xec } }, { 0x16798f0, { 0x8b, 0x11, 0x8b, 0xca, 0xc1, 0xe9, 0x14, 0x85 } } };
        bool two = true;
        for (const auto& f : called) {
            unsigned char b[8]{};
            if (!memory::SafeRead(scan::FromRva(f.rva), b, 8) || (std::memcmp(b, f.bytes, 8) != 0 && b[0] != 0xe9)) { LOG("exe+%llx is not the expected code", (unsigned long long)f.rva); two = false; }
        }
        two = two && Hook(0x909320, kPressedBytes, &PressedDetour, &g_pressed, "the press check") &&
              Hook(0x972df0, kStrikeBytes, &StrikeDetour, &g_strike, "the web strike") &&
              Hook(0x97cf40, kCheckBytes, &CheckDetour, &g_check, "the zip check");
        LOG("two-handed zips on the web strike press %s", two ? "ready" : "NOT available");
        return true;
    }
}
