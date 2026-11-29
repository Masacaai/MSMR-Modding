// Fresh Perspectives: opening the map lifts the gameplay camera up and out above Spider-Man, and only then does the map appear; closing it brings the camera back to the view
// it left. The flight is set in Settings > FRESH PERSPECTIVES (THE SWITCH style adds a blur and a flash, screenfx.cpp). When the player is idle the camera pulls back to an
// view and circles Spider-Man through a few shots (idlecam.cpp) until any input, with the HUD faded out (hudfade.cpp) and letterbox bars (screenfx.cpp). On walls,
// the surface becomes the camera's floor (surfacecam.cpp). Spider-Man.exe 4.0630.0.0 only.
//
// Camera method and addresses from Ilya Mezerowsky's SpidyVR (GPL-3.0, src/game_bridge.cpp): the follow camera's mover ends its frame in a "commit" that places the camera actor;
// after the original call, mover+8 -> transform pointer, a 4x4 with rows right / up / forward / position, and the position goes through the game's own setter.
// Read from the exe or found in game for this mod (not from a published source):
//   - the map button: the player HUD's update (around exe+761360) asks two input-gesture functions (exe+1698670, exe+1698490) every frame while no menu is open whether the
//     kSystemPause2 action fired, and opens the map if so. Hooking both and checking the return address lets the mod hold that "yes" back until the camera is up.
//   - menu state: [exe+6d89960 + 0xa0] == 1 while no menu is open (the same code requires it before opening the map).
//   - the follow camera's own tilt: mover+0x2b8 = minus the view pitch in radians. After a map visit the game takes the top view's tilt as its own; the mod writes the old one back.
// Log: scripts\FreshPerspectives.log.
#include "flight.h"
#include "hudfade.h"
#include "idlecam.h"
#include "menu.h"
#include "screenfx.h"
#include "settings.h"
#include "surfacecam.h"

#include "entity.h"

#include "log.h"
#include "memory.h"
#include "natives.h"
#include "actions.h"
#include "psinput.h"
#include "scan.h"

#include <MinHook.h>
#include <Windows.h>
#include <Xinput.h>
#include <intrin.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <string>
#include <thread>

namespace {
    using flight::V;

    constexpr uintptr_t kCommitRva = 0x1e1d600, kSetPositionRva = 0x191c590, kFollowVtableRva = 0x3871fd8;
    constexpr unsigned char kCommitBytes[] = { 0x48, 0x83, 0xec, 0x38, 0xf2, 0x0f, 0x10, 0x81, 0x3c, 0x03, 0, 0 };
    constexpr unsigned char kSetterBytes[] = { 0x0f, 0x10, 0x51, 0x30, 0x4c, 0x8b, 0xc1, 0x8b, 0x02 };
    constexpr uintptr_t kGestureRva[2] = { 0x1698670, 0x1698490 };
    constexpr uintptr_t kCallSiteRva[2] = { 0x761397, 0x761402 };    // the two map-button calls in the player HUD's update (5-byte calls: return address = site + 5)
    constexpr uintptr_t kPauseObjectRva = 0x6d89960, kPauseState = 0xa0;
    constexpr uintptr_t kWhichGestureRva = 0x7a88b10;                 // the byte the HUD uses to pick which of the two answers counts (0 = the first)
    constexpr unsigned char kGestureBytes[] = { 0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x08, 0x48 };
    constexpr uintptr_t kMoverTilt = 0x2b8, kMoverYaw = 0x2b4;     // two floats from kMoverYaw: yaw, pitch
    constexpr DWORD kOpenTimeoutMs = 1000;       // the press was handed to the game but no menu appeared (the game refused it): come back down
    constexpr float kSwitchStrength = 0.55f;     // how strong THE SWITCH's blur and flash are
    constexpr float kIdleLeash = 15.0f;          // metres: if the point the idle camera circles moves this far, something is happening after all

    using Commit = void (*)(void*, void*);
    using SetPosition = void (*)(void*, const float*);
    using Gesture = uint64_t (*)(void*, void*, void*, void*);
    Commit g_original = nullptr;
    Gesture g_gesture[2] = {};

    enum class Phase { Idle, Rising, Opening, InMap };       // the map flight; the idle camera runs in Idle
    std::atomic<Phase> g_phase{ Phase::Idle };
    constexpr float kFadeOut = 0.22f, kFadeIn = 0.35f;      // seconds: to black as the climb ends, and back once the map (or the game) is there
    std::atomic<bool> g_faded{ false };                     // the picture was sent to black for a map change

    void FadeBack() {
        if (g_faded.exchange(false)) screenfx::Fade(0, kFadeIn);
    }
    std::atomic<bool> g_up{ false };             // where the camera should be
    std::atomic<bool> g_ready{ false };          // fully up and the hang time is over
    std::atomic<bool> g_resting{ true };         // not between the two ends
    std::atomic<unsigned> g_commits{ 0 }, g_released_frame{ 0 };
    std::atomic<DWORD> g_last_commit{ 0 }, g_opening_since{ 0 };
    std::atomic<bool> g_idle{ false };           // the flight under way is the idle camera
    std::atomic<DWORD> g_input_at{ 0 };          // tick count of the last sign of the player (or of anything that rules the idle camera out)
    std::atomic<DWORD> g_queued{ 0 };            // the map button was pressed while the camera was still coming home (when: tick count), 0 = nothing waiting

    // Camera-thread state of the flight under way.
    flight::Params g_params;
    flight::View g_saved{};                      // the player's view at takeoff
    float g_t = 0;                               // 0 = the player's view, 1 = fully up
    float g_hung = 0;                            // seconds spent at the top
    idlecam::Director g_director;                // the idle camera's shots
    V g_pivot_offset{};                          // from Spider-Man's position to the point the idle camera circles
    int g_idle_shown = -1;
    float g_clock = 0;
    V g_pivot0{};                                // where the idle camera started circling
    bool g_flight_idle = false;                  // g_params are the idle camera's
    std::atomic<bool> g_active{ false };         // from the first frame up until the last frame down
    int g_report = 0;                            // frames left until the view is logged again after landing
    uintptr_t g_camera = 0;                      // the camera transform of the flight under way
    float g_tilt = 0;
    bool g_tilt_ok = false;
    bool g_was_hidden = false;
    LARGE_INTEGER g_last{}, g_freq{};

    float PitchOf(V f) { return std::asin(std::clamp(f.y, -1.0f, 1.0f)); }

    void LogView(const char* what, V f) {
        LOG("%s: pitch %.1f, heading %.1f", what, PitchOf(f) * 57.29578f, std::atan2(f.x, f.z) * 57.29578f);
    }

    bool ValidTransform(const float* m) {
        for (int i = 0; i < 16; ++i)
            if (!std::isfinite(m[i]) || std::fabs(m[i]) > 1e6f) return false;
        for (int r = 0; r < 3; ++r) {
            const float n = m[r * 4] * m[r * 4] + m[r * 4 + 1] * m[r * 4 + 1] + m[r * 4 + 2] * m[r * 4 + 2];
            if (std::fabs(n - 1) > .05f) return false;
        }
        return true;
    }

    void KeepTilt(uintptr_t mover) {
        if (g_tilt_ok) memory::Write(mover + kMoverTilt, g_tilt);
    }

    void WriteView(const flight::View& v) {
        const float rows[3][3] = { { v.right.x, v.right.y, v.right.z }, { v.up.x, v.up.y, v.up.z }, { v.forward.x, v.forward.y, v.forward.z } };
        if (g_camera)
            for (int i = 0; i < 3; ++i) memory::SafeWrite(g_camera + i * 16, rows[i], sizeof(rows[i]));
    }

    // Diagnostic for the part of the return that is not solved yet: which camera fields hold the TOP tilt right after a map visit? (log only)
    void LogTopTilt(uintptr_t mover, float top_rad) {
        if (std::fabs(top_rad - PitchOf(g_saved.forward)) < 0.25f) return;
        int found = 0;
        for (uintptr_t at = 0; at < 0x1800 && found < 24; at += 0x100) {
            float block[0x40] = {};
            if (!memory::SafeRead(mover + at, block, sizeof(block))) break;
            for (int i = 0; i < 0x40 && found < 24; ++i)
                if (std::fabs(std::fabs(block[i]) - std::fabs(top_rad)) < 0.004f) {
                    LOG("after the map: mover+0x%x = %.3f (the top tilt)", unsigned(at + i * 4), block[i]);
                    ++found;
                }
        }
        if (!found) LOG("after the map: no mover field holds the top tilt");
    }

    flight::Params IdleParams() {
        flight::Params p;
        p.rise_seconds = 3.5f; p.land_seconds = 0.45f;      // drifts out slowly, comes straight back
        p.top_distance = 28.0f; p.top_pitch = -35.0f;       // an isometric view
        return p;
    }

    // Spider-Man's position, the surface underneath and what kind of place it is. false: not readable.
    bool Hero(V& position, V& up, idlecam::Place& place) {
        uint32_t handle = 0;
        uintptr_t transform = 0;
        if (!memory::Read(scan::FromRva(natives::kHeroSystemRva) + 0x1C, handle) || !handle) return false;
        const uintptr_t hero = entity::FromHandle(handle);
        float t[16];
        if (!hero || !memory::Read(hero, transform) || !memory::SafeRead(transform, t, sizeof(t)) || !ValidTransform(t)) return false;
        bool wall = false, perch = false;
        entity::ForEachComponent(hero, [&](const std::string& n, uintptr_t) {
            if (n.rfind("HeroStateWall", 0) == 0) wall = true;
            if (n.rfind("HeroStatePerch", 0) == 0) perch = true;
        });
        position = { t[12], t[13], t[14] };
        up = { 0, 1, 0 };
        place = perch ? idlecam::kPerch : idlecam::kGround;
        if (wall) {
            // crawling, the body's up is the wall's normal; sitting on the wall, up is the sky and "forward" points out from the wall (recordings of 2026-11-27)
            const bool crawl = std::fabs(t[5]) < std::fabs(t[9]);
            const V out = crawl ? V{ t[4], 0, t[6] } : V{ t[8], 0, t[10] };
            if (flight::Dot(out, out) > 0.25f) { up = flight::Norm(out); place = idlecam::kWall; }
        }
        return true;
    }

    void StartIdle(const flight::View& saved, V camera) {
        const settings::S s = settings::Get();
        V position{}, up{ 0, 1, 0 };
        idlecam::Place place = idlecam::kGround;
        V pivot = camera + saved.forward * flight::kPivotDistance;
        g_pivot_offset = {};
        if (Hero(position, up, place)) {
            if (!s.idle_places) { up = { 0, 1, 0 }; place = idlecam::kGround; }
            g_pivot_offset = up * (place == idlecam::kWall ? 0.5f : 0.9f);
            pivot = position + g_pivot_offset;
        } else {
            g_pivot_offset = { 1e9f, 0, 0 };         // no hero: circle the point the player's view was on
        }
        g_pivot0 = pivot;
        g_director.Start(saved, up, place, s.idle_shots, s.shot_seconds);
        g_idle_shown = -1;
        static const char* const names[] = { "ground", "perch", "wall" };
        LOG("idle camera: %s", names[place]);
    }

    V IdlePivot() {
        V position{}, up{};
        idlecam::Place place;
        if (g_pivot_offset.x < 1e8f && Hero(position, up, place)) return position + g_pivot_offset;
        return g_pivot0;
    }

    void Drive(uintptr_t mover) {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        const float gap = g_last.QuadPart ? float(now.QuadPart - g_last.QuadPart) / float(g_freq.QuadPart) : 0;
        float dt = gap;
        g_last = now;
        dt = std::clamp(dt, 0.0f, 0.05f);
        const bool up = g_up.load();
        if (!g_active && !up && g_report <= 0) return;

        uintptr_t holder = 0, camera = 0;
        float m[16];
        if (!memory::Read(mover + 8, holder) || !memory::Read(holder, camera) || !memory::SafeRead(camera, m, sizeof(m)) || !ValidTransform(m)) return;
        // the idle camera was cut off (a cutscene or a load took the camera): forget it rather than fly home from somewhere else
        if (g_active && g_flight_idle && (camera != g_camera || gap > 0.5f)) {
            g_active = false; g_up = false; g_idle = false; g_resting = true;
            g_input_at = GetTickCount();
            LOG("idle camera: dropped (the follow camera went away)");
            return;
        }
        if (!g_active && !up) {                      // a while after landing: did the game keep the restored view?
            if (--g_report == 0) LogView("one second after landing", { m[8], m[9], m[10] });
            return;
        }
        if (!g_active) {                             // first frame of a flight: the transform is still the player's own view
            g_active = true;
            g_report = 0;
            g_t = 0; g_hung = 0; g_clock = 0; g_was_hidden = false;
            g_flight_idle = g_idle.load();
            g_params = g_flight_idle ? IdleParams() : settings::Flight(GetTickCount());
            g_pivot0 = V{ m[12], m[13], m[14] } + V{ m[8], m[9], m[10] } * flight::kPivotDistance;
            g_saved = { { m[0], m[1], m[2] }, { m[4], m[5], m[6] }, { m[8], m[9], m[10] } };
            if (g_flight_idle) StartIdle(g_saved, { m[12], m[13], m[14] });
            g_tilt_ok = memory::Read(mover + kMoverTilt, g_tilt) && std::isfinite(g_tilt) && std::fabs(g_tilt + PitchOf(g_saved.forward)) < 0.15f;
            LogView("takeoff from", g_saved.forward);
        }
        g_camera = camera;
        g_clock += dt;
        const float seconds = std::max(0.05f, up ? g_params.rise_seconds : g_params.land_seconds);
        g_t = std::clamp(g_t + (up ? dt : -dt) / seconds, 0.0f, 1.0f);
        if (g_t >= 1) {
            g_hung += dt;
        }
        V idle_pivot{};
        if (g_flight_idle) {
            idle_pivot = IdlePivot();
            const V moved = idle_pivot - g_pivot0;
            if (up && flight::Dot(moved, moved) > kIdleLeash * kIdleLeash) { g_input_at = GetTickCount(); g_up = false; LOG("idle camera: Spider-Man moved"); }
        }
        g_ready = g_t >= 1 && g_hung >= g_params.hang_seconds;
        // the last moments before the map: to black
        if (!g_flight_idle && up && g_phase.load() == Phase::Rising && !g_faded && settings::Get().map_fade
            && (1 - g_t) * seconds + std::max(0.0f, g_params.hang_seconds - g_hung) <= kFadeOut) {
            g_faded = true;
            screenfx::Fade(1, kFadeOut);
        }
        g_resting = g_t >= 1 || g_t <= 0;
        KeepTilt(mover);

        const bool hidden = g_phase.load() == Phase::InMap;     // the map covers the screen: give the game the player's own angle to carry on from
        if (hidden) { WriteView(g_saved); g_was_hidden = true; return; }
        if (g_was_hidden) { g_was_hidden = false; LogTopTilt(mover, (g_params.style == flight::kSwitch ? -89.0f : g_params.top_pitch) * 3.14159265f / 180); }

        const V game{ m[12], m[13], m[14] };
        const flight::Pose pose = g_flight_idle ? g_director.Step(game, idle_pivot, g_t, dt, !up) : flight::Evaluate(g_params, g_saved, game, g_t, up, 0, g_clock);
        if (g_flight_idle) {
            if (g_director.Shown() != g_idle_shown) { g_idle_shown = g_director.Shown(); LOG("idle camera: shot %d", g_idle_shown); }
            const settings::S now_set = settings::Get();
            screenfx::SetBars(now_set.bars_aspect, g_t * g_t * (3 - 2 * g_t));
        }
        WriteView(pose.view);
        const float at[4] = { pose.position.x, pose.position.y, pose.position.z, 1 };
        __try { reinterpret_cast<SetPosition>(scan::FromRva(kSetPositionRva))(reinterpret_cast<void*>(camera), at); } __except (EXCEPTION_EXECUTE_HANDLER) {}
        const flight::Fx fx = flight::Effect(g_params, g_t, up);
        screenfx::Set(fx.blur * kSwitchStrength, fx.flash * kSwitchStrength);
        if (!up && g_t <= 0) {                       // that was the remembered view exactly: let go
            g_active = false; g_resting = true; g_report = 60;
            if (g_flight_idle) g_idle = false;
            if (g_params.style == flight::kSwitch)
                LOG("switch effect so far: %u frames shown, %u wanted the effect, %u drawn%s", screenfx::PresentsSeen(), screenfx::PresentsWanted(), screenfx::FramesDrawn(),
                    screenfx::Failed() ? " (failed)" : "");
        }
    }

    int MenuState() {
        int state = -1;
        memory::Read(scan::FromRva(kPauseObjectRva) + kPauseState, state);
        return state;
    }

    void Down(const char* why) {
        // leaving the map: come in from black (the game is already back on the screen when this is noticed)
        if (g_phase.load() == Phase::InMap && settings::Get().map_fade) { screenfx::Fade(1, 0); g_faded = true; }
        FadeBack();
        g_phase = Phase::Idle;
        g_up = false;
        g_ready = false;
        g_input_at = GetTickCount();
        LOG("coming down: %s (menu state %d)", why, MenuState());
    }

    // Watches the map after the press was handed to the game. Runs from both hooks, so it keeps going whichever of them the game still calls while the map is up.
    void Watch() {
        const Phase phase = g_phase.load();
        if (phase == Phase::Opening) {
            const int state = MenuState();
            if (state != 1) { g_phase = Phase::InMap; WriteView(g_saved); FadeBack(); LOG("map open (menu state %d)", state); }
            else if (GetTickCount() - g_opening_since.load() > kOpenTimeoutMs) Down("the map did not open");
        } else if (phase == Phase::InMap && MenuState() == 1) {
            Down("map closed");
        }
    }

    // `result` = the game's own answer to "did the map button fire this frame" (low byte). Returns the answer the HUD gets.
    uint64_t MapButton(int n, uint64_t result) {
        Watch();
        uint8_t which = 0;
        memory::Read(scan::FromRva(kWhichGestureRva), which);
        const bool fired = (result & 0xff) != 0 && n == (which ? 1 : 0);   // the other gesture's answer is ignored by the game
        const uint64_t no = result & ~uint64_t(0xff), yes = no | 1;
        switch (g_phase.load()) {
        case Phase::Idle: {
            if (fired) g_input_at = GetTickCount();
            if (fired && g_idle.load()) {                    // the map button ends the idle camera; the map flight follows once the camera is home
                g_up = false;
                if (g_active.load() && settings::Get().enabled) {
                    g_resting = false;
                    g_queued = GetTickCount();
                    return no;
                }
                if (!g_active.load()) g_idle = false;        // it had not left yet
            }
            // only while the follow camera is the live one (not mid-fight or in a cutscene) and the mod is on
            const bool can = !g_up.load() && MenuState() == 1 && GetTickCount() - g_last_commit.load() < 200 && settings::Get().enabled;
            if (fired && can && !g_resting.load()) {         // pressed during the landing: remember it and take off again once home
                g_queued = GetTickCount();
                return no;
            }
            const bool queued = g_queued.load() && GetTickCount() - g_queued.load() < 6000;
            if ((fired || queued) && can && g_resting.load()) {
                g_queued = 0;
                g_ready = false;
                g_idle = false;
                g_phase = Phase::Rising;
                g_up = true;
                LOG("map button: taking off");
                return no;
            }
            return result;
        }
        case Phase::Rising:
            if (g_ready.load()) {
                g_released_frame = g_commits.load();
                g_opening_since = GetTickCount();
                g_phase = Phase::Opening;
                LOG("at the top: opening the map");
                return yes;
            }
            if (GetTickCount() - g_last_commit.load() > 500) { Down("the follow camera stopped on the way up"); return result; }
            return no;
        case Phase::Opening:
            // both calls of that same frame must say yes: which one the HUD uses depends on a setting
            return g_released_frame.load() == g_commits.load() ? yes : no;
        default:
            return result;
        }
    }

    template <int N> uint64_t GestureHook(void* a, void* b, void* c, void* d) {
        const uintptr_t from = reinterpret_cast<uintptr_t>(_ReturnAddress());
        const uint64_t result = g_gesture[N](a, b, c, d);
        return from == scan::FromRva(kCallSiteRva[N] + 5) ? MapButton(N, result) : result;
    }

    void CommitHook(void* self, void* target) {
        uintptr_t vtable = 0;
        const bool follow = memory::Read(reinterpret_cast<uintptr_t>(self), vtable) && vtable == scan::FromRva(kFollowVtableRva);
        if (follow && g_active) KeepTilt(reinterpret_cast<uintptr_t>(self));   // before the game's own update too
        g_original(self, target);
        if (follow) {
            ++g_commits;
            g_last_commit = GetTickCount();
            Watch();
            Drive(reinterpret_cast<uintptr_t>(self));
        }
    }

    bool Matches(uintptr_t rva, const unsigned char* bytes, size_t size) {
        unsigned char actual[32]{};
        return size <= sizeof(actual) && memory::SafeRead(scan::FromRva(rva), actual, size) && std::memcmp(actual, bytes, size) == 0;
    }

    // The game's bytes, or a jump another script's hook put there (Wall-Running Unlocked hooks both camera functions too): calls go through its hook.
    bool MatchesOrHooked(uintptr_t rva, const unsigned char* bytes, size_t size) {
        unsigned char first = 0;
        return Matches(rva, bytes, size) || (memory::Read(scan::FromRva(rva), first) && first == 0xe9);
    }

    // The call instruction at a map-button site still calls the function the mod hooks.
    bool CallSiteOk(int n) {
        unsigned char op = 0;
        int rel = 0;
        const uintptr_t at = scan::FromRva(kCallSiteRva[n]);
        return memory::Read(at, op) && op == 0xe8 && memory::Read(at + 1, rel) && at + 5 + rel == scan::FromRva(kGestureRva[n]);
    }

    bool Hook(uintptr_t rva, void* detour, void** original) {
        void* at = reinterpret_cast<void*>(scan::FromRva(rva));
        return MH_CreateHook(at, detour, original) == MH_OK && MH_EnableHook(at) == MH_OK;
    }

    bool PadActive() {
        using GetState = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
        static const GetState get = [] {
            HMODULE m = LoadLibraryA("xinput1_4.dll");
            if (!m) m = LoadLibraryA("xinput9_1_0.dll");
            return m ? reinterpret_cast<GetState>(GetProcAddress(m, "XInputGetState")) : nullptr;
        }();
        for (DWORD i = 0; get && i < 4; i++) {
            XINPUT_STATE s{};
            if (get(i, &s) != ERROR_SUCCESS) continue;
            const XINPUT_GAMEPAD& p = s.Gamepad;
            if (p.wButtons || p.bLeftTrigger > 30 || p.bRightTrigger > 30 || std::abs(int(p.sThumbLX)) > 9000 || std::abs(int(p.sThumbLY)) > 9000
                || std::abs(int(p.sThumbRX)) > 9000 || std::abs(int(p.sThumbRY)) > 9000) return true;
        }
        return false;
    }

    // A key or mouse button held, or the pointer moved. (Windows' own "last input" time is no use: a resting DualSense resets it all the time.)
    bool KeysOrMouseActive() {
        static POINT last{ -100000, -100000 };
        bool active = false;
        for (int vk = 1; vk < 255 && !active; ++vk)
            if (!(vk >= 0xc3 && vk <= 0xda) && (GetAsyncKeyState(vk) & 0x8000)) active = true;     // 0xc3..0xda are gamepad keys
        POINT p;
        if (GetCursorPos(&p)) {
            if (last.x != -100000 && (std::abs(p.x - last.x) > 2 || std::abs(p.y - last.y) > 2)) active = true;
            last = p;
        }
        return active;
    }

    // Hands the surface camera and the HUD their settings; runs every 30 ms.
    void Features() {
        const settings::S s = settings::Get();
        surfacecam::Set(s.wall_camera, s.wall_dwell);
        hudfade::Set(g_idle.load() && g_up.load() && s.idle_hides_hud);
    }

    // Runs every 30 ms: notes any sign of the player, starts the idle camera after the IDLE DELAY row's time without one, and ends it at the first.
    void WatchIdle() {
        static DWORD last_pad = 0, counting_since = 0;
        const DWORD now = GetTickCount();
        bool input = KeysOrMouseActive();
        if (PadActive()) input = true;                         // Xbox pads (XInput)
        const DWORD pad = psinput::LastInputTick();            // PlayStation pads, which the game reads directly
        if (pad != last_pad) { input = true; last_pad = pad; }
        // The game's own actions (sticks, jump, swing, ...) on any device: the only sign of a pad under Steam Input, which hides it from XInput and HID
        static DWORD last_action = 0;
        const DWORD action = actions::LastActivityTick();
        if (action != last_action) { input = true; last_action = action; }

        DWORD pid = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &pid);
        const bool in_play = pid == GetCurrentProcessId() && MenuState() == 1 && now - g_last_commit.load() < 200 && g_phase.load() == Phase::Idle;
        if (input || !in_play || !settings::Get().idle) {
            counting_since = 0;
            g_input_at = now;
            if (g_idle.load() && g_up.load()) { g_up = false; LOG("idle camera: coming back"); }
            return;
        }
        if (!counting_since) counting_since = now;
        const DWORD after = settings::Get().idle_ms;
        const bool waiting = g_queued.load() && now - g_queued.load() < 6000;   // a map press waiting for the camera comes first
        if (!g_up.load() && g_resting.load() && !waiting && now - g_input_at.load() >= after) {
            g_idle = true;
            g_up = true;
            LOG("idle camera: pulling back");
        }
    }

    bool GameHdr() {
        DWORD value = 0, size = sizeof(value);
        return RegGetValueA(HKEY_CURRENT_USER, "SOFTWARE\\Insomniac Games\\Marvel's Spider-Man Remastered\\Graphics", "HDR", RRF_RT_REG_DWORD, nullptr, &value, &size) == ERROR_SUCCESS && value != 0;
    }

    std::string ModuleDir() {
        HMODULE self = nullptr;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)&ModuleDir, &self);
        char path[MAX_PATH];
        GetModuleFileNameA(self, path, MAX_PATH);
        std::string s(path);
        return s.substr(0, s.find_last_of("\\/"));
    }

    void Main() {
        logging::Init(ModuleDir() + "\\FreshPerspectives.log");
        LOG("Fresh Perspectives 1.0.0 loaded");
        settings::Load();
        QueryPerformanceFrequency(&g_freq);
        const MH_STATUS init = MH_Initialize();
        if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) { LOG("MinHook would not start; disabled"); return; }
        // the surface camera stands on its own: it goes in even if the camera hooks below cannot
        const int found = natives::ResolveAll();
        LOG("%d/%d game addresses as expected", found, int(natives::Count));
        const bool actors = natives::Get(natives::ActorTable) && natives::Get(natives::ActorCount);
        LOG("surface camera %s", actors && surfacecam::Install() ? "ready" : "NOT available (unexpected code)");
        const uint32_t code = menu::Install();
        if (code) LOG("menu: not added (error %u); the ini file still works", code);
        if (!MatchesOrHooked(kCommitRva, kCommitBytes, sizeof(kCommitBytes)) || !MatchesOrHooked(kSetPositionRva, kSetterBytes, sizeof(kSetterBytes))
            || !Hook(kCommitRva, reinterpret_cast<void*>(&CommitHook), reinterpret_cast<void**>(&g_original))) {
            LOG("camera functions not as expected (wrong game build, or another mod changed them); no map flight or idle camera");
            for (;;) { Features(); Sleep(30); }
        }
        LOG("HUD fade %s", hudfade::Install() ? "ready" : "NOT available");
        bool map_ok = true;
        for (int n = 0; n < 2; ++n) map_ok = map_ok && Matches(kGestureRva[n], kGestureBytes, sizeof(kGestureBytes)) && CallSiteOk(n);
        map_ok = map_ok && Hook(kGestureRva[0], reinterpret_cast<void*>(&GestureHook<0>), reinterpret_cast<void**>(&g_gesture[0]))
                        && Hook(kGestureRva[1], reinterpret_cast<void*>(&GestureHook<1>), reinterpret_cast<void**>(&g_gesture[1]));
        LOG("ready. map button %s", map_ok ? "connected" : "NOT connected (unexpected code at the map-button site)");
        psinput::Start();
        g_input_at = GetTickCount();
        bool effects = false, input = false;
        for (;;) {
            // The picture effect is hooked only once a flight that uses it can happen, and only after the follow camera has run for a while: its setup makes a throwaway
            // swap chain, and doing that while the game was still starting its graphics crashed the Steam overlay (stack overflow, 2026-11-27).
            const settings::S now = settings::Get();
            const bool switching = now.enabled && (now.flight.style == flight::kSwitch || settings::Choice(settings::kVibe) == settings::kSurprise);
            if (!effects && g_commits.load() > 300 && (switching || (now.enabled && now.map_fade) || (now.idle && now.bars_aspect > 0))) {
                effects = true;
                screenfx::Install(GameHdr(), [](const char* line) { LOG("%s", line); });
            }
            // hooked once the follow camera has run for a while: by then the other scripts' own start-up hooks are in
            if (!input && g_commits.load() > 100) {
                input = true;
                LOG("input: game actions %s", actions::Install() ? "connected" : "NOT available (unexpected code); a Steam Input pad will not end the idle camera");
            }
            WatchIdle();
            Features();
            if (g_phase.load() == Phase::InMap && MenuState() != 1) WriteView(g_saved);   // the game may not call either hook while the map is up
            Sleep(30);
        }
    }
}

BOOL APIENTRY DllMain(HMODULE, DWORD, LPVOID) { return TRUE; }

extern "C" __declspec(dllexport) void script_enable() { std::thread(Main).detach(); }
