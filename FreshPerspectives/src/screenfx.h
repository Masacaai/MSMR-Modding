// screenfx: the SWITCH flight's picture effect, drawn over the finished frame just before it is shown: a soft, glowing haze everywhere except around the middle of the screen
// (where Spider-Man is while the camera looks down) and a flash of over-exposure. Hooks the swap chain's Present; draws nothing, and touches nothing, while both strengths are 0.
#pragma once

namespace screenfx {
    using LogFn = void (*)(const char* line);

    // Hooks Present / Present1, swap chain creation and the command queue's ExecuteCommandLists (to learn which queue each swap chain draws with). Safe to call again.
    // Draws on this process's swap chains of at least 640 pixels' width. `hdr`: 10-bit buffers carry HDR10 (brighten them gently). Returns false if the hooks failed.
    bool Install(bool hdr, LogFn log);

    // Strengths 0..1 for the frames shown from now. Ignored (drawn as 0) unless set again within a quarter of a second, so a stopped caller cannot leave the effect on screen.
    void Set(float blur, float flash);

    // Letterbox bars for the frames shown from now: the picture is cut to `aspect` (width / height, e.g. 2.39; 0 = none), the bars `amount` (0..1) of the way in.
    // Like Set, it lapses a quarter of a second after the last call.
    void SetBars(float aspect, float amount);

    // Fades the picture toward black (target 1) or back (0) over `seconds`, timed here, so it runs on while nobody calls (the map is up). A picture left black is
    // given back by itself after 2.5 seconds.
    void Fade(float target, float seconds);

    unsigned FramesDrawn();      // frames the effect has been drawn on
    unsigned PresentsSeen();     // all Present calls since the hooks went in
    unsigned PresentsWanted();   // those made while an effect was asked for
    bool Failed();               // something went wrong: the effect is off for the rest of the run
}
