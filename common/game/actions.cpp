#include "actions.h"

#include "memory.h"
#include "scan.h"

#include <MinHook.h>
#include <Windows.h>
#include <atomic>
#include <cmath>
#include <cstring>

namespace actions {
    namespace {
        constexpr uintptr_t kLookupRva = 0x169a690;
        constexpr unsigned char kLookupBytes[] = { 0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x48 };
        constexpr uintptr_t kValueRva = 0x1697fa0;
        constexpr unsigned char kValueBytes[] = { 0x48, 0x81, 0xec, 0xb8, 0x00, 0x00, 0x00, 0x48, 0x8b, 0x01 };
        constexpr ULONGLONG kFresh = 250;            // ms: an older reading counts as nothing
        constexpr float kActive = 0.25f;

        using LookupFn = uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t);
        using ValueFn = float (*)(uint64_t, uint64_t);
        LookupFn g_lookup = nullptr;                 // the trampoline: the game's own answer
        ValueFn g_value = nullptr;
        std::atomic<Filter> g_filter{ nullptr };
        std::atomic<bool> g_installed{ false };
        std::atomic<unsigned> g_questions{ 0 };
        std::atomic<uint64_t> g_hero{ 0 };           // the controller the game asks for kRoll (the hero's)
        ULONGLONG g_sampled_at = 0;                  // game thread only

        constexpr uint32_t kWatched[] = { kInteract, kMelee, kRoll, kJump, kEquipGadgetRight, kMoveX, kMoveY, kCameraInputX, kCameraInputY, kSwing, kWebZip };
        constexpr size_t kCount = sizeof(kWatched) / sizeof(kWatched[0]);
        struct Slot {
            Ref ref{};                               // game thread only
            std::atomic<float> value{ 0 };
            std::atomic<ULONGLONG> at{ 0 };
            std::atomic<unsigned> active_at{ 0 };
        };
        Slot g_slots[kCount];
        std::atomic<unsigned> g_activity{ 0 };

        int SlotOf(uint32_t hash) {
            for (size_t i = 0; i < kCount; ++i) if (kWatched[i] == hash) return int(i);
            return -1;
        }

        // No C++ objects here (SEH): a controller freed under us must not take the game down.
        bool SafeLookup(uint64_t controller, Ref* ref, uint64_t& state, float& value) {
            __try {
                state = g_lookup(controller, reinterpret_cast<uint64_t>(ref), 0, 0);
                value = state ? g_value(controller, state) : 0.0f;
                return true;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                return false;
            }
        }

        void Store(Slot& s, float v, ULONGLONG now) {
            if (!std::isfinite(v)) v = 0;
            s.value = v;
            s.at = now;
            if (std::fabs(v) > kActive) {
                const unsigned t = GetTickCount();
                s.active_at = t;
                g_activity = t;
            }
        }

        // Game thread, while the game is asking the hero's controller something: every watched action, with our own references.
        void Sample(uint64_t controller, ULONGLONG now) {
            for (size_t i = 0; i < kCount; ++i) {
                Slot& s = g_slots[i];
                if (s.ref.controller != controller) s.ref = { controller, 0, 0, kWatched[i] };
                uint64_t state = 0;
                float v = 0;
                if (!SafeLookup(controller, &s.ref, state, v)) { s.ref = { 0, 0, 0, kWatched[i] }; continue; }
                Store(s, v, now);
            }
        }

        uint64_t Hook(uint64_t controller, uint64_t ref, uint64_t c, uint64_t d) {
            const uint64_t result = g_lookup(controller, ref, c, d);
            ++g_questions;
            uint32_t hash = 0;
            if (!memory::Read(static_cast<uintptr_t>(ref) + 0x14, hash)) return result;
            if (hash == kRoll && result) g_hero = controller;
            if (controller && controller == g_hero.load()) {
                const ULONGLONG now = GetTickCount64();
                if (now != g_sampled_at) { g_sampled_at = now; Sample(controller, now); }   // GetTickCount64 steps every ~16 ms: about 60 readings a second
            }
            if (const Filter f = g_filter.load()) return f(controller, hash, result);
            return result;
        }
    }

    bool Install() {
        static std::atomic<int> state{ 0 };              // 0 not tried, 1 ok, 2 failed
        int expected = 0;
        if (!state.compare_exchange_strong(expected, 3)) {
            while (state.load() == 3) Sleep(1);
            return state.load() == 1;
        }
        // One script at a time. Every script has its own MinHook: two hooking this function at once both build on the same bytes, and the later one's jump
        // cuts the earlier one out of the chain without any error.
        wchar_t name[64];
        wsprintfW(name, L"Local\\MSMR_ActionsHook_%lu", GetCurrentProcessId());
        const HANDLE turn = CreateMutexW(nullptr, FALSE, name);
        if (turn) WaitForSingleObject(turn, 10000);
        const uintptr_t at = scan::FromRva(kLookupRva);
        unsigned char actual[sizeof(kLookupBytes)]{}, value[sizeof(kValueBytes)]{};
        // the game's bytes, or a jump another script's hook put there (we chain on top)
        bool ok = memory::SafeRead(at, actual, sizeof(actual)) && (std::memcmp(actual, kLookupBytes, sizeof(actual)) == 0 || actual[0] == 0xe9)
               && memory::SafeRead(scan::FromRva(kValueRva), value, sizeof(value)) && std::memcmp(value, kValueBytes, sizeof(value)) == 0;
        if (ok) {
            g_value = reinterpret_cast<ValueFn>(scan::FromRva(kValueRva));
            const MH_STATUS st = MH_Initialize();
            ok = (st == MH_OK || st == MH_ERROR_ALREADY_INITIALIZED)
              && MH_CreateHook(reinterpret_cast<void*>(at), reinterpret_cast<void*>(&Hook), reinterpret_cast<void**>(&g_lookup)) == MH_OK
              && MH_EnableHook(reinterpret_cast<void*>(at)) == MH_OK;
        }
        if (turn) { ReleaseMutex(turn); CloseHandle(turn); }
        g_installed = ok;
        state = ok ? 1 : 2;
        return ok;
    }

    bool Installed() { return g_installed.load(); }

    unsigned Questions() { return g_questions.load(); }

    float Value(uint32_t hash) {
        const int i = SlotOf(hash);
        if (i < 0) return 0;
        const Slot& s = g_slots[i];
        const ULONGLONG at = s.at.load();
        return at && GetTickCount64() - at <= kFresh ? s.value.load() : 0.0f;
    }

    bool Down(uint32_t hash) { return Value(hash) > 0.5f; }

    unsigned LastActiveTick(uint32_t hash) {
        const int i = SlotOf(hash);
        return i < 0 ? 0 : g_slots[i].active_at.load();
    }

    unsigned LastActivityTick() { return g_activity.load(); }

    bool KeyboardOrMouseHeld() {
        for (int vk = 1; vk < 255; ++vk)
            if (!(vk >= 0xc3 && vk <= 0xda) && (GetAsyncKeyState(vk) & 0x8000)) return true;     // 0xc3..0xda are the gamepad virtual keys
        return false;
    }

    void SetFilter(Filter filter) { g_filter = filter; }

    uint64_t Lookup(uint64_t controller, Ref* ref) { return g_lookup ? g_lookup(controller, reinterpret_cast<uint64_t>(ref), 0, 0) : 0; }

    float StateValue(uint64_t controller, uint64_t state) { return g_value && state ? g_value(controller, state) : 0.0f; }
}
