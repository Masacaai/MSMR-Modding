#include "slide.h"

#include "charge.h"

#include "actions.h"
#include "entity.h"
#include "log.h"
#include "memory.h"
#include "natives.h"
#include "scan.h"

#include <MinHook.h>
#include <Windows.h>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>

// Read from the exe and a log of the game's input questions (2026-11-28; not from a published source):
//   exe+169a690(controller, ref*) returns the state of the action whose name hash is at ref+0x14. On walls the mod answers two of them itself:
//     the dodge action (kRoll)          -> nothing, so dodge no longer dismounts;
//     the wall-run action (kWallRun)    -> while a slide is on, the dodge button's own state, so holding dodge starts and keeps up a wall run.
// Whether dodge is held is the game's own answer too: exe+1697fa0(controller, state) is the action's value (0 or 1 for a button), whatever it is bound to,
// on a pad or on keyboard and mouse (docs/internals/camera-time-and-input.md).
namespace slide {
    namespace {
        // The lookup is hooked once per DLL in common/game/actions.cpp (other scripts' hooks chain on it); this mod answers through its filter.
        constexpr uint32_t kRoll = actions::kRoll, kWallRun = 0x74465ea1;
        constexpr ULONGLONG kFresh = 250;                           // ms: an older reading counts as released
        using Fn = uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t);
        // No start for a slide: the crawl-into-run state asks exe+b5ac90(component) whether its animation is over (it is its only user) and is told yes at once.
        constexpr uintptr_t kStartOverRva = 0xb5ac90;
        constexpr unsigned char kStartOverBytes[] = { 0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0xd9, 0xe8, 0x72, 0x19, 0x58, 0x01, 0x0f };
        Fn g_start_over = nullptr;
        // Jumping off as a slide ends: the way back to the crawl (update exe+b54330, the manager at state+0x108) asks nothing about the jump button until its animation is
        // over. While it is a slide's ending it is also asked what the clinging crawl asks (exe+b43953): the manager's wall jump, function 52 of vtable exe+38b4350
        // (exe+974c90), which reads the button itself and does nothing without it.
        constexpr uintptr_t kBackRva = 0xb54330, kJumpRva = 0x974c90, kManagerRva = 0x38b4350;
        constexpr unsigned kManagerAt = 0x108, kJumpSlot = 52;
        constexpr unsigned char kBackBytes[] = { 0x40, 0x53, 0x48, 0x83, 0xec, 0x30, 0x48, 0x8b, 0xd9, 0x48, 0x8d, 0x15, 0xe0 };
        constexpr unsigned char kJumpBytes[] = { 0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x08, 0x48, 0x89, 0x70, 0x18, 0x48, 0x89, 0x78 };
        using Jump = uint8_t (*)(uintptr_t, uint8_t, int, int, void*, float);
        Fn g_back = nullptr;
        constexpr uintptr_t kRunIdleRva = 0xb63e20;                 // the standing wall run's update (the moving one is wallrun.cpp's own hook)
        constexpr unsigned char kRunIdleBytes[] = { 0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x08, 0x48, 0x89, 0x68, 0x10, 0x48, 0x89, 0x70 };
        Fn g_run_idle = nullptr;
        // The perch's update (exe+b4a7d0) answers a jump press by only dropping into the crawl; a charged jump makes the wall jump itself first.
        constexpr uintptr_t kPerchRva = 0xb4a7d0;
        constexpr unsigned char kPerchBytes[] = { 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x48, 0x81, 0xec, 0x90 };
        Fn g_perch = nullptr;
        std::atomic<ULONGLONG> g_jumped_at{ 0 };
        constexpr ULONGLONG kRunsOn = 200;                          // ms

        std::atomic<bool> g_enabled{ false }, g_on_wall{ false }, g_asked{ false }, g_armed{ false }, g_running{ false }, g_posing{ false }, g_from_run{ false }, g_held{ false };
        std::atomic<uint64_t> g_dodge_state{ 0 }, g_controller{ 0 };
        std::atomic<ULONGLONG> g_read_at{ 0 };

        // On the game's thread, along with the game's own questions to the hero's controller: the dodge action's state and whether it is held.
        // (A small reference of our own, the way the game's code asks for an action: the name's hash at +0x14.)
        void ReadDodge(uint64_t controller) {
            static thread_local actions::Ref ref{ 0, 0, 0, kRoll };
            if (ref.controller != controller) ref = { controller, 0, 0, kRoll };
            const uint64_t state = actions::Lookup(controller, &ref);
            g_dodge_state = state;
            g_held = state && actions::StateValue(controller, state) > 0.5f;
            g_read_at = GetTickCount64();
        }

        // A slide needs no direction from the player, but the game starts and keeps a wall run only while the move input is pushed (play test, 2026-11-29).
        // While dodge is held and the vertical input is at rest, the mod supplies a pull downward: the stick function (exe+1f2dd10) reads each source's current
        // value at +0x10 through this same lookup. The value is one no stick gives exactly, so that it can be told from the player's own.
        constexpr float kSupplied = 0.9987f, kRest = 0.25f;
        std::atomic<float> g_down{ -1 };                            // the sign of "downward" on the vertical move action
        std::atomic<ULONGLONG> g_supplied_at{ 0 };

        // No C++ objects here (SEH).
        void SetValue(uint64_t controller, uint64_t state, float value) {
            using Sources = uint32_t (*)(uint64_t, uint64_t, uint64_t*, uint32_t, uint8_t);
            __try {
                uint64_t found[16]{};
                const Sources get = *reinterpret_cast<Sources*>(*reinterpret_cast<uint64_t*>(controller));
                const uint32_t n = get(controller, state, found, 16, 1);
                for (uint32_t i = 0; i < n && i < 16; ++i) {
                    if (!found[i] || (*reinterpret_cast<uint8_t*>(found[i] + 0x0c) & 1)) continue;
                    *reinterpret_cast<float*>(found[i] + 0x10) = value;
                    return;
                }
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }

        void SupplyStick(uint64_t controller, uint64_t state) {
            const float value = actions::StateValue(controller, state), size = std::fabs(value);
            if (size > kRest && std::fabs(size - kSupplied) > 0.0001f) return;      // the player's own
            SetValue(controller, state, kSupplied * g_down);
            g_supplied_at = GetTickCount64();
        }

        uint64_t Filter(uint64_t controller, uint32_t hash, uint64_t result) {
            if (hash == kRoll && result) g_controller = controller;       // the hero's controller
            // the charged jump answers about the jump buttons, with or without the slide
            if (controller == g_controller) result = charge::Filter(controller, hash, result, g_on_wall);
            if (!g_enabled) return result;
            if (controller == g_controller) ReadDodge(controller);
            if (hash == actions::kMoveY && result && controller == g_controller && g_asked && g_held && g_on_wall) SupplyStick(controller, result);
            if (hash == kRoll) {
                if (g_on_wall) return 0;
            } else if (hash == kWallRun && g_asked && g_armed && g_held) {
                // g_held was read just now: from the question on which dodge is let go, the game gets the real wall-run button again. Waiting for the
                // worker to end the slide showed the game a released button first, and a held wall run dropped to the crawl before restarting.
                if (const uint64_t dodge = g_dodge_state) return dodge;
            }
            return result;
        }

        uint64_t StartOverHook(uint64_t component, uint64_t b, uint64_t c, uint64_t d) {
            const uint64_t result = g_start_over(component, b, c, d);
            return g_asked && g_armed ? (result & ~uint64_t(0xff)) | 1 : result;
        }

        // flags bit 0: jump without a press. (exe+974c90 goes on only when the buffered jump press is there, exe+909320, or that bit is set.)
        bool JumpOff(uintptr_t state, int flags = 0) {
            uintptr_t manager = 0, table = 0, function = 0;
            if (!memory::Read(state + kManagerAt, manager) || !memory::Read(manager, table) || table != scan::FromRva(kManagerRva)
                || !memory::Read(table + kJumpSlot * 8, function) || function != scan::FromRva(kJumpRva)) return false;
            __try { return reinterpret_cast<Jump>(function)(manager, 0x18, flags, 0, nullptr, 0.2f) != 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
        }

        uint64_t BackHook(uint64_t state, uint64_t b, uint64_t c, uint64_t d) {
            if (g_running && JumpOff(static_cast<uintptr_t>(state))) {
                LOG("slide: jumped off as it ended");
                return 1;                       // the state has been left, as the game's own update answers then
            }
            return g_back(state, b, c, d);
        }

        uint64_t PerchHook(uint64_t state, uint64_t b, uint64_t c, uint64_t d) {
            if (charge::FromPerch(static_cast<uintptr_t>(state))) return 1;
            return g_perch(state, b, c, d);
        }

        uint64_t RunIdleHook(uint64_t state, uint64_t b, uint64_t c, uint64_t d) {
            if (JumpMidSlide(static_cast<uintptr_t>(state))) return 1;
            return g_run_idle(state, b, c, d);
        }

    }

    bool ForcedWallJump(uintptr_t state) { return JumpOff(state, 1); }

    bool JumpMidSlide(uintptr_t state) {
        if (!g_posing || !JumpOff(state)) return false;
        LOG("slide: jumped off");
        return true;
    }

    bool Install() {
        unsigned char start[sizeof(kStartOverBytes)]{};
        void* over = reinterpret_cast<void*>(scan::FromRva(kStartOverRva));
        if (!memory::SafeRead(scan::FromRva(kStartOverRva), start, sizeof(start)) || std::memcmp(start, kStartOverBytes, sizeof(start)) != 0
            || MH_CreateHook(over, reinterpret_cast<void*>(&StartOverHook), reinterpret_cast<void**>(&g_start_over)) != MH_OK || MH_EnableHook(over) != MH_OK)
            LOG("slide: skipping the start is not available");
        unsigned char back[sizeof(kBackBytes)]{}, jump[sizeof(kJumpBytes)]{};
        void* ending = reinterpret_cast<void*>(scan::FromRva(kBackRva));
        if (!memory::SafeRead(scan::FromRva(kBackRva), back, sizeof(back)) || std::memcmp(back, kBackBytes, sizeof(back)) != 0
            || !memory::SafeRead(scan::FromRva(kJumpRva), jump, sizeof(jump)) || std::memcmp(jump, kJumpBytes, sizeof(jump)) != 0
            || MH_CreateHook(ending, reinterpret_cast<void*>(&BackHook), reinterpret_cast<void**>(&g_back)) != MH_OK || MH_EnableHook(ending) != MH_OK)
            LOG("slide: jumping off as it ends is not available");
        unsigned char standing[sizeof(kRunIdleBytes)]{};
        void* run_idle = reinterpret_cast<void*>(scan::FromRva(kRunIdleRva));
        if (!memory::SafeRead(scan::FromRva(kRunIdleRva), standing, sizeof(standing)) || std::memcmp(standing, kRunIdleBytes, sizeof(standing)) != 0
            || MH_CreateHook(run_idle, reinterpret_cast<void*>(&RunIdleHook), reinterpret_cast<void**>(&g_run_idle)) != MH_OK || MH_EnableHook(run_idle) != MH_OK)
            LOG("slide: jumping off a standing slide is not available");
        unsigned char sitting[sizeof(kPerchBytes)]{};
        void* perch = reinterpret_cast<void*>(scan::FromRva(kPerchRva));
        if (!memory::SafeRead(scan::FromRva(kPerchRva), sitting, sizeof(sitting)) || std::memcmp(sitting, kPerchBytes, sizeof(sitting)) != 0
            || MH_CreateHook(perch, reinterpret_cast<void*>(&PerchHook), reinterpret_cast<void**>(&g_perch)) != MH_OK || MH_EnableHook(perch) != MH_OK)
            LOG("slide: a charged jump from the perch goes by way of the crawl");
        return true;
    }

    bool Connect() {
        actions::SetFilter(&Filter);
        return actions::Install();
    }

    void SetEnabled(bool on) { g_enabled = on; }
    void Armed(bool ready) { g_armed = ready; }
    bool Running() { return g_running; }
    bool Posing() { return g_posing; }
    bool FromRun() { return g_from_run; }
    bool StickSupplied() { return g_asked && GetTickCount64() - g_supplied_at < 150; }
    unsigned long long JumpedAt() { return g_jumped_at; }

    bool Update() {
        static bool was_held = false;
        uint32_t handle = 0;
        bool wall = false, crawl = false, run = false, sliding = false, jumping = false;
        if (memory::Read(scan::FromRva(natives::kHeroSystemRva) + 0x1C, handle) && handle) {
            const uintptr_t hero = entity::FromHandle(handle);
            if (hero) entity::ForEachComponent(hero, [&](const std::string& n, uintptr_t) {
                if (n == "HeroStateJumpLocal") jumping = true;
                if (n.rfind("HeroStateWall", 0) != 0) return;
                wall = true;
                if (n.rfind("HeroStateWallCrawl", 0) == 0) crawl = true;
                if (n.rfind("HeroStateWallRun", 0) == 0) run = true;
                if (n.rfind("HeroStateWallRunMove", 0) == 0 || n.rfind("HeroStateWallRunIdle", 0) == 0) sliding = true;
            });
        }
        g_on_wall = wall;
        const bool held = g_enabled && g_held && GetTickCount64() - g_read_at < kFresh;
        bool asked = g_asked;
        // a slide begins with a press while clinging or running on a wall, and lasts while the button is held
        if (!asked && held && !was_held && (crawl || sliding)) { asked = true; g_from_run = !crawl; LOG("slide: started %s", crawl ? "from the crawl" : "from a wall run"); }
        else if (asked && (!held || !wall)) { asked = false; LOG("slide: over (%s)", held ? "left the wall" : "button released"); }
        was_held = held;
        g_asked = asked;
        // Should the crawl not give way to the run with the supplied input, "down" is the other sign: try it (and say which one is in use).
        static ULONGLONG waiting = 0;
        if (!asked || !crawl) waiting = 0;
        else if (!waiting) waiting = GetTickCount64();
        else if (GetTickCount64() - waiting > 450 && StickSupplied()) {
            g_down = -g_down;
            waiting = GetTickCount64();
            LOG("slide: still crawling with the supplied input, trying %+.0f", g_down.load());
        }
        g_running = asked || (g_running && (run || (wall && !crawl)));
        // A run that carries on after the release is the player's own (wall run still held): it gets its animation back. A slide that is ending leaves the run at once.
        static ULONGLONG released_at = 0;
        if (asked || !g_running || !sliding) released_at = 0;
        else if (!released_at) released_at = GetTickCount64();
        else if (GetTickCount64() - released_at > kRunsOn) { g_running = false; released_at = 0; LOG("slide: back to the wall run"); }
        g_posing = g_running && sliding;
        // a jump that begins during a slide, or right as it ends, is the slide's jump (whichever way the game was asked for it)
        static ULONGLONG slid_at = 0;
        static bool was_jumping = false;
        const ULONGLONG now = GetTickCount64();
        if (g_running) slid_at = now;
        if (jumping && !was_jumping && slid_at && now - slid_at < 900) { g_jumped_at = now; slid_at = 0; LOG("slide: jump"); }
        was_jumping = jumping;
        if (!asked) g_armed = false;
        return asked;
    }
}
