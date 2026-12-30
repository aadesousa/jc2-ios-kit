// A faster sprint and a faster parachute, each about one and a half times the original. Only Rico gets them.
//
// Sprint: Rico moves by the distance his running animation covers. The state "dash" plays that animation at
// 1.5625 times its speed (2.0 in the first moment); these become 1.2 times as much, and the ground covered per
// step grows by 1.25, so that the legs do not race. Together that is 1.5.
//
// Parachute: the game goes on calculating with its own speeds. Only when it hands the velocity to the character
// is the horizontal part raised, by half but by at most 20 m/s, and the reverse is done when it reads the velocity
// back. How fast Rico sinks does not change, and neither does what counts as a good or a bad landing.

#include "jc2_pch.h"

#include "speed_mod.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace {

constexpr uint32_t kProxy = 256;  // the part of a character that moves through the world

std::atomic<bool> g_fast_sprint{false};
std::atomic<bool> g_fast_parachute{false};

float LoadFloat(uint8_t* base, uint32_t address) {
  return std::bit_cast<float>(static_cast<uint32_t>(REX_LOAD_U32(address)));
}

void StoreFloat(uint8_t* base, uint32_t address, float value) {
  REX_STORE_U32(address, std::bit_cast<uint32_t>(value));
}

bool IsPlayer(uint8_t* base, uint32_t character) {
  return REX_LOAD_U8(character + 1880) != 0;  // as in sub_822202F0
}

// --- Sprint ---

constexpr float kStepRate = 1.2f, kStepLength = 1.25f;
// Rico while he dashes, and for how many more movement steps that holds. Some steps come between two updates.
std::atomic<uint32_t> g_dashing{0};
std::atomic<int> g_dash_steps{0};

void LengthenStep(uint8_t* base, uint32_t proxy) {
  if (g_dashing.load(std::memory_order_relaxed) != proxy) {
    return;
  }
  if (g_dash_steps.fetch_sub(1, std::memory_order_relaxed) <= 0) {
    g_dashing.store(0, std::memory_order_relaxed);
    return;
  }
  // Movement in Rico's own directions: right, up, forward. Up stays.
  for (const uint32_t offset : {648u, 656u}) {
    StoreFloat(base, proxy + offset, LoadFloat(base, proxy + offset) * kStepLength);
  }
}

// --- Parachute ---

constexpr float kGain = 1.5f, kMostAdded = 20.0f;
constexpr float kFull = kMostAdded / (kGain - 1.0f);  // from this speed of the game's on, 20 m/s are added

// The character whose parachute is being calculated on this thread.
thread_local uint32_t t_parachute = 0;

// The three numbers at r4 or r3: x, up, z.
void ScaleHorizontal(uint8_t* base, uint32_t velocity, bool raise) {
  const float x = LoadFloat(base, velocity), z = LoadFloat(base, velocity + 8);
  const float speed = std::sqrt(x * x + z * z);
  if (!(speed > 0.01f && speed < 1000.0f)) {
    return;
  }
  const float other = raise ? (speed < kFull ? speed * kGain : speed + kMostAdded)
                            : (speed < kFull * kGain ? speed / kGain : speed - kMostAdded);
  StoreFloat(base, velocity, x * other / speed);
  StoreFloat(base, velocity + 8, z * other / speed);
}

}  // namespace

void jc2::SetFastSprint(bool on) {
  g_fast_sprint.store(on);
}

void jc2::SetFastParachute(bool on) {
  g_fast_parachute.store(on);
}

// The state "dash" (r3) reads its numbers.
REX_EXTERN(__imp__sub_82531688);
REX_HOOK_RAW(sub_82531688) {
  const uint32_t state = ctx.r3.u32;
  __imp__sub_82531688(ctx, base);
  if (!g_fast_sprint.load()) {
    return;
  }
  for (const uint32_t offset : {40u, 44u}) {
    const float rate = LoadFloat(base, state + offset);
    if (rate >= 1.0f && rate <= 2.5f) {
      StoreFloat(base, state + offset, rate * kStepRate);
      std::fprintf(stderr, "App: sprint rate %g -> %g\n", rate, rate * kStepRate);
    }
  }
}

// The state's update. r4 leads to the character.
REX_EXTERN(__imp__sub_8252D188);
REX_EXTERN(__imp__sub_828DAAB8);
REX_HOOK_RAW(sub_8252D188) {
  if (g_fast_sprint.load(std::memory_order_relaxed)) {
    PPCContext call = ctx;
    call.r3.u64 = ctx.r4.u64;
    __imp__sub_828DAAB8(call, base);
    const uint32_t character = call.r3.u32;
    if (character && IsPlayer(base, character)) {
      g_dash_steps.store(4, std::memory_order_relaxed);
      g_dashing.store(character + kProxy, std::memory_order_relaxed);
    }
  }
  __imp__sub_8252D188(ctx, base);
}

// Both add up how far a character (r3 is its proxy) wants to go in this step.
REX_EXTERN(__imp__sub_8277DAD0);
REX_HOOK_RAW(sub_8277DAD0) {
  const uint32_t proxy = ctx.r3.u32;
  __imp__sub_8277DAD0(ctx, base);
  LengthenStep(base, proxy);
}
REX_EXTERN(__imp__sub_8277DB40);
REX_HOOK_RAW(sub_8277DB40) {
  const uint32_t proxy = ctx.r3.u32;
  __imp__sub_8277DB40(ctx, base);
  LengthenStep(base, proxy);
}

// The open parachute's update. r4 points at the character's address + 256.
REX_EXTERN(__imp__sub_824CC490);
REX_HOOK_RAW(sub_824CC490) {
  if (g_fast_parachute.load(std::memory_order_relaxed)) {
    const uint32_t proxy = REX_LOAD_U32(ctx.r4.u32);
    t_parachute = proxy && IsPlayer(base, proxy - kProxy) ? proxy : 0;
  }
  __imp__sub_824CC490(ctx, base);
  t_parachute = 0;
}

// The velocity of proxy r4 goes to r3.
REX_EXTERN(__imp__sub_827832D8);
REX_HOOK_RAW(sub_827832D8) {
  const uint32_t velocity = ctx.r3.u32;
  const bool parachute = t_parachute != 0 && ctx.r4.u32 == t_parachute;
  __imp__sub_827832D8(ctx, base);
  if (parachute) {
    ScaleHorizontal(base, velocity, false);
  }
}

// The proxy r3 gets the velocity at r4.
REX_EXTERN(__imp__sub_8277DCE0);
REX_HOOK_RAW(sub_8277DCE0) {
  if (t_parachute == 0 || ctx.r3.u32 != t_parachute) {
    __imp__sub_8277DCE0(ctx, base);
    return;
  }
  // The parachute goes on calculating with the numbers at r4, so they are put back.
  const uint32_t velocity = ctx.r4.u32, x = REX_LOAD_U32(velocity), z = REX_LOAD_U32(velocity + 8);
  ScaleHorizontal(base, velocity, true);
  __imp__sub_8277DCE0(ctx, base);
  REX_STORE_U32(velocity, x);
  REX_STORE_U32(velocity + 8, z);
}
