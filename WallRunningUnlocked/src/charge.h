#pragma once

#include <cstdint>

// The charged wall jump: on a wall, JUMP is held to charge and fires on release; the longer the hold, the harder the jump or the web pull-up (see charge.cpp).
namespace charge {
    void Set(bool on, float power, float seconds);          // power: strength of a full charge (1 = the middle choice); seconds: hold for a full charge
    // From the input filter (game thread), for every question to Spider-Man's controller. Returns the answer the game gets.
    uint64_t Filter(uint64_t controller, uint32_t hash, uint64_t result, bool on_wall);
    bool FromPerch(uintptr_t state);                        // from the perch's update: a released charge jumps straight off. True = it did.
    void Tick();                                            // from the main loop: reports what a charged jump turned into
}
