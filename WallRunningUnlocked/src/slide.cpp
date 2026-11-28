#include "slide.h"

#include "entity.h"
#include "log.h"
#include "memory.h"
#include "natives.h"
#include "scan.h"

#include <MinHook.h>
#include <Windows.h>
#include <atomic>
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
        constexpr uintptr_t kStateRva = 0x169a690;
        constexpr unsigned char kStateBytes[] = { 0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x48 };
        constexpr uint32_t kRoll = 0x5f911068, kWallRun = 0x74465ea1;
        constexpr uintptr_t kValueRva = 0x1697fa0;
        constexpr unsigned char kValueBytes[] = { 0x48, 0x81, 0xec, 0xb8, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x01 };
        using Value = float (*)(uint64_t, uint64_t);
        Value g_value = nullptr;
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
        Fn g_state = nullptr;
        std::atomic<ULONGLONG> g_jumped_at{ 0 };
        constexpr ULONGLONG kRunsOn = 200;                          // ms

        std::atomic<bool> g_enabled{ false }, g_on_wall{ false }, g_asked{ false }, g_armed{ false }, g_running{ false }, g_posing{ false }, g_from_run{ false }, g_held{ false };
        std::atomic<uint64_t> g_dodge_state{ 0 }, g_controller{ 0 };
        std::atomic<ULONGLONG> g_read_at{ 0 };

        // the way the game's own code asks for an action: a small reference it keeps, with the name's hash at +0x14
        struct ActionRef { uint64_t controller, cached; uint32_t generation, hash; };

        // On the game's thread, along with the game's own questions to the hero's controller: the dodge action's state and whether it is held.
        void ReadDodge(uint64_t controller) {
            static thread_local ActionRef ref{ 0, 0, 0, kRoll };
            if (ref.controller != controller) ref = { controller, 0, 0, kRoll };
            const uint64_t state = g_state(controller, reinterpret_cast<uint64_t>(&ref), 0, 0);
            g_dodge_state = state;
            g_held = state && g_value(controller, state) > 0.5f;
            g_read_at = GetTickCount64();
        }

        uint64_t Hook(uint64_t controller, uint64_t ref, uint64_t c, uint64_t d) {
            const uint64_t result = g_state(controller, ref, c, d);
            if (!g_enabled) return result;
            uint32_t hash = 0;
            if (!memory::Read(static_cast<uintptr_t>(ref) + 0x14, hash)) return result;
            if (hash == kRoll && result) g_controller = controller;       // the hero's controller
            if (controller == g_controller) ReadDodge(controller);
            if (hash == kRoll) {
                if (g_on_wall) return 0;
            } else if (hash == kWallRun && g_asked && g_armed) {
                if (const uint64_t dodge = g_dodge_state) return dodge;
            }
            return result;
        }

        uint64_t StartOverHook(uint64_t component, uint64_t b, uint64_t c, uint64_t d) {
            const uint64_t result = g_start_over(component, b, c, d);
            return g_asked && g_armed ? (result & ~uint64_t(0xff)) | 1 : result;
        }

        bool JumpOff(uintptr_t state) {
            uintptr_t manager = 0, table = 0, function = 0;
            if (!memory::Read(state + kManagerAt, manager) || !memory::Read(manager, table) || table != scan::FromRva(kManagerRva)
                || !memory::Read(table + kJumpSlot * 8, function) || function != scan::FromRva(kJumpRva)) return false;
            __try { return reinterpret_cast<Jump>(function)(manager, 0x18, 0, 0, nullptr, 0.2f) != 0; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
        }

        uint64_t BackHook(uint64_t state, uint64_t b, uint64_t c, uint64_t d) {
            if (g_running && JumpOff(static_cast<uintptr_t>(state))) {
                LOG("slide: jumped off as it ended");
                return 1;                       // the state has been left, as the game's own update answers then
            }
            return g_back(state, b, c, d);
        }

        uint64_t RunIdleHook(uint64_t state, uint64_t b, uint64_t c, uint64_t d) {
            if (JumpMidSlide(static_cast<uintptr_t>(state))) return 1;
            return g_run_idle(state, b, c, d);
        }

    }

    bool JumpMidSlide(uintptr_t state) {
        if (!g_posing || !JumpOff(state)) return false;
        LOG("slide: jumped off");
        return true;
    }

    bool Install() {
        unsigned char actual[sizeof(kStateBytes)]{};
        if (!memory::SafeRead(scan::FromRva(kStateRva), actual, sizeof(actual)) || std::memcmp(actual, kStateBytes, sizeof(kStateBytes)) != 0) return false;
        unsigned char value[sizeof(kValueBytes)]{};
        if (!memory::SafeRead(scan::FromRva(kValueRva), value, sizeof(value)) || std::memcmp(value, kValueBytes, sizeof(value)) != 0) return false;
        g_value = reinterpret_cast<Value>(scan::FromRva(kValueRva));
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
        void* at = reinterpret_cast<void*>(scan::FromRva(kStateRva));
        return MH_CreateHook(at, reinterpret_cast<void*>(&Hook), reinterpret_cast<void**>(&g_state)) == MH_OK && MH_EnableHook(at) == MH_OK;
    }

    void SetEnabled(bool on) { g_enabled = on; }
    void Armed(bool ready) { g_armed = ready; }
    bool Running() { return g_running; }
    bool Posing() { return g_posing; }
    bool FromRun() { return g_from_run; }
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
