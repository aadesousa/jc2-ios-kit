// Host code for Just Cause 2, default.xex 0.0.0.1 (title 534307E7, media 57290BAA). Part of the
// iPhone app and of the Linux test build. jc2_manifest.toml places the functions that are called
// from the middle of a translated function; game_fixes.h has the switches for the app.

#include "jc2_pch.h"

#include "game_fixes.h"
#include "wide_mod.h"

#include <atomic>
#include <bit>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <thread>

#include <rex/kernel/object/kernel_thread.h>

namespace {

// The pause of a loop that polls. Call Next() each time the loop is about to look again.
//
// A wait starts cheap and gets lazier the longer it lasts:
//   up to kSpinFor      only the rest of the time slice is given away, so a short wait stays short;
//   up to kNapsFor      short naps;
//   after that          long naps, which cost a few percent of a core at most.
// The loop's own work between two calls takes microseconds. A longer gap therefore means the
// thread was doing something else, and the wait starts again from the cheap end.
class PollingPause {
 public:
  void Next() {
    const Clock::time_point now = Clock::now();
    if (!waiting_ || now - left_ > kFreshAfter) {
      waiting_ = true;
      began_ = now;
    }
    const Clock::duration waited = now - began_;
    // The runtime's own sleep, and its check, end the thread when the game is being shut down.
    // A plain sleep would leave a thread in such a loop running for ever.
    if (waited < kSpinFor) {
      rex::kernel::KernelThread::CheckStop();
      std::this_thread::yield();
    } else if (waited < kNapsFor) {
      rex::kernel::KernelThread::SleepFor(kShortNap);
    } else {
      rex::kernel::KernelThread::SleepFor(kLongNap);
    }
    left_ = Clock::now();
  }

  // The loop got what it waited for.
  void Over() { waiting_ = false; }

 private:
  using Clock = std::chrono::steady_clock;
  static constexpr Clock::duration kSpinFor = std::chrono::microseconds(250);
  static constexpr Clock::duration kNapsFor = std::chrono::milliseconds(3);
  static constexpr std::chrono::microseconds kShortNap{100};
  static constexpr std::chrono::microseconds kLongNap{900};
  static constexpr Clock::duration kFreshAfter = std::chrono::milliseconds(2);

  bool waiting_ = false;
  Clock::time_point began_{};
  Clock::time_point left_{};
};

std::atomic<bool> g_skip_intros{false};

constexpr uint32_t kControllers = 0x82F202B8;  // where the game keeps the address of its controllers
uint32_t g_controller_change = 0;              // whose answer was put off; only the main thread uses it
std::atomic<bool> g_one_strip{false};

}  // namespace

void jc2::SetSkipIntros(bool skip) {
  g_skip_intros.store(skip);
}

void jc2::SetOneStrip(bool one_strip) {
  g_one_strip.store(one_strip);
}

// The renderer's set-up, called once. r3 is its settings record: width, height at +4, multisampling
// at +32 (1 is 2x), number of strips at +40 and their rectangles (left, top, right, bottom) at +44.
// The console's fast memory cannot hold the whole picture with multisampling, so the game asks for
// two strips and draws everything twice. Without multisampling one strip is enough.
REX_EXTERN(__imp__sub_82895C90);
REX_HOOK_RAW(sub_82895C90) {
  constexpr uint32_t kAspect = 0x8319FB08;  // the picture's width by its height, which the game takes for 16:9
  const uint32_t settings = ctx.r3.u32;
  const uint32_t strips = REX_LOAD_U32(settings + 40), multisampling = REX_LOAD_U32(settings + 32);
  const bool change = g_one_strip.load() && strips == 2 && multisampling == 1;
  if (change) {
    const uint32_t height = REX_LOAD_U32(settings + 4);
    REX_STORE_U32(settings + 32, 0);
    REX_STORE_U32(settings + 40, 1);
    REX_STORE_U32(REX_LOAD_U32(settings + 44) + 12, height);
  }
  const uint32_t width = jc2::PictureWidth();
  if (width) {  // wide_mod.cpp; every strip has a rectangle of 16 bytes
    REX_STORE_U32(settings, width);
    for (uint32_t i = 0; i < REX_LOAD_U32(settings + 40); ++i) {
      REX_STORE_U32(REX_LOAD_U32(settings + 44) + 16 * i + 8, width);
    }
  }
  std::fprintf(stderr, "App: picture %ux%u, the game asks for %u strips and multisampling %u%s\n",
               static_cast<uint32_t>(REX_LOAD_U32(settings)), static_cast<uint32_t>(REX_LOAD_U32(settings + 4)), strips,
               multisampling, change ? "; changed to 1 strip and none" : "");
  const uint32_t height = REX_LOAD_U32(settings + 4);
  __imp__sub_82895C90(ctx, base);
  if (width) {
    REX_STORE_U32(kAspect, std::bit_cast<uint32_t>(float(width) / float(height)));
  }
}

// Asks the teleport manager (r3) to move the player to the matrix in r4, for the next film. With 0 in r5
// it lists the world cells around the target that are not loaded yet and later waits for them. With 1,
// which the film's data can ask for, it makes no list, but the one of the teleport before stays, and it
// waits for that one. Those cells were loaded then and may have been unloaded since, because the player is
// far away by now; nothing loads them again, and the loading screen never ends. That happened to the film
// after the first skydive (km01_01b). So a list left over from a finished teleport is emptied first.
// +204 is the manager's state, 0 when idle; otherwise it ignores the call. The list's begin is at +300,
// its end at +304.
REX_EXTERN(__imp__sub_8222DC58);
REX_HOOK_RAW(sub_8222DC58) {
  const uint32_t manager = ctx.r3.u32;
  if ((ctx.r5.u32 & 0xFF) != 0 && REX_LOAD_U32(manager + 204) == 0) {
    const uint32_t begin = REX_LOAD_U32(manager + 300), end = REX_LOAD_U32(manager + 304);
    if (begin != end) {
      REX_STORE_U32(manager + 304, begin);
      std::fprintf(stderr, "App: teleport without waiting for the world, %u old cells dropped\n", (end - begin) / 4);
    }
  }
  __imp__sub_8222DC58(ctx, base);
}

// Direct3D waits for the GPU. The library calls sub_821B9CA0 in a loop with its wait record in r3;
// the answer in r3 is 1 for "not yet" and 0 for "done". Its own pause is a processor hint, of
// which nothing is left after translation. The main thread spends the rest of every frame here.
REX_EXTERN(__imp__sub_821B9CA0);
REX_HOOK_RAW(sub_821B9CA0) {
  thread_local PollingPause pause;
  __imp__sub_821B9CA0(ctx, base);
  if (ctx.r3.u32 != 0) {
    pause.Next();
  } else {
    pause.Over();
  }
}

// The thread of the game's online service (sub_8233CFA0) is a state machine that means to try
// again once a second. While the console is offline it overwrites its "wait a second" state with
// "try again" before it gets there, so it runs without any pause and keeps a whole core busy. The
// manifest calls this where that happens.
//
// The nap has to be short. With 250 ms here the game sometimes stayed on its loading screen after the
// opening film; without any pause it did not. That the nap caused it is likely, not proven.
// 2 ms leave the loop almost as quick as it was and still free the core.
void Jc2OfflineRetry() {
  rex::kernel::KernelThread::SleepFor(std::chrono::milliseconds(2));
}

// The title screen's script asks sub_82332848 ("SkipTitleScreenLogos") whether to leave the logos
// out, which the game wants when the player comes back from a game. The answer is the second byte
// of the object that sub_82330190 returns, and asking clears it. With the logos switched off the
// byte is set first. The still picture with the legal text is shown before that and stays.
REX_EXTERN(sub_82330190);
REX_EXTERN(__imp__sub_82332848);
REX_HOOK_RAW(sub_82332848) {
  if (g_skip_intros.load()) {
    const uint64_t script = ctx.r3.u64;
    sub_82330190(ctx, base);
    REX_STORE_U8(ctx.r3.u32 + 1, 1);
    ctx.r3.u64 = script;
  }
  __imp__sub_82332848(ctx, base);
}

// Tells the game's scripts whether the player's controller is connected, when the system reports a change. r3 is
// the object that reads the system's messages, one a picture. The runtime reports two changes as soon as the game
// listens, the fifth and sixth message. The game creates its controllers (0x82F202B8) once a load in the background
// is done, and shows pictures until then: when that takes longer than about 90 ms, the fifth message comes first, and
// the game reads from address 0 and crashes. The answer is put off until the controllers exist.
REX_EXTERN(__imp__sub_8279D810);
REX_HOOK_RAW(sub_8279D810) {
  if (REX_LOAD_U32(kControllers) == 0) {
    g_controller_change = ctx.r3.u32;
    std::fprintf(stderr, "App: a controller changed before the game was ready, put off\n");
    return;
  }
  __imp__sub_8279D810(ctx, base);
}

// Reads one of the system's messages, once a picture.
REX_EXTERN(sub_8279D810);
REX_EXTERN(__imp__sub_8279DB20);
REX_HOOK_RAW(sub_8279DB20) {
  const uint64_t reader = ctx.r3.u64;
  if (g_controller_change == ctx.r3.u32 && g_controller_change != 0 && REX_LOAD_U32(kControllers) != 0) {
    g_controller_change = 0;
    sub_8279D810(ctx, base);
    ctx.r3.u64 = reader;
  }
  __imp__sub_8279DB20(ctx, base);
}

// Sets up a car body's draw (render block "CarPaint", also its shadow and depth passes). r5 is the
// render context; its +3256 leads to Direct3D's device. The body's vertex shader has a third vertex
// stream with the dents. For an undamaged body the game leaves that stream alone and switches the
// reads off in the shader (boolean constant 0). Each of the game's command lists begins with this
// stream's fetch constant (number 93) all zero, so it stays empty until something else in the list
// uses the stream. The console does not mind. Our graphics drivers refuse every draw whose shader
// mentions an empty one, and cars drove around as wheels, seats and driver without a body.
// A vertex buffer of size 0 satisfies them: for that they fetch and copy nothing. It gets the byte
// order of the real ones, for the Metal driver builds another pipeline for each byte order: this way
// an undamaged body needs the same one whether the stream is empty or left over from another draw.
REX_EXTERN(__imp__sub_828BFD48);
REX_HOOK_RAW(sub_828BFD48) {
  constexpr uint32_t kDentStream = 1896;      // Direct3D's copy of fetch constant 93
  constexpr uint32_t kFetchToSend = 28;       // which groups of fetch constants the GPU must get
  constexpr uint32_t kLastGroup = 1;          // constants 93 to 95, vertex streams 2 to 0
  constexpr uint32_t kTypeMask = 3, kTypeVertex = 3;
  constexpr uint32_t kBytesReversed = 2;      // 8 in 32, in the word with the size
  const uint32_t device = REX_LOAD_U32(REX_LOAD_U32(ctx.r5.u32 + 3256) + 4);
  __imp__sub_828BFD48(ctx, base);
  if ((REX_LOAD_U32(device + kDentStream) & kTypeMask) != kTypeVertex) {
    REX_STORE_U32(device + kDentStream, kTypeVertex);
    REX_STORE_U32(device + kDentStream + 4, kBytesReversed);
    REX_STORE_U32(device + kFetchToSend, REX_LOAD_U32(device + kFetchToSend) | kLastGroup);
  }
}
