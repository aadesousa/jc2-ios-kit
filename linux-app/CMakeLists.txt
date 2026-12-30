# Linux test program for the Jc2 port. stage.py puts this file at the top of local/, which is the
# source tree; linux-app/build.sh configures and builds it in a container.
cmake_minimum_required(VERSION 3.25)
project(jc2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(rexglue 0.13.1 REQUIRED CONFIG)
rexglue_project(jc2 OUTPUT_DIR generated/default)

# jc2_register.cpp is left out. It is one function with a call for each of about 73,000
# translated functions, which takes a compiler very long, and nothing calls it: the runtime fills
# its function table from the list in jc2_init.cpp (kPPCFuncMappings). Nothing
# imports functions from default.xex by address; the game finds PathEngine.dll's one entry by name.
list(FILTER REXGLUE_ENTRYPOINT_GENERATED_SOURCES EXCLUDE REGEX "/jc2_register\\.cpp$")

add_executable(
  jc2 src/main.cpp src/game_fixes.cpp src/input_script.cpp src/test_stats.cpp src/latency_probe.cpp
  src/load_log.cpp src/frame_pacing.cpp src/grapple_mod.cpp src/ammo_mod.cpp
  src/view_mod.cpp src/speed_mod.cpp src/steer_mod.cpp src/pickup_mod.cpp src/tether_mod.cpp src/wide_mod.cpp
  src/minimap_mod.cpp
  src/target_mod.cpp src/shader_guard.cpp
  src/forest_draws.cpp src/small_draws.cpp
)
rexglue_setup_target(jc2)

# input_script.cpp talks to SDL itself. It has to be the copy the runtime's modules load.
target_link_libraries(jc2 PRIVATE SDL3::SDL3-shared)
