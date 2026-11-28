#pragma once

// Wall running in every direction, with the climbing wall-run animation swapped in while it is on (clips.cpp).
namespace wallrun {
    bool Install();                 // false: some function is not as expected (wrong build, or another mod hooked it first); nothing is changed then
    void SetFree(bool on);          // camera-relative steering, downward included, with the climbing animation; off = wall running exactly as the game has it
    bool StartingDown();            // a downward start from a crawl is under way (its first 1.2 s)
}
