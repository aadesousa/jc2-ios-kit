// The switch for twice the carried ammunition in ammo_mod.cpp.
#pragma once

namespace jc2 {

// Doubles what Rico can carry for every weapon, and his grenades and triggered explosives.
// Set it before the game starts: the game reads the limits of the weapons while it loads.
void SetDoubleAmmo(bool on);

}  // namespace jc2
