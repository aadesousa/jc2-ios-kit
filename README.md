# Just Cause 2 on iPhone: build kit

Builds an iPhone app from **your own Xbox 360 disc** of *Just Cause 2* (2010). The game's program is translated to C++ on your computer with
[ReXGlue](https://github.com/rexglue/rexglue-sdk) and compiled for the phone; the game's files stay in your disc image, which you copy
to the phone yourself.

- **Unofficial.** Not connected with, or approved by, Avalanche Studios, Eidos, Square Enix, Microsoft or Apple.
- **No game files and no game code are in this repository, and no app is distributed.** You need your own disc, an image of it, and you
  build the app yourself.
- **The app you build contains the game's translated program. Do not share it**, nor the `local` folder the build makes.
- **A game controller is required.** There are no touch controls.
- **It runs on a real iPhone, and it is young.** About an hour in one go has been played on one phone. It is not smooth everywhere,
  and most of the game is untested. See [What works, and what is untested](#what-works-and-what-is-untested) and
  [Known problems](#known-problems).
- **An app from this kit will stutter more than ours did at first.** Our own latest builds held a set of prepared graphics pipelines. It is
  made from the game's shaders, so it is not here. See [Known problems](#known-problems).
- **Some gameplay changes are on when you first start it**: a wider view, a longer grapple, a tether that stays, a faster sprint and parachute,
  double ammunition, sharper steering, a larger minimap, and lights over pickups and last targets. Each has its own switch.
- **It owes a lot to [ibuhs](https://github.com/ibuhs).** The build uses ibuhs's iOS runtime, and some files here were rewritten from
  ibuhs's iPhone ports. That work has no licence and we have no permission for it. Read [Credit to ibuhs](#credit-to-ibuhs-and-what-has-no-licence).

The steps, in short: check your disc image (step 2), translate the game's program (step 3), let a Mac make the app (step 4), install it,
copy the disc image to the phone and play (step 5).

## What you need

| | Exact version | Notes |
|---|---|---|
| Just Cause 2, Xbox 360 disc | the edition with media ID `57290BAA` (title ID `534307E7`, version 0.0.0.1) | checked by the kit and again by the app; other editions are refused |
| An image of that disc | one `.iso` file, about 7.8 GB | made from your own disc; how depends on your equipment and is not covered here |
| iPhone | iOS 26 or newer | needs 8 GB free for the image. Only one phone has been tried, with the A19 Pro chip and iOS 27 |
| Game controller | Bluetooth or USB-C: Xbox, PlayStation, Backbone or another MFi controller | required. Only an Xbox Wireless Controller is known to have been used |
| A way to install the app | a sideloading program (SideStore, AltStore, Sideloadly) that signs the unsigned IPA with your Apple ID | |
| Mac with Xcode | Xcode 26.6 was used | plus CMake 3.25 or newer and Ninja (`brew install cmake ninja`), and Python 3 |
| ReXGlue SDK | **0.13.1** exactly | fetched and checked by the build script (Mac) or by you (Linux, step 3) |
| The iOS runtime package by ibuhs | one exact file, see below | fetched and checked by the build script, from ibuhs's own repository |
| Linux with Docker | only for step 3 B | Ubuntu 24.04 in the container; any x86-64 Linux as host |
| Free disk space | 2 GB on the Mac; 3 GB on Linux (2 GB of it the container image) | besides Xcode and the disc image |

## Credit to ibuhs, and what has no licence

[ibuhs](https://github.com/ibuhs) brought other Xbox 360 games to the iPhone with ReXGlue before this port existed:
[BatmanACiOS](https://github.com/ibuhs/BatmanACiOS), [SpecOpsiOS](https://github.com/ibuhs/SpecOpsiOS) and
[ac3ios](https://github.com/ibuhs/ac3ios). This port would not exist without that work. Two things here depend on it:

- **The iOS runtime** that the build downloads is ibuhs's (next section).
- **Some files in this kit were rewritten from ibuhs's files, and several still resemble them** in structure, order or wording:
  mainly `ios-app/main.mm`, `ios-app/overlay_view.mm`, `ios-app/gpu_hold.mm`, `ios-app/remoteio.mm`, `ios-app/cpu_log.h`,
  `ios-app/metal_options.h`, `ios-app/Info.plist.in`, the two iOS `CMakeLists.txt`, one class of `game_fixes.cpp`, and
  `linux-app/input_script.cpp`. The full list is in [PROVENANCE.md](PROVENANCE.md).

Those three repositories have **no licence**. ibuhs was [asked for one](https://github.com/ibuhs/BatmanACiOS/issues/1) on 2026-12-25 and
had not answered by 2026-12-30. **So this part has no licence from ibuhs, and nobody gave us permission.** We cannot pass on any
rights to it, and our MIT licence does not cover it.

**ibuhs: if you want any of this removed, open an issue here or answer there, and it will be taken down.**

## The iOS runtime

ReXGlue publishes its SDK for Windows, Linux and the Mac. There is no official build of its runtime for iOS, and it has no Metal
graphics driver. The app needs both. The only iOS build of the ReXGlue 0.13.1 runtime known to us is ibuhs's file `toolchain.tar.gz`:

    https://raw.githubusercontent.com/ibuhs/ac3ios/eca23a965b16f45653880ccbc67d4ef51798c2e0/toolchain.tar.gz
    sha256 aa88899b26a2ab7b4d0903eca7628345b1282acc7dabdb5f81fb36a45a2f8713   (9,884,544 bytes)

It holds ReXGlue's libraries and SDL3 built for iOS, ReXGlue's headers, and the Metal renderer of
[XeniOS](https://github.com/xenios-jp/XeniOS). Those are open source, and their licence texts are in the package. In the same binary
files are ibuhs's own patches and glue code, **which have no licence**. [PROVENANCE.md](PROVENANCE.md) has the details.

- **This kit contains none of it** and we do not host a copy. `build_ipa.sh` downloads it from ibuhs's repository to your Mac and stops
  if the checksum differs. If ibuhs removes the file, the kit can no longer be built without a copy of your own.
- **We cannot give you any rights to it.** Whether to use it is your decision.
- **An app built with it contains those libraries and must not be passed on.** (It must not anyway: it contains the game's program.)
- To use no unlicensed runtime you would have to build ReXGlue 0.13.1 and XeniOS for iOS yourself. We have not done that. What the app
  expects from such a build is listed under [For developers](#for-developers).

The ReXGlue SDK for the Mac and for Linux is another matter: it is the official release, under ReXGlue's licence, downloaded from
ReXGlue with a checksum.

## Step 1: get the kit

Download this kit (green *Code* button, or `git clone`) to the Mac, and to the Linux computer if you use step 3 B. Everything below is
typed in the kit's folder.

## Step 2: check your disc image

```bash
python3 tools/check_disc.py /path/to/JustCause2.iso
```

It must print a line that starts with `PASS`. The image is only read, never changed. `FAIL` with a reason means the image is incomplete
or is another game or another edition; the kit's fixes are made for these program files and will not work with others.

## Step 3: translate the game's program

This turns the game's two program files, `default.xex` and `PathEngine.dll`, from your image into about 240 MB of C++ in
`local/generated`. It is your copy of the game in another form: it stays on your computers, and `local` is ignored by git.

**A. On an Apple Silicon Mac.** Nothing to do here: step 4 does it when you give it the image. *This way has not been tried* (our Mac
is an Intel one, and the SDK's code generator for the Mac is for Apple Silicon only).

**B. On Linux, with Docker.** This is the way that was used and tested. The translation took half a minute.

```bash
docker build -t jc2-linux linux-app

mkdir -p local
curl -fL -o local/rexglue-linux.zip https://github.com/rexglue/rexglue-sdk/releases/download/v0.13.1/rexglue-sdk-0.13.1-linux-amd64.zip
echo "ea928eeeda906e8e1b6d0bc3d67c0a8969e1c35be42a349e3a2f94cdf003162c  local/rexglue-linux.zip" | sha256sum -c
unzip -q local/rexglue-linux.zip -d local/sdk-linux

python3 stage.py /path/to/JustCause2.iso
linux-app/codegen.sh
```

Then copy the folder `local/generated` into `local/` of the kit on the Mac, so that there are `local/generated/default/sources.cmake` and
`local/generated/pathengine/sources.cmake`.

## Step 4: the Mac makes the app

Read [The iOS runtime](#the-ios-runtime) first: the script downloads that package from ibuhs's repository. Then:

```bash
./build_ipa.sh                              # after step 3 B
./build_ipa.sh /path/to/JustCause2.iso      # step 3 A: translate here first
```

The script fetches the ReXGlue SDK for the Mac from ReXGlue's release and the iOS runtime package from ibuhs's repository, checks both
against their sha256, compiles, and checks and packs the app. The result is `out/JustCause2-unsigned.ipa`, about 34 MB. Our builds took
about 3 minutes with 6 compiler jobs on a fast desktop computer; allow more on a laptop. If something fails, fix it and run the same
command again: finished parts are kept.

Settings, if you need them: `JC2_JOBS=8` (compiler jobs, default 4), `JC2_BUNDLE_ID=com.yourname.justcause2` (the default is
`io.github.aadesousa.justcause2`; sideloading programs usually change it, and if you sign the app yourself, use one of your own),
`JC2_RUNTIME=/path/to/toolchain.tar.gz` (use a copy you already have; nothing is downloaded then).

## Step 5: install, copy the disc image, play

1. Give the IPA to your sideloading program, which signs it with your Apple ID and installs it. With a free Apple ID the app stops after
   7 days and has to be signed again; saves stay if you install over the old app.
2. Start the app once. It says that the disc image is missing.
3. Copy your `.iso` into the app's folder: in the Files app under *On My iPhone > Just Cause 2*, or from a computer with file sharing.
   Then choose *Check again*. The app checks the image the same way as step 2.
4. Connect a controller, look through the settings on the start screen, and choose *Play*.

The controls are the game's own, as on the Xbox 360. What the app adds:

| Setting | At first | What it does |
|---|---|---|
| (hold View and Menu for a second, or tap the screen twice) | | opens the settings during the game. Most rows then count from the next start |
| Rumble | iPhone | on the controller, the iPhone, both or off, with a test. Not every controller offers rumble on iOS |
| Quicker controls | on | reads the controller later in each picture, so the game answers sooner |
| Skip intro logos | on | leaves out the logos before the title screen |
| Faster graphics, rougher edges | on | draws the picture once instead of twice, without smoothed edges |
| Longer, faster grapple (mod) | on | see below |
| Camera view | Wider | original, wider or widest |
| Faster sprint, Faster parachute | on | about one and a half times the original speed |
| Free tether | on | a tether between two things stays while you use the hook for something else. Hold D-pad down to pull the two together, hold D-pad up to cut it. A short press picks weapons as always |
| Double ammo | on | carries twice the ammunition, grenades and explosives. Magazines and pickups are as before |
| Sharper steering | on | cars, bikes and boats answer the stick sooner. Aircraft are unchanged |
| Minimap | Large | one and a half times as wide and high, clear of the Dynamic Island; or original |
| Light columns over pickups | on | a column of light over crates that are not collected yet |
| Red light columns on last targets | on | over what is left to destroy when a settlement needs three things or fewer |
| Picture | original aspect ratio | *Widescreen* shows more of the world left and right on the whole screen; *Stretched* pulls the original picture wide |
| Sharper picture | off | enlarges the picture with Apple's MetalFX |
| Performance stats | off | frame rate, load, memory and temperature |
| New shaders | wait until ready | or build while playing: no pause, but things can flash black or in wrong colours |

**For the game as it was,** set the grapple, tether, ammo, sprint, parachute, steering and both rows of light columns to *Off*, and the camera view and
the minimap to *Original*.

The tether follows the idea of the PC mod *Independent Tether*, and the steering was made knowing what *JC2-Vehicle-Improvements* does, both by
Neonalig. No code of either is here.

The grapple's values follow the PC mod *Increased Grapple Range Speed* 1.1. Its readme says that its author takes no credit for it,
because it only changes a few values, and names nobody. None of the mod's files is used or included here: the app changes five numbers
in memory, four to the mod's value and the range to a shorter one.

## Where the files are on the phone

Everything you need is in the app's own folder, which the Files app shows under *On My iPhone > Just Cause 2*:

| File | What it is |
|---|---|
| your `.iso` | the disc image; it may be in a folder up to two levels down |
| folders made by the runtime | the game's saves and the runtime's settings |
| `just-cause-2.log` | a readable log; `just-cause-2.old.log` is the run before |
| `For support` | a copy of the graphics store. It holds shader code of the game: **do not post it** |

Deleting the app deletes all of them, the image and the saves included.

## What works, and what is untested

**On an iPhone** (one phone: A19 Pro chip, iOS 27, an Xbox Wireless Controller), played with builds made from the same port
code as this kit:

- start to the title screen, the opening, the first objective and what follows, big fights, driving; one session of 56 minutes without a
  crash. That was an earlier version, from before the gameplay changes were added
- memory use stayed at about 1.35 GB, and iOS reported at most its second lowest heat level
- the version this kit is made from (build 10, 2026-12-30): its player reports that it works great, with the large minimap. How long it was
  played and which missions were not written down. An earlier version crashed when the controller's rumble failed, another once in the wide
  picture. The first is fixed; the cause of the second was never found, but a guard was added (`shader_guard.cpp`) and it has not been reported since

**The app made by this kit has not been built.** The builds above were made on an Intel Mac from the same port code, with another bundle
identifier and our own build script; the app's own code differs in comments, the wording of a log line,
an unused function that was left out, and how the prepared pipelines are found. `build_ipa.sh`, the bundle identifier and the build without prepared pipelines are new in the kit.
Checked on Linux, from a copy of the kit: steps 2 and 3 B, which gave the same code, function for function (76,275 of them), as the one our app
is made of; and the tests in `tests/run.sh`. All of this port's own files for the Linux test build compile. With the kit's first version, and not again: the download and checksum of the iOS
runtime package, and the CMake configuration of the iPhone app with stand-ins for Apple's tools.
Not run for this: `docker build`, the download of the Linux SDK, and anything in step 4 that needs Xcode.

Tested on Linux only (the same translated program with ReXGlue's Vulkan renderer, worked by a scripted controller): the opening film
and the load after the first skydive, a street of the capital in which whole cars drive by, the frame limiter, and the grapple's reach and
speed in the first mission.

Not tested anywhere, as far as we know:

- most of the game: later missions, long free play, the end
- the grapple while falling, and what the gameplay changes do to missions later on
- step 3 A (translating on a Mac), other Xcode versions, other iPhones and controllers, iPads. The app does not install below iOS 26

## Known problems

- **Short freezes when something new appears,** most in the first hour and in big fights. The phone has to build a graphics pipeline the
  first time each kind of thing is drawn, which takes 15 to 30 milliseconds each, often dozens at once. What was built is kept, so it
  gets better: in the long session the freezes became rare after about 40 minutes. *New shaders: Build while playing* avoids the wait but can show wrong
  colours for a moment. For developers there is a tool to prepare pipelines beforehand, see `tools/pipeline_seed`.
- While driving, an earlier version dropped to about 28 frames a second. This one reads the controller later and draws less that cannot be seen; the
  frame rate has not been measured again.
- **A person on a tether comes loose** about five seconds after being tied. That is the game's own rule.
- With a tether between two things, the D-pad's weapon change happens when you let go, not when you press.
- The game runs at 30 frames a second. That is its own limit. A mode with 60 is not planned.
- **Sound effects were reported missing in cutscenes** with the first version. The cause is not known, and nothing was changed for it.
- The loading screen was black behind its text in the first version, and on Linux. Whether the original is like that is not known.
- In *Widescreen*, the view through a sniper scope and a mission's timers have not been looked at.
- On Linux one start in seven stood still before the opening film. It has not been reported from the phone.
- The long grapple can carry you out of a mission's area, which fails the mission by the game's own rule. Turn it off there.
- There is no Xbox Live: expect the game's online functions not to work.
- iOS can empty the app's caches and an iOS update makes them useless. The start then takes longer once, behind a cover with a counter.
- With a free Apple ID the app stops after 7 days and has to be signed again.

## Reporting a problem

Open an issue in this repository. Say which step failed and the exact message, or for a problem in the game: your iPhone model, iOS
version and controller, where in the game it happened, which settings were on, and attach `just-cause-2.log` from the app's folder.
**Never post game files, the disc image, the `local` folder, the `For support` folder or the app, and do not ask for them.**

## Common errors

| You see | What to do |
|---|---|
| `FAIL not the disc of Just Cause 2: media_id is ...` | Another edition of the game. The kit works with media ID 57290BAA only. |
| `FAIL ... lies beyond the end of the image` | The image is not complete. Copy it again. |
| `FAIL no Xbox 360 game partition found` | Not a plain disc image. Packed or converted formats do not work. |
| `the iOS runtime package could not be fetched` | No connection, or its author has removed the file. We do not have a copy to give; see [The iOS runtime](#the-ios-runtime). |
| `is not the expected file` | A download is damaged or is another version. Delete it and fetch it again. |
| `the SDK's code generator runs on Apple Silicon only` | Use step 3 B. |
| `'ninja' is missing` | `brew install cmake ninja` |
| `No starting set of pipelines in ...` | Not an error. See the first of the [known problems](#known-problems). |
| `package_ipa: ... must not be in the app` | Game data got into the bundle. Delete `build` and run the script again. |
| The app says the image is a different edition, or incomplete | Same as step 2; wait until the copy to the phone has finished. |
| The app shows *The game stopped* | Report it with `just-cause-2.log`. |

## For developers

- `jc2_manifest.toml`: what the code generator is told about the two program files. The addresses in all files belong to the
  `default.xex` named in `disc-manifest.json`.
- `game_fixes.cpp`: waits that now pause, a load that never ended, cars without bodies, the logos, the picture in one piece.
  `frame_pacing.cpp`: an even 30 pictures a second, and when the controller is read. `wide_mod.cpp`: the wide picture. `forest_draws.cpp`, `small_draws.cpp`:
  leave out what cannot be seen. `shader_guard.cpp`: checks shaders before the driver gets them. `grapple_mod.cpp`, `tether_mod.cpp`, `ammo_mod.cpp`,
  `steer_mod.cpp`, `view_mod.cpp`, `speed_mod.cpp`, `minimap_mod.cpp`, `pickup_mod.cpp`, `target_mod.cpp`: the gameplay changes. `load_log.cpp`: what a long loading screen waits for, in the log.
- `ios-app`: the app (start screen, settings over the game, controller, rumble, sound driver, graphics store, pause in the background).
  `ios-cpu`: compiles the translated program. `tools/package_ipa.py`: checks and packs the bundle.
- `linux-app`: a test build for Linux. After step 3 B: `linux-app/build.sh 4`, then `linux-app/run.sh /path/to/JustCause2.iso` starts
  it in a container on a virtual display (it expects a GPU at `/dev/dri/renderD128`); `run.sh` and `input_script.cpp` describe the
  scripted controller, and `linux-app/shot.sh name` saves a screenshot.
- `tests/run.sh <SDK include folder>`: the controller test and the graphics store test, on any computer. `CXX=g++` works, and in the
  container it has to be `CXX=g++-13`. `tests/rumble` is for a Mac; its first lines say how.
- `tools/pipeline_seed`: how the set of prepared pipelines was made. It needs a changed runtime and play recorded on Linux, and
  what it makes is game data that must stay with you.
- What the app expects from an iOS runtime, if you build your own: the ReXGlue 0.13.1 libraries as `.dylib` files built with
  `REX_PHYSICAL_OFFSET_IN_CODE=1` (`librexbase`, `librexppc`, `librexapp`, `librexkernel`, `librexxam`, `librexxbdm`,
  `librexfilesystem`, `librexhid`, `librexapu`, `librexui`, `librexgpu`, `librexapu-sdl3`, `librexhid-sdl3`, `librexui-sdl3`,
  `librexgpu-xenos-vulkan`) and `libSDL3.0.dylib`; headers in which `rex::NativeWindow::Type` has a member `kUIKit` whose window is a
  `UIWindow*`; and a graphics driver `librexgpu-xenos-metal.dylib` that the runtime loads for `--gpu.driver=metal`. Without that file
  the app falls back to `--gpu.driver=vulkan`. The driver's optional functions are looked up by name in `ios-app/gpu_hold.mm`,
  `ios-app/overlay_view.mm` and `ios-app/metal_options.h`; `ios-app/CMakeLists.txt` and `tools/package_ipa.py` list the files.

## Licence and credits

MIT for **our own work** in this repository, see [LICENSE](LICENSE). Not covered: anything in our files that is ibuhs's (see
[Credit to ibuhs](#credit-to-ibuhs-and-what-has-no-licence)), `ios-app/xxhash.h`, the parts of `tools/pipeline_seed` that follow XeniOS
and ReXGlue, the licence texts of others in `third-party`, the game, and everything the build downloads. Where every part comes from is in
[PROVENANCE.md](PROVENANCE.md).

- [ibuhs](https://github.com/ibuhs): the iOS runtime package, and the iPhone ports this one learned from
- [ReXGlue](https://github.com/rexglue/rexglue-sdk) 0.13.1 translates the game's program and is the runtime it runs on. ReXGlue is
  derived from [Xenia](https://xenia.jp)
- [XeniOS](https://github.com/xenios-jp/XeniOS) is where the Metal renderer comes from
- [xxHash](https://github.com/Cyan4973/xxHash) by Yann Collet
- [SDL](https://libsdl.org) 3
- The PC mod *Increased Grapple Range Speed*, for the grapple's values
- Neonalig, whose PC mods *Independent Tether* and *JC2-Vehicle-Improvements* gave the ideas for the tether and the steering
- *Just Cause 2* is by Avalanche Studios, published by Eidos Interactive and Square Enix
