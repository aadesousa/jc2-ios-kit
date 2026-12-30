// The last things to destroy in a settlement: found here, given a column of light by pickup_mod.cpp.
//
// Everything comes from the game's own count. A settlement has an event "one more is done", which raises its count, and
// everything that counts sends it: a box when it is collected, a thing when it is destroyed. Some things send an event of
// their own instead, and an invisible object passes that on: a trigger, a timer, or for the boxes a zone.
// So the things are found by the events they carry, never by what they look like.
//
// The game builds everything again when the player comes back, and what was destroyed before then counts once more. So
// more may stand than is needed. The columns go to those that were not destroyed before, then to the nearest.

#include "jc2_pch.h"

#include "target_mod.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdio>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace {

constexpr int kMostLeft = 3;

// In a settlement.
constexpr uint32_t kNumber = 84, kTotal = 96, kDone = 98, kOneMore = 120;
// In a thing that can be destroyed: the events it sends then, and the interface that knows its place.
constexpr uint32_t kDestroyed = 104, kPlaceInterface = 4, kGetPlace = 72;
// In a trigger and a timer: the event that starts it, and the list with the events it sends.
constexpr uint32_t kTriggerStart = 84, kTriggerList = 108, kTriggerStep = 24;
constexpr uint32_t kTimerStart = 104, kTimerList = 140, kTimerStep = 16;
constexpr uint32_t kZoneStart = 224, kZoneEvents = 212;
// The boxes: see pickup_mod.cpp.
constexpr uint32_t kFirstPickup = 0x82F87828, kNextPickup = 72, kCollected = 76, kPickupEvents = 148;

constexpr uint32_t kExitText = 0x82020BD0;  // "gui_settlement_exit"

std::atomic<bool> g_on{false};

// The game loads and frees things on more than one thread.
// The lock may be taken again by what the game does when it is asked for a place.
std::recursive_mutex g_lock;
std::unordered_set<uint32_t> g_things;  // those that did not send their event yet
std::unordered_map<uint32_t, std::unordered_set<uint32_t>> g_passed_on;  // event to events, by their numbers
std::unordered_set<uint32_t> g_destroyed;  // the first event of each thing that was destroyed; it has no other like it
bool g_changed = true;
uint32_t g_settlement = 0;

// Only the game's main thread uses these.
std::vector<uint32_t> g_counted;         // the things that count for g_settlement
std::vector<uint32_t> g_lit;             // those that get a column
std::unordered_set<uint32_t> g_wanted;  // the events that raise its count, directly or not
uint32_t g_reported = 0;

float LoadFloat(uint8_t* base, uint32_t address) {
  return std::bit_cast<float>(static_cast<uint32_t>(REX_LOAD_U32(address)));
}

// Calls f with the number of each event in a list. The game makes that number from the event's name.
template <typename F>
void ForEachEvent(uint8_t* base, uint32_t list, F f) {
  const uint32_t events = REX_LOAD_U32(list);
  const uint32_t count = events ? REX_LOAD_U16(events) >> 10 : 0;
  for (uint32_t i = 1; i <= count; ++i) {
    if (const uint32_t event = REX_LOAD_U32(events + 4 * i)) {
      f(static_cast<uint32_t>(REX_LOAD_U32(event)));
    }
  }
}

uint32_t FirstEvent(uint8_t* base, uint32_t list) {
  uint32_t first = 0;
  ForEachEvent(base, list, [&](uint32_t event) { first = first ? first : event; });
  return first;
}

bool Sends(uint8_t* base, uint32_t list) {
  bool found = false;
  ForEachEvent(base, list, [&](uint32_t event) { found |= g_wanted.contains(event); });
  return found;
}

void PassOn(uint8_t* base, uint32_t start, uint32_t list) {
  std::lock_guard lock(g_lock);
  ForEachEvent(base, start, [&](uint32_t from) {
    ForEachEvent(base, list, [&](uint32_t to) { g_changed |= g_passed_on[from].insert(to).second; });
  });
}

// g_lock is held.
void FindCounted(uint8_t* base) {
  g_changed = false;
  g_counted.clear();
  g_wanted.clear();
  if (!g_settlement) {
    return;
  }
  ForEachEvent(base, g_settlement + kOneMore, [](uint32_t event) { g_wanted.insert(event); });
  for (size_t before = 0; before != g_wanted.size();) {
    before = g_wanted.size();
    for (const auto& [from, to] : g_passed_on) {
      if (std::any_of(to.begin(), to.end(), [](uint32_t event) { return g_wanted.contains(event); })) {
        g_wanted.insert(from);
      }
    }
  }
  for (const uint32_t thing : g_things) {
    if (Sends(base, thing + kDestroyed)) {
      g_counted.push_back(thing);
    }
  }
}

int BoxesLeft(uint8_t* base) {
  int boxes = 0;
  uint32_t pickup = REX_LOAD_U32(kFirstPickup);
  for (int i = 0; pickup && i < 4096; ++i, pickup = REX_LOAD_U32(pickup + kNextPickup)) {
    boxes += REX_LOAD_U8(pickup + kCollected) == 0 && Sends(base, pickup + kPickupEvents);
  }
  return boxes;
}

}  // namespace

void jc2::SetTargetLights(bool on) {
  g_on.store(on);
}

bool jc2::TargetLights() {
  return g_on.load(std::memory_order_relaxed);
}

namespace {

void Call(PPCContext& ctx, uint8_t* base, uint32_t function) {
  REX_CALL_INDIRECT_FUNC(function);
}

bool Place(PPCContext& ctx, uint8_t* base, uint32_t thing, jc2::Target& place) {
  PPCContext call = ctx;
  call.r1.u64 = ctx.r1.u32 - 256;  // room for the matrix
  REX_STORE_U32(call.r1.u32, ctx.r1.u32);
  const uint32_t matrix = call.r1.u32 + 128, object = thing + kPlaceInterface;
  call.r3.u64 = object;
  call.r4.u64 = matrix;
  Call(call, base, REX_LOAD_U32(REX_LOAD_U32(object) + kGetPlace));
  place = {LoadFloat(base, matrix + 48), LoadFloat(base, matrix + 52), LoadFloat(base, matrix + 56)};
  return call.r3.u8 != 0;
}

}  // namespace

namespace {

// Chooses what gets a column when so many are left. g_lock is held.
void Choose(PPCContext& ctx, uint8_t* base, int left, float x, float y, float z) {
  g_lit.clear();
  if (left < 1 || left > kMostLeft) {
    return;
  }
  struct Choice {
    bool again;
    float distance;
    uint32_t thing;
    auto operator<=>(const Choice&) const = default;
  };
  std::vector<Choice> choices;
  for (const uint32_t thing : g_counted) {
    jc2::Target place;
    if (Place(ctx, base, thing, place)) {
      choices.push_back({g_destroyed.contains(FirstEvent(base, thing + kDestroyed)),
                         std::hypot(place.x - x, place.y - y, place.z - z), thing});
    }
  }
  std::sort(choices.begin(), choices.end(), [](const Choice& a, const Choice& b) { return (a <=> b) < 0; });
  choices.resize(std::min(choices.size(), size_t(left)));
  for (const Choice& choice : choices) {
    g_lit.push_back(choice.thing);
    std::fprintf(stderr, "App: last target %.0f m away%s\n", choice.distance, choice.again ? ", destroyed before" : "");
  }
}

}  // namespace

std::vector<jc2::Target> jc2::LastTargets(PPCContext& ctx, uint8_t* base, float x, float y, float z) {
  std::vector<Target> targets;
  std::lock_guard lock(g_lock);
  const bool changed = g_changed;
  if (changed) {
    FindCounted(base);
  }
  if (!g_settlement) {
    return targets;
  }
  const int all = int(REX_LOAD_U16(g_settlement + kTotal)) - int(REX_LOAD_U16(g_settlement + kDone));
  const int boxes = BoxesLeft(base), left = all - boxes;
  const uint32_t report = (g_settlement << 12) ^ uint32_t(all << 16 | boxes << 8 | int(g_counted.size()));
  if (report != g_reported) {
    std::fprintf(stderr, "App: settlement %u, %d left: %d boxes, %d to destroy, %zu of them found\n",
                 uint32_t(REX_LOAD_U32(g_settlement + kNumber)), all, boxes, left, g_counted.size());
  }
  if (changed || report != g_reported) {
    g_reported = report;
    Choose(ctx, base, left, x, y, z);
  }
  for (const uint32_t thing : g_lit) {
    Target place;
    if (Place(ctx, base, thing, place)) {
      targets.push_back(place);
    }
  }
  return targets;
}

// --- What there is to destroy ---

// Reads the properties of something with health; r3 is its address + 4.
REX_EXTERN(__imp__sub_82459FF8);
REX_HOOK_RAW(sub_82459FF8) {
  const uint32_t thing = ctx.r3.u32 - 4;
  __imp__sub_82459FF8(ctx, base);
  if (jc2::TargetLights() && REX_LOAD_U32(thing + kDestroyed) != 0) {
    std::lock_guard lock(g_lock);
    g_things.insert(thing);
    g_changed = true;
  }
}

namespace {

void Forget(uint32_t thing) {
  std::lock_guard lock(g_lock);
  if (g_things.erase(thing) != 0) {
    std::erase(g_counted, thing);
    std::erase(g_lit, thing);
  }
}

}  // namespace

// Thing r3 is destroyed and sends its event.
REX_EXTERN(__imp__sub_8244EF58);
REX_HOOK_RAW(sub_8244EF58) {
  if (jc2::TargetLights()) {
    std::lock_guard lock(g_lock);
    if (g_things.contains(ctx.r3.u32)) {
      g_destroyed.insert(FirstEvent(base, ctx.r3.u32 + kDestroyed));
    }
    Forget(ctx.r3.u32);
  }
  __imp__sub_8244EF58(ctx, base);
}

// The destructor of thing r3.
REX_EXTERN(__imp__sub_8245A648);
REX_HOOK_RAW(sub_8245A648) {
  Forget(ctx.r3.u32);
  __imp__sub_8245A648(ctx, base);
}

// Reads the properties of trigger r3.
REX_EXTERN(__imp__sub_822A9AF0);
REX_HOOK_RAW(sub_822A9AF0) {
  const uint32_t trigger = ctx.r3.u32;
  __imp__sub_822A9AF0(ctx, base);
  if (jc2::TargetLights()) {
    const uint32_t end = REX_LOAD_U32(trigger + kTriggerList + 4);
    for (uint32_t entry = REX_LOAD_U32(trigger + kTriggerList); entry < end; entry += kTriggerStep) {
      const uint32_t last = REX_LOAD_U32(entry + 16);
      for (uint32_t events = REX_LOAD_U32(entry + 12); events < last; events += 4) {
        PassOn(base, trigger + kTriggerStart, events);
      }
    }
  }
}

// Reads the properties of timer r3.
REX_EXTERN(__imp__sub_82291E28);
REX_HOOK_RAW(sub_82291E28) {
  const uint32_t timer = ctx.r3.u32;
  __imp__sub_82291E28(ctx, base);
  if (jc2::TargetLights()) {
    const uint32_t end = REX_LOAD_U32(timer + kTimerList + 4);
    for (uint32_t entry = REX_LOAD_U32(timer + kTimerList); entry < end; entry += kTimerStep) {
      PassOn(base, timer + kTimerStart, entry + 12);
    }
  }
}

// Reads the properties of zone r3.
REX_EXTERN(__imp__sub_82291298);
REX_HOOK_RAW(sub_82291298) {
  const uint32_t zone = ctx.r3.u32;
  __imp__sub_82291298(ctx, base);
  if (jc2::TargetLights()) {
    PassOn(base, zone + kZoneStart, zone + kZoneEvents);
  }
}

// --- Where the player is ---

namespace {

void Enter(uint32_t settlement) {
  std::lock_guard lock(g_lock);
  if (g_settlement != settlement) {
    g_settlement = settlement;
    g_reported = 0;
    g_changed = true;
  }
}

}  // namespace

// The player comes into settlement r3; with r4 = 1 it only becomes known.
REX_EXTERN(__imp__sub_82336398);
REX_HOOK_RAW(sub_82336398) {
  if (ctx.r4.u8 == 0) {
    Enter(ctx.r3.u32);
  }
  __imp__sub_82336398(ctx, base);
}

// Tells the screen about r5, among others that the player left.
REX_EXTERN(__imp__sub_8232BFC8);
REX_HOOK_RAW(sub_8232BFC8) {
  if (ctx.r5.u32 == kExitText) {
    Enter(0);
  }
  __imp__sub_8232BFC8(ctx, base);
}

// The destructor of settlement r3.
REX_EXTERN(__imp__sub_8230E858);
REX_HOOK_RAW(sub_8230E858) {
  {
    std::lock_guard lock(g_lock);
    if (g_settlement == ctx.r3.u32) {
      Enter(0);
    }
  }
  __imp__sub_8230E858(ctx, base);
}
