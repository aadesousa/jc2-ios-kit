// Diagnostic log for loading screens that never end. Lines:
//   event   named events the game sends that have to do with films, missions and loading
//   loading from 15 s into a wait, every 15 s: what the film, the world streaming check and the
//           load manager are doing
// The hooks copy a few words into host variables; a thread of its own prints them, so there are
// lines even when the game's threads hang. No guest function is called and nothing is changed.

#include "jc2_pch.h"

#include "log_writer.h"

#include <atomic>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>

namespace {

using jc2::log::Now;
using jc2::log::Topic;
using jc2::log::Wanted;

Topic g_event_log("event", 500'000);
Topic g_loading("loading", 500'000);

std::string GuestText(uint8_t* base, uint32_t address) {
  std::string text;
  for (; address >= 0x10000 && text.size() < 100; ++address) {
    const char c = static_cast<char>(REX_LOAD_U8(address));
    if (c == 0) {
      break;
    }
    text += (c >= 32 && c < 127) ? c : '.';
  }
  return text;
}

// How many times an event may be printed: 0 for the frequent ones without interest.
unsigned Limit(std::string_view name) {
  for (std::string_view noise :
       {"{", "__", "icon.", "gui.savemanager", "broadphase", "footstep", "subtitle", "autosave", "tit.blink", "statechanged", "playervelocity",
        "minimap", "sniper", "signalstrength", "run_turn", "crosshair", "gui.aim"}) {
    if (name.find(noise) != name.npos) {
      return 0;
    }
  }
  if (name.starts_with("fx_")) {
    return 0;
  }
  for (std::string_view topic : {"cutscene", "loadingscreen", "loadscreen", "resume_game", "new_game", "teleport",
                                 "skydive", "gamerestarted", "mainmenu", "gui.hud."}) {
    if (name.find(topic) != name.npos) {
      return 300;
    }
  }
  if (name.starts_with("msy.") || name.starts_with("km") || name.ends_with(".finishedloading")) {
    return 30;
  }
  return 6;
}

struct Named {
  std::string name;
  unsigned left;
};

std::mutex g_mutex;
auto& g_names = *new std::unordered_map<uint32_t, Named>;

// Since when the screen has been the one that says LOADING between films and play; -1 if not.
std::atomic<double> g_screen_since{-1};

struct Film {
  std::atomic<uint32_t> object{0}, state{0}, updates{0};
  std::atomic<double> state_since{0}, updated{-1};
} g_film;

struct Check {
  std::atomic<uint32_t> asked{0}, waiting{0}, answer{0}, own_flag{0};
  std::atomic<uint32_t> busy{0};  // the word the second question looks at
  std::atomic<uint32_t> cells{0}, missing{0};
  std::atomic<double> last{-1};
} g_check;

// The teleport manager: moves the player for the next film and waits for the world there.
struct Teleport {
  std::atomic<uint32_t> state{0}, cells{0}, missing{0};
  std::atomic<double> busy_since{-1};
} g_teleport;

struct Manager {
  std::atomic<uint32_t> updates{0}, step{0}, step_new{0}, queue{0}, flags{0}, global{0};
  std::atomic<double> busy_since{-1}, updated{-1};
} g_manager;

// A list of world cells. One is not loaded when the top two bits of its word 4 are clear, bit 5 of
// byte 20 is set and it has no data (word 9) or data that is not in state 4.
struct Cells {
  uint32_t count = 0, missing = 0;  // missing: the first one's address
};

Cells Look(uint8_t* base, uint32_t begin, uint32_t end) {
  Cells cells;
  cells.count = begin != 0 && end > begin ? (end - begin) / 4 : 0;
  for (uint32_t i = 0; i < cells.count && i < 4096; ++i) {
    const uint32_t cell = REX_LOAD_U32(begin + 4 * i);
    if (cell == 0 || (REX_LOAD_U32(cell + 16) & 0xC0000000) != 0 || (REX_LOAD_U8(cell + 20) & 0x20) == 0) {
      continue;
    }
    const uint32_t data = REX_LOAD_U32(cell + 36);
    if (data == 0 || REX_LOAD_U32(data + 12) != 4) {
      cells.missing = cell;
      break;
    }
  }
  return cells;
}

void Report(double now, double waited) {
  static uint32_t film_before = 0, asked_before = 0, manager_before = 0;
  const auto since = [](uint32_t value, uint32_t& before) {
    const uint32_t result = value - before;
    before = value;
    return result;
  };
  const uint32_t film_updates = since(g_film.updates, film_before);
  const uint32_t asked = since(g_check.asked, asked_before);
  const uint32_t manager_updates = since(g_manager.updates, manager_before);
  g_loading.Line("%.0f s so far. Film object %08x: state %u for %.0f s, %u updates since the last report%s", waited,
                 g_film.object.load(), g_film.state.load(), now - g_film.state_since, film_updates,
                 g_film.updated < 0 ? " (none seen yet)" : "");
  g_loading.Line(
      "  film's streaming check: asked %u times, last %.0f s ago, answer %s; cells %u, first one not loaded %08x; "
      "teleport word %u; film's own flag %u",
      asked, g_check.last < 0 ? -1.0 : now - g_check.last, g_check.answer ? "WAIT" : "go on", g_check.cells.load(),
      g_check.missing.load(), g_check.busy.load(), g_check.own_flag.load());
  g_loading.Line("  teleport: state %u for %.0f s, cells %u, first one not loaded %08x", g_teleport.state.load(),
                 g_teleport.busy_since < 0 ? 0.0 : now - g_teleport.busy_since, g_teleport.cells.load(),
                 g_teleport.missing.load());
  g_loading.Line("  load manager: step %u%s, %u steps queued, flags %08x, %u updates; game state %u", g_manager.step.load(),
                 g_manager.step_new ? " (just started)" : "", g_manager.queue.load(), g_manager.flags.load(),
                 manager_updates, g_manager.global.load());
}

void Watch() {
  double next = 15;
  bool waiting = false;
  double began = 0;
  for (;;) {
    std::this_thread::sleep_for(std::chrono::seconds(1));
    const double now = Now();
    // Any of three signs counts as a wait: the black screen's event, a film that waits for the
    // world or for its fade (states 1 to 3), and a load manager with work left.
    double since = g_screen_since;
    const auto earlier = [&](double other) { since = since < 0 || other < since ? other : since; };
    if (g_film.updated >= 0 && now - g_film.updated < 2 && g_film.state >= 1 && g_film.state <= 3) {
      earlier(g_film.state_since);
    }
    if (g_manager.busy_since >= 0) {
      earlier(g_manager.busy_since);
    }
    if (g_teleport.busy_since >= 0) {
      earlier(g_teleport.busy_since);
    }
    if (since < 0) {
      if (waiting && now - began > 15) {
        g_loading.Line("over after %.0f s", now - began);
      }
      waiting = false;
      next = 15;
      continue;
    }
    if (!waiting) {
      waiting = true;
      began = since;
    }
    if (now - began >= next) {
      Report(now, now - began);
      next = (now - began) + 15;
    }
  }
}

void StartWatch() {
  static std::once_flag once;
  std::call_once(once, [] { std::thread(Watch).detach(); });
}

}  // namespace

// ---- Named events: registering one (name in r3, the event comes back) and sending one ----

REX_EXTERN(__imp__sub_825E7328);
REX_HOOK_RAW(sub_825E7328) {
  if (!Wanted()) {
    __imp__sub_825E7328(ctx, base);
    return;
  }
  std::string name = GuestText(base, ctx.r3.u32);
  __imp__sub_825E7328(ctx, base);
  if (ctx.r3.u32 != 0) {
    const unsigned limit = name.empty() ? 0 : Limit(name);
    std::lock_guard lock(g_mutex);
    if (limit == 0) {
      g_names.erase(ctx.r3.u32);
    } else if (const auto it = g_names.find(ctx.r3.u32); it == g_names.end() || it->second.name != name) {
      g_names[ctx.r3.u32] = {std::move(name), limit};
    }
  }
}

REX_EXTERN(__imp__sub_825DAB00);
REX_HOOK_RAW(sub_825DAB00) {
  if (Wanted()) {
    std::lock_guard lock(g_mutex);
    if (const auto it = g_names.find(ctx.r3.u32); it != g_names.end()) {
      const std::string& name = it->second.name;
      if (name == "gui.cutscene.loadingscreen" || name == "gui.loadingscreen.show") {
        if (g_screen_since < 0) {
          g_screen_since = Now();
        }
      } else if (name == "gui.cutscene" || name == "resume_game" || name == "gui.hud.show" ||
                 name == "gui.mainmenu.show") {
        g_screen_since = -1;
      }
      if (it->second.left > 0) {
        g_event_log.Line("%s%s", name.c_str(), --it->second.left == 0 ? " (further ones are not shown)" : "");
      }
    }
  }
  __imp__sub_825DAB00(ctx, base);
}

// ---- The film ----

// Its update. Word 3 is the state: 0 begins, 1 counts down, 2 waits for the world, 3 waits for the fade, 4 plays.
REX_EXTERN(__imp__sub_827A4E78);
REX_HOOK_RAW(sub_827A4E78) {
  if (!Wanted()) {
    __imp__sub_827A4E78(ctx, base);
    return;
  }
  StartWatch();
  const uint32_t object = ctx.r3.u32;
  const uint32_t before = REX_LOAD_U32(object + 12);
  __imp__sub_827A4E78(ctx, base);
  const uint32_t after = REX_LOAD_U32(object + 12);
  const double now = Now();
  if (g_film.object != object || g_film.state != after || before != after) {
    g_film.object = object;
    g_film.state = after;
    g_film.state_since = now;
    g_event_log.Line("film object %08x: state %u -> %u", object, before, after);
  }
  g_film.updated = now;
  ++g_film.updates;
}

// "Is the world around the film still loading?" 1 means wait. It asks the streaming system
// (0x82F21F84) whether all cells of the list at +84 are loaded, then whether word 51 of another
// object is 0, then looks at a flag of the film. The same words are read here once more.
REX_EXTERN(__imp__sub_827A3910);
REX_HOOK_RAW(sub_827A3910) {
  if (!Wanted()) {
    __imp__sub_827A3910(ctx, base);
    return;
  }
  const uint32_t film = ctx.r3.u32;
  __imp__sub_827A3910(ctx, base);
  const double now = Now();
  ++g_check.asked;
  g_check.answer = ctx.r3.u32;
  if (now - g_check.last < 0.5) {
    return;
  }
  g_check.last = now;
  g_check.own_flag = REX_LOAD_U8(film + 20);
  if (const uint32_t other = REX_LOAD_U32(0x82F202A8)) {
    if (const uint32_t loader = REX_LOAD_U32(other + 84); loader && REX_LOAD_U32(loader) == 0x82016560) {
      g_check.busy = REX_LOAD_U32(loader + 204);
    }
  }
  // Words 11 and 12 of the film are the begin and end of the list of cells.
  const Cells cells = Look(base, REX_LOAD_U32(film + 44), REX_LOAD_U32(film + 48));
  g_check.cells = cells.count;
  g_check.missing = cells.missing;
}

// ---- The teleport manager ----

// Its update. +204 is the state: 0 idle, 1 and 3 asked for, 2 and 4 wait for the world. In state 4
// the cells of the list at +300 have to be loaded, and the game's physics ready.
REX_EXTERN(__imp__sub_82236240);
REX_HOOK_RAW(sub_82236240) {
  if (!Wanted()) {
    __imp__sub_82236240(ctx, base);
    return;
  }
  const uint32_t manager = ctx.r3.u32;
  __imp__sub_82236240(ctx, base);
  const uint32_t state = REX_LOAD_U32(manager + 204);
  if (const uint32_t before = g_teleport.state.exchange(state); before != state) {
    g_event_log.Line("teleport state %u -> %u", before, state);
  }
  if (state == 0) {
    g_teleport.busy_since = -1;
    return;
  }
  const double now = Now();
  if (g_teleport.busy_since < 0) {
    g_teleport.busy_since = now;
  }
  static double looked = -1;  // only the game's main thread comes here
  if (state == 4 && now - looked > 1) {
    looked = now;
    const Cells cells = Look(base, REX_LOAD_U32(manager + 300), REX_LOAD_U32(manager + 304));
    g_teleport.cells = cells.count;
    g_teleport.missing = cells.missing;
  }
}

// ---- The load manager ----

REX_EXTERN(__imp__sub_8243D288);
REX_HOOK_RAW(sub_8243D288) {
  if (!Wanted()) {
    __imp__sub_8243D288(ctx, base);
    return;
  }
  StartWatch();
  const uint32_t manager = ctx.r3.u32;
  __imp__sub_8243D288(ctx, base);
  const uint32_t step = REX_LOAD_U8(manager + 32), queue = REX_LOAD_U32(manager + 64);
  g_manager.step = step;
  g_manager.step_new = REX_LOAD_U8(manager + 33);
  g_manager.queue = queue;
  g_manager.flags = REX_LOAD_U32(manager + 1044);
  g_manager.global = REX_LOAD_U32(0x82EE84F4);
  const double now = Now();
  if (step == 0 && queue == 0) {
    g_manager.busy_since = -1;
  } else if (g_manager.busy_since < 0) {
    g_manager.busy_since = now;
  }
  g_manager.updated = now;
  ++g_manager.updates;
}
