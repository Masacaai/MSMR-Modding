#include "clips.h"

#include "log.h"
#include "memory.h"
#include "scan.h"

#include <Windows.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <vector>

// A loaded animation clip has a record of 0xc0 bytes (found in the running game, 2026-11-28; not from a published source):
//   +0x00 u64 asset id (CRC-64 of its path)     +0x08 pointer, differs per clip (kept)
//   +0x10 .. +0xbf: the clip's own description: a pointer to its data at +0x12, frame count, rate and length around +0x28, the data pointer again at +0x48, its size at
//                   +0x50, and counts and pointers into the data's sections from +0x58 to the end (all of them go together: with only the first part moved the
//                   body played the new clip at a wrong angle, 2026-11-28)
// Giving one clip's record another's +0x10 .. +0xbf makes the game play the other; putting the saved bytes back undoes it. The data begins "1TAD" with its size at +8.
namespace clips {
    // The turn starts: which one the game takes for a downward start varies with the stick and the run before (watched in game 2026-11-28: "turn round and run up",
    // "down to the side" and "side to the other side"), and any of them, played in the body held head-down, goes into the wall. All three give way to the straight one.
    namespace {
        constexpr unsigned kFrom = 0x10, kLength = 0xb0, kData = 0x48, kSize = 0x50, kInside = 0x58;

        // Asset ids: CRC-64 of characters/hero/hero_spiderman/animations/<name>.animclip (computed offline with tools/ALERT, which uses the game's own variant).
        struct Clip { const char* name; uint64_t id; uintptr_t record; };
        enum { kLevel, k45, kUp, kTurnUp, kStraight, kTurnSide, kTurnOver, kSlideClip, kIntro0, kIntro1, kIntro2, kIntro3, kIntro4, kIntro5, kIntro6, kIntro7, kIntro8, kCount };
        Clip g_clips[kCount] = {
            { "wall_run_spiderman", 0x821710ad37f3b545ull, 0 },
            { "wall_run_45_spiderman", 0xacfe0fe8217461ecull, 0 },
            { "wall_run_up_spiderman", 0x8a0f00f6910e0a0cull, 0 },
            { "wall_crawl_dn_towallrun_up_spiderman", 0xb750d8c40ef969abull, 0 },
            { "wall_crawl_u000_towallrun_u000_spiderman", 0x8c2826d3ff554dc8ull, 0 },
            { "wall_crawl_dn_towallrun_r090_spiderman", 0xbfe44a86233ff802ull, 0 },
            { "wall_crawl_r090_towallrun_l090_spiderman", 0xaa84d7383ca4b8aaull, 0 },
            { "wall_slide_dn_spiderman", 0x8535b0dac8aadf25ull, 0 },
            { "wall_run_up_intro_spiderman", 0xaa605fd38398a539ull, 0 },
            { "wall_run_up_intro_l045_spiderman", 0xa824cbf09da34568ull, 0 },
            { "wall_run_up_intro_r045_spiderman", 0xa65030e752da58e5ull, 0 },
            { "wall_run_up_intro_l090_spiderman", 0xa0e5ed0df5d7ad72ull, 0 },
            { "wall_run_up_intro_r090_spiderman", 0xae91161a3aaeb0ffull, 0 },
            { "wall_run_intro_u000_spiderman", 0x924f1290f6cce420ull, 0 },
            { "wall_run_intro_l045_spiderman", 0x812482f8f4404158ull, 0 },
            { "wall_run_intro_r045_spiderman", 0x8f5079ef3b395cd5ull, 0 },
            { "wall_run_intro_r090_spiderman", 0x87915f12534db4cfull, 0 },
        };
        struct Swap { int target, source; bool on; unsigned char own[kLength], given[kLength]; };
        Swap g_climb[] = { { kLevel, kUp }, { k45, kUp }, { kTurnUp, kStraight }, { kTurnSide, kStraight }, { kTurnOver, kStraight } };
        // The starts too: the game no longer waits in them during a slide (slide.cpp), and anything left of their own showed as a run-up (play test, 2026-11-28).
        Swap g_slide[] = { { kLevel, kSlideClip }, { k45, kSlideClip }, { kUp, kSlideClip }, { kStraight, kSlideClip }, { kTurnUp, kSlideClip }, { kTurnSide, kSlideClip },
            { kTurnOver, kSlideClip }, { kIntro0, kSlideClip }, { kIntro1, kSlideClip }, { kIntro2, kSlideClip }, { kIntro3, kSlideClip }, { kIntro4, kSlideClip }, { kIntro5, kSlideClip }, { kIntro6, kSlideClip }, { kIntro7, kSlideClip }, { kIntro8, kSlideClip } };
        struct Set { Swap* swaps; int count; };
        Set Of(Mode mode) { return mode == kClimb ? Set{ g_climb, int(std::size(g_climb)) } : mode == kSlide ? Set{ g_slide, int(std::size(g_slide)) } : Set{ nullptr, 0 }; }
        Mode g_mode = kStock;                                     // the set that is on (or going on)

        bool IsRecord(uintptr_t at, uint64_t id) {
            uint64_t found = 0;
            uintptr_t data = 0, again = 0, inside = 0;
            uint32_t size = 0, inner = 0, magic = 0;
            return memory::Read(at, found) && found == id && memory::Read(at + kData, data) && data > 0x10000 && memory::Read(at + 0x12, again) && again == data
                && memory::Read(at + kSize, size) && size > 256 && size < (1u << 24) && memory::Read(data, magic) && magic == 0x44415431u && memory::Read(data + 8, inner) && inner == size
                && memory::Read(at + kInside, inside) && inside >= data && inside < data + size;
        }

        // one pass over the game's memory for every record still missing
        void Find() {
            static std::vector<unsigned char> buffer(1 << 20);
            MEMORY_BASIC_INFORMATION info{}, own{};
            VirtualQuery(buffer.data(), &own, sizeof(own));
            for (uintptr_t at = 0x10000; VirtualQuery(reinterpret_cast<void*>(at), &info, sizeof(info)) == sizeof(info); at = uintptr_t(info.BaseAddress) + info.RegionSize) {
                if (info.State != MEM_COMMIT || info.Type != MEM_PRIVATE || info.Protect != PAGE_READWRITE || info.AllocationBase == own.AllocationBase) continue;
                const uintptr_t from = uintptr_t(info.BaseAddress);
                for (size_t done = 0; done < info.RegionSize; done += buffer.size() - 64) {
                    const size_t n = std::min(buffer.size(), size_t(info.RegionSize - done));
                    if (memory::SafeRead(from + done, buffer.data(), n))
                        for (size_t i = 0; i + 8 <= n; i += 8) {
                            uint64_t v;
                            std::memcpy(&v, buffer.data() + i, 8);
                            for (Clip& c : g_clips)
                                if (v == c.id && !c.record && IsRecord(from + done + i, c.id)) c.record = from + done + i;
                        }
                    if (n < buffer.size()) break;
                }
            }
        }

        void PutBack() {
            const Set set = Of(g_mode);
            for (int i = set.count - 1; i >= 0; --i) {
                Swap& s = set.swaps[i];
                if (!s.on) continue;
                const uintptr_t record = g_clips[s.target].record;
                unsigned char now[kLength];
                // only over what the mod itself wrote: after a reload the memory may be something else's
                if (record && IsRecord(record, g_clips[s.target].id) && memory::SafeRead(record + kFrom, now, kLength) && std::memcmp(now, s.given, kLength) == 0)
                    memory::SafeWrite(record + kFrom, s.own, kLength);
                s.on = false;
            }
        }
    }

    bool Update(Mode want, bool search) {
        static ULONGLONG searched = 0;
        static bool was = false;
        // forget what has been unloaded
        for (int i = 0; i < kCount; ++i) {
            Clip& c = g_clips[i];
            if (c.record && !IsRecord(c.record, c.id)) {
                c.record = 0;
                for (Mode m : { kClimb, kSlide })
                    for (int n = 0; n < Of(m).count; ++n)
                        if (Of(m).swaps[n].target == i) Of(m).swaps[n].on = false;
            }
        }
        // one set at a time: the other goes back first, so every record is read in its own state
        if (want != g_mode) {
            PutBack();
            if (was) LOG("clips: the game's own wall-run animations are back");
            was = false;
            g_mode = want;
        }
        const Set set = Of(g_mode);
        // a source that went away takes the swaps made from it
        for (int i = 0; i < set.count; ++i)
            if (set.swaps[i].on && !g_clips[set.swaps[i].source].record) PutBack();
        bool missing = false;
        for (int i = 0; i < kIntro0; ++i) missing = missing || !g_clips[i].record;      // the intros after them are extras: swapped if there
        // the clips load with the hero; look until they turn up (also while stock, so that a slide can start at once)
        if (search && missing && (!searched || GetTickCount64() - searched >= 5000)) {
            Find();
            searched = GetTickCount64();
        }
        if (g_mode == kStock) return false;
        // every source's bytes are taken before any record changes: a source of this set may itself be a target
        for (int i = 0; i < set.count; ++i) {
            Swap& w = set.swaps[i];
            if (!w.on && g_clips[w.target].record && g_clips[w.source].record) memory::SafeRead(g_clips[w.source].record + kFrom, w.given, kLength);
        }
        bool all = set.count > 0;
        for (int i = 0; i < set.count; ++i) {
            Swap& w = set.swaps[i];
            const uintptr_t target = g_clips[w.target].record, source = g_clips[w.source].record;
            if (!w.on && target && source && memory::SafeRead(target + kFrom, w.own, kLength)) w.on = memory::SafeWrite(target + kFrom, w.given, kLength);
            if (w.target < kIntro0) all = all && w.on;
        }
        // all or nothing: the turned body needs every one of them
        if (!all) PutBack();
        if (all != was) LOG(all ? (g_mode == kClimb ? "clips: climbing animation swapped in" : "clips: slide animation swapped in") : "clips: waiting for the animations to load");
        was = all;
        return all;
    }
}
