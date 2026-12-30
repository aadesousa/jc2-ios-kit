// A wider field of view while playing, on foot and in vehicles.
//
// The game's play camera (the controller at [82F21F3C]) works out its field of view from the camera settings,
// 50 degrees from top to bottom for most of them, and gives it to the camera object with sub_82870AE0. Films use
// other callers of that function, so only this one is widened. Culling and the shadow map read the same camera
// object. The controllers that blend from one view to another read the last field of view back from the camera;
// they must find the game's own value there, or the view would grow a little in every frame. So while they run
// the game's value is put back.

#include "jc2_pch.h"

#include "view_mod.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>

namespace {

constexpr uint32_t kCameraManager = 0x82F21F80;  // its active camera is at +16
constexpr uint32_t kFieldOfView = 1496;          // in the camera, in radians
constexpr uint32_t kViews = 428, kViewSize = 168, kViewIndex = 16;  // in the controller
constexpr uint32_t kViewZoom = 156;              // in a view: the object that changes over to the aiming view
constexpr uint32_t kZoomClass = 0x82014F6C;      // +4 is its normal field of view, +8 the one for aiming
// A scope's view is narrower than any normal one: 34 degrees and less is left alone, full effect from 43 degrees.
constexpr float kNarrow = 0.6f, kNormal = 0.75f;

std::atomic<float> g_scale{1.0f};
// The last field of view the game asked for and what was made of it. Only the game's main thread uses them.
float g_game = 0, g_wide = 0;

float LoadFloat(uint8_t* base, uint32_t address) {
  return std::bit_cast<float>(static_cast<uint32_t>(REX_LOAD_U32(address)));
}

void StoreFloat(uint8_t* base, uint32_t address, float value) {
  REX_STORE_U32(address, std::bit_cast<uint32_t>(value));
}

// The camera has the game's own field of view as long as this exists.
class GameView {
 public:
  explicit GameView(uint8_t* base) : base_(base) {
    if (g_wide == 0) {
      return;
    }
    const uint32_t manager = REX_LOAD_U32(kCameraManager);
    camera_ = manager ? static_cast<uint32_t>(REX_LOAD_U32(manager + 16)) : 0;
    changed_ = camera_ && LoadFloat(base, camera_ + kFieldOfView) == g_wide;
    if (changed_) {
      StoreFloat(base, camera_ + kFieldOfView, g_game);
    }
  }
  ~GameView() {
    if (changed_ && LoadFloat(base_, camera_ + kFieldOfView) == g_game) {
      StoreFloat(base_, camera_ + kFieldOfView, g_wide);
    }
  }
  GameView(const GameView&) = delete;
  GameView& operator=(const GameView&) = delete;

 private:
  uint8_t* base_;
  uint32_t camera_ = 0;
  bool changed_ = false;
};

// 1 for a normal view, 0 while aiming, in between while one changes into the other.
float Share(uint8_t* base, uint32_t view, float fov) {
  float share = std::clamp((fov - kNarrow) / (kNormal - kNarrow), 0.0f, 1.0f);
  const uint32_t zoom = REX_LOAD_U32(view + kViewZoom);
  if (zoom >= 0x40000000 && zoom < 0xC0000000 && REX_LOAD_U32(zoom) == kZoomClass) {
    const float normal = LoadFloat(base, zoom + 4), aiming = LoadFloat(base, zoom + 8);
    if (normal > aiming) {
      share = std::min(share, std::clamp((fov - aiming) / (normal - aiming), 0.0f, 1.0f));
    }
  }
  return share;
}

}  // namespace

void jc2::SetViewScale(float scale) {
  g_scale.store(scale);
}

REX_EXTERN(__imp__sub_82870AE0);  // camera (r3) gets field of view f1
REX_EXTERN(__imp__sub_82221A48);  // view (r3) works out the size of its near plane from camera r4

// The controller (r3) gives the camera (r4) its field of view.
REX_EXTERN(__imp__sub_8222E2B8);
REX_HOOK_RAW(sub_8222E2B8) {
  const float scale = g_scale.load(std::memory_order_relaxed);
  if (scale == 1.0f) {
    __imp__sub_8222E2B8(ctx, base);
    return;
  }
  const uint32_t controller = ctx.r3.u32, camera = ctx.r4.u32;
  if (g_wide != 0 && LoadFloat(base, camera + kFieldOfView) == g_wide) {
    StoreFloat(base, camera + kFieldOfView, g_game);
  }
  __imp__sub_8222E2B8(ctx, base);
  g_wide = 0;
  const float fov = LoadFloat(base, camera + kFieldOfView);
  const uint32_t view = controller + kViews + kViewSize * REX_LOAD_U32(controller + kViewIndex);
  if (!(fov > 0.05f && fov < 2.5f)) {
    return;
  }
  const float wider = 1.0f + (scale - 1.0f) * Share(base, view, fov);
  g_game = fov;
  g_wide = 2.0f * std::atan(std::tan(fov * 0.5f) * wider);
  PPCContext call = ctx;
  call.r3.u64 = camera;
  call.f1.f64 = g_wide;
  __imp__sub_82870AE0(call, base);
  call = ctx;
  call.r3.u64 = view;
  call.r4.u64 = camera;
  __imp__sub_82221A48(call, base);
}

// The controller's update, and the objects that read the camera's field of view to blend from it.
#define JC2_WITH_GAME_VIEW(function)   \
  REX_EXTERN(__imp__##function);       \
  REX_HOOK_RAW(function) {             \
    const GameView game_view(base);    \
    __imp__##function(ctx, base);      \
  }
JC2_WITH_GAME_VIEW(sub_82252830)
JC2_WITH_GAME_VIEW(sub_82233430)
JC2_WITH_GAME_VIEW(sub_82222EB8)
JC2_WITH_GAME_VIEW(sub_82237390)
JC2_WITH_GAME_VIEW(sub_8224CD00)
