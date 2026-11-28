#pragma once

// The wall-run animation swap, made in memory and undone again: while it is on, the level and 45-degree wall runs play the climbing clip, and the "turn round and run
// up" start from a downward crawl plays the straight crawl-into-run clip. No game files are changed and none are shipped.
namespace clips {
    // kClimb: every-direction running. kSlide: the wall runs and the starts into them play the game's wall-slide animation instead.
    enum Mode { kStock, kClimb, kSlide };
    // Call often from one worker thread. Returns true while all of the wanted swap is on, false while it is not (or for kStock).
    // `search` = a hero exists, so the animations are loaded and worth looking for.
    bool Update(Mode want, bool search);
}
