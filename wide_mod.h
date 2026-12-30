// wide_mod.cpp: a picture wider than the console's 1280x720.
#pragma once

#include <cstdint>

namespace jc2 {

// The width, at 720 lines, that fits a screen of this shape; 0 when the game's own 1280 is wide enough.
uint32_t PictureWidthFor(double screen_width, double screen_height);

// How wide the game draws. 0 leaves its own 1280. Set it before the game starts.
void SetPictureWidth(uint32_t width);
uint32_t PictureWidth();

}  // namespace jc2
