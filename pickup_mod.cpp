// A tall column of light over every box with armour, cash, a vehicle part or a weapon part that is still there, and over
// the last things to destroy in a settlement (target_mod.cpp).
//
// The columns are drawn by the game itself. It has 64 ribbons for the trails of bullets (class CContrailManager):
// up to ten points, each with a width and a colour. Every frame the nearest boxes each borrow one or two of them,
// laid upright and turned to the camera. A ribbon in use is left alone by the bullets, as with any trail of theirs.
// The boxes are in a list of the game's own; each one says whether it was collected.

#include "jc2_pch.h"

#include "pickup_mod.h"
#include "target_mod.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <vector>

namespace {

constexpr uint32_t kFirstPickup = 0x82F87828, kNextPickup = 72;
constexpr uint32_t kCollected = 76, kKind = 80, kPosition = 132;  // in a pickup
constexpr uint32_t kCameraManager = 0x82F21F80, kCamera = 16, kCameraPosition = 84;

constexpr uint32_t kRibbons = 16, kRibbonSize = 12, kRibbonCount = 64;  // in the manager: used, age, the ribbon itself
constexpr uint32_t kPoints = 32, kPointSize = 44, kStrength = 36;       // in a ribbon
constexpr uint32_t kPointsPerRibbon = 9;  // it holds 10; the game adds one without looking

constexpr size_t kMostColumns = 16;
constexpr float kReach = 1000.0f, kHeight = 46.0f;
// A column gets wider with the distance, or it would be thinner than a pixel.
constexpr float kWidth = 0.85f, kWidthPerMetre = 0.0022f;
// The nearest columns get a second, narrow ribbon in the middle, so that they look like light and not like paint.
constexpr size_t kMostCores = 6;
constexpr float kCoreReach = 200.0f, kCoreWidth = 0.35f, kCoreWhite = 0.4f;

struct Colour {
  float red, green, blue;
};
// At night the game darkens these a lot and moves orange towards green, so they are full colours and orange is on the red
// side. Above 1 a value starts again at 0: orange times three is pink.
constexpr std::array<Colour, 5> kColours{{
    {0.1f, 0.8f, 1.0f},    // armour: light blue, or it is lost in the sky
    {0.75f, 0.15f, 1.0f},  // weapon part: violet
    {1.0f, 0.45f, 0.0f},   // vehicle part: orange
    {0.15f, 1.0f, 0.2f},   // cash: green
    {1.0f, 0.04f, 0.02f},  // to destroy: red
}};
// Those to destroy stand inside towers and tanks, so their columns are wider and taller.
constexpr uint32_t kToDestroy = 4;
constexpr float kToDestroyWidth = 1.4f, kToDestroyHeight = 2.0f;  // times the others

struct Column {
  float x, y, z, distance;
  uint32_t kind;
};

struct Strip {
  Column column;
  float width;
  float white;  // how much white is in it
};

std::atomic<bool> g_on{false};
// Only the game's main thread uses these.
uint32_t g_manager = 0, g_table = 0;
std::vector<uint32_t> g_borrowed;  // addresses of entries in that table

float LoadFloat(uint8_t* base, uint32_t address) {
  return std::bit_cast<float>(static_cast<uint32_t>(REX_LOAD_U32(address)));
}

void StoreFloat(uint8_t* base, uint32_t address, float value) {
  REX_STORE_U32(address, std::bit_cast<uint32_t>(value));
}

std::vector<Column> NearestColumns(uint8_t* base, float x, float y, float z) {
  std::vector<Column> columns;
  uint32_t pickup = REX_LOAD_U32(kFirstPickup);
  for (int i = 0; pickup && i < 4096; ++i, pickup = REX_LOAD_U32(pickup + kNextPickup)) {
    if (REX_LOAD_U8(pickup + kCollected) != 0) {
      continue;
    }
    Column column{LoadFloat(base, pickup + kPosition), LoadFloat(base, pickup + kPosition + 4),
                  LoadFloat(base, pickup + kPosition + 8), 0, REX_LOAD_U32(pickup + kKind)};
    column.distance = std::hypot(column.x - x, column.y - y, column.z - z);
    // A box that is being loaded still stands at 0, 0, 0.
    if (column.distance < kReach && (column.x != 0 || column.z != 0) && column.kind < kToDestroy) {
      columns.push_back(column);
    }
  }
  if (columns.size() > kMostColumns) {
    std::nth_element(columns.begin(), columns.begin() + kMostColumns, columns.end(),
                     [](const Column& a, const Column& b) { return a.distance < b.distance; });
    columns.resize(kMostColumns);
  }
  return columns;
}

std::vector<Strip> StripsFor(std::vector<Column> columns) {
  std::sort(columns.begin(), columns.end(), [](const Column& a, const Column& b) { return a.distance < b.distance; });
  std::vector<Strip> strips;
  for (size_t i = 0; i < columns.size(); ++i) {
    const Column& column = columns[i];
    const bool red = column.kind == kToDestroy;
    const float width = (kWidth + kWidthPerMetre * column.distance) * (red ? kToDestroyWidth : 1.0f);
    strips.push_back({column, width, 0.0f});
    if (red || (i < kMostCores && column.distance < kCoreReach)) {
      strips.push_back({column, width * kCoreWidth, kCoreWhite});
    }
  }
  return strips;
}

void Return(uint8_t* base, uint32_t entry) {
  REX_STORE_U8(entry, 0);
  StoreFloat(base, entry + 4, 10.0f);
  REX_STORE_U32(REX_LOAD_U32(entry + 8) + kPoints, 0);
}

// The entry that has been free for the longest time, or 0.
uint32_t Borrow(uint8_t* base, uint32_t table) {
  uint32_t found = 0;
  float oldest = 0;
  for (uint32_t i = 0; i < kRibbonCount; ++i) {
    const uint32_t entry = table + i * kRibbonSize;
    const float age = LoadFloat(base, entry + 4);
    if (REX_LOAD_U8(entry) == 0 && age > oldest) {
      found = entry;
      oldest = age;
    }
  }
  if (found) {
    REX_STORE_U8(found, 1);
  }
  return found;
}

}  // namespace

void jc2::SetPickupLights(bool on) {
  g_on.store(on);
}

REX_EXTERN(__imp__sub_828AE840);  // empties ribbon r3

namespace {

void Draw(PPCContext& ctx, uint8_t* base, uint32_t entry, const Strip& strip, float camera_x, float camera_z) {
  const Column& column = strip.column;
  const uint32_t ribbon = REX_LOAD_U32(entry + 8);
  PPCContext call = ctx;
  call.r3.u64 = ribbon;
  __imp__sub_828AE840(call, base);
  StoreFloat(base, entry + 4, 0.0f);
  StoreFloat(base, ribbon + kStrength, 1.0f);

  float side_x = camera_x - column.x, side_z = camera_z - column.z;
  const float length = std::max(std::hypot(side_x, side_z), 0.01f);
  side_x /= length;
  side_z /= length;
  const Colour& colour = kColours[column.kind];
  const auto mixed = [&](float value) { return value + strip.white * (1.0f - value); };
  const float height = kHeight * (column.kind == kToDestroy ? kToDestroyHeight : 1.0f);
  for (uint32_t i = 0; i < kPointsPerRibbon; ++i) {
    const uint32_t point = ribbon + kPointSize * (i + 1);
    const float share = float(i) / float(kPointsPerRibbon - 1);
    StoreFloat(base, point, column.x);
    StoreFloat(base, point + 4, column.y + share * height);
    StoreFloat(base, point + 8, column.z);
    StoreFloat(base, point + 12, strip.width);
    StoreFloat(base, point + 16, mixed(colour.red));
    StoreFloat(base, point + 20, mixed(colour.green));
    StoreFloat(base, point + 24, mixed(colour.blue));
    StoreFloat(base, point + 28, 1.0f - share);
    // The flat of the ribbon faces this way.
    StoreFloat(base, point + 32, side_x);
    StoreFloat(base, point + 36, 0.0f);
    StoreFloat(base, point + 40, side_z);
  }
  REX_STORE_U32(ribbon + kPoints, kPointsPerRibbon);
}

}  // namespace

// Draws the ribbons (r3 is their manager), once a frame.
REX_EXTERN(__imp__sub_822BAB58);
REX_HOOK_RAW(sub_822BAB58) {
  const uint32_t manager = ctx.r3.u32;
  const uint32_t table = REX_LOAD_U32(manager + kRibbons);
  if (g_manager != manager || g_table != table) {
    // The game made them anew. What was borrowed went with the old ones.
    g_manager = manager;
    g_table = table;
    g_borrowed.clear();
  }
  const bool boxes = g_on.load(std::memory_order_relaxed);
  const bool on = boxes || jc2::TargetLights();
  if (table && (on || !g_borrowed.empty())) {
    const uint32_t cameras = REX_LOAD_U32(kCameraManager);
    const uint32_t camera = cameras ? static_cast<uint32_t>(REX_LOAD_U32(cameras + kCamera)) : 0;
    std::vector<Strip> strips;
    if (on && camera) {
      const uint32_t at = camera + kCameraPosition;
      const float x = LoadFloat(base, at), y = LoadFloat(base, at + 4), z = LoadFloat(base, at + 8);
      std::vector<Column> columns;
      if (boxes) {
        columns = NearestColumns(base, x, y, z);
      }
      if (jc2::TargetLights()) {
        for (const jc2::Target& target : jc2::LastTargets(ctx, base, x, y, z)) {
          columns.push_back({target.x, target.y, target.z, std::hypot(target.x - x, target.y - y, target.z - z), kToDestroy});
        }
      }
      strips = StripsFor(std::move(columns));
      while (g_borrowed.size() < strips.size()) {
        const uint32_t entry = Borrow(base, table);
        if (!entry) {
          break;
        }
        g_borrowed.push_back(entry);
      }
      for (size_t i = 0; i < std::min(strips.size(), g_borrowed.size()); ++i) {
        Draw(ctx, base, g_borrowed[i], strips[i], x, z);
      }
    }
    while (g_borrowed.size() > strips.size()) {
      Return(base, g_borrowed.back());
      g_borrowed.pop_back();
    }
  }
  __imp__sub_822BAB58(ctx, base);
}
