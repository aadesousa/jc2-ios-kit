// Twice the carried ammunition for Rico. The magazines keep their size.
//
// The game has one limit for each of its 20 kinds of ammunition, counted in magazines: ammunition.bin,
// "max_ammo_0" to "max_ammo_19". Every place that needs a limit takes it from one table and multiplies it by
// the size of the weapon's magazine: picking up, a full refill, loading a save, and the display. So the table is
// doubled after the game has read it. Enemies are not in it: for anyone but the player the game answers
// 100000 rounds (sub_82352720).
//
// The limit of grenades and triggered explosives comes from weapons.bin and grows with their upgrades, 10 to
// 20. One function gives it to the three places that ask; its answer is doubled.
//
// The save holds the rounds carried, no limits. Without the switch the game cuts them to its own limit when it
// loads. It does not do that for grenades and explosives: more than the limit stay until they are used, or
// until the next one is picked up.

#include "jc2_pch.h"

#include "ammo_mod.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <iterator>

namespace {

std::atomic<bool> g_double_ammo{false};

// ammunition.bin of the disc. A number that is not the disc's is left alone.
constexpr uint32_t kDiscMagazines[] = {0, 15, 7, 7, 10, 4, 6, 4, 9, 15, 20, 20, 20, 20, 6, 9, 20, 20, 20, 20};
// The table in the object that sub_8237CD98 fills.
constexpr uint32_t kTable = 192;

}  // namespace

void jc2::SetDoubleAmmo(bool on) {
  g_double_ammo.store(on);
}

// Reads the game's settings files, ammunition.bin among them, into the object in r3.
REX_EXTERN(__imp__sub_8237CD98);
REX_HOOK_RAW(sub_8237CD98) {
  const uint32_t settings = ctx.r3.u32;
  __imp__sub_8237CD98(ctx, base);
  if (!g_double_ammo.load()) {
    return;
  }
  uint32_t doubled = 0;
  for (uint32_t kind = 0; kind < std::size(kDiscMagazines); ++kind) {
    const uint32_t address = settings + kTable + kind * 4;
    const uint32_t now = REX_LOAD_U32(address);
    if (now != kDiscMagazines[kind]) {
      std::fprintf(stderr, "App: ammunition %u is %u magazines, not %u; left alone\n", kind, now,
                   kDiscMagazines[kind]);
      continue;
    }
    REX_STORE_U32(address, now * 2);
    ++doubled;
  }
  std::fprintf(stderr, "App: ammunition limits doubled: %u of %u\n", doubled,
               static_cast<uint32_t>(std::size(kDiscMagazines)));
}

// How many of a grenade or explosive (r4) Rico can carry at his present upgrade.
REX_EXTERN(__imp__sub_821F2030);
REX_HOOK_RAW(sub_821F2030) {
  __imp__sub_821F2030(ctx, base);
  if (g_double_ammo.load()) {
    ctx.r3.u64 = ctx.r3.u32 * 2;
  }
}
