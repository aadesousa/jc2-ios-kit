// The game's frame limiter, made to hold 30 pictures per second when the system wakes a sleeping
// thread late, and one log line per 300 pictures with what the main thread waited for.
//
// In play, sub_821EF368 ends each frame like this: a timer of 33,333 us runs since the end of the last
// limiter, the time that is left is cut to whole milliseconds, the thread sleeps that long in one
// piece, and the timer starts again from the moment it woke up. Every late wake-up is therefore added
// to the frame for good. The console wakes on time; an iPhone may let a sleep of a normal thread run
// over by a quarter of its length, at most 5 ms (Apple's kernel source, arm_timer.c, latency tier 1).
// With nearly idle threads the sleep is some 25 ms long, so frames took 37 ms instead of 33.3.
//
// After the limiter the picture itself waits for the second vertical blank since the last one. That wait
// is even by nature, but it only counts when the picture is asked for in time.

#include "jc2_pch.h"

#include "game_fixes.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>

namespace {

using Clock = std::chrono::steady_clock;
using Us = std::chrono::duration<double, std::micro>;

constexpr uint32_t kLimiterReturn = 0x821EFDE8;  // in sub_821EF368, after the limiter's sleep
constexpr uint32_t kLimiterTimer = 0x82F219E8;   // clock ticks: per second +0, last look +8, left +16
constexpr uint32_t kDevice = 0x8319FC90;         // pointer to the Direct3D device
constexpr uint32_t kPresentInterval = 13804;     // in the device: vertical blanks per picture

constexpr Us kFrame{33333.3};
// With two vertical blanks per picture the blanks set the pace. The limiter then ends a little early, as
// the game's own does by cutting to whole milliseconds, so that it never competes with them.
constexpr Us kAheadOfBlank{500};
// A picture that came late is made up for by the next ones, by no more than this each.
constexpr Us kCatchUp{8000};

std::atomic<bool> g_even_pacing{true};

// Sleeps up to a point in time in shrinking steps. Each step leaves room for the lateness seen so far,
// so only the last, short one can end late. It never spins: when less is left than a short sleep is
// usually late by, it stops early instead, and the limiter's fixed schedule evens that out.
class Sleeper {
 public:
  // `nap` sleeps for about the given number of microseconds.
  template <typename Nap>
  void Until(Clock::time_point due, Nap nap) {
    for (int step = 0; step < kMostNaps; ++step) {
      const Clock::time_point from = Clock::now();
      const double left = Us(due - from).count();
      if (left < std::max(kShortest, usual_late_ / 2)) {
        break;
      }
      const double ask = left < kLastNap ? left : std::max((left - usual_late_) / (1 + stretch_), kLastNap / 2);
      nap(ask);
      const double late = Us(Clock::now() - from).count() - ask;
      ++naps;
      worst_nap = std::max(worst_nap, late);
      if (late < 0) {
        continue;  // woken for a finished file read
      }
      if (ask < kShortNap) {
        usual_late_ += (std::min(late, kMostUsual) - usual_late_) / 16;
      } else {
        const double over = std::clamp((late - usual_late_) / ask, 0.0, 1.0);
        stretch_ = over > stretch_ ? over : stretch_ + (std::max(over, kLeastStretch) - stretch_) / 64;
      }
    }
  }

  // For the log; the reader sets them back.
  int naps = 0;
  double worst_nap = 0;

 private:
  static constexpr int kMostNaps = 40;
  static constexpr double kShortest = 60;       // not worth a sleep
  static constexpr double kLastNap = 400;       // below this the rest is slept in one piece
  static constexpr double kShortNap = 2500;     // sleeps up to here tell how late a short one is
  static constexpr double kMostUsual = 3000;
  static constexpr double kLeastStretch = 0.25;

  double usual_late_ = 100;  // microseconds
  double stretch_ = 0.3;     // part of its length by which a longer sleep ran over
};

struct Waits {
  Us limiter{}, picture{}, gpu{}, helpers{};
};

// All of this belongs to the main thread, the only one that shows pictures.
thread_local bool t_main = false;
thread_local int t_inside = 0;
bool g_showing = false;
Waits g_waits;
Sleeper g_sleeper;
Clock::time_point g_due{};
double g_limiter_off = 0, g_limiter_worst = 0;
int g_limited = 0;

// Runs a function of the game and adds its time to one kind of wait. A wait inside a wait counts once.
template <typename Call>
void Count(Us Waits::*kind, Call call) {
  if (!t_main || t_inside > 0) {
    call();
    return;
  }
  struct Inside {
    Inside() { ++t_inside; }
    ~Inside() { --t_inside; }
  } inside;
  const Clock::time_point from = Clock::now();
  call();
  g_waits.*kind += Clock::now() - from;
}

void CountPicture(uint32_t interval) {
  static Clock::time_point last = Clock::now(), log_from = last;
  static int pictures = 0, even = 0, two_blanks = 0;
  static double shortest = 1e9, longest = 0;
  const Clock::time_point now = Clock::now();
  const double frame = Us(now - last).count() / 1000;
  last = now;
  shortest = std::min(shortest, frame);
  longest = std::max(longest, frame);
  even += frame > 32.3 && frame < 34.4;
  two_blanks += interval >= 2;
  if (++pictures < 300) {
    return;
  }
  const double n = pictures * 1000.0;
  const double each = Us(now - log_from).count() / n;
  const Waits& w = g_waits;
  std::fprintf(stderr,
               "Pace: %.2f ms a picture (%.1f to %.1f), %d of %d within 1 ms of 33.3, %d on every 2nd blank; "
               "waits per picture: limiter %.2f, picture %.2f, GPU %.2f, helper threads %.2f, not waiting %.2f ms; "
               "limiter ran %d times, ended %.2f ms late (most %.2f), %.1f sleeps each, a sleep up to %.2f ms late\n",
               each, shortest, longest, even, pictures, two_blanks, w.limiter.count() / n, w.picture.count() / n,
               w.gpu.count() / n, w.helpers.count() / n,
               each - (w.limiter + w.picture + w.gpu + w.helpers).count() / n, g_limited,
               g_limited ? g_limiter_off / g_limited / 1000 : 0.0, g_limiter_worst / 1000,
               g_limited ? double(g_sleeper.naps) / g_limited : 0.0, g_sleeper.worst_nap / 1000);
  log_from = now;
  pictures = even = two_blanks = g_limited = g_sleeper.naps = 0;
  shortest = 1e9;
  longest = g_limiter_off = g_limiter_worst = g_sleeper.worst_nap = 0;
  g_waits = {};
}

}  // namespace

void jc2::SetEvenPacing(bool even) {
  g_even_pacing.store(even);
}

REX_EXTERN(__imp__KeDelayExecutionThread);

// Sleep of r3 milliseconds; the limiter is one of its callers. Its sleep is alertable: finished file
// reads are reported to the main thread during it, so the shorter ones have to be alertable too.
REX_EXTERN(__imp__sub_829AF5F0);
REX_HOOK_RAW(sub_829AF5F0) {
  if (static_cast<uint32_t>(ctx.lr) != kLimiterReturn) {
    __imp__sub_829AF5F0(ctx, base);
    return;
  }
  const Clock::time_point now = Clock::now();
  const double per_second = static_cast<double>(REX_LOAD_U64(kLimiterTimer));
  const double ticks = static_cast<double>(static_cast<int64_t>(REX_LOAD_U64(kLimiterTimer + 16)));
  const Us left{per_second > 0 && ticks > 0 ? std::min(ticks * 1e6 / per_second, kFrame.count()) : 0.0};
  const Clock::time_point latest = now + std::chrono::duration_cast<Clock::duration>(left);

  const uint32_t device = REX_LOAD_U32(kDevice);
  const bool blanks_pace = device != 0 && REX_LOAD_U32(device + kPresentInterval) == 2;
  Clock::time_point due = g_due + std::chrono::duration_cast<Clock::duration>(blanks_pace ? kFrame - kAheadOfBlank : kFrame);
  due = std::max(std::clamp(due, latest - std::chrono::duration_cast<Clock::duration>(kCatchUp), latest), now);

  Count(&Waits::limiter, [&] {
    if (!g_even_pacing.load(std::memory_order_relaxed)) {
      due = now + std::chrono::milliseconds(ctx.r3.s32);
      __imp__sub_829AF5F0(ctx, base);
      return;
    }
    // The kernel call reads its length, in 100 ns and negative, from the game's stack.
    const PPCRegister stack = ctx.r1;
    const uint64_t back = ctx.lr;
    ctx.r1.u32 = stack.u32 - 128;
    REX_STORE_U32(ctx.r1.u32, stack.u32);
    const uint32_t length = ctx.r1.u32 + 80;
    g_sleeper.Until(due, [&](double us) {
      REX_STORE_U64(length, static_cast<uint64_t>(-static_cast<int64_t>(us * 10)));
      ctx.r3.u64 = 1;  // user mode
      ctx.r4.u64 = 1;  // alertable
      ctx.r5.u64 = length;
      __imp__KeDelayExecutionThread(ctx, base);
    });
    ctx.r1 = stack;
    ctx.lr = back;
  });
  g_due = due;
  if (due > now) {
    const double off = Us(Clock::now() - due).count();
    g_limiter_off += off;
    g_limiter_worst = std::max(g_limiter_worst, off);
  }
  ++g_limited;
}

// Shows the picture. The wait for the last one's vertical blank is in here.
REX_EXTERN(__imp__sub_82893010);
REX_HOOK_RAW(sub_82893010) {
  t_main = true;
  g_showing = true;
  __imp__sub_82893010(ctx, base);
  g_showing = false;
  const uint32_t device = REX_LOAD_U32(kDevice);
  CountPicture(device != 0 ? REX_LOAD_U32(device + kPresentInterval) : 0);
}

#define COUNT_WAIT(function, kind)                                   \
  REX_EXTERN(__imp__##function);                                     \
  REX_HOOK_RAW(function) {                                           \
    Count(&Waits::kind, [&] { __imp__##function(ctx, base); });      \
  }

// Direct3D waits until the GPU has passed a mark in its commands. While a picture is being shown the
// mark is the end of the last one, which the GPU passes at that one's vertical blank.
REX_EXTERN(__imp__sub_821B8418);
REX_HOOK_RAW(sub_821B8418) {
  Count(t_main && g_showing ? &Waits::picture : &Waits::gpu, [&] { __imp__sub_821B8418(ctx, base); });
}

COUNT_WAIT(sub_821B7CD0, gpu)      // waits for room in the command buffer
COUNT_WAIT(sub_821B7D68, gpu)
COUNT_WAIT(sub_821D5F88, gpu)
COUNT_WAIT(sub_821D6598, gpu)
COUNT_WAIT(sub_82C73178, helpers)  // WaitForMultipleObjectsEx: jobs on the other threads
COUNT_WAIT(sub_821B7BD0, helpers)  // WaitForSingleObjectEx
