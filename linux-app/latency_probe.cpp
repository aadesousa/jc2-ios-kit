// Where in a frame the game reads the controller, for the Linux test build (JC2_PROBE=1).
//
// One line per 300 pictures with the moments of a play frame, in ms after the last picture was handed over: frame
// begins, controller read, work done (the limiter begins), picture handed over. And one line, on the
// computer's monotonic clock, when the game first sees a stick go past half; tests/latency.py puts
// the moment before it (the scripted pad) and the one after it (the picture on the display) next to it.

#include "jc2_pch.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <thread>

#include "tether_mod.h"

namespace {

double Now() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool On() {
  static const bool on = [] {
    const char* value = std::getenv("JC2_PROBE");
    return value && *value == '1';
  }();
  return on;
}

double g_shown = 0, g_begin = 0, g_read = 0;
double g_sum[4];
int g_frames = 0;

// After a push: when each of the next pictures was simulated, handed to the GPU and finished by it.
int g_follow = 0;
double g_pushed_at = 0;
std::atomic<uint32_t> g_marks[16];
std::atomic<uint32_t> g_mark_count{0};

// Looks every half millisecond how far the GPU is. The mark of a picture is passed when it is shown.
void WatchGpu(uint8_t* base) {
  std::thread([base] {
    uint32_t next = 0;
    for (;;) {
      std::this_thread::sleep_for(std::chrono::microseconds(300));
      const uint32_t device = REX_LOAD_U32(0x8319FC90);
      const uint32_t block = device ? REX_LOAD_U32(device + 10896) : 0;
      if (!block) {
        continue;
      }
      const uint32_t passed = REX_LOAD_U32(block);
      while (next < g_mark_count.load() && int32_t(passed - g_marks[next % 16].load()) >= 0) {
        if (g_follow > 0) {
          std::fprintf(stderr, "Probe: +%.1f picture %u passed by the GPU\n", Now() - g_pushed_at, next);
        }
        ++next;
      }
    }
  }).detach();
}

}  // namespace

// tether_mod.cpp, which has the hook of the function that reads a pad, calls this with the first player's
// state, big-endian: packet +0, buttons +4, triggers +6, sticks +8.
static void PadRead(uint32_t state, uint8_t* base) {
  g_read = Now();
  static bool pushed = false;
  bool now_pushed = false;
  for (int axis = 0; axis < 4; ++axis) {
    const int value = static_cast<int16_t>(REX_LOAD_U16(state + 8 + 2 * axis));
    now_pushed = now_pushed || std::abs(value) > 16384;
  }
  if (now_pushed != pushed) {
    pushed = now_pushed;
    std::fprintf(stderr, "Probe: game sees the stick %s at %.3f\n", pushed ? "pushed" : "released", g_read);
    if (pushed) {
      g_follow = 8;
      g_pushed_at = g_read;
    }
  }
}

REX_EXTERN(__imp__sub_821EF368);
REX_HOOK_RAW(sub_821EF368) {
  if (On()) {
    g_begin = Now();
  }
  __imp__sub_821EF368(ctx, base);
}

// Hands the picture over; called right after the limiter.
REX_EXTERN(__imp__sub_82895010);
REX_HOOK_RAW(sub_82895010) {
  const double asked = On() ? Now() : 0;
  __imp__sub_82895010(ctx, base);
  if (!On()) {
    return;
  }
  const double shown = Now();
  if (g_follow > 0) {
    const uint32_t holder = REX_LOAD_U32(0x82F21F80);
    const float x = std::bit_cast<float>(uint32_t(REX_LOAD_U32(REX_LOAD_U32(holder + 16) + 36)));
    const float z = std::bit_cast<float>(uint32_t(REX_LOAD_U32(REX_LOAD_U32(holder + 16) + 44)));
    std::fprintf(stderr, "Probe: +%.1f simulated, camera at %.3f degrees\n", shown - g_pushed_at, std::atan2(x, z) * 57.29578);
    --g_follow;
  }
  if (g_shown != 0 && g_begin > g_shown) {
    g_sum[0] += g_begin - g_shown;
    g_sum[1] += g_read - g_shown;
    g_sum[2] += asked - g_shown;
    g_sum[3] += shown - g_shown;
    if (++g_frames == 300) {
      std::fprintf(stderr,
                   "Probe: ms after the last picture: frame begins %.2f, pad read %.2f, picture asked for %.2f, "
                   "handed over %.2f\n",
                   g_sum[0] / 300, g_sum[1] / 300, g_sum[2] / 300, g_sum[3] / 300);
      std::fill(std::begin(g_sum), std::end(g_sum), 0.0);
      g_frames = 0;
    }
  }
  g_shown = shown;
}

void ProbeSwap(uint8_t* base) {
  if (!On()) {
    return;
  }
  jc2::pad_watcher.store(&PadRead);
  static bool watching = false;
  if (!watching) {
    watching = true;
    WatchGpu(base);
  }
  const uint32_t device = REX_LOAD_U32(0x8319FC90);
  const uint32_t n = g_mark_count.load();
  g_marks[n % 16].store(REX_LOAD_U32(device + 15148));
  g_mark_count.store(n + 1);
  if (g_follow > 0) {
    std::fprintf(stderr, "Probe: +%.1f swap %u returns, mark %x\n", Now() - g_pushed_at, n, uint32_t(REX_LOAD_U32(device + 15148)));
  }
}

// Test of the display alone: when the file run/flash is there, the next swap shows some other memory.
// Returns the texture to show.
uint32_t ProbeFlash(PPCContext& ctx, uint8_t* base) {
  if (!On() || std::remove("/work/run/flash") != 0) {
    return ctx.r4.u32;
  }
  const uint32_t copy = ctx.r1.u32 - 4096;
  for (int i = 0; i < 16; ++i) {
    REX_STORE_U32(copy + 4 * i, REX_LOAD_U32(ctx.r4.u32 + 4 * i));
  }
  REX_STORE_U32(copy + 32, REX_LOAD_U32(ctx.r4.u32 + 32) - 0x00300000);
  g_follow = 4;
  g_pushed_at = Now();
  std::fprintf(stderr, "Probe: flash in swap %u at %.3f\n", g_mark_count.load(), g_pushed_at);
  return copy;
}
