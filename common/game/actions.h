#pragma once

#include <cstdint>

// The game's own named input actions (kInteract, kJump, ...), read the way the game reads them, so a mod's controls work on every device the
// game supports: XInput, its native DualSense layer, Steam Input (the game talks to Steam's ISteamInput006 itself, and with Steam Input on, Steam
// keeps the pad away from XInput and HID readers: a user report of 2026-11, every pad control of Endless Arena and Echoes of Time dead),
// the Steam Deck, and keyboard and mouse with the player's own bindings.
//
// How: exe+169a690(controller, ref) is the game's "state of the action named ref+0x14" (docs/internals/camera-time-and-input.md). One hook on
// it (chained with any other script's) sees every question the game asks. The hero's controller is the one asked for kRoll and answered; while the
// game is asking it something, every action below is looked up on it with the mod's own references and its value (exe+1697fa0) kept. Values are
// what the game sees after its own bindings and dead zones: buttons 0/1, sticks -1..1. Wall-Running Unlocked has read actions this way since
// 2026-11-28 [verified]; this module fixed Steam Input pads in game (maintainer, 2026-11-28) [verified].
//
// Default pad buttons of these actions (HeroBindingsConfig, the static table built at exe+a4a00..a8700 [RE]): kInteract Triangle/Y, kMelee
// Square/X, kRoll Circle/B, kJump Cross/A, kEquipGadgetRight D-pad Right, kHeal D-pad Down.
namespace actions {
    // Insomniac CRC-32 of the action names (recon/enums_4.0630.txt, recon/input_actions_4.0630.txt).
    constexpr uint32_t kInteract = 0x85920bad, kMelee = 0x2221b6d3, kRoll = 0x5f911068, kJump = 0xd69724b0;
    constexpr uint32_t kEquipGadgetRight = 0xa08798e7;
    constexpr uint32_t kMoveX = 0x04453c00, kMoveY = 0x73420c96, kCameraInputX = 0x5404c1eb, kCameraInputY = 0x2303f17d;
    constexpr uint32_t kSwing = 0x0cd07a28, kWebZip = 0x8eed688b, kWebStrike = 0x775e96e1;

    // Hooks the lookup (idempotent; any thread). false if the code is not this game's. Needs MinHook (MH_Initialize is done here if needed).
    // Scripts take turns through a named mutex. Builds from before 2026-11-28 do not, so a script that can wait calls this once Spider-Man is in
    // the world, after the others' start-up hooks.
    bool Install();
    bool Installed();
    unsigned Questions();                        // how many of the game's questions have come through this hook (0 for long in play: cut out of the chain)

    // Latest value of one of the actions above as the game sees it, 0 when unknown or older than 250 ms (a menu, a load, no hero).
    float Value(uint32_t hash);
    bool Down(uint32_t hash);                    // Value > 0.5
    unsigned LastActiveTick(uint32_t hash);      // GetTickCount() of the last reading off rest (|value| > 0.25), 0 = never
    unsigned LastActivityTick();                 // the same for any of them

    // A keyboard key or mouse button is held now (gamepad virtual keys excluded). The actions answer keyboard and mouse too, so a mod that wants
    // "a controller button" from an action checks this first (a keyboard player's left click is also kMelee).
    bool KeyboardOrMouseHeld();

    // For a mod that changes the game's answers itself (Wall-Running Unlocked): called on the game thread after the game's own answer to every
    // question; returns the answer the game gets. One filter per DLL.
    using Filter = uint64_t (*)(uint64_t controller, uint32_t hash, uint64_t result);
    void SetFilter(Filter filter);

    // The game's lookup and value functions, for use from a filter (game thread). A reference must outlive its use and stay per controller.
    struct Ref { uint64_t controller, cached; uint32_t generation, hash; };
    uint64_t Lookup(uint64_t controller, Ref* ref);
    float StateValue(uint64_t controller, uint64_t state);
}
