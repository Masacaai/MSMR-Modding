#include "surfacecam.h"

#include "entity.h"
#include "log.h"
#include "memory.h"
#include "natives.h"
#include "scan.h"

#include <MinHook.h>
#include <Windows.h>
#include <intrin.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <string>

// The surface Spider-Man is on becomes the camera's floor.
//
// How (read from the exe, 2026-11-27; not from a published source):
//   - HeroCameraManager's per-frame function exe+914720 sets the follow camera's reference frame with exe+1e1e630(mover, const float3* forward, const float3* up, int flags):
//     flag 1 keeps the view's world heading (yaw is recomputed), flag 2 its world pitch; with 0 the view turns together with the frame.
//     World axes normally, a CameraOrientationVolume's axes inside one (blended). The frame lives at mover+0x200 (right, up, forward; 3 x float3).
//   - the setter is hooked and, for that one caller, handed an "up" of the mod's own; the game keeps placing the camera, colliding and mapping the stick.
//   - the surface: in HeroStateWallCrawl* the hero actor's up is the wall's normal; in HeroStateWallRunMove the state holds it at +0x258 (measured 2026-11-27); in other wall
//     states the last one is kept; anywhere else the game's own request goes through.
// "Up" follows on a critically damped spring (it starts and ends gently), slower on the way back to level, and waits a moment after Spider-Man leaves a wall.
// Corners are left to the player (decision after play tests, 2026-11-27: every correction tried did more harm than good).
namespace surfacecam {
namespace {
    constexpr uintptr_t kSetReferenceRva = 0x1e1e630, kCallerRva = 0x914bc3, kWallRunVtableRva = 0x38dbd00;
    constexpr unsigned kFrame = 0x200, kWallNormal = 0x258;
    constexpr unsigned char kBytes[] = { 0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x08, 0x48, 0x89, 0x68, 0x10, 0x48, 0x89, 0x70, 0x18, 0x57 };

    struct V { float x, y, z; };
    V operator+(V a, V b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
    V operator*(V a, float s) { return { a.x * s, a.y * s, a.z * s }; }
    float Dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
    V Cross(V a, V b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
    float Length(V a) { return std::sqrt(Dot(a, a)); }
    bool Unit(V a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z) && std::fabs(Length(a) - 1) < 0.05f; }
    V Rotate(V v, V axis, float angle) {
        const float c = std::cos(angle), s = std::sin(angle);
        return v * c + Cross(axis, v) * s + axis * (Dot(axis, v) * (1 - c));
    }

    enum Surface { kNone, kCrawl, kRun, kHeld };

    using SetReference = uintptr_t (*)(void*, const float*, const float*, int);
    SetReference g_original = nullptr;

    std::atomic<bool> g_on{ false };
    std::atomic<float> g_dwell{ 0.6f };             // seconds of continuous wall contact before the view starts to tilt (0 = at once)
    constexpr float g_rate = 5;                     // spring rate onto a surface: a change takes about 5 / rate seconds
    constexpr float g_back = 3.5f;                  // the same for the way back to level
    constexpr float g_delay = 0.55f;                // seconds off every wall before the way back starts
    float g_on_wall = 0;                             // seconds of continuous wall contact (camera thread)
    bool g_over_the_top = false, g_any_wall = false;
    constexpr float g_settle = 0.2f;                // seconds a sudden change of surface must last
    constexpr float kMaxTurn = 4.2f;                // radians per second
    // camera thread
    V g_up{ 0, 1, 0 }, g_normal{ 0, 1, 0 };
    bool g_tilted = false;
    V g_turning{ 0, 0, 0 };                         // angular velocity of "up"
    float g_off_wall = 0;                           // seconds since the last surface
    LARGE_INTEGER g_last{}, g_frequency{};

    Surface Look(V& normal) {
        uint32_t handle = 0;
        if (!memory::Read(scan::FromRva(natives::kHeroSystemRva) + 0x1C, handle) || !handle) return kNone;
        const uintptr_t hero = entity::FromHandle(handle);
        if (!hero) return kNone;
        bool crawl = false, wall = false, settled = false, top = false;
        uintptr_t run = 0;
        entity::ForEachComponent(hero, [&](const std::string& n, uintptr_t instance) {
            if (n.rfind("HeroStateWall", 0) != 0) return;
            wall = true;
            // vaulting over the top of a wall: the way back to level starts at once (the tilted view over a roof reads as upside down)
            if (n.find("TopCrest") != std::string::npos || n.find("TopMount") != std::string::npos || n.find("ToLedge") != std::string::npos) top = true;
            if (n.rfind("HeroStateWallCrawl", 0) == 0) crawl = true;
            // corners, entries and exits swing the actor's up through level (log of 2026-11-27): only plain crawling is taken at its word
            if (n == "HeroStateWallCrawlIdleLocal" || n == "HeroStateWallCrawlMoveLocal") settled = true;
            if (n == "HeroStateWallRunMoveLocal") run = instance;
        });
        g_any_wall = wall && !top;
        g_over_the_top = top;
        if (top) return kNone;
        if (crawl) {
            if (!settled) return g_tilted ? kHeld : kNone;
            uintptr_t transform = 0;
            if (memory::Read(hero, transform) && memory::Read(transform + 0x10, normal) && Unit(normal)) return kCrawl;
            return kNone;
        }
        if (run) {
            uintptr_t vtable = 0;
            if (memory::Read(run, vtable) && vtable == scan::FromRva(kWallRunVtableRva) && memory::Read(run + kWallNormal, normal) && Unit(normal)) return kRun;
        }
        return wall && g_tilted ? kHeld : kNone;
    }

    // The game's reference-frame setter: for the follow camera's per-frame caller, "up" is replaced while a surface is being followed.
    uintptr_t Hook(void* mover, const float* forward, const float* up, int flags) {
        if (scan::Rva(reinterpret_cast<uintptr_t>(_ReturnAddress())) != kCallerRva) return g_original(mover, forward, up, flags);
        V frame[3], wanted;
        const bool readable = memory::SafeRead(reinterpret_cast<uintptr_t>(mover) + kFrame, frame, sizeof(frame)) && memory::SafeRead(reinterpret_cast<uintptr_t>(up), &wanted, sizeof(wanted))
            && Unit(frame[1]) && Unit(frame[2]) && Unit(wanted);
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        const float gap = g_last.QuadPart ? float(now.QuadPart - g_last.QuadPart) / float(g_frequency.QuadPart) : 0;
        g_last = now;
        if (!readable) { g_tilted = false; return g_original(mover, forward, up, flags); }
        V normal{};
        g_any_wall = false;
        g_over_the_top = false;
        Surface surface = g_on ? Look(normal) : kNone;
        g_on_wall = g_any_wall ? g_on_wall + std::clamp(gap, 0.0f, 0.05f) : 0;
        // a short touch of a wall (hopping between buildings) leaves the view alone
        if (surface != kNone && g_on_wall < g_dwell) surface = kNone;
        // surfaces facing downward are not followed: the tilt stops at a vertical wall
        if ((surface == kCrawl || surface == kRun) && normal.y < 0) {
            normal.y = 0;
            if (Length(normal) > 0.2f) normal = normal * (1 / Length(normal));
            else surface = kNone;
        }
        if (surface == kCrawl || surface == kRun) {
            // a jump of more than 50 degrees counts only once it has lasted
            static V odd{ 0, 1, 0 };
            static float odd_for = 0;
            const float lasted = std::clamp(gap, 0.0f, 0.05f);
            if (!g_tilted || Dot(normal, g_normal) > 0.64f) { g_normal = normal; odd_for = 0; }
            else {
                odd_for = Dot(normal, odd) > 0.9f ? odd_for + lasted : 0;
                odd = normal;
                if (odd_for >= g_settle) { g_normal = normal; odd_for = 0; }
            }
        }
        // a long pause (menu, load, cutscene) starts over from whatever the camera holds
        if (gap > 0.5f) g_tilted = false;
        const float dt = std::clamp(gap, 0.0f, 0.05f);
        if (!g_tilted) {
            if (surface == kNone) return g_original(mover, forward, up, flags);
            g_up = frame[1];
            g_turning = { 0, 0, 0 };
        }
        g_off_wall = surface == kNone ? g_off_wall + dt : 0;
        // just off a wall: stay on it for a moment (a jump to the next wall then never turns back to level first); switched off, go at once
        const bool leaving = surface == kNone && (!g_on || g_over_the_top || g_off_wall >= g_delay);
        const V target = leaving ? wanted : g_normal;
        const float angle = std::acos(std::clamp(Dot(g_up, target), -1.0f, 1.0f));
        V turn_axis = Cross(g_up, target);
        if (Length(turn_axis) < 0.001f) turn_axis = angle > 1 ? frame[2] : V{ 0, 0, 0 };      // opposite: roll over around the view's forward
        else turn_axis = turn_axis * (1 / Length(turn_axis));
        const float k = leaving ? g_back : g_rate;
        g_turning = g_turning + (turn_axis * (angle * k * k) + g_turning * (-2 * k)) * dt;
        float speed = Length(g_turning);
        if (speed > kMaxTurn) { g_turning = g_turning * (kMaxTurn / speed); speed = kMaxTurn; }
        if (speed > 0.00001f) {
            g_up = Rotate(g_up, g_turning * (1 / speed), speed * dt);
            g_up = g_up * (1 / Length(g_up));
        }
        // back on the game's own up: hand the camera back
        if (leaving && std::acos(std::clamp(Dot(g_up, wanted), -1.0f, 1.0f)) < 0.009f && Length(g_turning) < 0.05f) { g_tilted = false; return g_original(mover, forward, up, flags); }
        g_tilted = true;
        // carry the camera's forward along with its up, by the smallest turn between the two
        V f = frame[2];
        V axis = Cross(frame[1], g_up);
        const float length = Length(axis);
        if (length > 0.00001f) f = Rotate(f, axis * (1 / length), std::atan2(length, Dot(frame[1], g_up)));
        const float new_forward[4] = { f.x, f.y, f.z, 0 }, new_up[4] = { g_up.x, g_up.y, g_up.z, 0 };
        return g_original(mover, new_forward, new_up, flags);
    }
}

    bool Install() {
        unsigned char actual[sizeof(kBytes)]{};
        if (!memory::SafeRead(scan::FromRva(kSetReferenceRva), actual, sizeof(actual)) || std::memcmp(actual, kBytes, sizeof(kBytes)) != 0) return false;
        QueryPerformanceFrequency(&g_frequency);
        void* target = reinterpret_cast<void*>(scan::FromRva(kSetReferenceRva));
        return MH_CreateHook(target, reinterpret_cast<void*>(&Hook), reinterpret_cast<void**>(&g_original)) == MH_OK && MH_EnableHook(target) == MH_OK;
    }

    void Set(bool on, float dwell) {
        g_dwell = dwell;
        if (g_on.exchange(on) != on) LOG("surface camera %s", on ? "on" : "off");
    }
}
