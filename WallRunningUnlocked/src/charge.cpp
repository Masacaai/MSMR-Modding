#include "charge.h"

#include "slide.h"
#include "wallrun.h"

#include "actions.h"
#include "entity.h"
#include "gamethread.h"
#include "log.h"
#include "memory.h"
#include "natives.h"
#include "scan.h"

#include <Windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <string>

// How it works (build 4.0630.0.0; read from the exe for this mod, 2026-11-29):
//   - while JUMP is held on a wall, the game's questions about kJump and kWallRunLeap are answered "no such action", so nothing happens yet;
//   - on release the same questions are answered with the real action state, its first source made to read "pressed this frame": the game asks
//     exe+1698d10(controller, state, threshold), true when a source has its suppressed bit (+0x0c, bit 0) clear, |current +0x10| above the threshold and
//     |previous +0x14| not above it. The sources come from the controller's first virtual function (controller, state, out[16], 16, 1). The game's next
//     input update overwrites them.
//   - the strength is a push added to Spider-Man's position that fades out (wallrun.cpp), as the slide's jump already has: up the wall for a run that is
//     climbing (the web pull-up); mostly away from the wall, with a little height, otherwise. A tap adds nothing.
//   - the rumble: the ground's charged jump is run by a tracker (exe+8629f0) that sends the events HeroJumpChargeStart and HeroJumpChargeEnd to Spider-Man;
//     no code handles them, so they are taken to drive the data's feedback. The wall charge sends the same two. [I: not yet felt in game]
namespace charge {
    namespace {
        constexpr uint32_t kJump = actions::kJump, kLeap = 0xd183e5e8;     // kWallRunLeap
        constexpr ULONGLONG kPress = 50;            // ms the release reads as a press
        constexpr float kTap = 0.15f;               // seconds: a hold this short is a tap, the game's own jump
        constexpr float kUpPull = 24, kPullSeconds = 0.5f;               // metres a second at full charge, power 1, and how long it takes to fade: the pull-up
        // The pull-up's animation webs a point higher up before it pulls: in recordings of the game's own leap Spider-Man climbs slowly for about 0.4 s and
        // then jumps to about 30 m/s. The added push waits for that pull.
        constexpr float kPullDelay = 0.42f;
        constexpr float kOut = 13, kUp = 3, kJumpSeconds = 0.7f;         // the jump off the wall: mostly distance (higher, Spider-Man left the picture)
        constexpr uint32_t kChargeStart = 0x23a215dc, kChargeEnd = 0x1ba4fc2e;      // HeroJumpChargeStart / End
        using SendEventFn = uintptr_t (*)(uintptr_t, uint32_t, uint32_t, const uint32_t*, int32_t, uint8_t, uint64_t, uint32_t, uint8_t, float, float, const void*, uint64_t);
        bool g_rumbling = false;                    // game thread: a start has been sent and its end not yet
        float g_from[3]{};                          // where Spider-Man was as a push began (for the report)

        std::atomic<bool> g_on{ false };
        std::atomic<float> g_power{ 1 }, g_seconds{ 0.7f };
        // game thread
        bool g_was_held = false, g_charging = false;
        ULONGLONG g_began = 0, g_fire_until = 0, g_wall_at = 0;
        std::atomic<ULONGLONG> g_fired_at{ 0 };
        // A released jump off the wall, until Spider-Man is off it. From the perch the first press only brings him into the crawl (play test and exe+b4a7d0,
        // 2026-11-29), so the press is offered again; the push waits for the jump itself.
        struct Pending { bool on = false; float n[3]{}, out = 0, up = 0; ULONGLONG released = 0; int presses = 0; };
        Pending g_pending;                                  // game thread
        constexpr ULONGLONG kAgain = 110, kGiveUp = 700;    // ms between presses; ms after which no jump is coming
        constexpr int kPresses = 4;

        void Await(ULONGLONG now, bool on_wall) {
            if (!g_pending.on) return;
            if (!on_wall) {
                g_pending.on = false;
                if (g_pending.out > 0 || g_pending.up > 0) {
                    wallrun::Push(g_pending.n, g_pending.out, g_pending.up, kJumpSeconds, 0.0f);
                    g_fired_at = now;
                }
                LOG("charge: off the wall after %d press(es)", g_pending.presses);
            } else if (now - g_pending.released > kGiveUp) {
                g_pending.on = false;
                LOG("charge: no jump came (%d presses)", g_pending.presses);
            } else if (g_pending.presses < kPresses && now >= g_fire_until + kAgain) {
                g_fire_until = now + kPress;
                ++g_pending.presses;
            }
        }

        std::string States() {
            std::string out;
            uint32_t handle = 0;
            if (!memory::Read(scan::FromRva(natives::kHeroSystemRva) + 0x1C, handle) || !handle) return out;
            const uintptr_t hero = entity::FromHandle(handle);
            if (hero) entity::ForEachComponent(hero, [&](const std::string& n, uintptr_t) {
                if (n.rfind("HeroState", 0) == 0 && n.size() > 14 && n.compare(n.size() - 5, 5, "Local") == 0) out += (out.empty() ? "" : " ") + n.substr(9, n.size() - 14);
            });
            return out;
        }

        // No C++ objects here (SEH).
        bool FakePress(uint64_t controller, uint64_t state) {
            using Sources = uint32_t (*)(uint64_t, uint64_t, uint64_t*, uint32_t, uint8_t);
            __try {
                uint64_t found[16]{};
                const Sources get = *reinterpret_cast<Sources*>(*reinterpret_cast<uint64_t*>(controller));
                const uint32_t n = get(controller, state, found, 16, 1);
                for (uint32_t i = 0; i < n && i < 16; ++i) {
                    if (!found[i] || (*reinterpret_cast<uint8_t*>(found[i] + 0x0c) & 1)) continue;
                    *reinterpret_cast<float*>(found[i] + 0x10) = 1.0f;
                    *reinterpret_cast<float*>(found[i] + 0x14) = 0.0f;
                    return true;
                }
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
            return false;
        }

        bool Held(uint64_t controller) {
            static actions::Ref ref{ 0, 0, 0, kJump };
            if (ref.controller != controller) ref = { controller, 0, 0, kJump };
            const uint64_t state = actions::Lookup(controller, &ref);
            return state && actions::StateValue(controller, state) > 0.5f;
        }

        // Sends one of the charge events to Spider-Man, from the game's per-frame function (not from inside the input question).
        void Feedback(bool start) {
            if (start == g_rumbling) return;
            g_rumbling = start;
            const auto send = reinterpret_cast<SendEventFn>(natives::Get(natives::SendEvent));
            const uintptr_t system = natives::Get(natives::EventSys);
            uint32_t hero = 0;
            if (!send || !system || !gamethread::Installed() || !memory::Read(scan::FromRva(natives::kHeroSystemRva) + 0x1C, hero) || !hero) return;
            gamethread::Post([=] {
                uint32_t source = hero;
                send(system, start ? kChargeStart : kChargeEnd, hero, &source, 1, 0, 0, 0, 1, 0.0f, 0.0f, nullptr, 0);
                LOG("charge: feedback %s sent", start ? "start" : "end");
            });
        }

        bool HeroPosition(float p[3]) {
            uint32_t handle = 0;
            uintptr_t transform = 0;
            if (!memory::Read(scan::FromRva(natives::kHeroSystemRva) + 0x1C, handle) || !handle) return false;
            const uintptr_t hero = entity::FromHandle(handle);
            return hero && memory::Read(hero, transform) && memory::SafeRead(transform + 0x30, p, 12);
        }

        void Fire(float seconds) {
            const float full = std::max(0.2f, g_seconds.load());
            const float share = seconds <= kTap ? 0.0f : std::min(1.0f, (seconds - kTap) / (full - kTap > 0.05f ? full - kTap : 0.05f));
            float n[3]{};
            bool climbing = false;
            const bool wall = wallrun::WallInfo(n, climbing);
            const float s = share * g_power;
            const float out = climbing ? 0 : kOut * s, up = (climbing ? kUpPull : kUp) * s;
            if (climbing) {
                if (wall && share > 0) wallrun::Push(n, out, up, kPullSeconds, kPullDelay);
            } else {
                g_pending = { true, { n[0], n[1], n[2] }, wall ? out : 0, wall ? up : 0, GetTickCount64(), 1 };
            }
            if (!HeroPosition(g_from)) g_from[0] = 0;
            g_fired_at = GetTickCount64();
            LOG("charge: held %.2f s (%d%%), %s%s, push out %.1f up %.1f; in %s", seconds, int(share * 100), climbing ? "pull-up" : "wall jump",
                wall ? "" : " (no wall found: no push)", out, up, States().c_str());
        }
    }

    void Set(bool on, float power, float seconds) { g_on = on; g_power = power; g_seconds = seconds; }

    uint64_t Filter(uint64_t controller, uint32_t hash, uint64_t result, bool on_wall) {
        if (hash != kJump && hash != kLeap) return result;
        const ULONGLONG now = GetTickCount64();
        if (on_wall) g_wall_at = now;
        Await(now, on_wall);
        if (now < g_fire_until) {
            if (result && on_wall) FakePress(controller, result);
            g_was_held = true;          // the faked press reads as held until the next input update: a new charge needs a real release first
            return result;
        }
        if (!g_on) { g_charging = false; g_was_held = false; Feedback(false); return result; }
        const bool held = Held(controller);
        const bool pressed = held && !g_was_held;
        g_was_held = held;
        if (g_charging) {
            if (now - g_wall_at > 150) { g_charging = false; Feedback(false); LOG("charge: dropped, Spider-Man left the wall"); return result; }
            if (held) {
                if (now - g_began > ULONGLONG(kTap * 1000)) Feedback(true);       // a tap stays silent, as on the ground
                return 0;
            }
            g_charging = false;
            Feedback(false);
            g_fire_until = now + kPress;
            Fire(float(now - g_began) / 1000);
            if (result && !FakePress(controller, result)) LOG("charge: the press could not be handed to the game");
            return result;
        }
        if (on_wall && pressed && !g_pending.on) {
            g_charging = true;
            g_began = now;
            return 0;
        }
        return result;
    }

    bool FromPerch(uintptr_t state) {
        if (!g_pending.on) return false;
        static ULONGLONG refused = 0;
        if (!slide::ForcedWallJump(state)) {
            if (refused != g_pending.released) { refused = g_pending.released; LOG("charge: the perch refused the direct jump"); }
            return false;
        }
        g_fire_until = 0;                   // no press is left to hand out: the jump is made
        LOG("charge: jumped straight off the perch");
        return true;
    }

    void Tick() {
        const ULONGLONG at = g_fired_at;
        if (!at || GetTickCount64() - at < 1300) return;
        g_fired_at = 0;
        float p[3]{}, dx = 0, dy = 0;
        if (g_from[0] != 0 && HeroPosition(p)) { dx = std::sqrt((p[0] - g_from[0]) * (p[0] - g_from[0]) + (p[2] - g_from[2]) * (p[2] - g_from[2])); dy = p[1] - g_from[1]; }
        LOG("charge: 1.3 s later in %s; push added %.1f m; Spider-Man moved %.1f m across, %.1f m up", States().c_str(), wallrun::Pushed(), dx, dy);
    }
}
