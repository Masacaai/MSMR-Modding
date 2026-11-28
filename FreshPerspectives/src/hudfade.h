#pragma once

// Fades the whole HUD (map, health, gadgets, markers, prompts) out and back, for the idle camera.
namespace hudfade {
    bool Install();             // false: the game's functions are not as expected, or no per-frame hook
    void Set(bool hidden);      // any thread; applied on the game thread. Only what this hid is shown again.
}
