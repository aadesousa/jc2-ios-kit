// Switches for the game-specific host code in game_fixes.cpp.
#pragma once

#include <cstdint>

namespace jc2 {

// Leaves out the logos that the game shows between its start and the title screen. Set it
// before the game starts.
void SetSkipIntros(bool skip);

// Renders the picture in one piece without multisampling, instead of in two strips with it. That
// is less work for the GPU; edges are less smooth. Set it before the game starts.
void SetOneStrip(bool one_strip);

// Holds the game's frame limiter to a fixed schedule however late the system ends a sleep (on by
// default). Off, the limiter sleeps as the original does. See frame_pacing.cpp.
void SetEvenPacing(bool even);

// Shows a frame as soon as it is drawn and reads the controller as late as the picture allows (on by
// default). Off, a picture shows what the controller said three pictures ago. See frame_pacing.cpp.
void SetShortDelay(bool on);

// Where the short delay learns how long the GPU works on a picture: nanoseconds of work so far, from
// any thread. Without it only the time until the GPU's commands are through counts.
void SetGpuClock(uint64_t (*busy_nanoseconds)());

}  // namespace jc2
