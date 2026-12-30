// target_mod.cpp: the last things to destroy in the settlement the player is in.
#pragma once

#include <cstdint>
#include <vector>

struct PPCContext;

namespace jc2 {

struct Target {
  float x, y, z;
};

void SetTargetLights(bool on);
bool TargetLights();

// Where they are, or nothing while more than three are left. x, y, z is the player.
// For the game's main thread; pickup_mod.cpp draws them.
std::vector<Target> LastTargets(PPCContext& ctx, uint8_t* base, float x, float y, float z);

}  // namespace jc2
