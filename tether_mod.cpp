// A tether that stands on its own, after the idea of the PC mod "Independent Tether" by Neonalig. None of its code is here.
//
// The game can already tie two things together: hold the grapple button on the first, release it over the second.
// Four things are added:
//   - Released with nothing under the crosshair, Rico is pulled to the first one. The game drops the wire then.
//   - A finished tether stays while the hook is used for other things. In the game the next press cuts it.
//     A new tether still replaces the old one.
//   - D-pad down, held: the two are pulled together. The game cuts a tether between a vehicle and the ground as soon as
//     the rope is taut. One that was pulled holds.
//   - D-pad up, held: the tether is cut.
// A short press on the D-pad picks a weapon as always, and without a tether the D-pad is not touched at all.

#include "jc2_pch.h"

#include "tether_mod.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace {

using Clock = std::chrono::steady_clock;

// In the grappling hook's object.
constexpr uint32_t kTethers = 304, kTetherCount = 308;  // a ring of nodes: next, previous, wire
constexpr uint32_t kActiveWire = 312;                   // the wire that is being used, until it has two targets
// In a wire.
constexpr uint32_t kLife = 16, kEnds = 44, kEndsEnd = 48, kEndSize = 92;
constexpr uint32_t kRope = 40;        // in an end: the physical connection, which only one of the two has
constexpr uint32_t kRopeLength = 36;  // in that
// In the action "fire the grappling hook".
constexpr uint32_t kButton = 36, kCancelled = 51, kMode = 56, kReleased = 64;
constexpr uint32_t kHanging = 8, kAimSecond = 9;  // modes
// The ray through the crosshair: [[82F202A4] + 13712] + 428.
constexpr uint32_t kRayOwner = 0x82F202A4, kRayFraction = 24, kRayHit = 68;
constexpr uint32_t kHookHolds = 0x82F22E10;  // the event that makes Rico follow the wire

constexpr float kSameSpot = 1.0f;  // metres
constexpr float kSlowPull = 3.0f, kFastPull = 12.0f, kPullGrowth = 9.0f;  // metres per second, and per second more
constexpr float kShortest = 1.0f, kMostStretch = 3.0f;
constexpr auto kHold = std::chrono::milliseconds(300), kTap = std::chrono::milliseconds(100);
constexpr uint16_t kUp = 0x0001, kDown = 0x0002;  // D-pad

std::atomic<bool> g_on{false};

// When the game last saw a finished tether, in the clock's ticks. In a menu this gets old.
std::atomic<int64_t> g_tether_seen{0};
std::atomic<bool> g_pull{false}, g_cut{false};

// Only the game's main thread uses these.
float g_speed = kSlowPull;
bool g_slack_gone = false;
bool g_was_hanging = false;
bool g_ignore_distance = false;
uint32_t g_pulled = 0;  // the tether that was pulled

float LoadFloat(uint8_t* base, uint32_t address) {
  return std::bit_cast<float>(static_cast<uint32_t>(REX_LOAD_U32(address)));
}

bool IsTether(uint8_t* base, uint32_t wire) {
  return LoadFloat(base, wire + kLife) > 0.0f &&
         REX_LOAD_U32(wire + kEndsEnd) - REX_LOAD_U32(wire + kEnds) == 2 * kEndSize;
}

// The finished tether, or 0. The game keeps one at most.
uint32_t FindTether(uint8_t* base, uint32_t hook) {
  const uint32_t ring = REX_LOAD_U32(hook + kTethers), count = REX_LOAD_U32(hook + kTetherCount);
  uint32_t node = ring ? static_cast<uint32_t>(REX_LOAD_U32(ring)) : 0;
  for (uint32_t i = 0; i < count && node && node != ring; ++i, node = REX_LOAD_U32(node)) {
    const uint32_t wire = REX_LOAD_U32(node + 8);
    if (wire && IsTether(base, wire)) {
      return wire;
    }
  }
  return 0;
}

}  // namespace

void jc2::SetFreeTether(bool on) {
  g_on.store(on);
}

REX_EXTERN(__imp__sub_822202A0);  // what character r3 carries: the hook's object is at +216
REX_EXTERN(__imp__sub_8261B548);  // the state of button r4 in input r3
REX_EXTERN(__imp__sub_82369788);  // the place of a wire's end r3 goes to r4
REX_EXTERN(__imp__sub_824DBAE8);  // ends the fire action r3 of character r4 with hook r5
REX_EXTERN(__imp__sub_82225AC8);  // character r3 gets event r4 for its layer r5
REX_EXTERN(__imp__sub_8236A398);  // f1: how far the ends of wire r3 are apart, squared
REX_EXTERN(__imp__sub_82370BF8);  // gives a tether (r3) a rope that is f1 longer
REX_EXTERN(__imp__sub_8235AA18);  // is there a finished tether at hook r3?
REX_EXTERN(__imp__sub_8235AB00);  // cuts it
REX_EXTERN(__imp__sub_8234F078);  // is rope r3 slack (0) or taut (1)?
REX_EXTERN(__imp__sub_82218598);  // the class of characters

// --- Rico is pulled to the first target ---

namespace {

// Is there a second target under the crosshair, other than the spot the hook holds already?
bool SecondTarget(PPCContext& ctx, uint8_t* base, uint32_t wire) {
  const uint32_t owner = REX_LOAD_U32(kRayOwner);
  const uint32_t aim = owner ? static_cast<uint32_t>(REX_LOAD_U32(owner + 13712)) : 0;
  const uint32_t ray = aim ? static_cast<uint32_t>(REX_LOAD_U32(aim + 428)) : 0;
  if (!ray || !(LoadFloat(base, ray + kRayFraction) < 1.0f)) {
    return false;
  }
  PPCContext call = ctx;
  call.r1.u64 = ctx.r1.u32 - 256;  // room for the result
  const uint32_t place = call.r1.u32 + 128;
  REX_STORE_U32(call.r1.u32, ctx.r1.u32);
  call.r3.u64 = REX_LOAD_U32(wire + kEnds);
  call.r4.u64 = place;
  __imp__sub_82369788(call, base);
  const float x = LoadFloat(base, ray + kRayHit) - LoadFloat(base, place);
  const float y = LoadFloat(base, ray + kRayHit + 4) - LoadFloat(base, place + 4);
  const float z = LoadFloat(base, ray + kRayHit + 8) - LoadFloat(base, place + 8);
  return std::sqrt(x * x + y * y + z * z) > kSameSpot;
}

}  // namespace

// The fire action's update: action r3, r4 points at the character's address + 256, input r5. Returns whether it is over.
REX_EXTERN(__imp__sub_824DDB28);
REX_HOOK_RAW(sub_824DDB28) {
  const uint32_t action = ctx.r3.u32, proxy = REX_LOAD_U32(ctx.r4.u32), character = proxy - 256;
  if (!g_on.load(std::memory_order_relaxed) || !proxy || REX_LOAD_U8(character + 1880) == 0) {
    __imp__sub_824DDB28(ctx, base);
    return;
  }
  const uint32_t mode = REX_LOAD_U32(action + kMode);
  if (mode != kAimSecond) {
    g_was_hanging = mode == kHanging;
  } else if (REX_LOAD_U8(action + kCancelled) == 0) {
    PPCContext call = ctx;
    call.r3.u64 = ctx.r5.u32;
    call.r4.u64 = REX_LOAD_U32(action + kButton);
    __imp__sub_8261B548(call, base);
    const uint32_t phase = (REX_LOAD_U32(call.r3.u32) >> 5) & 7;
    call = ctx;
    call.r3.u64 = character;
    __imp__sub_822202A0(call, base);
    const uint32_t hook = REX_LOAD_U32(call.r3.u32 + 216);
    const uint32_t wire = hook ? static_cast<uint32_t>(REX_LOAD_U32(hook + kActiveWire)) : 0;
    const bool held = phase == 2 || phase == 3;
    const bool released = REX_LOAD_U8(action + kReleased) != 0 || !held;
    if (released && wire && !SecondTarget(ctx, base, wire)) {
      call = ctx;
      call.r3.u64 = action;
      call.r4.u64 = character;
      call.r5.u64 = hook;
      __imp__sub_824DBAE8(call, base);
      // Who hangs on the wire already just goes on hanging.
      if (!g_was_hanging) {
        call = ctx;
        call.r3.u64 = character;
        call.r4.u64 = kHookHolds;
        call.r5.u64 = 0;
        __imp__sub_82225AC8(call, base);
        std::fprintf(stderr, "App: tether, Rico goes to the first target\n");
      }
      ctx.r3.u64 = 1;
      return;
    }
  }
  __imp__sub_824DDB28(ctx, base);
}

// --- The tether stays ---

// Two callers ask because the next shot would cut the tether: whether a shot is allowed, and the shot itself.
REX_HOOK_RAW(sub_8235AA18) {
  const uint32_t caller = static_cast<uint32_t>(ctx.lr);
  if (g_on.load(std::memory_order_relaxed) && (caller == 0x824D7634 || caller == 0x824E8F5C)) {
    ctx.r3.u64 = 0;
    return;
  }
  __imp__sub_8235AA18(ctx, base);
}

// A hook that hit something it cannot hold cuts the tether too.
REX_HOOK_RAW(sub_8235AB00) {
  if (g_on.load(std::memory_order_relaxed) && static_cast<uint32_t>(ctx.lr) == 0x823776A0) {
    return;
  }
  __imp__sub_8235AB00(ctx, base);
}

// --- Pull together, cut ---

// The game does not shorten a rope that is taut. For the one call below the ends seem to be together.
REX_HOOK_RAW(sub_8236A398) {
  if (g_ignore_distance) {
    ctx.f1.f64 = 0.0;
    return;
  }
  __imp__sub_8236A398(ctx, base);
}

namespace {

void Call(PPCContext& ctx, uint8_t* base, uint32_t function) {
  REX_CALL_INDIRECT_FUNC(function);
}

bool IsCharacter(PPCContext& ctx, uint8_t* base, uint32_t end) {
  const uint32_t object = REX_LOAD_U32(end);
  if (!object) {
    return false;
  }
  PPCContext call = ctx;
  __imp__sub_82218598(call, base);
  call.r4.u64 = call.r3.u32;
  call.r3.u64 = object;
  Call(call, base, REX_LOAD_U32(REX_LOAD_U32(object) + 8));
  return call.r3.u8 != 0;
}

}  // namespace

// Asked by the update of a wire, which cuts the tether when the rope is taut. A character on it needs what else that does.
REX_HOOK_RAW(sub_8234F078) {
  const uint32_t rope = ctx.r3.u32, caller = static_cast<uint32_t>(ctx.lr);
  __imp__sub_8234F078(ctx, base);
  if (ctx.r3.u32 != 1 || caller != 0x82378EF4 || !g_pulled || !g_on.load(std::memory_order_relaxed)) {
    return;
  }
  const uint32_t ends = REX_LOAD_U32(g_pulled + kEnds);
  const bool pulled = rope == REX_LOAD_U32(ends + kRope) || rope == REX_LOAD_U32(ends + kEndSize + kRope);
  if (pulled && !IsCharacter(ctx, base, ends) && !IsCharacter(ctx, base, ends + kEndSize)) {
    ctx.r3.u64 = 0;
  }
}

namespace {

void PullTogether(PPCContext& ctx, uint8_t* base, uint32_t wire, float seconds) {
  const uint32_t ends = REX_LOAD_U32(wire + kEnds);
  uint32_t rope = REX_LOAD_U32(ends + kRope);
  if (!rope) {
    rope = REX_LOAD_U32(ends + kEndSize + kRope);
  }
  if (!rope) {
    return;  // both ends are fixed
  }
  PPCContext call = ctx;
  call.r3.u64 = wire;
  __imp__sub_8236A398(call, base);
  const float distance = std::sqrt(std::max(float(call.f1.f64), 0.0f));
  const float length = LoadFloat(base, rope + kRopeLength);
  g_speed = std::min(g_speed + kPullGrowth * seconds, kFastPull);
  // If something is in the way, the rope must not get so short that the two shoot at each other later.
  // The slack goes at once. After that only the rope counts, or a thing that is already flying would be pulled faster still.
  const float wanted = std::max({(g_slack_gone ? length : std::min(length, distance)) - g_speed * seconds,
                                 distance - kMostStretch, kShortest});
  g_slack_gone = true;
  if (!(wanted < length)) {
    return;
  }
  call = ctx;
  call.r3.u64 = wire;
  call.f1.f64 = wanted - length;
  g_ignore_distance = true;
  __imp__sub_82370BF8(call, base);
  g_ignore_distance = false;
}

}  // namespace

// The hook's update (r3), f1 is the time since the last one.
REX_EXTERN(__imp__sub_82374D70);
REX_HOOK_RAW(sub_82374D70) {
  const uint32_t hook = ctx.r3.u32;
  if (g_on.load(std::memory_order_relaxed)) {
    const uint32_t wire = FindTether(base, hook);
    if (g_pulled != wire) {
      g_pulled = 0;
    }
    if (wire) {
      g_tether_seen.store(Clock::now().time_since_epoch().count(), std::memory_order_relaxed);
      if (g_cut.exchange(false)) {
        PPCContext call = ctx;
        call.r3.u64 = hook;
        __imp__sub_8235AB00(call, base);
      } else if (g_pull.load(std::memory_order_relaxed)) {
        const float seconds = std::clamp(float(ctx.f1.f64), 0.0f, 0.1f);
        g_pulled = wire;
        PullTogether(ctx, base, wire, seconds);
      } else {
        g_speed = kSlowPull;
        g_slack_gone = false;
      }
    } else {
      g_cut.store(false);
    }
  }
  __imp__sub_82374D70(ctx, base);
}

// --- The D-pad ---

namespace {

// One of the two directions. While there is a tether the game gets a press only when it turns out to be a short one.
struct Direction {
  bool down = false, passed = false;
  Clock::time_point since{}, tap_until{};

  // Returns whether it is held for the tether; `game` says whether the game shall see it.
  bool Update(bool pressed, bool tether, Clock::time_point now, bool& game) {
    if (pressed && !down) {
      since = now;
      passed = !tether;  // a press that began without a tether stays the game's
    }
    if (!pressed && down && !passed && now - since < kHold) {
      tap_until = now + kTap;
    }
    down = pressed;
    game = (pressed && passed) || now < tap_until;
    return pressed && !passed && now - since >= kHold;
  }
};

Direction g_up_key, g_down_key;  // only the thread that reads the pad uses them

}  // namespace

// XInputGetState: pad r3, the state goes to r4 with the buttons as 16 bits at +4.
REX_EXTERN(__imp__sub_82C73258);
REX_HOOK_RAW(sub_82C73258) {
  const uint32_t user = ctx.r3.u32, state = ctx.r4.u32;
  __imp__sub_82C73258(ctx, base);
  if (const auto watcher = jc2::pad_watcher.load(std::memory_order_relaxed); watcher && user == 0 && ctx.r3.u32 == 0) {
    watcher(state, base);
  }
  if (!g_on.load(std::memory_order_relaxed) || user != 0 || ctx.r3.u32 != 0 || !state) {
    return;
  }
  const auto now = Clock::now();
  const Clock::time_point seen{Clock::duration(g_tether_seen.load(std::memory_order_relaxed))};
  const bool tether = now - seen < std::chrono::milliseconds(200);
  const uint16_t buttons = REX_LOAD_U16(state + 4);
  bool up = false, down = false;
  const bool cut = g_up_key.Update((buttons & kUp) != 0, tether, now, up);
  g_pull.store(g_down_key.Update((buttons & kDown) != 0, tether, now, down) && tether, std::memory_order_relaxed);
  if (cut && tether) {
    g_cut.store(true);
  }
  REX_STORE_U16(state + 4, uint16_t((buttons & ~(kUp | kDown)) | (up ? kUp : 0) | (down ? kDown : 0)));
}
