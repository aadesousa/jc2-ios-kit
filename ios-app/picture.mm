#import "picture.h"

#import <UIKit/UIKit.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>

#include "preferences.h"
#include "wide_mod.h"

namespace {

picture::Choice g_choice;
std::atomic<double> g_drawable_height{0};
double g_safe_area = 62;  // points; a 2868x1320 iPhone's; stays if the window knows of none

// Where the minimap begins, in the game's pixels: just right of the safe area, or 18 from the picture's edge if that is
// further. The phone may be turned either way, so both sides count alike.
uint32_t MinimapLeft(const picture::Choice& choice, double long_side, double short_side, double pixels_per_point) {
  const double width = choice.width ? choice.width : 1280.0;
  const double shown = choice.shape == picture::Shape::kOriginal ? std::min(short_side * width / 720, long_side) : long_side;
  const double hidden = g_safe_area * pixels_per_point - (long_side - shown) / 2;
  return uint32_t(std::lround(std::clamp(hidden * width / shown + 4, 18.0, 200.0)));
}

}  // namespace

// The Metal driver asks the game's view how many rows its picture on the screen has, when the view can say so.
// Below 1 it takes its own 720, and iOS enlarges that.
@interface UIView (JustCause2Picture)
@end

@implementation UIView (JustCause2Picture)
- (CGFloat)xeniaDrawableHeight {
  return g_drawable_height.load(std::memory_order_relaxed);
}
@end

void picture::SetSafeArea(double left, double right) {
  if (const double area = std::max(left, right); area > 0) {
    g_safe_area = area;
  }
}

const picture::Choice& picture::Start() {
  const CGSize screen = UIScreen.mainScreen.nativeBounds.size;  // in pixels, always upright
  const double long_side = std::max(screen.width, screen.height), short_side = std::min(screen.width, screen.height);
  Choice choice;
  choice.shape = Shape(std::clamp(preferences::GetNumber(preferences::kPicture), 0, 2));
  choice.sharper = preferences::Get(preferences::kSharperPicture);
  if (choice.shape == Shape::kWide) {
    choice.width = jc2::PictureWidthFor(long_side, short_side);
    if (choice.width == 0) {
      choice.shape = Shape::kOriginal;
    }
  }
  // The wide picture differs from the screen's shape by a few pixels in 1000. Fitted to 720 rows it would be scaled
  // twice and blur in places.
  const bool every_pixel = choice.sharper || choice.shape == Shape::kWide;
  g_drawable_height.store(every_pixel ? short_side : 0);
  choice.minimap_left = MinimapLeft(choice, long_side, short_side, UIScreen.mainScreen.nativeScale);
  constexpr const char* kNames[] = {"original aspect ratio", "widescreen", "stretched"};
  std::fprintf(stderr, "App: screen %.0fx%.0f, picture: %s, the game draws %ux720, sharper picture %s\n", long_side,
               short_side, kNames[int(choice.shape)], choice.width ? choice.width : 1280u,
               choice.sharper ? "on" : "off");
  std::fprintf(stderr, "App: safe area %.0f points, a large minimap begins at %u\n", g_safe_area, choice.minimap_left);
  g_choice = choice;
  return g_choice;
}

const picture::Choice& picture::Current() { return g_choice; }
