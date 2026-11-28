#pragma once

// The surface camera: the wall Spider-Man crawls or runs on becomes the camera's floor.
namespace surfacecam {
    bool Install();                      // false: the camera function is not as expected (wrong build, or another mod hooked it first)
    void Set(bool on, float dwell);      // dwell: seconds of continuous wall contact before the view starts to tilt
}
