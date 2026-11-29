#pragma once

#include <cstdint>

// The wall slide: holding DODGE on a wall slides Spider-Man down it (a wall run underneath, so ledges and corners end it as they end any run), and dodge no longer
// dismounts from a wall.
namespace slide {
    bool Install();                 // false: the input function is not as expected
    bool Connect();                 // hooks the game's input; called once Spider-Man is in the world. false: the code is not as expected
    void SetEnabled(bool on);
    // From the wall-run worker thread, every few milliseconds: reads the button and Spider-Man's states. Returns true while a slide is asked for (button held).
    bool Update();
    unsigned long long JumpedAt();  // when Spider-Man last jumped off out of a slide (GetTickCount64; 0 = never)
    // From a wall-run state's update, before the game's own: while a slide is on, the clinging crawl's wall jump (it reads the button itself). True = Spider-Man jumped off.
    bool JumpMidSlide(uintptr_t state);
    bool ForcedWallJump(uintptr_t state);  // the game's wall jump from a wall state, made without asking about the button. True = Spider-Man jumped off.
    bool Running();                 // a wall run is still playing out a slide (its animation must stay)
    bool StickSupplied();           // the move input being read now is the mod's own (the player's stick or keys are at rest)
    bool FromRun();                 // the slide began half way into a wall run (not from the crawl)
    bool Posing();                  // the slide itself is on screen: starting, or under way (not the way back to the crawl)
    void Armed(bool ready);         // the slide's animation is in place: the run may start
}
