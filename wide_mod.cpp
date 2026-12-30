// The game's own picture wider than 1280x720, so that it fills a phone's screen without stretching.
//
// The engine takes the picture's size from its settings record (sub_82895C90 in game_fixes.cpp changes that), and
// nearly everything follows: render targets, projection, culling, the aim, markers on the screen. The game's menus
// and displays are 3D scenes of their own, 720 units high; their camera takes the wider shape too, so they keep
// their proportions in the middle 1280 units, and what is beside those comes into view. Three things there were never
// meant to be seen, and are put right here:
//   - the picture of Rico behind the menus ends at the old right edge;
//   - tints over the whole picture (red when Rico is hurt or dies) are only as wide as the old one;
//   - the map keeps its closed side panels just outside the old picture.
//
// One buffer does not follow. The renderer keeps a copy of the picture in the memory of the shadow maps' depth buffer
// (sub_82894A80), without asking whether it fits: 1024x1024 has room for 1280x720, but not for a wider picture, whose
// copy then runs over the start of the next render target. So that buffer is made larger when the game creates it.

#include "jc2_pch.h"

#include "wide_mod.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace {

constexpr uint32_t kGameWidth = 1280, kGameHeight = 720;
constexpr uint32_t kGameState = 0x82F2192C, kStateMap = 5;  // 3 is play, 4 pause
constexpr uint32_t kShownCopy = 0x82EF0470;                 // 0 or 1: which of an item's two transforms is drawn

std::atomic<uint32_t> g_width{0};
thread_local bool t_creating_shadow_maps = false;
thread_local uint32_t t_effects_size = 0;    // while the effects' textures are created: bytes they need
thread_local uint32_t t_effects_memory = 0;  // the texture record that stands for that memory

float LoadFloat(uint8_t* base, uint32_t address) {
  return std::bit_cast<float>(static_cast<uint32_t>(REX_LOAD_U32(address)));
}

void StoreFloat(uint8_t* base, uint32_t address, float value) {
  REX_STORE_U32(address, std::bit_cast<uint32_t>(value));
}

}  // namespace

uint32_t jc2::PictureWidthFor(double screen_width, double screen_height) {
  if (!(screen_width > 0 && screen_height > 0)) {
    return 0;
  }
  // Rows of pixels are stored in multiples of 32. Wider than 1680 the colour and depth of a strip, twice sampled,
  // no longer fit in the console's fast memory (21 by 48 blocks each, of 2048).
  const double wanted = kGameHeight * screen_width / screen_height;
  const uint32_t width = uint32_t(std::lround(std::min(wanted, 1680.0) / 32.0)) * 32;
  return width > kGameWidth ? width : 0;
}

void jc2::SetPictureWidth(uint32_t width) {
  g_width.store(width);
}

uint32_t jc2::PictureWidth() {
  return g_width.load(std::memory_order_relaxed);
}

REX_EXTERN(sub_821BF110);  // Direct3D: device r3 gets the scissor rectangle r4 (left, top, right, bottom)

// Draws one item (r5) of the menus or displays. r4 is the render context. The item has two copies of its transform,
// 3x3 at +68 (36 bytes each) and position at +32 (12 bytes each).
REX_EXTERN(__imp__sub_829783C0);
REX_HOOK_RAW(sub_829783C0) {
  const uint32_t width = jc2::PictureWidth();
  if (width == 0) {
    __imp__sub_829783C0(ctx, base);
    return;
  }
  const uint32_t item = ctx.r5.u32;
  const uint32_t copy = REX_LOAD_U32(kShownCopy);
  const uint32_t position = item + 32 + 12 * copy, scale = item + 68 + 36 * copy;
  const float x = LoadFloat(base, position), scale_x = LoadFloat(base, scale);

  // Rico's picture: 1276 units wide, 11.26 times enlarged, 7000 units from its camera (field of view 60 degrees).
  if (std::abs(scale_x - 11.26f) < 0.02f && std::abs(LoadFloat(base, position + 8) - 4380.0f) < 100.0f) {
    const float units_per_pixel = 7000.0f * 0.57735f / (kGameHeight / 2);
    StoreFloat(base, position, x + (float(width) - kGameWidth) / 2 * units_per_pixel);
    __imp__sub_829783C0(ctx, base);
    StoreFloat(base, position, x);
    return;
  }

  // A tint: a patch of 100 by 100 units with a tiny texture, in the middle and enlarged beyond the old picture.
  const uint32_t texture = REX_LOAD_U32(item + 244);
  if (scale_x >= 12.8f && LoadFloat(base, scale + 16) >= 7.2f && std::abs(x) < 1 &&
      std::abs(LoadFloat(base, position + 4)) < 1 && texture) {
    const uint32_t size = REX_LOAD_U32(texture + 12);  // width << 16 | height
    if ((size >> 16) <= 32 && (size & 0xFFFF) <= 32) {
      StoreFloat(base, scale, scale_x * float(width) / kGameWidth);
      __imp__sub_829783C0(ctx, base);
      StoreFloat(base, scale, scale_x);
      return;
    }
  }
  __imp__sub_829783C0(ctx, base);
}

// Draws all items and texts of one layer (r3) of the menus or displays. r4 is the render context.
REX_EXTERN(__imp__sub_8297CD98);
REX_HOOK_RAW(sub_8297CD98) {
  constexpr uint32_t kScissorOn = 12032, kScissor = 12852;  // in the device
  const uint32_t width = jc2::PictureWidth();
  if (width == 0 || REX_LOAD_U32(kGameState) != kStateMap) {
    __imp__sub_8297CD98(ctx, base);
    return;
  }
  // The map: nothing beside the old picture. Its surroundings are black.
  const uint32_t device = REX_LOAD_U32(REX_LOAD_U32(ctx.r4.u32 + 3256) + 4);
  const uint32_t was_on = REX_LOAD_U32(device + kScissorOn);
  std::array<uint32_t, 4> was;
  for (uint32_t i = 0; i < 4; ++i) {
    was[i] = REX_LOAD_U32(device + kScissor + 4 * i);
  }
  const auto set = [&](uint32_t on, const std::array<uint32_t, 4>& rectangle) {
    PPCContext call = ctx;
    call.r1.u32 -= 256;
    const uint32_t copy = call.r1.u32 + 128;
    for (uint32_t i = 0; i < 4; ++i) {
      REX_STORE_U32(copy + 4 * i, rectangle[i]);
    }
    REX_STORE_U32(device + kScissorOn, on);
    call.r3.u64 = device;
    call.r4.u64 = copy;
    sub_821BF110(call, base);
  };
  const uint32_t side = (width - kGameWidth) / 2;
  set(1, {side, 0, side + kGameWidth, kGameHeight});
  __imp__sub_8297CD98(ctx, base);
  set(was_on, was);
}

// Creates the textures of the shadow maps.
REX_EXTERN(__imp__sub_8289B270);
REX_HOOK_RAW(sub_8289B270) {
  t_creating_shadow_maps = true;
  __imp__sub_8289B270(ctx, base);
  t_creating_shadow_maps = false;
}

// Memory for a texture: r4 is its size in bytes.
REX_EXTERN(__imp__sub_8288D800);
REX_HOOK_RAW(sub_8288D800) {
  constexpr uint32_t kDepthBuffer = 1024 * 1024 * 4;
  const uint32_t width = jc2::PictureWidth();
  if (width != 0 && t_creating_shadow_maps && ctx.r4.u32 == kDepthBuffer) {
    const uint32_t picture = width * ((kGameHeight + 31) / 32 * 32) * 4;  // stored in blocks of 32x32 pixels
    ctx.r4.u64 = std::max(kDepthBuffer, picture);
    std::fprintf(stderr, "App: shadow depth buffer of %u bytes made %u, for the wide picture\n", kDepthBuffer,
                 ctx.r4.u32);
  }
  __imp__sub_8288D800(ctx, base);
}

// The blur of the picture is made in three textures that the game puts in the memory of the nearest shadow map, one
// after another: half the picture's size, and two of 256x256. In an earlier version, on the phone, a picture read that map while
// the blur was in it and took it for shadows: stripes. With memory of their own that cannot happen.
REX_EXTERN(__imp__sub_82875AE8);  // creates the effects; r4 and r5 are the picture's size
REX_HOOK_RAW(sub_82875AE8) {
  const auto blocks = [](uint32_t pixels) { return (pixels + 31) / 32 * 32; };
  t_effects_size = (blocks(ctx.r4.u32 / 2) * blocks(ctx.r5.u32 / 2) + 2 * 256 * 256) * 4 + 3 * 4096;
  t_effects_memory = 0;
  __imp__sub_82875AE8(ctx, base);
  t_effects_size = 0;
}

// Creates a texture in the memory of another one (r3), r4 bytes from its start.
REX_EXTERN(sub_821B02E8);  // memory for an object of r3 bytes
REX_EXTERN(__imp__sub_82892410);
REX_HOOK_RAW(sub_82892410) {
  constexpr uint32_t kRecord = 88, kMemory = 4, kAddress = 8, kHeader = 36;  // of a texture record
  if (t_effects_size != 0 && t_effects_memory == 0) {
    PPCContext call = ctx;
    call.r1.u32 -= 256;
    call.r3.u64 = kRecord;
    sub_821B02E8(call, base);
    if (const uint32_t record = call.r3.u32) {
      for (uint32_t i = 0; i < kRecord; i += 4) {
        REX_STORE_U32(record + i, 0);
      }
      call = ctx;
      call.r1.u32 -= 256;
      call.r3.u64 = 1;  // a texture that is drawn to, as sub_82892110 asks for one
      call.r4.u64 = t_effects_size;
      call.r5.u64 = 2;
      call.r6.u64 = record + kHeader;
      call.r7.u64 = record + kMemory;
      __imp__sub_8288D800(call, base);
      if (call.r3.u32 != 0) {
        t_effects_memory = record;
        std::fprintf(stderr, "App: the blur has %u bytes of its own at %08x, not a shadow map's\n", t_effects_size,
                     static_cast<uint32_t>(REX_LOAD_U32(record + kAddress)));
      }
    }
  }
  if (t_effects_size != 0 && t_effects_memory != 0) {
    ctx.r3.u64 = t_effects_memory;
  }
  __imp__sub_82892410(ctx, base);
}
