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
//
// Second part: the delay from the controller to the picture. The original reads the controller right after
// a picture was shown, calculates, sleeps, and then draws on other threads WHILE it calculates the next
// frame. The finished drawing is handed over a frame later and queues behind the picture before it. So
// a picture shows what the controller said three pictures ago, 99 ms. Here (jc2::SetShortDelay):
//  - a frame is handed over as soon as it is drawn, before the next one is calculated. The GPU gets the
//    same commands in the same order;
//  - the sleep comes before the controller is read, not after the calculation, and is as long as it can
//    be with the picture still ready for its blank (class Lead).

#include "jc2_pch.h"

#include "game_fixes.h"
#include "shader_guard.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <utility>

namespace {

using Clock = std::chrono::steady_clock;
using Us = std::chrono::duration<double, std::micro>;

constexpr uint32_t kLimiterReturn = 0x821EFDE8;  // in sub_821EF368, after the limiter's sleep
constexpr uint32_t kLimiterTimer = 0x82F219E8;   // clock ticks: per second +0, last look +8, left +16
constexpr uint32_t kDevice = 0x8319FC90;         // pointer to the Direct3D device
constexpr uint32_t kPresentInterval = 13804;     // in the device: vertical blanks per picture

constexpr uint32_t kBlanks = 16756, kShownAt = 16764;  // in the device: blanks so far, the last picture's
constexpr uint32_t kDrawing = 0x8319FC88;              // pointer to the drawing context: device +4, users +20

constexpr Us kFrame{33333.3};
// With two vertical blanks per picture the blanks set the pace. The limiter then ends a little early, as
// the game's own does by cutting to whole milliseconds, so that it never competes with them.
constexpr Us kAheadOfBlank{500};
// A picture that came late is made up for by the next ones, by no more than this each.
constexpr Us kCatchUp{8000};

std::atomic<bool> g_even_pacing{true};
std::atomic<bool> g_short_delay{true};

double NowUs() {
  return Us(Clock::now().time_since_epoch()).count();
}

// How much later the next frame may begin. Every picture says how long it was held for its blank, or how
// late it came; the second worst of the last ones counts, less a margin. The main thread asks, the thread
// that runs the GPU's interrupts reports.
class Lead {
 public:
  // A blank has begun.
  void Blank() {
    std::lock_guard lock(mutex_);
    last_blank_ = NowUs();
  }

  // The GPU's commands are through up to the end of a picture, and the picture is or will be ready at
  // `ready`. `blanks` until it is shown; 0 when at once, and then `missed` blanks ago was the one it was
  // meant for. Returns when it is shown.
  double Arrived(int blanks, int missed, double ready) {
    std::lock_guard lock(mutex_);
    const double due = last_blank_ + (blanks - missed) * kBlank;
    if (missed > 0) {
      // The pictures after this one are timed from this one.
      for (double& room : room_) {
        room += missed * kBlank;
      }
    }
    room_[next_++ % kWindow] = due + missed * kBlank - ready + begun_later_;
    return std::max(due, ready);
  }

  // Microseconds by which the next frame should begin later (or earlier) than one frame after the last.
  double Next() {
    std::lock_guard lock(mutex_);
    if (next_ < 4) {
      return 0;
    }
    double worst = 1e9, second = 1e9;
    for (unsigned i = 0; i < std::min(next_, kWindow); ++i) {
      if (room_[i] < worst) {
        second = std::exchange(worst, room_[i]);
      } else {
        second = std::min(second, room_[i]);
      }
    }
    return std::clamp(second - begun_later_ - kMargin, -kFasterBy, kSlowerBy);
  }

  // By how much the frame really began later.
  void Began(double later) {
    std::lock_guard lock(mutex_);
    begun_later_ += later;
  }

  void Reset() {
    std::lock_guard lock(mutex_);
    next_ = 0;
    begun_later_ = 0;
  }

 private:
  static constexpr double kBlank = 1e6 / 60;
  static constexpr unsigned kWindow = 60;  // pictures: two seconds
  static constexpr double kMargin = 4000;
  static constexpr double kSlowerBy = 1000, kFasterBy = 6000;  // a frame

  std::mutex mutex_;
  double last_blank_ = 0;
  double begun_later_ = 0;    // all shifts so far
  double room_[kWindow] = {};  // plus begun_later_ of its time
  unsigned next_ = 0;
};

Lead g_lead;
// When the controller was read: for the frame being calculated, the one before, and the picture handed over.
double g_read = 0, g_read_before = 0;
std::atomic<double> g_read_of_shown{0};
std::atomic<uint64_t (*)()> g_gpu_clock{nullptr};
std::atomic<double> g_drawing_began{0};

// Pictures as they are shown, for the log. The thread of the GPU's interrupts writes, the main thread reads.
struct Shown {
  std::mutex mutex;
  double last = 0, shortest = 1e9, longest = 0, delay = 0, most_delay = 0, gpu = 0;
  int pictures = 0, even = 0, late = 0;
} g_shown;

// How long the GPU works on a picture, a little on the safe side: grows at once, shrinks slowly.
double GpuTime() {
  static uint64_t before = 0;
  static double usual = 0;
  const auto clock = g_gpu_clock.load(std::memory_order_relaxed);
  if (!clock) {
    return 0;
  }
  const uint64_t now = clock();
  const double spent = std::min(double(now - std::exchange(before, now)) / 1000, 60'000.0);
  usual += (spent - usual) / (spent > usual ? 4 : 32);
  return usual;
}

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
bool g_hold_show = false, g_show_asked = false;  // the picture is asked for before its drawing is done
bool g_play_frame = false;                       // the limiter ran since the last picture
double g_frame_began = 0;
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
  jc2::shader_guard::NextPicture();
  static Clock::time_point log_from = Clock::now();
  static int pictures = 0, two_blanks = 0;
  const Clock::time_point now = Clock::now();
  two_blanks += interval >= 2;
  if (++pictures < 300) {
    return;
  }
  const double n = pictures * 1000.0;
  const double each = Us(now - log_from).count() / n;
  const Waits& w = g_waits;
  Shown shown;
  {
    std::lock_guard lock(g_shown.mutex);
    const auto take = [](auto& from, auto& to, auto fresh) { to = std::exchange(from, fresh); };
    take(g_shown.shortest, shown.shortest, 1e9);
    take(g_shown.longest, shown.longest, 0.0);
    take(g_shown.delay, shown.delay, 0.0);
    take(g_shown.most_delay, shown.most_delay, 0.0);
    take(g_shown.gpu, shown.gpu, 0.0);
    take(g_shown.pictures, shown.pictures, 0);
    take(g_shown.even, shown.even, 0);
    take(g_shown.late, shown.late, 0);
  }
  std::fprintf(stderr,
               "Pace: %.2f ms a picture (%.1f to %.1f), %d of %d within 1 ms of 33.3, %d on every 2nd blank; "
               "waits per picture: limiter %.2f, picture %.2f, GPU %.2f, helper threads %.2f, not waiting %.2f ms; "
               "limiter ran %d times, ended %.2f ms late (most %.2f), %.1f sleeps each, a sleep up to %.2f ms late; "
               "controller to picture %.1f ms (most %.1f), %d pictures late for their blank, GPU %.1f ms\n",
               each, shown.shortest, shown.longest, shown.even, shown.pictures, two_blanks, w.limiter.count() / n, w.picture.count() / n,
               w.gpu.count() / n, w.helpers.count() / n,
               each - (w.limiter + w.picture + w.gpu + w.helpers).count() / n, g_limited,
               g_limited ? g_limiter_off / g_limited / 1000 : 0.0, g_limiter_worst / 1000,
               g_limited ? double(g_sleeper.naps) / g_limited : 0.0, g_sleeper.worst_nap / 1000,
               shown.delay / std::max(1, shown.pictures), shown.most_delay, shown.late,
               shown.gpu / std::max(1, shown.pictures));
  log_from = now;
  pictures = two_blanks = g_limited = g_sleeper.naps = 0;
  g_limiter_off = g_limiter_worst = g_sleeper.worst_nap = 0;
  g_waits = {};
}

}  // namespace

void jc2::SetEvenPacing(bool even) {
  g_even_pacing.store(even);
}

void jc2::SetShortDelay(bool on) {
  g_short_delay.store(on);
}

void jc2::SetGpuClock(uint64_t (*busy_nanoseconds)()) {
  g_gpu_clock.store(busy_nanoseconds);
}

REX_EXTERN(__imp__KeDelayExecutionThread);

namespace {

// Sleeps up to a point in time, alertable, with the length of each step on the game's stack.
void SleepUntil(Clock::time_point due, PPCContext& ctx, uint8_t* base) {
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
}

}  // namespace

// Sleep of r3 milliseconds; the limiter is one of its callers. Its sleep is alertable: finished file
// reads are reported to the main thread during it, so the shorter ones have to be alertable too.
REX_EXTERN(__imp__sub_829AF5F0);
REX_HOOK_RAW(sub_829AF5F0) {
  if (static_cast<uint32_t>(ctx.lr) != kLimiterReturn) {
    __imp__sub_829AF5F0(ctx, base);
    return;
  }
  const Clock::time_point now = Clock::now();
  g_play_frame = true;
  if (g_short_delay.load(std::memory_order_relaxed)) {
    // The frame waits later, before it reads the controller. Finished file reads are still reported here.
    ctx.r3.u64 = 0;
    __imp__sub_829AF5F0(ctx, base);
    g_due = now;
    ++g_limited;
    return;
  }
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
    SleepUntil(due, ctx, base);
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
  if (g_hold_show) {
    g_show_asked = true;
    return;
  }
  g_read_of_shown.store(g_short_delay.load(std::memory_order_relaxed) ? g_read : g_read_before);
  g_showing = true;
  __imp__sub_82893010(ctx, base);
  g_showing = false;
  const uint32_t device = REX_LOAD_U32(kDevice);
  CountPicture(device != 0 ? REX_LOAD_U32(device + kPresentInterval) : 0);
}

// Reads the controllers, once a frame, before anything is calculated.
REX_EXTERN(__imp__sub_8261C888);
REX_HOOK_RAW(sub_8261C888) {
  if (t_main) {
    g_read_before = std::exchange(g_read, NowUs());
  }
  __imp__sub_8261C888(ctx, base);
}

REX_EXTERN(__imp__sub_8288E238);  // waits until the other threads have drawn the frame
REX_EXTERN(__imp__sub_821B9E20);  // takes the Direct3D device for this thread
REX_EXTERN(__imp__sub_821B9E60);  // gives it back

// The drawing half of the main loop: waits for the drawing of the frame before, shows it, and has the other
// threads draw this one. With the short delay the showing comes last and shows this one.
REX_EXTERN(__imp__sub_828A1E48);
REX_HOOK_RAW(sub_828A1E48) {
  const bool short_delay = g_short_delay.load(std::memory_order_relaxed);
  const uint32_t renderer = ctx.r3.u32;
  g_hold_show = short_delay;
  g_drawing_began.store(NowUs());
  g_show_asked = false;
  __imp__sub_828A1E48(ctx, base);
  g_hold_show = false;
  if (!short_delay || !g_show_asked) {
    return;
  }
  ctx.r3.u64 = renderer;
  __imp__sub_8288E238(ctx, base);
  const uint32_t drawing = REX_LOAD_U32(kDrawing);
  const uint32_t users = REX_LOAD_U32(drawing + 20) + 1;
  REX_STORE_U32(drawing + 20, users);
  if (users == 1) {
    ctx.r3.u64 = REX_LOAD_U32(drawing + 4);
    __imp__sub_821B9E20(ctx, base);
  }
  sub_82893010(ctx, base);
  REX_STORE_U32(drawing + 20, REX_LOAD_U32(drawing + 20) - 1);
  if (REX_LOAD_U32(drawing + 20) == 0) {
    ctx.r3.u64 = REX_LOAD_U32(drawing + 4);
    __imp__sub_821B9E60(ctx, base);
  }

  const uint32_t device = REX_LOAD_U32(kDevice);
  if (!std::exchange(g_play_frame, false) || REX_LOAD_U32(device + kPresentInterval) != 2) {
    g_lead.Reset();
    g_frame_began = NowUs();
    return;
  }
  const double planned = g_frame_began + kFrame.count();
  const double from = NowUs();
  // After a long frame the next one is not hurried.
  const double due = std::min(planned + g_lead.Next(), from + kFrame.count());
  Count(&Waits::limiter, [&] {
    if (due > from) {
      SleepUntil(Clock::time_point(std::chrono::duration_cast<Clock::duration>(Us(due))), ctx, base);
    }
  });
  const double began = NowUs();
  g_lead.Began(began - planned);
  g_frame_began = began;
  if (due > from) {
    g_limiter_off += began - due;
    g_limiter_worst = std::max(g_limiter_worst, began - due);
  }
}

// The vertical blank interrupt (r3 is 0) and the GPU's own ones.
REX_EXTERN(__imp__sub_821BA4B8);
REX_HOOK_RAW(sub_821BA4B8) {
  const uint32_t device = REX_LOAD_U32(kDevice);
  const uint32_t before = device ? REX_LOAD_U32(device + kBlanks) : 0;
  __imp__sub_821BA4B8(ctx, base);
  if (device && REX_LOAD_U32(device + kBlanks) != before) {
    g_lead.Blank();
  }
}

// The GPU has come to the end of a picture: at which blank is it shown?
REX_EXTERN(__imp__sub_821BA5D0);
REX_HOOK_RAW(sub_821BA5D0) {
  const uint32_t interval = (ctx.r3.u32 >> 8) & 15;
  const uint32_t device = REX_LOAD_U32(kDevice);
  const uint32_t meant = device ? REX_LOAD_U32(device + kShownAt) + interval : 0;
  __imp__sub_821BA5D0(ctx, base);
  if (!device) {
    return;
  }
  const uint32_t at = REX_LOAD_U32(device + kShownAt);
  const double now = NowUs(), gpu = GpuTime();
  const double ready = std::max(now, g_drawing_began.load() + gpu);
  const int missed = std::max(0, int(at - meant));
  const double shown = g_lead.Arrived(std::max(0, int(at - REX_LOAD_U32(device + kBlanks))), missed, ready);

  std::lock_guard lock(g_shown.mutex);
  if (g_shown.last == 0) {
    g_shown.last = shown;
    return;
  }
  const double frame = (shown - std::exchange(g_shown.last, shown)) / 1000;
  const double delay = (shown - g_read_of_shown.load()) / 1000;
  g_shown.shortest = std::min(g_shown.shortest, frame);
  g_shown.longest = std::max(g_shown.longest, frame);
  g_shown.even += frame > 32.3 && frame < 34.4;
  g_shown.delay += delay;
  g_shown.most_delay = std::max(g_shown.most_delay, delay);
  g_shown.late += shown == ready;
  g_shown.gpu += gpu / 1000;
  ++g_shown.pictures;
}

// Direct3D waits until the GPU has passed a mark in its commands. While a picture is being shown the
// mark is the end of the last one, which the GPU passes at that one's vertical blank.
REX_EXTERN(__imp__sub_821B8418);
REX_HOOK_RAW(sub_821B8418) {
  Count(t_main && g_showing ? &Waits::picture : &Waits::gpu, [&] { __imp__sub_821B8418(ctx, base); });
}

#define COUNT_WAIT(function, kind)                                   \
  REX_EXTERN(__imp__##function);                                     \
  REX_HOOK_RAW(function) {                                           \
    Count(&Waits::kind, [&] { __imp__##function(ctx, base); });      \
  }

COUNT_WAIT(sub_821B7CD0, gpu)      // waits for room in the command buffer
COUNT_WAIT(sub_821B7D68, gpu)
COUNT_WAIT(sub_821D5F88, gpu)
COUNT_WAIT(sub_821D6598, gpu)
COUNT_WAIT(sub_82C73178, helpers)  // WaitForMultipleObjectsEx: jobs on the other threads
COUNT_WAIT(sub_821B7BD0, helpers)  // WaitForSingleObjectEx
