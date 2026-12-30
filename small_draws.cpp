// Things of the landscape that are only a few pixels large in the picture are not drawn.
//
// The game leaves a thing out beyond a distance that depends on how many versions of it there are, not on its size. In
// Panau City a third of the solid things it draws are less than four pixels high and wide, and all of them together
// make up about a hundred pixels. Each still costs the processor and the graphics chip a whole draw.
//
// What such a thing adds to a shadow map stays. Only things that come through the two functions below are left out: those
// the landscape is furnished with. People and vehicles get into the lists on other ways.

#include "jc2_pch.h"

#include <bit>
#include <cstdint>

namespace {

constexpr float kSmallest = 4;                   // from corner to corner of its box, in pixels of a picture 720 high
constexpr uint32_t kCameraManager = 0x82F21F80;  // its active camera is at +16
constexpr uint32_t kCameraPlace = 84, kCameraScale = 1500;  // the latter is 1 / tan(half the field of view)
constexpr uint32_t kFrame = 0x831578F8;  // which one of a thing's two places counts in this picture
constexpr uint32_t kMesh = 196, kMeshBox = 4;

thread_local bool g_landscape = false;

float LoadFloat(uint8_t* base, uint32_t address) {
  return std::bit_cast<float>(static_cast<uint32_t>(REX_LOAD_U32(address)));
}

bool IsSmall(uint8_t* base, uint32_t thing) {
  const uint32_t cameras = REX_LOAD_U32(kCameraManager), mesh = REX_LOAD_U32(thing + kMesh);
  const uint32_t camera = cameras ? static_cast<uint32_t>(REX_LOAD_U32(cameras + 16)) : 0;
  if (!camera || !mesh) {
    return false;
  }
  const uint32_t places = REX_LOAD_U32(thing);
  const uint32_t place = (places & ~3u) + 12 * (places & REX_LOAD_U32(kFrame));
  float size = 0, distance = 0;  // both squared
  for (uint32_t i = 0; i < 12; i += 4) {
    const float side = LoadFloat(base, mesh + kMeshBox + 12 + i) - LoadFloat(base, mesh + kMeshBox + i);
    const float way = LoadFloat(base, place + i) - LoadFloat(base, camera + kCameraPlace + i);
    size += side * side;
    distance += way * way;
  }
  const float pixels = 360 * LoadFloat(base, camera + kCameraScale);  // of one metre at a distance of one metre
  return size > 0 && size * pixels * pixels < kSmallest * kSmallest * distance;
}

}  // namespace

REX_EXTERN(__imp__sub_826EDF78);  // a thing of the landscape (r4): chooses its version and gives it to the lists
REX_EXTERN(__imp__sub_828584B8);  // the same for things that can break
REX_EXTERN(__imp__sub_827F4780);  // gives the thing r3 to the lists; r6 and r7: to those of shadow maps too

REX_HOOK_RAW(sub_826EDF78) {
  g_landscape = true;
  __imp__sub_826EDF78(ctx, base);
  g_landscape = false;
}

REX_HOOK_RAW(sub_828584B8) {
  g_landscape = true;
  __imp__sub_828584B8(ctx, base);
  g_landscape = false;
}

REX_HOOK_RAW(sub_827F4780) {
  const bool shadow = ((ctx.r6.u32 | ctx.r7.u32) & 0xFF) != 0;
  if (g_landscape && !shadow && IsSmall(base, ctx.r3.u32)) {
    return;
  }
  __imp__sub_827F4780(ctx, base);
}
