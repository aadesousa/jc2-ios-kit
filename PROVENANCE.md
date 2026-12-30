# Where the files of this kit come from

This file lists every part of the kit and of the build, with its origin and its licence. Written on 2026-12-29 for the first commit of the
repository, brought up to date on 2026-12-30 for build 10.

## In short

- **Our own work is under the MIT licence** in `LICENSE`. It was written for this port and for two sister ports of other games that share
  the app's general parts, with Claude, an AI model made by Anthropic.
- **Part of the kit was rewritten from the work of [ibuhs](https://github.com/ibuhs), and some of it still resembles that work.** That
  work has no licence. We have no permission from ibuhs, and our MIT licence does not cover this part. The files are listed in the next section.
  It will be removed if ibuhs asks.
- **Included from others, with their licence:** the xxHash header (`ios-app/xxhash.h`), some code in `tools/pipeline_seed` that follows
  XeniOS or quotes ReXGlue, and three licence texts (`third-party/`), which the app shows.
- **Nothing of the game is here:** no disc file, no program code of the game, no disassembly, no translated code, no shader or pipeline
  store, no picture, sound or text of it, no app.
- **The build downloads two things that are not in the kit:** the official ReXGlue SDK, and ibuhs's iOS runtime package from ibuhs's own
  repository. Parts of that package have no licence. See "Used by the build, not included".

## What comes from ibuhs

ibuhs published iPhone ports of other Xbox 360 games made with the same tools:

- [ibuhs/BatmanACiOS](https://github.com/ibuhs/BatmanACiOS)
- [ibuhs/SpecOpsiOS](https://github.com/ibuhs/SpecOpsiOS)
- [ibuhs/ac3ios](https://github.com/ibuhs/ac3ios)

They are public but carry no licence. ibuhs was asked for one on 2026-12-25
([issue 1 of BatmanACiOS](https://github.com/ibuhs/BatmanACiOS/issues/1)) and had not answered by 2026-12-30. No answer is not
permission, and we do not claim any. **If ibuhs wants this part gone, an issue in this repository or an answer there is enough, and it
will be taken down.**

This port was started from a sister port (Viva Piñata). The first private versions of that port contained files copied or adapted from those
repositories. Those files, or those parts, were deleted and written again before this port was begun, from a written description of what each
file has to do. The description was made by reading the old files. The writing was done without opening them. No file in this kit is
a plain copy of one of ibuhs's; the only files with the same bytes are the licence texts of ReXGlue and XeniOS.

**That did not make every file independent.** Two later reviews of the sister ports compared the new files with the old ones and found that
several still follow them in structure, order of work, timings or wording, because the description had followed them too closely. This port
has those files, some of them changed since. A second rewrite was not done here. This is the list:

| File in this kit | Rewritten from ibuhs's | State |
|---|---|---|
| `ios-app/main.mm` | `ios-app/main.mm` | the part that starts the game still resembles it; the graphics store and the settings are ours |
| `ios-app/overlay_view.h`, `ios-app/overlay_view.mm` | `ios-app/game_overlay.h`, `.mm` | the display of shader progress still resembles it |
| `ios-app/gpu_hold.mm`, the first comment of `ios-app/gpu_hold.h` | `ios-app/guest_hooks.mm` (ac3ios), `metal-driver/metal_driver.mm` | still resembles it |
| `ios-app/remoteio.mm` | `ios-app/remoteio.mm` | still resembles it |
| `ios-app/cpu_log.h` | `ios-app/cpu_report.h` | still resembles it |
| `ios-app/metal_options.h` | `renderer_options.h` | still resembles it; five of the options are ours |
| `ios-app/Info.plist.in` | `ios-app/Info.plist.in` | still resembles it; mostly Apple's keys |
| `ios-app/CMakeLists.txt`, `ios-cpu/CMakeLists.txt` | the files of the same name | still resemble them |
| `game_fixes.cpp`: the class `PollingPause` and the hook on `sub_821B9CA0` | `game_fixes.cpp` | still resemble it; the other hooks are ours |
| `linux-app/input_script.cpp` | `mac-app/input_script.cpp` | still resembles it, and its script words are partly the same |
| `ios-app/controllers.mm`: the driver module near the end and two observer registrations | `ios-app/remoteio.mm` | small resemblance; the rest is ours |
| `ios-app/metal_driver.h`, `stage.py`, `linux-app/test_stats.cpp` (its first comment) | `ios-app/game_overlay.mm`, `stage.py`, `ios-app/remoteio.mm` | small resemblance |
| `ios-app/disc_check.cpp`, `tools/check_disc.py` | `tools/verify_disc.py` | rewritten; the reviews did not send them back |
| `tools/package_ipa.py` | `ci/package.py` (ac3ios) | rewritten; the reviews did not send it back |
| `linux-app/main.cpp`, `linux-app/CMakeLists.txt` | `mac-app/main.cpp`, `mac-app/CMakeLists.txt` | rewritten; the reviews did not send them back |
| `jc2_manifest.toml`, `disc-manifest.json` | the files for the same purpose | rewritten; the reviews did not send them back |

These also follow ibuhs's projects: the names of the folders `ios-app` and `ios-cpu` and of several files; the build variable
`REXGLUE_IOS_SOURCE` and the pattern of the other variables and targets in the two iOS `CMakeLists.txt`; and the general plan of the sound driver.
The names of the graphics driver's functions are fixed by the runtime package.

Everything else in the kit is ours or is listed with its licence below.

As a further check, a script counts, for every file of the kit, the lines of more than 12 characters that also occur anywhere in those
three repositories (211 text files; `ac3ios` at commit eca23a9), ignoring spacing. It was run on this tree. Include lines count
too. **A low number does not prove independence, and a high one does not prove copying.** For files above 15% the last column says what
the shared lines are.

| File | Shared lines | What the shared lines are |
|---|---|---|
| .gitignore | 0% (0 of 1) | - |
| LICENSE | 0% (0 of 28) | - |
| README.md | 1% (3 of 231) | not listed (15% or less) |
| ammo_mod.cpp | 9% (4 of 46) | not listed (15% or less) |
| ammo_mod.h | 0% (0 of 6) | - |
| build_ipa.sh | 1% (1 of 87) | not listed (15% or less) |
| disc-manifest.json | 0% (0 of 6) | - |
| forest_draws.cpp | 6% (4 of 71) | not listed (15% or less) |
| frame_pacing.cpp | 3% (9 of 349) | not listed (15% or less) |
| game_fixes.cpp | 4% (7 of 171) | not listed (15% or less) |
| game_fixes.h | 5% (1 of 19) | not listed (15% or less) |
| grapple_mod.cpp | 11% (6 of 56) | not listed (15% or less) |
| grapple_mod.h | 0% (0 of 6) | - |
| ios-app/CMakeLists.txt | 2% (4 of 168) | not listed (15% or less) |
| ios-app/Info.plist.in | 17% (6 of 35) | The XML and DOCTYPE lines, `<plist version="1.0">` and three of Apple's key names |
| ios-app/controllers.h | 8% (3 of 39) | not listed (15% or less) |
| ios-app/controllers.mm | 13% (26 of 204) | not listed (15% or less) |
| ios-app/cpu_log.h | 10% (7 of 71) | not listed (15% or less) |
| ios-app/disc_check.cpp | 7% (15 of 225) | not listed (15% or less) |
| ios-app/disc_check.h | 12% (2 of 16) | not listed (15% or less) |
| ios-app/exception_log.h | 11% (4 of 35) | not listed (15% or less) |
| ios-app/gpu_hold.h | 6% (1 of 16) | not listed (15% or less) |
| ios-app/gpu_hold.mm | 11% (6 of 53) | not listed (15% or less) |
| ios-app/icon.py | 11% (3 of 27) | not listed (15% or less) |
| ios-app/log_filter.h | 8% (10 of 132) | not listed (15% or less) |
| ios-app/main.mm | 8% (23 of 273) | not listed (15% or less) |
| ios-app/menu_list.h | 8% (2 of 25) | not listed (15% or less) |
| ios-app/menu_list.mm | 2% (6 of 240) | not listed (15% or less) |
| ios-app/metal_driver.h | 13% (4 of 30) | not listed (15% or less) |
| ios-app/metal_options.h | 4% (2 of 45) | not listed (15% or less) |
| ios-app/overlay_view.h | 25% (3 of 12) | The UIKit import and the two lines that declare `rex::gpu::IGraphicsSystem` |
| ios-app/overlay_view.mm | 9% (29 of 322) | not listed (15% or less) |
| ios-app/pad_input.h | 8% (13 of 171) | not listed (15% or less) |
| ios-app/picture.h | 11% (2 of 18) | not listed (15% or less) |
| ios-app/picture.mm | 10% (5 of 50) | not listed (15% or less) |
| ios-app/pipeline_store.cpp | 6% (15 of 244) | not listed (15% or less) |
| ios-app/pipeline_store.h | 5% (3 of 55) | not listed (15% or less) |
| ios-app/preferences.h | 4% (2 of 55) | not listed (15% or less) |
| ios-app/remoteio.mm | 17% (42 of 241) | 21 include lines; 21 lines fixed by ReXGlue's driver and module interfaces or by Apple's API |
| ios-app/start_screen.h | 17% (1 of 6) | One include line |
| ios-app/start_screen.mm | 5% (9 of 185) | not listed (15% or less) |
| ios-app/vibration.h | 4% (1 of 26) | not listed (15% or less) |
| ios-app/vibration.mm | 5% (16 of 312) | not listed (15% or less) |
| ios-app/xxhash.h | 0% (2 of 4557) | not listed (15% or less) |
| ios-cpu/CMakeLists.txt | 6% (4 of 63) | not listed (15% or less) |
| jc2_manifest.toml | 26% (5 of 19) | Four keys with values fixed by ReXGlue's manifest format and this layout of folders (`sdk_version`, `game_root`, `file_path`, `out_directory_path`) and the table name `[[entrypoint.midasm_hook]]` |
| linux-app/CMakeLists.txt | 17% (4 of 24) | `cmake_minimum_required`, the two C++ standard lines and `find_package(rexglue 0.13.1 ...)`, as in the file `rexglue init` writes |
| linux-app/Dockerfile | 0% (0 of 11) | - |
| linux-app/build.sh | 0% (0 of 12) | - |
| linux-app/codegen.sh | 0% (0 of 8) | - |
| linux-app/input_script.cpp | 9% (16 of 183) | not listed (15% or less) |
| linux-app/latency_probe.cpp | 9% (9 of 102) | not listed (15% or less) |
| linux-app/main.cpp | 5% (3 of 60) | not listed (15% or less) |
| linux-app/run.sh | 0% (0 of 42) | - |
| linux-app/shot.sh | 0% (0 of 2) | - |
| linux-app/stall_thread.py | 8% (3 of 37) | not listed (15% or less) |
| linux-app/test_stats.cpp | 13% (7 of 53) | not listed (15% or less) |
| load_log.cpp | 4% (9 of 227) | not listed (15% or less) |
| log_writer.h | 15% (6 of 40) | not listed (15% or less) |
| minimap_mod.cpp | 5% (12 of 260) | not listed (15% or less) |
| minimap_mod.h | 12% (1 of 8) | not listed (15% or less) |
| pickup_mod.cpp | 4% (7 of 163) | not listed (15% or less) |
| pickup_mod.h | 0% (0 of 4) | - |
| shader_guard.cpp | 9% (15 of 159) | not listed (15% or less) |
| shader_guard.h | 0% (0 of 7) | - |
| small_draws.cpp | 4% (2 of 46) | not listed (15% or less) |
| speed_mod.cpp | 5% (6 of 116) | not listed (15% or less) |
| speed_mod.h | 0% (0 of 5) | - |
| stage.py | 4% (4 of 99) | not listed (15% or less) |
| steer_mod.cpp | 5% (8 of 147) | not listed (15% or less) |
| steer_mod.h | 0% (0 of 4) | - |
| target_mod.cpp | 7% (16 of 217) | not listed (15% or less) |
| target_mod.h | 17% (2 of 12) | One include line and the closing line of a namespace |
| tests/late_sleep.c | 8% (3 of 39) | not listed (15% or less) |
| tests/latency.py | 2% (1 of 62) | not listed (15% or less) |
| tests/pad_input_test.cpp | 4% (5 of 122) | not listed (15% or less) |
| tests/pipeline_store_test.cpp | 5% (8 of 150) | not listed (15% or less) |
| tests/rumble/UIKit/UIKit.h | 25% (1 of 4) | One import line |
| tests/rumble/rumble_test.mm | 7% (3 of 46) | not listed (15% or less) |
| tests/run.sh | 0% (0 of 9) | - |
| tether_mod.cpp | 5% (11 of 236) | not listed (15% or less) |
| tether_mod.h | 22% (2 of 9) | One include line and the closing line of a namespace |
| third-party/ReXGlue-LICENSE | 100% (25 of 25) | ReXGlue's licence text, which those repositories carry too |
| third-party/XeniOS-LICENSE | 100% (22 of 22) | XeniOS's licence text, which those repositories carry too |
| third-party/xxHash-LICENSE | 38% (8 of 21) | Common wording of the BSD licences |
| tools/check_disc.py | 3% (4 of 116) | not listed (15% or less) |
| tools/check_ios_constants.py | 12% (2 of 17) | not listed (15% or less) |
| tools/disc_check_main.cpp | 38% (3 of 8) | An include line, the `main` line and the loop over the arguments |
| tools/package_ipa.py | 8% (10 of 129) | not listed (15% or less) |
| tools/pipeline_seed/CMakeLists.txt | 3% (1 of 32) | not listed (15% or less) |
| tools/pipeline_seed/README.md | 0% (0 of 33) | - |
| tools/pipeline_seed/game_shaders.py | 0% (0 of 111) | - |
| tools/pipeline_seed/main.cpp | 5% (6 of 126) | not listed (15% or less) |
| tools/pipeline_seed/make_seed.py | 2% (6 of 292) | not listed (15% or less) |
| tools/pipeline_seed/metal_key.cpp | 1% (5 of 432) | not listed (15% or less) |
| tools/pipeline_seed/metal_key.h | 4% (4 of 91) | not listed (15% or less) |
| tools/pipeline_seed/record_draws.patch | 15% (14 of 91) | not listed (15% or less) |
| tools/pipeline_seed/stand_ins.cpp | 25% (7 of 28) | Six include lines and the end of a namespace |
| view_mod.cpp | 6% (5 of 89) | not listed (15% or less) |
| view_mod.h | 0% (0 of 6) | - |
| wide_mod.cpp | 5% (7 of 151) | not listed (15% or less) |
| wide_mod.h | 11% (1 of 9) | not listed (15% or less) |

`PROVENANCE.md` itself and the four icon pictures were not counted.

## Every file, by origin

| Files | Origin | Licence |
|---|---|---|
| All files not named in the rows below | Written for this port and its sister ports; partly rewritten from ibuhs's files, see "What comes from ibuhs" | MIT (`LICENSE`) for our own work; **none** for what is ibuhs's |
| `ios-app/icons/*.png` | Drawn by `ios-app/icon.py`: a parachute over the sea. Not taken from the game's art | MIT (`LICENSE`) |
| `ios-app/xxhash.h` | [xxHash](https://github.com/Cyan4973/xxHash) by Yann Collet, unchanged | BSD-2-Clause, in the file and in `third-party/xxHash-LICENSE` |
| `tools/pipeline_seed/metal_key.cpp`, `metal_key.h` | Ours, but they follow the source of the Metal renderer in [XeniOS](https://github.com/xenios-jp/XeniOS) (commit 0761cac) line by line, so that the result is the same | BSD-3-Clause (`third-party/XeniOS-LICENSE`) for what follows XeniOS; MIT for the rest |
| `tools/pipeline_seed/stand_ins.cpp` | Ours; it fills in for functions that XeniOS declares | MIT; the declarations are XeniOS's, BSD-3-Clause |
| `tools/pipeline_seed/record_draws.patch` | The added lines are ours; the lines around them are from ReXGlue 0.13.1's `src/gpu/xenos/vulkan/command_processor.cpp` | BSD-3-Clause (`third-party/ReXGlue-LICENSE`) for ReXGlue's lines; MIT for ours |
| `third-party/ReXGlue-LICENSE` | The licence text of ReXGlue (Tom Clay; derived from Xenia, Ben Vanik and the Xenia contributors) | BSD-3-Clause; the text itself is reproduced as its licence requires |
| `third-party/XeniOS-LICENSE` | The licence text of XeniOS (the Xenia licence, Ben Vanik) | BSD-3-Clause; as above |
| `third-party/xxHash-LICENSE` | The licence text of xxHash (Yann Collet) | BSD-2-Clause; as above |

Parts of our code that follow someone else's published interface or pattern:

| Our file | Follows | That project's licence |
|---|---|---|
| `linux-app/CMakeLists.txt`, the `rexglue_*` calls in `ios-cpu/CMakeLists.txt` | The project file that ReXGlue's `rexglue init` writes, and ReXGlue's CMake helpers | BSD-3-Clause |
| `jc2_manifest.toml` | ReXGlue's manifest format. The addresses and sizes in it are facts about the game's program files | BSD-3-Clause (the format) |
| `ios-app/remoteio.mm`, `ios-app/controllers.mm` (the driver module), `ios-app/main.mm`, `linux-app/main.cpp`, `game_fixes.cpp` and the other `.cpp` files in the top folder (the `REX_HOOK` macros) | ReXGlue's interfaces for audio drivers, input drivers, modules, the title application and hooks, as declared in its headers | BSD-3-Clause |
| `ios-app/gpu_hold.mm`, `ios-app/overlay_view.mm`, `ios-app/metal_options.h`, `ios-app/metal_driver.h` | Call the Metal driver of the runtime package by exported names only: `RexMetalSetPaused`, `RexMetalSetFillDisplay`, `RexMetalShaderPrebuildProgress`, `RexMetalShaderBacklog`, `RexMetalGpuBusyNanoseconds`, the variable `REX_METAL_OPTIONS`, and the flag `rex_host_gpu_paused` | none (see below); names only, no code |
| `ios-app/main.mm` | Uses the window kind `rex::NativeWindow::Type::kUIKit`, which exists only in the runtime package's version of one ReXGlue header. The header is not in the kit | none for that addition; the name only |
| `ios-app/pipeline_store.cpp`, `tools/pipeline_seed/*` | The layout of the shader and pipeline files that XeniOS's renderer writes | BSD-3-Clause (the format) |
| `tools/pipeline_seed/game_shaders.py` | The layout of the game's own shader file and the naming of its shaders, found by looking at the file. It contains no shader | facts, no code taken |
| `tools/check_disc.py`, `ios-app/disc_check.cpp` | The publicly documented layout of Xbox 360 game discs and of the XEX2 file header | facts, no code taken |
| `game_fixes.cpp` and the other `.cpp` files in the top folder | Function addresses and places of values in the game's program, found by reading its disassembly as far as each change needed. No game code is reproduced | - |
| `grapple_mod.cpp` | Values from the PC mod *Increased Grapple Range Speed* 1.1, see below | five numbers, no file |

### The grapple's values

`grapple_mod.cpp` changes five numbers of the grappling hook. Which five, and the new value of four of them, come from the PC mod
*Increased Grapple Range Speed* 1.1, by comparing its two data files with the game's. The fifth, the range, has a shorter value of our own. The mod's readme says that its author takes
no credit, because it is a basic change with only a few values edited, and gives the credit to whoever made modding possible. It names no author and has
no licence. Neither of its files nor its readme is in this kit. The other gameplay changes are our own code. Two follow ideas of PC mods by
Neonalig, without any of their code: `tether_mod.cpp` the mod *Independent Tether*, and `steer_mod.cpp` was written knowing what *JC2-Vehicle-Improvements*
(MIT) changes. `minimap_mod.cpp` changes values in three of the game's own scripts in memory; the scripts are not here.

## Used by the build, not included

| What | From | Licence |
|---|---|---|
| ReXGlue SDK 0.13.1, `mac-arm64` and `linux-amd64` | ReXGlue's own release, `github.com/rexglue/rexglue-sdk`, checked by sha256 | BSD-3-Clause. Its code generator `rexglue` is GPL-2.0-or-later (it contains the PowerPC disassembler of GNU binutils) and is only run, not linked. The SDK brings SDL3 (zlib) and other libraries with their texts in its `licenses` folder |
| The iOS runtime package `toolchain.tar.gz` | `ibuhs/ac3ios`, commit eca23a965b16f45653880ccbc67d4ef51798c2e0, sha256 aa88899b26a2ab7b4d0903eca7628345b1282acc7dabdb5f81fb36a45a2f8713. Downloaded by `build_ipa.sh` from there to the computer of the person who builds, and checked | Mixed, see below |
| Xcode and the iOS SDK | Apple | Apple's terms |
| CMake, Ninja, Python, Docker with Ubuntu 24.04 packages (clang, Mesa and others, see `linux-app/Dockerfile`) | their projects | BSD-3-Clause, Apache-2.0, PSF, and each package's own |

### The iOS runtime package in detail

| Part | Contents | Licence |
|---|---|---|
| `rexglue-source/out/ios-arm64` | 16 ReXGlue libraries and SDL3, built for iOS | ReXGlue 0.13.1 BSD-3-Clause; SDL3 zlib; inside them FFmpeg and libmspack (LGPL 2.1), MoltenVK (Apache 2.0) and the other libraries named in the package's `licenses`. **Also compiled in: the patches to ReXGlue of `ibuhs/ac3ios` (17 patch files, about 2,900 patch lines), which have no licence.** Their READMEs say the patches "retain" ReXGlue's notice; that is not a licence for the changes. Which patches are in the binaries is inferred, not proven |
| `rexglue-source/include` | 55 ReXGlue headers and `SDL_main.h` | BSD-3-Clause and zlib. `rex/platform/native_window.h` differs from ReXGlue's by 2 lines from one of those patches (the `kUIKit` window kind): no licence for those lines |
| `xenios-gpu/ios/librexgpu-xenos-metal.dylib` | The Metal renderer of XeniOS, built from `github.com/ibuhs/XeniOS` | XeniOS BSD-3-Clause. **Four renderer patches and the glue code around it (a driver file of 852 lines, an overlay, stand-in headers, a host shim) are that author's and have no licence** |
| `licenses` | Licence texts of the libraries | No text covers that author's own parts |

The package cannot be split into a licensed and an unlicensed half: both are in the same binary files. There is no official ReXGlue
build for iOS to use in its place.

What follows from that, and what this kit does about it:

- The kit holds no copy and no mirror of the package, and no header from it. `build_ipa.sh` fetches it from ibuhs's own repository, at
  one fixed commit, and checks it. If ibuhs removes it there, we do not offer it elsewhere.
- We can give nobody any rights to the package. The MIT licence of this kit covers our own work in the kit only.
- An app built with it contains those libraries (in its `Frameworks` folder) and their licence texts (in `Licenses`), together with
  the game's translated program. It is for the person who built it and must not be passed on.
- Someone who wants no unlicensed part has to build ReXGlue 0.13.1 and upstream XeniOS for iOS from the official sources with
  changes of their own. The kit does not provide that. `README.md` lists what the app expects from such a build.

## The game

*Just Cause 2* is by Avalanche Studios and was published by Eidos Interactive and Square Enix. The kit works with one edition of the Xbox 360 disc
(`disc-manifest.json`: title ID, media ID, version, and the sha256 of its program files `default.xex` and `PathEngine.dll`; these identify
the disc and contain nothing of it). The disc image, the program files, the code translated from them (`local/generated`), any set of
prepared pipelines (`local/seed`) and the app are made and kept on the computers of the person who owns the disc. `.gitignore` keeps them
out of the repository.
