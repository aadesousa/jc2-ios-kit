// Just Cause 2 in a window on Linux, to test the translated game without a phone.
// The iPhone app has its own program in ios-app/main.mm.

#include <cstdlib>
#include <string>

#include <rex/app/title_app.h>

#include "ammo_mod.h"
#include "game_fixes.h"
#include "generated/default/jc2_init.h"
#include "grapple_mod.h"
#include "minimap_mod.h"
#include "pickup_mod.h"
#include "speed_mod.h"
#include "steer_mod.h"
#include "target_mod.h"
#include "tether_mod.h"
#include "view_mod.h"
#include "wide_mod.h"

// input_script.cpp: lets a test script press the buttons of a virtual controller.
void StartScriptedPad();
// test_stats.cpp: where its "stats:" lines get the count of late sound from.
void WatchAudio(const rex::apu::IAudioSystem& audio);

namespace {

class JustCause2OnLinux final : public rex::app::TitleApp {
 public:
  JustCause2OnLinux() : TitleApp("jc2", kPPCImageConfig) {}

 protected:
  rex::Result<void> OnTitleLaunch(rex::kernel::TitleRuntime& game) override {
    const char* intros = std::getenv("JC2_INTROS");
    jc2::SetSkipIntros(!(intros && std::string(intros) == "1"));
    const char* one_strip = std::getenv("JC2_ONESTRIP");
    jc2::SetOneStrip(one_strip && std::string(one_strip) == "1");
    const char* old_pacing = std::getenv("JC2_OLDPACE");
    jc2::SetEvenPacing(!(old_pacing && std::string(old_pacing) == "1"));
    const char* old_delay = std::getenv("JC2_OLDDELAY");
    jc2::SetShortDelay(!(old_delay && std::string(old_delay) == "1") && !(old_pacing && std::string(old_pacing) == "1"));
    if (std::getenv("JC2_GPUMS")) {  // pretends a GPU that works this long on every picture
      jc2::SetGpuClock([]() -> uint64_t {
        static const double each = std::atof(std::getenv("JC2_GPUMS"));
        static uint64_t busy = 0;
        return busy += uint64_t(each * 1e6);
      });
    }
    const char* long_grapple = std::getenv("JC2_LONGGRAPPLE");
    jc2::SetLongGrapple(long_grapple && std::string(long_grapple) == "1");
    const auto is_on = [](const char* name) {
      const char* value = std::getenv(name);
      return value && std::string(value) == "1";
    };
    const char* view = std::getenv("JC2_VIEW");
    jc2::SetViewScale(view && *view ? float(std::atof(view)) : 1.0f);
    jc2::SetDoubleAmmo(is_on("JC2_DOUBLEAMMO"));
    jc2::SetFastSprint(is_on("JC2_FASTSPRINT"));
    jc2::SetFastParachute(is_on("JC2_FASTPARACHUTE"));
    jc2::SetSharpSteering(is_on("JC2_SHARPSTEERING"));
    jc2::SetPickupLights(is_on("JC2_PICKUPLIGHTS"));
    jc2::SetFreeTether(is_on("JC2_FREETETHER"));
    const char* width = std::getenv("JC2_WIDTH");
    jc2::SetPictureWidth(width ? uint32_t(std::atoi(width)) : 0);
    jc2::SetLargeMinimap(is_on("JC2_MINIMAP"));
    if (const char* left = std::getenv("JC2_MINIMAPLEFT")) {
      jc2::SetMinimapLeft(uint32_t(std::atoi(left)));
    }
    jc2::SetTargetLights(is_on("JC2_TARGETLIGHTS"));
    StartScriptedPad();
    WatchAudio(GetAudio());
    return TitleApp::OnTitleLaunch(game);
  }
};

}  // namespace

REX_TITLE_APP(JustCause2OnLinux)
