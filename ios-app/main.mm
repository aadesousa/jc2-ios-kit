// Just Cause 2 as an iPhone app: start-up, the game's run loop and the end.
//
// SDL owns the real entry point. With SDL_main.h included, main() below is run by SDL inside the
// UIKit application it has set up, on the main thread.

#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_main.h>

#import <UIKit/UIKit.h>

#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <rex/app/title_app.h>
#include <rex/apu/audio_system.h>
#include <rex/cli.h>
#include <rex/kernel/title_exit.h>
#include <rex/platform/native_window.h>
#include <rex/ui/ui_system.h>

#include "jc2_init.h"
#include "ammo_mod.h"
#include "controllers.h"
#include "cpu_log.h"
#include "exception_log.h"
#include "game_fixes.h"
#include "gpu_hold.h"
#include "grapple_mod.h"
#include "log_filter.h"
#include "metal_driver.h"
#include "metal_options.h"
#import "overlay_view.h"
#include "minimap_mod.h"
#include "pickup_mod.h"
#include "picture.h"
#include "pipeline_store.h"
#include "preferences.h"
#include "speed_mod.h"
#include "start_screen.h"
#include "steer_mod.h"
#include "target_mod.h"
#include "tether_mod.h"
#include "view_mod.h"
#include "wide_mod.h"

namespace {

constexpr char kGameName[] = "Just Cause 2";
constexpr auto kAudioLookEvery = std::chrono::seconds(5);
constexpr auto kStoreSavedEvery = std::chrono::minutes(2);

std::string Utf8(NSString* text) { return text ? std::string(text.UTF8String) : std::string(); }

// One log file in Documents, where the Files app shows it. The log of the session before is kept
// under a second name. Everything any code writes to stdout or stderr ends up in the file.
std::string OpenLog(NSString* documents) {
  NSString* log = [documents stringByAppendingPathComponent:@"just-cause-2.log"];
  NSString* older = [documents stringByAppendingPathComponent:@"just-cause-2.old.log"];
  rename(log.fileSystemRepresentation, older.fileSystemRepresentation);  // replaces an older one
  const int file = open(log.fileSystemRepresentation, O_WRONLY | O_CREAT | O_APPEND, 0644);
  if (file < 0) {
    return Utf8(log);  // the app works without a log
  }
  dup2(file, STDOUT_FILENO);
  dup2(file, STDERR_FILENO);
  close(file);
  // A line is in the file as soon as it is complete.
  setvbuf(stdout, nullptr, _IOLBF, 0);
  setvbuf(stderr, nullptr, _IOLBF, 0);
  log_filter::Install();
  return Utf8(log);
}

class JustCause2App final : public rex::app::TitleApp {
 public:
  JustCause2App() : TitleApp("jc2", kPPCImageConfig) {}

  // What went wrong, for the player. Empty when nothing did.
  const std::string& Problem() const { return problem_; }
  void SetProblem(std::string_view text) {
    if (problem_.empty()) {
      problem_ = text;
    }
  }

 protected:
  void OnRegisterModules(std::vector<rex::IModule*>& modules) override {
    TitleApp::OnRegisterModules(modules);
    modules.push_back(&controllers::InputModule());
  }

  // The runtime would open a message window here, which a controller cannot close. The message
  // goes to the log, and the app's own error screen shows it after the shutdown.
  void ReportError(std::string_view message) override {
    rex::app::App::ReportError(message);
    SetProblem(message);
  }

  void OnTitleExit(rex::kernel::TitleExitReason reason) override {
    const std::string_view name = rex::kernel::GetTitleExitReasonName(reason);
    std::fprintf(stderr, "App: the game ended by itself (%.*s)\n", int(name.size()), name.data());
    if (reason == rex::kernel::TitleExitReason::kTitleDataError) {
      SetProblem("The game couldn't read its data from the disc image.");
    } else if (reason == rex::kernel::TitleExitReason::kBugCheck) {
      SetProblem("The game stopped because of a system error.");
    }
    rex::app::RequestShutdown(0);
  }

 private:
  std::string problem_;
};

// The runtime's settings for the phone, then whatever the process was started with, so that a
// developer can override any of them.
std::vector<std::string> Settings(const std::string& documents, const std::string& image,
                                  const std::string& log, int argc, char** argv) {
  const bool metal = [NSFileManager.defaultManager fileExistsAtPath:metal_driver::Path()];
  std::fprintf(stderr, "App: graphics driver %s\n", metal ? "metal" : "vulkan");

  std::vector<std::string> settings = {
      "--app.root=" + documents,          // saves and settings, visible in the Files app
      "--title.game_root=" + image,       // the game reads its files from the image
      "--log.file_name=" + log,
      "--log.console=false",              // stdout already ends in the same file
      "--ui.sdl.high_pixel_density=false",  // a window in points keeps the GPU load down
      "--apu.driver=remoteio",            // remoteio.mm
      "--hid.drivers=gamecontroller",     // controllers.mm
      "--hid.shared_pads=true",           // one pad serves whichever player the game asks for
      "--kernel.headless=true",           // system dialogs answer with their default
      std::string("--gpu.driver=") + (metal ? "metal" : "vulkan"),
  };
  if (!metal) {
    // The Vulkan driver's name for what metal_options.h sets for the Metal one.
    settings.push_back("--gpu.xenos.gamma_render_target_as_unorm16=false");
  }
  for (int i = 1; i < argc; ++i) {
    settings.push_back(argv[i]);
  }
  return settings;
}

// Runs the game until it ends. Returns what went wrong, or nothing.
std::string RunGame(const std::string& documents, const std::string& image, const std::string& log,
                    int argc, char** argv) {
  const picture::Choice& picture = picture::Start();
  jc2::SetPictureWidth(picture.width);  // wide_mod.cpp
  metal_options::Apply(preferences::Get(preferences::kBackgroundShaders), picture.shape == picture::Shape::kWide,
                       picture.sharper);
  const std::vector<std::string> settings = Settings(documents, image, log, argc, argv);
  SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");

  // game_fixes.cpp: the logos before the title screen.
  const bool skip_intros = preferences::Get(preferences::kSkipIntros);
  std::fprintf(stderr, "App: intro logos are %s\n", skip_intros ? "skipped" : "shown");
  jc2::SetSkipIntros(skip_intros);
  // game_fixes.cpp: the picture in one piece, without multisampling.
  const bool one_strip = preferences::Get(preferences::kFasterGraphics);
  std::fprintf(stderr, "App: faster graphics %s\n", one_strip ? "on" : "off");
  jc2::SetOneStrip(one_strip);
  // frame_pacing.cpp: reads the controller as late as the GPU's work on a picture allows.
  const bool quick_controls = preferences::Get(preferences::kQuickControls);
  std::fprintf(stderr, "App: quicker controls %s\n", quick_controls ? "on" : "off");
  jc2::SetShortDelay(quick_controls);
  jc2::SetGpuClock([]() -> uint64_t {
    const auto busy = metal_driver::Function<uint64_t (*)()>("RexMetalGpuBusyNanoseconds");
    return busy ? busy() : 0;
  });
  // grapple_mod.cpp: the grappling hook of the PC mod.
  const bool long_grapple = preferences::Get(preferences::kLongGrapple);
  std::fprintf(stderr, "App: longer, faster grapple %s\n", long_grapple ? "on" : "off");
  jc2::SetLongGrapple(long_grapple);
  const bool double_ammo = preferences::Get(preferences::kDoubleAmmo);  // ammo_mod.cpp
  std::fprintf(stderr, "App: double ammo %s\n", double_ammo ? "on" : "off");
  jc2::SetDoubleAmmo(double_ammo);
  const bool free_tether = preferences::Get(preferences::kFreeTether);  // tether_mod.cpp
  std::fprintf(stderr, "App: free tether %s\n", free_tether ? "on" : "off");
  jc2::SetFreeTether(free_tether);
  constexpr float kViews[] = {1.0f, 1.2f, 1.4f};  // view_mod.cpp
  const int view = std::clamp(preferences::GetNumber(preferences::kView), 0, 2);
  const bool sprint = preferences::Get(preferences::kFastSprint);
  const bool parachute = preferences::Get(preferences::kFastParachute);
  const bool lights = preferences::Get(preferences::kPickupLights);
  std::fprintf(stderr, "App: view x%g, faster sprint %s, faster parachute %s, light columns %s\n", kViews[view],
               sprint ? "on" : "off", parachute ? "on" : "off", lights ? "on" : "off");
  jc2::SetViewScale(kViews[view]);
  jc2::SetFastSprint(sprint);
  jc2::SetFastParachute(parachute);
  jc2::SetPickupLights(lights);
  const bool sharp = preferences::Get(preferences::kSharpSteering);
  std::fprintf(stderr, "App: sharper steering %s\n", sharp ? "on" : "off");
  jc2::SetSharpSteering(sharp);
  const bool target_lights = preferences::Get(preferences::kTargetLights);  // target_mod.cpp
  std::fprintf(stderr, "App: light columns on last targets %s\n", target_lights ? "on" : "off");
  jc2::SetTargetLights(target_lights);
  const bool large_minimap = preferences::Get(preferences::kLargeMinimap);  // minimap_mod.cpp
  std::fprintf(stderr, "App: minimap %s\n", large_minimap ? "large" : "original");
  jc2::SetLargeMinimap(large_minimap);
  jc2::SetMinimapLeft(picture.minimap_left);
  setenv("JC2_LOADLOG", "1", 0);  // load_log.cpp

  // The driver asks iOS for the Caches folder in the same way, whatever the runtime's paths say.
  const auto folder = [](NSSearchPathDirectory which) {
    return std::filesystem::path(
        Utf8(NSSearchPathForDirectoriesInDomains(which, NSUserDomainMask, YES).firstObject));
  };
  const std::filesystem::path shader_store = pipeline_store::DriverStore(folder(NSCachesDirectory));
  const std::filesystem::path safe_copy = folder(NSApplicationSupportDirectory) / "shader store";
  const pipeline_store::Parts parts =
      pipeline_store::TrimParts(pipeline_store::DriverParts(folder(NSCachesDirectory)));
  std::fprintf(stderr, "App: compiled graphics: %zu parts saved%s\n", parts.found,
               parts.removed ? (", the " + std::to_string(parts.removed) +
                                " smallest removed, or the driver would drop them all").c_str()
                             : "");
  const bool restored = pipeline_store::Restore(shader_store, safe_copy);
  const bool exported =
      pipeline_store::Export(shader_store, std::filesystem::path(documents) / "For support");
  const pipeline_store::Result store = pipeline_store::Prepare(
      shader_store, std::filesystem::path(Utf8(NSBundle.mainBundle.resourcePath)) / "Shaders",
      one_strip);
  std::fprintf(stderr, "App: shader store: %s%s%s\n", shader_store.c_str(),
               restored ? "; it was empty and was taken from the safe copy" : "",
               exported ? "; copied to \"For support\"" : "");
  std::fprintf(stderr,
               "App: shader store: %zu pipelines before, %zu now; new: %zu from the starting set (with "
               "%zu shaders), %zu copies without multisampling%s%s\n",
               store.before, store.descriptions, store.seeded, store.shaders_added,
               store.single_sampled, store.note.empty() ? "" : "; ", store.note.c_str());
  log_filter::g_pipelines_expected = long(store.descriptions);
  // The copying is kept off the game's thread, and one copy waits for the other.
  const dispatch_queue_t copying = dispatch_queue_create(
      "shader store", dispatch_queue_attr_make_with_qos_class(DISPATCH_QUEUE_SERIAL, QOS_CLASS_UTILITY, 0));
  const auto save = [&] {
    dispatch_async(copying, ^{
      if (pipeline_store::Save(shader_store, safe_copy)) {
        std::fprintf(stderr, "App: shader store: safe copy renewed\n");
      }
    });
  };

  // Declared before the app: the app refers to its arguments for as long as it lives.
  const rex::CLIArgList arguments = rex::CLIArgList::Parse(std::span<const std::string>(settings));
  JustCause2App app;
  OverlayView* overlay = nil;
  const auto started = app.Init(arguments);
  exception_log::Install();  // once more, in front of the runtime's own handler
  if (!started) {
    app.SetProblem(started.error().GetDescription());
  } else {
    const auto native = app.GetUI().GetNativeWindow();
    if (native && native->type == rex::NativeWindow::Type::kUIKit && native->window) {
      UIWindow* window = (__bridge UIWindow*)native->window;
      overlay = [[OverlayView alloc] initWithGraphicsSystem:app.GetGraphics()];
      overlay.frame = window.bounds;
      [window addSubview:overlay];  // on top of the game's view
      controllers::KeepPressesFromUIKit(window);
    } else {
      std::fprintf(stderr, "App: no UIKit window, so no overlay\n");
    }

    if (const auto launched = app.LaunchTitle(); !launched) {
      app.SetProblem(launched.error().GetDescription());
    } else {
      using Clock = std::chrono::steady_clock;
      CpuLog cpu_log;
      Clock::time_point audio_look = Clock::now() + kAudioLookEvery;
      unsigned long long underruns_seen = 0;
      Clock::time_point store_save = Clock::now() + kStoreSavedEvery;
      bool store_built = false;
      while (app.RunFrame()) {
        @autoreleasepool {
          [overlay frame];
        }
        if (!store_built && overlay.shadersPrepared) {
          store_built = true;
          pipeline_store::Built(shader_store);
          if ([NSFileManager.defaultManager fileExistsAtPath:metal_driver::Path()] &&
              !log_filter::g_pipelines_reported) {
            std::fprintf(stderr, "App: WARNING: the driver has not said how many stored pipelines it found\n");
          }
          save();
        }
        if (store_built && Clock::now() >= store_save) {
          store_save = Clock::now() + kStoreSavedEvery;
          save();
        }
        if (const std::string line = cpu_log.Poll(); !line.empty()) {
          std::fprintf(stderr, "%s\n", line.c_str());
        }
        if (Clock::now() >= audio_look) {
          audio_look = Clock::now() + kAudioLookEvery;
          const rex::apu::AudioStats audio = app.GetAudio().GetStats();
          if (audio.underruns > underruns_seen) {
            std::fprintf(stderr,
                         "Audio: %llu periods without sound from the game in %lld s "
                         "(streams %u, queued %u, latency %u us)\n",
                         static_cast<unsigned long long>(audio.underruns) - underruns_seen,
                         static_cast<long long>(kAudioLookEvery.count()), audio.open_streams,
                         audio.queued_frames, audio.latency_us);
          }
          underruns_seen = audio.underruns;
        }
      }
    }
  }
  [overlay removeFromSuperview];
  app.Shutdown();
  save();  // the driver has closed its files
  dispatch_sync(copying, ^{});
  return app.Problem();
}

}  // namespace

int main(int argc, char** argv) {
  NSString* documents =
      NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES).firstObject;
  const std::string log = OpenLog(documents);
  exception_log::Install();

  NSBundle* bundle = NSBundle.mainBundle;
  std::printf("%s %s (build %s), %s\n", kGameName,
              Utf8([bundle objectForInfoDictionaryKey:@"CFBundleShortVersionString"]).c_str(),
              Utf8([bundle objectForInfoDictionaryKey:@"CFBundleVersion"]).c_str(),
              Utf8(NSProcessInfo.processInfo.operatingSystemVersionString).c_str());

  preferences::RegisterDefaults(metal_options::kBuildWhilePlayingDefault);
  UIApplication.sharedApplication.idleTimerDisabled = YES;  // no dimming or locking while playing
  controllers::Start();
  const std::string image = RunStartScreen();
  gpu_hold::ObserveApp();

  const std::string problem = RunGame(Utf8(documents), image, log, argc, argv);
  if (!problem.empty()) {
    RunErrorScreen(problem, log);
  }
  // Returning is not enough: an iOS app goes on running after main.
  std::fflush(nullptr);
  _Exit(0);
}
