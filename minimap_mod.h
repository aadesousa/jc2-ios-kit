// minimap_mod.cpp: the minimap 1.5 times as large, with everything that belongs to it.
#pragma once

#include <cstdint>

namespace jc2 {

// Set it before the game starts: the displays take their size when they are loaded.
void SetLargeMinimap(bool on);

// Where the outermost part on the left begins, in pixels of the game's picture (720 rows). Before the game starts.
void SetMinimapLeft(uint32_t left);

}  // namespace jc2
