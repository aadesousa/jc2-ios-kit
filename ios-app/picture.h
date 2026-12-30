// How the game's picture is shown on this screen.
#pragma once

#include <cstdint>

namespace picture {

// The settings row "Picture"; the numbers are what the preference keeps.
enum class Shape { kOriginal = 0, kWide = 1, kStretched = 2 };

struct Choice {
  Shape shape = Shape::kOriginal;
  uint32_t width = 0;    // for jc2::SetPictureWidth
  bool sharper = false;  // enlarged by MetalFX
  uint32_t minimap_left = 0;  // for jc2::SetMinimapLeft
};

// How far the Dynamic Island or the notch reaches into the screen, in points: from the start screen's window.
void SetSafeArea(double left, double right);

// Reads the preferences and this screen, and keeps the result for the whole session. Main thread, before the
// runtime starts. A screen no wider than the original picture gets the original one in place of the wide one.
const Choice& Start();
// What Start() found.
const Choice& Current();

}  // namespace picture
