// Sharper steering: cars, bikes, quads and boats that the player drives answer the stick sooner. Aircraft, traffic and
// drivers of missions keep the original.
//
// What the original does:
// - sub_82620338 ignores the first 35 % of a stick's way and spreads the rest over 0 to 1.
// - sub_8228B218, the update of a land vehicle, follows the steering with a time constant of the vehicle's own: a small motorcycle
//   has 0.5 s (+3348) while the stick is out and 0.3 s (+3352) once it is let go, a truck 0.8 and 0.45 s. Above the
//   vehicle's speed of full lock both get shorter. For the motorcycle, 90 % take 1.1 s. A computer's driver has 0.01 s, and throttle and brake have 0.1 s (+3356).
// - Havok then turns the wheels by steering x largest angle, less above a speed of each vehicle's own:
//   (that speed / speed)^2. This stays, it is what keeps a fast car controllable.
// - From about 20 km/h on the tyres' grip limits a turn, not the angle of the wheels. That, and where Havok keeps
//   the grip, is known from Neonalig's JC2-Vehicle-Improvements (MIT) for the PC game; no code was taken over.
//
// What this does: a dead zone of 12 % and full steering at 92 % of the way, 0.3 times those time constants,
// and 1.15 times the grip. From 60 to 100 km/h it gets milder.

#include "jc2_pch.h"

#include "steer_mod.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace {

constexpr float kDeadZone = 0.12f, kFullAt = 0.92f;
// Each at 60 km/h or less, and at 100 or more. With the second curve half the stick steers as much as in the
// original: some cars taken from traffic keep the setting of a computer's driver, 1000 m/s as their speed of full
// lock. Havok turns their wheels less at no speed at all, and with the first curve they spin at 100 km/h.
constexpr float kSlow = 16.7f, kFast = 27.8f;  // m/s
constexpr float kCurve[] = {1.2f, 2.0f};
constexpr float kTime[] = {0.3f, 0.5f};  // of the original's time constants
constexpr float kGrip = 1.15f;

std::atomic<bool> g_sharp{false};
std::atomic<float> g_stick{0.0f};         // left stick, -1 left to 1 right, as the controller gives it
std::atomic<float> g_game_stick{0.0f};    // the same after the game's dead zone
std::atomic<uint32_t> g_vehicle{0};       // the land vehicle under the player
std::atomic<float> g_speed{0.0f};         // its speed, m/s
std::atomic<uint32_t> g_physics{0};       // Havok's vehicle under the player

float LoadFloat(uint8_t* base, uint32_t address) {
  return std::bit_cast<float>(static_cast<uint32_t>(REX_LOAD_U32(address)));
}

void StoreFloat(uint8_t* base, uint32_t address, float value) {
  REX_STORE_U32(address, std::bit_cast<uint32_t>(value));
}

float AtSpeed(const float (&values)[2], float speed) {
  return std::lerp(values[0], values[1], std::clamp((speed - kSlow) / (kFast - kSlow), 0.0f, 1.0f));
}

float Shaped(float stick, float speed) {
  const float way = std::clamp((std::fabs(stick) - kDeadZone) / (kFullAt - kDeadZone), 0.0f, 1.0f);
  return std::copysign(std::pow(way, AtSpeed(kCurve, speed)), stick);
}

// The stick's steering in place of the game's. Zero from the game although the stick is far out means that the
// game takes no input now (a film, a menu); more from the game than from the stick, that something else steers.
float Steering(float game, float speed) {
  static std::atomic<int> silent{0};
  const float far_out = g_game_stick.load(std::memory_order_relaxed);
  if (game == 0.0f && std::fabs(far_out) > 0.05f) {
    // The game gets the stick a step late, so the first times are not a sign yet.
    if (silent.fetch_add(1, std::memory_order_relaxed) >= 3) {
      return game;
    }
  } else {
    silent.store(0, std::memory_order_relaxed);
  }
  const float mine = Shaped(g_stick.load(std::memory_order_relaxed), speed);
  return std::fabs(mine) > std::fabs(game) ? mine : game;
}

}  // namespace

void jc2::SetSharpSteering(bool on) {
  g_sharp.store(on);
}

// Does a driver sit in this vehicle, and is he not a computer's?
REX_EXTERN(__imp__sub_822826E0);  // the driver of vehicle r4, a counted reference, goes to r3
REX_EXTERN(__imp__sub_821B2960);  // gives the count r3 back
REX_EXTERN(__imp__sub_822AD3B0);  // has vehicle r3 a driver who is a computer's?
static bool PlayerDrives(const PPCContext& ctx, uint8_t* base, uint32_t vehicle) {
  PPCContext call = ctx;
  call.r3.u64 = vehicle;
  __imp__sub_822AD3B0(call, base);
  if ((call.r3.u32 & 0xFF) != 0) {
    return false;
  }
  call = ctx;
  call.r1.u64 -= 160;
  const uint32_t driver = call.r1.u32 + 80;
  call.r3.u64 = driver;
  call.r4.u64 = vehicle;
  __imp__sub_822826E0(call, base);
  const bool sits = REX_LOAD_U32(driver) != 0;
  if (const uint32_t count = REX_LOAD_U32(driver + 4)) {
    call.r3.u64 = count;
    __imp__sub_821B2960(call, base);
  }
  return sits;
}

// A stick's two numbers, r3 and r4, go to r5 and r6. +68 of a pad is its left stick, +60 the player.
REX_EXTERN(__imp__sub_82620338);
REX_HOOK_RAW(sub_82620338) {
  const uint32_t out = ctx.r5.u32;
  const float x = static_cast<int16_t>(ctx.r3.u32) / 32767.0f;
  const bool left = ctx.lr == 0x8261B8B8;
  __imp__sub_82620338(ctx, base);
  if (left && REX_LOAD_U32(out - 68 + 60) == 0) {
    g_stick.store(x, std::memory_order_relaxed);
    g_game_stick.store(LoadFloat(base, out), std::memory_order_relaxed);
  }
}

// Vehicle r3 is to be steered by f1.
REX_EXTERN(__imp__sub_82272B70);
REX_HOOK_RAW(sub_82272B70) {
  if (g_sharp.load(std::memory_order_relaxed)) {
    // The four places where a driver on the ground or the water steers. Not the pilots, sub_824C0FF8 and
    // sub_824C28A8, and not who steers from the roof, sub_824E5390.
    const uint32_t from = static_cast<uint32_t>(ctx.lr);
    if ((from == 0x824C1780 || from == 0x824C90EC || from == 0x824B664C || from == 0x824BAB84) &&
        PlayerDrives(ctx, base, ctx.r3.u32)) {
      // Boats have another update and no speed here, so they always get the quick curve.
      const bool on_land = ctx.r3.u32 == g_vehicle.load(std::memory_order_relaxed);
      const float speed = on_land ? g_speed.load(std::memory_order_relaxed) : 0.0f;
      ctx.f1.f64 = Steering(static_cast<float>(ctx.f1.f64), speed);
    }
  }
  __imp__sub_82272B70(ctx, base);
}

// The update of a land vehicle, r3.
REX_EXTERN(__imp__sub_8228B218);
REX_HOOK_RAW(sub_8228B218) {
  const uint32_t vehicle = ctx.r3.u32;
  if (!g_sharp.load(std::memory_order_relaxed)) {
    __imp__sub_8228B218(ctx, base);
    return;
  }
  const bool player = PlayerDrives(ctx, base, vehicle);
  const uint32_t body = REX_LOAD_U32(vehicle + 3184);
  const uint32_t physics = body ? static_cast<uint32_t>(REX_LOAD_U32(body + 436)) : 0;
  if (player) {
    if (g_physics.exchange(physics, std::memory_order_relaxed) != physics) {
      std::fprintf(stderr, "App: sharper steering in vehicle %08x\n", vehicle);
    }
  } else {
    uint32_t left_behind = physics;  // the player got out, or this one has the address of a vehicle that is gone
    g_physics.compare_exchange_strong(left_behind, 0, std::memory_order_relaxed);
  }
  float speed = 0;
  if (player && physics) {
    const uint32_t velocity = REX_LOAD_U32(physics + 24) + 416;  // of Havok's body
    const float x = LoadFloat(base, velocity), y = LoadFloat(base, velocity + 4), z = LoadFloat(base, velocity + 8);
    speed = std::sqrt(x * x + y * y + z * z);
    g_speed.store(speed, std::memory_order_relaxed);
    g_vehicle.store(vehicle, std::memory_order_relaxed);
  }
  const uint32_t turn = REX_LOAD_U32(vehicle + 3348), back = REX_LOAD_U32(vehicle + 3352);
  if (player) {
    StoreFloat(base, vehicle + 3348, std::bit_cast<float>(turn) * AtSpeed(kTime, speed));
    StoreFloat(base, vehicle + 3352, std::bit_cast<float>(back) * AtSpeed(kTime, speed));
  }
  __imp__sub_8228B218(ctx, base);
  if (player) {
    REX_STORE_U32(vehicle + 3348, turn);
    REX_STORE_U32(vehicle + 3352, back);
  }
}

// hkpVehicleInstance (r3) works out the forces of one step. Its data (+28) has the wheels at +140, 40 bytes each,
// with the grip at +12 and its upper limit at +20, and their number at +32.
REX_EXTERN(__imp__sub_82C33810);
REX_HOOK_RAW(sub_82C33810) {
  const uint32_t physics = ctx.r3.u32;
  if (physics == 0 || physics != g_physics.load(std::memory_order_relaxed) ||
      !g_sharp.load(std::memory_order_relaxed)) {
    __imp__sub_82C33810(ctx, base);
    return;
  }
  constexpr int kMostWheels = 12;
  const uint32_t data = REX_LOAD_U32(physics + 28);
  const uint32_t wheels = REX_LOAD_U32(data + 140);
  const int count = std::min<int>(REX_LOAD_U8(data + 32), kMostWheels);
  uint32_t before[kMostWheels][2];
  for (int i = 0; i < count; ++i) {
    for (int k = 0; k < 2; ++k) {
      const uint32_t at = wheels + 40 * i + 12 + 8 * k;
      before[i][k] = REX_LOAD_U32(at);
      StoreFloat(base, at, LoadFloat(base, at) * kGrip);
    }
  }
  __imp__sub_82C33810(ctx, base);
  for (int i = 0; i < count; ++i) {
    for (int k = 0; k < 2; ++k) {
      REX_STORE_U32(wheels + 40 * i + 12 + 8 * k, before[i][k]);
    }
  }
}
