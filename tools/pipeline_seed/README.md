# The starting set of Metal pipelines

**Optional, and for developers.** The kit has no set and the app does not need one: without it a pipeline is built
when it is first needed, which makes play stutter until most have been seen once. A set is made from
the game's own shaders, so it is game data: it stays on your computer, like the translated game, and must
never be published. Making one takes a changed ReXGlue runtime, a build of XeniOS's sources and a file from the
disc's archives (`Shaders_F.shader_bundle`), which this kit has no tool to take out. The steps are described as they were done
for this port; they were not tried again from this kit.

The graphics driver builds a pipeline the first time a combination of shaders and drawing state is
used, and the draw waits for it (`ios-app/metal_options.h` says why it must): about 20 to 30 ms each,
often dozens in one moment. What it has built it keeps in `Library/Caches/rexgpu-xenos-metal/shaders` of
the app and rebuilds at the next start, behind a cover with a progress line. This tool makes a store for the very first
start, so that play does not have to fill it.

A pipeline is looked up by its complete description, so one made here is of use only if every byte
is right. Wrong ones are never drawn with; they only cost time at the first start.

1. `record_draws.patch` adds a recorder to the Linux runtime's Vulkan driver (ReXGlue 0.13.1,
   `src/gpu/xenos/vulkan/command_processor.cpp`): with `JC2_RECORD_DRAWS=FILE` every new combination
   is appended to the file. Play with it.
2. `pipeline_seed` (C++, Linux) turns the draws into the Metal driver's descriptions. It is built
   from the driver's own sources, XeniOS at commit 0761cac; `CMakeLists.txt` says how.
3. `make_seed.py` runs it, and adds what was not played: the disc names all of the game's shaders, so
   the variants of a material that was seen can be made up (`game_shaders.py`, `make_seed.py`).

    python3 make_seed.py --bundle Shaders_F.shader_bundle --tool BUILD/pipeline_seed --out local/seed \
      --stores 'RUNS/**/534307E7.xsh' --draws 'RUNS/**/draws*.bin' --phone-logs LOG... --check

`main.cpp` completes the draws first: every vertex stream a shader reads gets the byte order that all
of the game's have, and a vehicle's body is taken with and without dents.

It needs the Python package xxhash. `Shaders_F.shader_bundle` comes out of the disc's archives.

`seed.xsh` holds shader code of the game: it goes into your own app and never into git
(`build_ipa.sh` takes the set from `local/seed` if there is one). The app
adds it to the driver's store when it starts (`ios-app/pipeline_store.h`).

The best source is a phone's own store. The app copies it at every start to "For support" in its
folder in the Files app, and once, from before this set was added, to "before the starting set" in
there: that one holds only what the phone drew. `534307E7.xsh` can go straight to `--stores`, and the descriptions in
`534307E7.metal.xpso` next to it are the truth that this tool's can be compared with.
