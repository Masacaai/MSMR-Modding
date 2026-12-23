// util.h: small helpers the zip files share.
#pragma once

#include "aimed.h"

#include "entity.h"
#include "log.h"
#include "memory.h"
#include "scan.h"

#include <MinHook.h>
#include <Windows.h>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace aimed {
    inline double Seconds() { LARGE_INTEGER n, f; QueryPerformanceCounter(&n); QueryPerformanceFrequency(&f); return double(n.QuadPart) / double(f.QuadPart); }
    inline float Length(const float v[3]) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

    inline uintptr_t HeroTransform() {
        const uint32_t handle = g_hero_handle.load();
        const uintptr_t hero = handle ? entity::FromHandle(handle) : 0;
        uintptr_t transform = 0;
        return hero && memory::Read(hero, transform) ? transform : 0;
    }
    inline bool HeroPosition(float p[3]) { const uintptr_t t = HeroTransform(); return t && memory::SafeRead(t + 0x30, p, 12); }

    inline bool HasVtable(uintptr_t object, uintptr_t rva) { uintptr_t v = 0; return object && memory::Read(object, v) && v == scan::FromRva(rva); }

    // Hooks a function whose first bytes are known; another script's jump there (e9) is chained on.
    template <size_t N, class F> bool Hook(uintptr_t rva, const unsigned char (&bytes)[N], F detour, F* original, const char* what) {
        const uintptr_t at = scan::FromRva(rva);
        unsigned char b[N]{};
        if (!memory::SafeRead(at, b, N) || (std::memcmp(b, bytes, N) != 0 && b[0] != 0xe9)) { LOG("hook: %s (exe+%llx) is not the expected code; off", what, (unsigned long long)rva); return false; }
        if (MH_CreateHook(reinterpret_cast<void*>(at), reinterpret_cast<void*>(detour), reinterpret_cast<void**>(original)) != MH_OK ||
            MH_EnableHook(reinterpret_cast<void*>(at)) != MH_OK) { LOG("hook: could not hook %s; off", what); return false; }
        return true;
    }
}
