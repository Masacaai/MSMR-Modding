#pragma once

// Wall running in every direction, with the climbing wall-run animation swapped in while it is on (clips.cpp).
namespace wallrun {
    bool Install();                 // false: some function is not as expected (wrong build, or another mod hooked it first); nothing is changed then
    void SetSlideRate(float rate);   // the wall slide's speed down the wall, as a share of the usual one
    bool InstallStick();            // the camera-relative steering's hook; call once Spider-Man is in the world. false: the code is not as expected
    void SetFree(bool on);          // camera-relative steering, downward included, with the climbing animation; off = wall running exactly as the game has it
    bool StartingDown();            // a downward start from a crawl is under way (its first 1.2 s)
    // For the charged jump (game thread): the wall's normal under Spider-Man and whether a wall run is climbing it. false: no wall found.
    bool WallInfo(float normal[3], bool& climbing);
    // metres a second away from the wall and upward, beginning `delay` seconds from now and fading out over `seconds`
    void Push(const float normal[3], float out, float up, float seconds, float delay);
    bool PushTimes(unsigned long long& begins, float& seconds);      // the latest push (GetTickCount64); false: none yet
    float Pushed();                                          // metres the latest push has moved Spider-Man
}
