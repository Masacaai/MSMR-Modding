#include "camerahold.h"

#include "wallrun.h"

#include "actions.h"
#include "log.h"
#include "memory.h"
#include "psinput.h"
#include "scan.h"

#include <MinHook.h>
#include <Windows.h>
#include <Xinput.h>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>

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

        void CommitHook(void* self, void* target) {
            uintptr_t vtable = 0;
            if (memory::Read(reinterpret_cast<uintptr_t>(self), vtable) && vtable == scan::FromRva(kFollowVtableRva)) HoldStart(reinterpret_cast<uintptr_t>(self));
            g_original(self, target);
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
