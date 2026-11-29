#include "camerahold.h"

#include "wallrun.h"

#include "actions.h"
#include "entity.h"
#include "log.h"
#include "memory.h"
#include "natives.h"
#include "psinput.h"
#include "scan.h"

#include <MinHook.h>
#include <Windows.h>
#include <Xinput.h>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>

// A wall run starting downward from a crawl: the game swung the camera round toward "up" as it began, and with it the camera-relative steering (recordings of
// 2026-11-27). The view's yaw and pitch (mover+0x2b4, +0x2b8) are held for those first moments; the camera stick takes it back at once.
// The follow camera's per-frame "commit" and the method of hooking it are from Ilya Mezerowsky's SpidyVR (GPL-3.0, src/game_bridge.cpp). Another script
// (Fresh Perspectives, in the same repository) hooks the same function; each chains on top of the other.
namespace camerahold {
    namespace {
        constexpr uintptr_t kCommitRva = 0x1e1d600, kFollowVtableRva = 0x3871fd8;
        constexpr unsigned char kCommitBytes[] = { 0x48, 0x83, 0xec, 0x38, 0xf2, 0x0f, 0x10, 0x81, 0x3c, 0x03, 0, 0 };
        constexpr uintptr_t kMoverYaw = 0x2b4;      // two floats: yaw, pitch
        using Commit = void (*)(void*, void*);
        Commit g_original = nullptr;

        // The camera input since `since`: the game's own camera actions (any device, Steam Input and the mouse included), or the right stick of a
        // PlayStation controller (HID) or of anything XInput presents.
        bool CameraStick(DWORD since) {
            for (const uint32_t a : { actions::kCameraInputX, actions::kCameraInputY }) {
                const DWORD t = actions::LastActiveTick(a);
                if (t && int(t - since) > 0) return true;
            }
            using GetState = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
            static const GetState get = [] {
                HMODULE m = LoadLibraryA("xinput1_4.dll");
                return m ? reinterpret_cast<GetState>(GetProcAddress(m, "XInputGetState")) : nullptr;
            }();
            const DWORD at = psinput::LastRightStickTick();
            if (at && int(at - since) > 0) return true;
            XINPUT_STATE s{};
            return get && get(0, &s) == ERROR_SUCCESS && (std::abs(int(s.Gamepad.sThumbRX)) > 9000 || std::abs(int(s.Gamepad.sThumbRY)) > 9000);
        }

        void HoldStart(uintptr_t mover) {
            static bool holding = false, released = false;
            static float view[2]{};
            static DWORD began = 0;
            if (!wallrun::StartingDown()) { holding = false; return; }
            if (!holding) {
                if (!memory::SafeRead(mover + kMoverYaw, view, sizeof(view)) || !std::isfinite(view[0] + view[1])) return;
                holding = true;
                released = false;
                began = GetTickCount();
                LOG("camera: held for a downward start");
            }
            if (!released && CameraStick(began)) { released = true; LOG("camera: the stick took it back"); }
            if (!released) memory::SafeWrite(mover + kMoverYaw, view, sizeof(view));
        }

        // A charged jump outruns the game's camera. While its push lasts the camera keeps the place on screen Spider-Man had as it began (the same offset in the
        // camera's own right / up / forward, so the view can still be turned), and then eases back to the game's own.
        // It stays while Spider-Man is still in the air and the game's camera still far behind (a dive off a downward crawl went on well past the push).
        constexpr float kFollowIn = 0.12f, kFollowStays = 0.25f, kFollowOut = 0.9f, kFollowMost = 5.0f;      // seconds
        constexpr float kCaughtUp = 3.0f;                                                                     // metres
        constexpr uintptr_t kSetPositionRva = 0x191c590;
        using SetPosition = void (*)(void*, const float*);

        bool HeroPosition(float p[3]) {
            uint32_t handle = 0;
            uintptr_t transform = 0;
            if (!memory::Read(scan::FromRva(natives::kHeroSystemRva) + 0x1C, handle) || !handle) return false;
            const uintptr_t hero = entity::FromHandle(handle);
            return hero && memory::Read(hero, transform) && memory::SafeRead(transform + 0x30, p, 12);
        }

        bool Airborne() {
            uint32_t handle = 0;
            if (!memory::Read(scan::FromRva(natives::kHeroSystemRva) + 0x1C, handle) || !handle) return false;
            const uintptr_t hero = entity::FromHandle(handle);
            bool air = false;
            if (hero) entity::ForEachComponent(hero, [&](const std::string& n, uintptr_t) {
                air = air || n.rfind("HeroStateJump", 0) == 0 || n.rfind("HeroStateFall", 0) == 0 || n.rfind("HeroStateDive", 0) == 0;
            });
            return air;
        }

        void Follow(uintptr_t mover) {
            static unsigned long long followed = 0;
            static float offset[3]{};                // camera minus Spider-Man, along the camera's own axes
            static float leaving = -1;               // seconds into the follow at which the ease back began (-1: not yet)
            unsigned long long begins = 0;
            float seconds = 0;
            if (!wallrun::PushTimes(begins, seconds)) return;
            const unsigned long long now = GetTickCount64();
            if (now < begins) return;
            const float since = float(now - begins) / 1000, hold = seconds + kFollowStays;
            if (followed == begins && leaving >= 0 && since >= leaving + kFollowOut) return;
            if (followed != begins && since > 0.1f) return;
            uintptr_t holder = 0, camera = 0;
            float m[16], hero[3];
            if (!memory::Read(mover + 8, holder) || !memory::Read(holder, camera) || !memory::SafeRead(camera, m, sizeof(m)) || !HeroPosition(hero)) return;
            const float from[3] = { m[12] - hero[0], m[13] - hero[1], m[14] - hero[2] };
            if (followed != begins) {
                if (!(from[0] * from[0] + from[1] * from[1] + from[2] * from[2] < 900)) return;
                followed = begins;
                leaving = -1;
                for (int r = 0; r < 3; ++r) offset[r] = from[0] * m[r * 4] + from[1] * m[r * 4 + 1] + from[2] * m[r * 4 + 2];
                LOG("camera: following a charged jump");
            }
            if (leaving < 0 && since >= hold) {
                float behind = 0;
                for (int i = 0; i < 3; ++i) {
                    const float d = hero[i] + offset[0] * m[i] + offset[1] * m[4 + i] + offset[2] * m[8 + i] - m[12 + i];
                    behind += d * d;
                }
                if (since >= kFollowMost || behind < kCaughtUp * kCaughtUp || !Airborne()) {
                    leaving = since;
                    LOG("camera: easing back after %.1f s, %.1f m behind", since, std::sqrt(behind));
                }
            }
            float w = leaving >= 0 ? 1 - (since - leaving) / kFollowOut : since < kFollowIn ? since / kFollowIn : 1.0f;
            w = std::fmax(0.0f, std::fmin(1.0f, w));
            w = w * w * (3 - 2 * w);
            alignas(16) float at[4] = { 0, 0, 0, 1 };
            for (int i = 0; i < 3; ++i) {
                const float wanted = hero[i] + offset[0] * m[i] + offset[1] * m[4 + i] + offset[2] * m[8 + i];
                at[i] = m[12 + i] + (wanted - m[12 + i]) * w;
                if (!std::isfinite(at[i]) || std::fabs(at[i] - m[12 + i]) > 120) return;
            }
            __try { reinterpret_cast<SetPosition>(scan::FromRva(kSetPositionRva))(reinterpret_cast<void*>(camera), at); } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }

        void CommitHook(void* self, void* target) {
            uintptr_t vtable = 0;
            const bool follow = memory::Read(reinterpret_cast<uintptr_t>(self), vtable) && vtable == scan::FromRva(kFollowVtableRva);
            if (follow) HoldStart(reinterpret_cast<uintptr_t>(self));
            g_original(self, target);
            if (follow) Follow(reinterpret_cast<uintptr_t>(self));
        }
    }

    bool Install() {
        const uintptr_t at = scan::FromRva(kCommitRva);
        unsigned char actual[sizeof(kCommitBytes)]{};
        // the game's own bytes, or a jump another script's hook put there
        if (!memory::SafeRead(at, actual, sizeof(actual)) || (std::memcmp(actual, kCommitBytes, sizeof(actual)) != 0 && actual[0] != 0xe9)) return false;
        void* target = reinterpret_cast<void*>(at);
        if (MH_CreateHook(target, reinterpret_cast<void*>(&CommitHook), reinterpret_cast<void**>(&g_original)) != MH_OK || MH_EnableHook(target) != MH_OK) return false;
        psinput::Start();
        actions::Install();
        return true;
    }
}
