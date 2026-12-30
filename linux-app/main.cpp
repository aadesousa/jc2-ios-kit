// Just Cause 2 in a window on Linux, to test the translated game without a phone.
// The iPhone app has its own program in ios-app/main.mm.

#include <cstdlib>
#include <string>

#include <rex/app/title_app.h>

#include "game_fixes.h"
#include "generated/default/jc2_init.h"
#include "grapple_mod.h"
#include "pickup_mod.h"
#include "speed_mod.h"
#include "view_mod.h"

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
    const char* long_grapple = std::getenv("JC2_LONGGRAPPLE");
    jc2::SetLongGrapple(long_grapple && std::string(long_grapple) == "1");
    const auto is_on = [](const char* name) {
      const char* value = std::getenv(name);
      return value && std::string(value) == "1";
    };
    const char* view = std::getenv("JC2_VIEW");
    jc2::SetViewScale(view && *view ? float(std::atof(view)) : 1.0f);
    jc2::SetFastSprint(is_on("JC2_FASTSPRINT"));
    jc2::SetFastParachute(is_on("JC2_FASTPARACHUTE"));
    jc2::SetPickupLights(is_on("JC2_PICKUPLIGHTS"));
    StartScriptedPad();
    WatchAudio(GetAudio());
    return TitleApp::OnTitleLaunch(game);
  }
};

}  // namespace

REX_TITLE_APP(JustCause2OnLinux)
