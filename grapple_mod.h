// The switch for the longer, faster grappling hook in grapple_mod.cpp.
#pragma once

namespace jc2 {

// Gives the grappling hook the reach and speed of the PC mod "Increased Grapple Range Speed" 1.1.
// Set it before the game starts: the game reads these values while it loads.
void SetLongGrapple(bool on);

}  // namespace jc2
