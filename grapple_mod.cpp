// A grappling hook with more reach and speed, after the PC mod "Increased Grapple Range Speed" 1.1.
//
// The mod replaces two whole files, grapplingparams.bin and weapons.bin. Compared value by value with the
// same files on the console's disc, it changes five numbers, all of them of the grappling hook. So the
// game loads its own files, and the five numbers are changed in the objects it fills from them, four to the
// mod's value and the range to a shorter one. A number that is not the disc's is left alone. With the switch
// off nothing is touched. The mod's readme says its author takes no credit for it. None of its files is used
// or included here.

#include "jc2_pch.h"

#include "grapple_mod.h"

#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace {

std::atomic<bool> g_long_grapple{false};

struct Change {
  uint32_t offset;  // in the game's object
  float disc;
  float mod;
  const char* name;
};

// grapplingparams.bin. The files hold hashes of the names; "reel_in_speed" is the name that fits its hash.
constexpr Change kHook[] = {
    {224, 40.0f, 100.0f, "reel_in_speed"},
    {248, 50.0f, 500.0f, "320b8cd2"},
    // The square of a length in metres: 90 and 900. A wire that is longer lets go (sub_82374D70).
    {268, 8100.0f, 810000.0f, "72104687"},
};

// weapons.bin, the weapon with the number 52, the grappler. The mod's range is 8000. A hook that hits
// nothing flies that far and is then wound in, so after a shot at the sky the wire hung in the air for more
// than 10 s (the mod's readme names this fault). With 500 it is back in about 1.5 s. The longest hold seen
// with the mod's 8000 was 346 m; whether it holds beyond 500 m is not known.
constexpr uint32_t kGrapplerId = 52;
constexpr Change kGrappler[] = {
    {400, 240.0f, 8000.0f, "ammo_velocity"},
    {404, 80.0f, 500.0f, "ammo_max_range"},
};

template <size_t N>
void Apply(uint8_t* base, uint32_t object, const Change (&changes)[N]) {
  for (const Change& change : changes) {
    const float now = std::bit_cast<float>(static_cast<uint32_t>(REX_LOAD_U32(object + change.offset)));
    if (now != change.disc) {
      std::fprintf(stderr, "App: grapple %s is %g, not %g; left alone\n", change.name, now, change.disc);
      continue;
    }
    REX_STORE_U32(object + change.offset, std::bit_cast<uint32_t>(change.mod));
    std::fprintf(stderr, "App: grapple %s %g -> %g\n", change.name, change.disc, change.mod);
  }
}

}  // namespace

void jc2::SetLongGrapple(bool on) {
  g_long_grapple.store(on);
}

// Fills the grappling hook's object (r3) from grapplingparams.bin.
REX_EXTERN(__imp__sub_8236E678);
REX_HOOK_RAW(sub_8236E678) {
  const uint32_t hook = ctx.r3.u32;
  __imp__sub_8236E678(ctx, base);
  if (g_long_grapple.load()) {
    Apply(base, hook, kHook);
  }
}

// Fills one weapon's description (r3, its number first) from weapons.bin.
REX_EXTERN(__imp__sub_82206448);
REX_HOOK_RAW(sub_82206448) {
  const uint32_t weapon = ctx.r3.u32;
  __imp__sub_82206448(ctx, base);
  if (g_long_grapple.load() && REX_LOAD_U32(weapon) == kGrapplerId) {
    Apply(base, weapon, kGrappler);
  }
}
