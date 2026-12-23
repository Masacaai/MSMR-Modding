#pragma once

#include <cstdint>

// Rays against the city's solid geometry. First used by Wall Slingshot's flight (its push moves Spider-Man's position directly, which the game's collision
// knows nothing of, and went into buildings: play test, 2026-11-30) [verified]; Aimed Webs uses them for web points beyond the game's wall test.
// One question at a time per DLL. Each DLL that uses this hooks the cast itself (MinHook chains the hooks). If another script's hook cuts this one out
// (both went in at once), Ask notices within 2 s and chains back in (2026-12-21; rays.cpp, Heal).
namespace rays {
    bool Install();                 // false: the query function is not as expected
    constexpr int kMost = 4;
    // Ask whether any of `count` segments meets something. Answered at the game's next ray cast of its own (many a frame), from inside it.
    void Ask(const float (*from)[3], const float (*to)[3], int count);
    // The answer to the latest question not yet taken: the nearest hit as a share of its segment (1 = nothing met). false: no new answer.
    bool Answer(float& share);
    // Each segment's own answer, for a question whose segments are asked together but mean different things (Aimed Webs 2.0.0: the marker and a point for
    // each hand). Right after Answer. false: that segment met nothing.
    bool Each(int segment, float& share, float normal[3]);
    // The surface normal of that nearest hit (read it right after Answer; zeros when nothing was met). Aimed Webs 0.9.3: the zip needs the wall's own facing.
    void Normal(float normal[3]);
    // The nearest hit's Havok body id (hit +0x48, low 24 bits; 0xffffff none) and its owner's handle (hit +0x70), read like the game's own caller
    // exe+1817190 does (docs/internals/web-moves-and-afterimages.md 11.1, 2026-12-21) [RE]. Read right after Answer; 0 when nothing was met.
    void Owner(uint32_t& body, uint32_t& owner);
}
