#include "hudfade.h"

#include "gamethread.h"
#include "log.h"
#include "memory.h"
#include "scan.h"

#include <Windows.h>
#include <atomic>
#include <cstring>

// Read from the exe for this mod (not from a published source): the mission script action HUDVisibilityAction (exe+7f0a30), pins Show / Hide, ends in
//   exe+762bf0(u32 parts, u8 fade, int 2)              hide: ORs the parts into the player's SyncedHUDVisibilityObject +0x48 (a mask of hidden parts)
//   exe+762c80(u32 parts, u8 fade, u8 intro, int 2)    show: clears them
// Parts (flag set at exe+5e0c8e0): kHUDAll 0x1, ammo 0x2, health 0x4, ... minimap 0x400, ... location 0x8000.
// The mod uses the single parts, not kHUDAll (which the game uses itself), and shows again only the parts that were visible when it hid them.
namespace hudfade {
    namespace {
        constexpr uintptr_t kHideRva = 0x762bf0, kShowRva = 0x762c80;
        constexpr uintptr_t kSystemRva = 0x7c2b5b0, kFindRva = 0x15a0560, kValidRva = 0x159e040, kInArrayRva = 0x16799a0, kInListRva = 0x167ab40, kTypeRva = 0x6d9fc40;
        constexpr uint32_t kParts = 0xfffe;
        const unsigned char kHideBytes[] = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10 };
        const unsigned char kShowBytes[] = { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10 };
        bool g_ready = false;
        std::atomic<bool> g_wanted{ false };
        uint32_t g_hid = 0;             // game thread: the parts this hid

        // the mask of parts the game hides now; false: no HUD object (the same lookup the two functions make)
        bool Hidden(uint32_t& mask) {
            __try {
                const uintptr_t object = reinterpret_cast<uintptr_t (*)(uintptr_t)>(scan::FromRva(kFindRva))(scan::FromRva(kSystemRva));
                if (!object || !reinterpret_cast<uint8_t (*)(uintptr_t)>(scan::FromRva(kValidRva))(object)) return false;
                const bool array = *reinterpret_cast<uint16_t*>(object + 0x88) > 0;
                const uintptr_t part = reinterpret_cast<uintptr_t (*)(uintptr_t, uintptr_t)>(scan::FromRva(array ? kInArrayRva : kInListRva))(
                    object + (array ? 0x80 : 0x58), scan::FromRva(kTypeRva));
                if (!part) return false;
                mask = *reinterpret_cast<uint32_t*>(part + 0x48);
                return true;
            } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
        }

        void Call(bool hide, uint32_t parts) {
            __try {
                if (hide) reinterpret_cast<void (*)(uint32_t, uint8_t, int)>(scan::FromRva(kHideRva))(parts, 1, 2);
                else reinterpret_cast<void (*)(uint32_t, uint8_t, uint8_t, int)>(scan::FromRva(kShowRva))(parts, 1, 0, 2);
            } __except (EXCEPTION_EXECUTE_HANDLER) {}
        }

        void Apply() {
            const bool hide = g_wanted;
            uint32_t mask = 0;
            if (hide && !g_hid) {
                if (!Hidden(mask)) { LOG("hud: no HUD object; left alone"); return; }
                g_hid = kParts & ~mask;
                LOG("hud: fading out parts %04x (the game was hiding %04x)", g_hid, mask);
                if (g_hid) Call(true, g_hid);
                if (Hidden(mask)) LOG("hud: hidden now %04x", mask);
            } else if (!hide && g_hid) {
                Call(false, g_hid);
                if (Hidden(mask)) LOG("hud: fading back in (hidden now %04x)", mask);
                g_hid = 0;
            }
        }
    }

    bool Install() {
        auto there = [](uintptr_t rva, const unsigned char* bytes, size_t size) {
            unsigned char actual[16]{};
            return memory::SafeRead(scan::FromRva(rva), actual, size) && std::memcmp(actual, bytes, size) == 0;
        };
        if (!there(kHideRva, kHideBytes, sizeof(kHideBytes)) || !there(kShowRva, kShowBytes, sizeof(kShowBytes))) return false;
        g_ready = gamethread::Install();
        return g_ready;
    }

    void Set(bool hidden) {
        if (!g_ready || g_wanted.exchange(hidden) == hidden) return;
        gamethread::Post(&Apply);
    }
}
