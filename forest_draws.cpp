// Distant forest that cannot be seen is not drawn.
//
// The game draws a forest far away in two ways: as layers on the ground (TerrainShaderForest) and as rows of upright
// pictures of trees (TerrainShaderForestFin). Both fade with the distance, in the alpha channel, and the alpha test drops
// every pixel below one half. So nothing of them can reach the picture nearer or farther than certain distances, but
// the game draws the squares of land there all the same, and the graphics chip runs the shader for each of their pixels:
// millions in one picture, for the squares around the player stand all over the screen.
//
// The limits below come from the shaders. Both measure the distance as the larger one of the differences in x and z.

#include "jc2_pch.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>

namespace {

constexpr uint32_t kPatchSizes = 0x820B5AE8;  // the lengths of a patch of land's side, in metres
constexpr float kAlphaTest = 128.0f / 255.0f;
constexpr float kFinSquare = 544.0f;  // a square of fins, as the game scales it
// A fin reaches from one point of a grid of 64 m to one next to it, across at most; each is off by up to 16 m.
constexpr float kFinLength = 144.0f;

float LoadFloat(uint8_t* base, uint32_t address) {
  return std::bit_cast<float>(static_cast<uint32_t>(REX_LOAD_U32(address)));
}

void StoreFloat(uint8_t* base, uint32_t address, float value) {
  REX_STORE_U32(address, std::bit_cast<uint32_t>(value));
}

// What the game's setup of the two shaders reads from the view.
struct Fade {
  float start, length, zoom;

  Fade(uint8_t* base, uint32_t view)
      : length(LoadFloat(base, view + 3352)), zoom(LoadFloat(base, view + 3240)) {
    zoom = std::max(zoom * zoom, 0.38f);
    start = LoadFloat(base, view + 3348) / zoom;
  }
  float FinsFrom() const { return start + length * kAlphaTest / 2; }  // their alpha rises to 2
  float FinsTo() const { return (1 - kAlphaTest / 2 + 0.75f / zoom) / 0.0005f; }
  float LayersFrom() const { return start + length * kAlphaTest; }
};

// Is a part of the square between the two distances from the camera? One metre is left for rounding.
bool Between(uint8_t* base, uint32_t view, float x, float z, float size, float from, float to) {
  x -= LoadFloat(base, view + 3152);
  z -= LoadFloat(base, view + 3160);
  const float farthest = std::max({-x, x + size, -z, z + size});
  const float nearest = std::max({x, -x - size, z, -z - size, 0.0f});
  return !(farthest < from - 1 || nearest > to + 1);
}

}  // namespace

REX_EXTERN(__imp__sub_8284DC90);  // state for all fins; view in r4
REX_EXTERN(__imp__sub_8284E010);  // draws the square of fins r3; view in r4
REX_EXTERN(__imp__sub_8284DB38);  // draws the forest layers of a patch of land r3; view in r4
REX_EXTERN(sub_8288BCF8);         // shader constants: device, 1 for the vertex shader, first, data, count

// The vertex shader drops the fins within a distance of its own, which leaves far more than needed.
REX_HOOK_RAW(sub_8284DC90) {
  const uint32_t view = ctx.r4.u32;
  __imp__sub_8284DC90(ctx, base);
  const float from = Fade(base, view).FinsFrom() - kFinLength;
  if (!(from > LoadFloat(base, view + 3348) - 64)) {  // the game's own
    return;
  }
  PPCContext call = ctx;
  call.r1.u64 = ctx.r1.u32 - 128;
  REX_STORE_U32(call.r1.u32, ctx.r1.u32);
  const uint32_t data = call.r1.u32 + 80;
  StoreFloat(base, data, from);
  for (uint32_t i = 1; i < 4; ++i) {
    StoreFloat(base, data + 4 * i, 0);
  }
  call.r3.u64 = REX_LOAD_U32(view + 3256);
  call.r4.u64 = 1;
  call.r5.u64 = 4;
  call.r6.u64 = data;
  call.r7.u64 = 1;
  sub_8288BCF8(call, base);
}

REX_HOOK_RAW(sub_8284E010) {
  const uint32_t square = ctx.r3.u32, view = ctx.r4.u32;
  const Fade fade(base, view);
  if (Between(base, view, LoadFloat(base, square + 20), LoadFloat(base, square + 24), kFinSquare, fade.FinsFrom(),
              fade.FinsTo())) {
    __imp__sub_8284E010(ctx, base);
  }
}

REX_HOOK_RAW(sub_8284DB38) {
  const uint32_t view = ctx.r4.u32, patch = REX_LOAD_U32(ctx.r3.u32 + 20);
  const float size = LoadFloat(base, kPatchSizes + 4 * (REX_LOAD_U8(patch + 2) >> 4));
  if (Between(base, view, LoadFloat(base, patch + 20), LoadFloat(base, patch + 28), size, Fade(base, view).LayersFrom(),
              INFINITY)) {
    __imp__sub_8284DB38(ctx, base);
  }
}
