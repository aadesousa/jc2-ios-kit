// Options for the Metal graphics driver, which reads them from the environment when it starts.
#pragma once

#include <cstdlib>
#include <string>

namespace metal_options {

// Where the settings row "New shaders" starts: the draw waits for its shader. Built in the
// background instead, a shader that is not ready leaves its draws out or wrong for a moment, and
// things flash black or in wrong colours the first time they appear. Waiting is a short pause,
// once for each new shader.
inline constexpr bool kBuildWhilePlayingDefault = false;

// The game measures its brightness in targets that it uses both as gamma and as plain 8-bit colour.
// Kept as 16-bit linear, gamma targets no longer share their contents with the plain ones and the
// picture goes nearly black. Off, the driver keeps them at 8 bits; its log line
// "MetalRenderTargetCache: 8_8_8_8_GAMMA ..." then says "8-bit gamma", with or without "with shader
// blending". tools/package_ipa.py checks that the driver knows every option named here: it ends
// the app at once when it is given an unknown one.
inline constexpr char kGammaTargets[] = " --gamma_render_target_as_unorm16=false";

// The threads that build shaders go ahead of the game's own, so a wait for a new shader is shorter.
inline constexpr char kCompileThreads[] = " --metal_compile_thread_qos=user-initiated";

// One line for each picture with what the processor waited for on the GPU, by reason. It is for the
// slow stretches without new shaders; log_filter.h turns the lines into one summary for 300 pictures.
inline constexpr char kGpuWaits[] = " --metal_log_frame_gpu_waits=true";

// The game's picture covers the whole of the driver's, without black bars: for the wide picture.
inline constexpr char kWholeScreen[] = " --present_letterbox=false";

// The picture is enlarged to the screen's pixels by MetalFX. The driver does so only when its own picture has more
// rows than the game's, for which picture.mm sees to; its factors stay 0, "fit the window".
inline constexpr char kMetalFx[] = " --metal_presenter_use_metalfx=true";

// Call once, before the runtime starts. The driver is also told to rebuild, before the first
// picture, everything it saved in earlier sessions. Words a developer put in the variable come
// last and so win.
inline void Apply(bool build_while_playing, bool whole_screen, bool metal_fx) {
  constexpr char kVariable[] = "REX_METAL_OPTIONS";
  std::string words = "--async_shader_compilation=";
  words += build_while_playing ? "true" : "false";
  words += " --metal_prebuild_stored_pipelines=true";
  words += kGammaTargets;
  words += kCompileThreads;
  words += kGpuWaits;
  if (whole_screen) {
    words += kWholeScreen;
  }
  if (metal_fx) {
    words += kMetalFx;
  }
  if (const char* given = std::getenv(kVariable); given && *given) {
    words += ' ';
    words += given;
  }
  setenv(kVariable, words.c_str(), 1);
}

}  // namespace metal_options
