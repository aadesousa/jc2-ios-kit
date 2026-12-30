# Just Cause 2 as an iPhone app bundle, build/jc2.app.
#
#   cmake -S ios-app -B build -G Ninja -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT=iphoneos \
#     -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=26.0 -DCMAKE_BUILD_TYPE=Release \
#     -DREXGLUE_SDK=... -DREXGLUE_IOS_SOURCE=... -DJC2_METAL_DRIVER=... -DJC2_RUNTIME_LICENSES=...
#
# Targets: jc2_app (the port's own code; quick, build it first), jc2_remoteio (the audio
# driver), jc2_ios_cpu and jc2_pathengine_cpu (the translated game; long), jc2_pathengine (the
# game's second executable, as a library) and jc2 (the bundle).
cmake_minimum_required(VERSION 3.25)

set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
project(jc2 LANGUAGES CXX OBJCXX)

set(REXGLUE_SDK "" CACHE PATH "The unpacked ReXGlue 0.13.1 SDK for the Mac (folder mac-arm64)")
set(REXGLUE_IOS_SOURCE "" CACHE PATH "rexglue-source of the iOS runtime package")
set(JC2_METAL_DRIVER "" CACHE FILEPATH "librexgpu-xenos-metal.dylib of the iOS runtime package")
set(JC2_RUNTIME_LICENSES "" CACHE PATH "licenses folder of the iOS runtime package")
# Optional: a folder with seed.xsh and seed.xpso, made by tools/pipeline_seed. They are game data and are
# never committed, like the translated game. Without them the app builds every pipeline when it is
# first needed.
set(JC2_SHADER_SEED "${CMAKE_CURRENT_SOURCE_DIR}/../local/seed"
    CACHE PATH "The starting set of shaders and pipelines (optional)"
)
# Saved games belong to the identifier: a build with another one starts without them.
set(JC2_BUNDLE_IDENTIFIER "io.github.aadesousa.justcause2"
    CACHE STRING "Bundle identifier of the app"
)

set(jc2_runtime_libraries "${REXGLUE_IOS_SOURCE}/out/ios-arm64")
foreach (
  needed IN
  ITEMS "REXGLUE_SDK|${REXGLUE_SDK}/include/rex/ppc/context.h"
        "REXGLUE_IOS_SOURCE|${jc2_runtime_libraries}/librexbase.dylib"
        "REXGLUE_IOS_SOURCE|${REXGLUE_IOS_SOURCE}/thirdparty/sdl3/include/SDL3/SDL_main.h"
        "JC2_METAL_DRIVER|${JC2_METAL_DRIVER}"
        "JC2_RUNTIME_LICENSES|${JC2_RUNTIME_LICENSES}/LICENSE"
)
  string(REPLACE "|" ";" needed "${needed}")
  list(GET needed 0 variable)
  list(GET needed 1 file)
  if (NOT EXISTS "${file}" OR IS_DIRECTORY "${file}")
    message(FATAL_ERROR "${variable} is not set or wrong: there is no file '${file}'")
  endif ()
endforeach ()

set(jc2_seed_files "${JC2_SHADER_SEED}/seed.xsh" "${JC2_SHADER_SEED}/seed.xpso")
set(jc2_copy_seed "")
if (EXISTS "${JC2_SHADER_SEED}/seed.xsh" AND EXISTS "${JC2_SHADER_SEED}/seed.xpso")
  set(jc2_copy_seed COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_CONTENT_DIR:jc2>/Shaders"
                    COMMAND ${CMAKE_COMMAND} -E copy ${jc2_seed_files}
                            "$<TARGET_BUNDLE_CONTENT_DIR:jc2>/Shaders"
  )
else ()
  message(STATUS "No starting set of pipelines in '${JC2_SHADER_SEED}': the app is built without one")
  set(jc2_seed_files "")
endif ()

# The translated game: targets jc2_ios_cpu and jc2_pathengine_cpu, and JC2_GENERATED_DIR.
add_subdirectory(../ios-cpu ios-cpu)

# Libraries of the runtime that the program uses symbols of ...
set(jc2_linked rexbase rexppc rexapp rexkernel rexxam rexxbdm SDL3.0 rexgpu-xenos-vulkan)
# ... and those the runtime opens by name when it starts. All of them go into the bundle.
set(jc2_opened_by_name rexfilesystem rexhid rexapu rexui rexgpu rexapu-sdl3 rexhid-sdl3
                         rexui-sdl3
)
set(jc2_link_files "")
set(jc2_bundled_libraries "${JC2_METAL_DRIVER}")
foreach (name IN LISTS jc2_linked jc2_opened_by_name)
  set(file "${jc2_runtime_libraries}/lib${name}.dylib")
  if (NOT EXISTS "${file}")
    message(FATAL_ERROR "The runtime package lacks ${file}")
  endif ()
  list(APPEND jc2_bundled_libraries "${file}")
  if (name IN_LIST jc2_linked)
    list(APPEND jc2_link_files "${file}")
  endif ()
endforeach ()

# What ReXGlue's headers need from every file that includes them here. The runtime package's
# headers come before the SDK's: its native_window.h knows the UIKit window.
function (jc2_uses_rexglue target)
  set_target_properties(
    ${target}
    PROPERTIES CXX_STANDARD 23
               CXX_STANDARD_REQUIRED ON
               CXX_EXTENSIONS OFF
               OBJCXX_STANDARD 23
               OBJCXX_STANDARD_REQUIRED ON
               OBJCXX_EXTENSIONS OFF
  )
  target_include_directories(
    ${target} SYSTEM PRIVATE "${REXGLUE_IOS_SOURCE}/include" "${REXGLUE_SDK}/include"
  )
  target_compile_definitions(${target} PRIVATE REX_PHYSICAL_OFFSET_IN_CODE=1)
  target_compile_options(
    ${target} PRIVATE -Wall -Wextra -fexperimental-library -fno-char8_t
                      $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>
  )
endfunction ()

# The port's own code, apart from the bundle so that it compiles (and fails) in a minute.
add_library(
  jc2_app OBJECT
  main.mm
  start_screen.mm
  overlay_view.mm
  menu_list.mm
  picture.mm
  controllers.mm
  vibration.mm
  gpu_hold.mm
  disc_check.cpp
  pipeline_store.cpp
  ../game_fixes.cpp
  ../load_log.cpp
  ../frame_pacing.cpp
  ../grapple_mod.cpp
  ../ammo_mod.cpp
  ../view_mod.cpp
  ../speed_mod.cpp
  ../steer_mod.cpp
  ../tether_mod.cpp
  ../target_mod.cpp
  ../pickup_mod.cpp
  ../wide_mod.cpp
  ../minimap_mod.cpp
  ../shader_guard.cpp
  ../forest_draws.cpp
  ../small_draws.cpp
)
jc2_uses_rexglue(jc2_app)
target_include_directories(
  jc2_app PRIVATE "${JC2_GENERATED_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/.."
                    "${REXGLUE_IOS_SOURCE}/thirdparty/sdl3/include"
)

# The audio driver, a library of its own that the runtime opens by name.
add_library(jc2_remoteio SHARED remoteio.mm)
jc2_uses_rexglue(jc2_remoteio)
set_target_properties(
  jc2_remoteio
  PROPERTIES OUTPUT_NAME rexapu-remoteio
             CXX_VISIBILITY_PRESET hidden
             OBJCXX_VISIBILITY_PRESET hidden
             BUILD_WITH_INSTALL_RPATH ON
             INSTALL_RPATH "@loader_path"
)
target_link_options(jc2_remoteio PRIVATE -fexperimental-library)
target_link_libraries(
  jc2_remoteio PRIVATE "${jc2_runtime_libraries}/librexbase.dylib" objc
                         "-framework Foundation" "-framework AVFoundation" "-framework AudioToolbox"
)

# PathEngine.dll, the library the game loads by name while it runs. The runtime then opens
# libjc2_PathEngine.dylib (the name is in the generated module_registry.cpp) in Frameworks, where
# it also finds its own drivers.
add_library(jc2_pathengine SHARED $<TARGET_OBJECTS:jc2_pathengine_cpu>)
set_target_properties(
  jc2_pathengine
  PROPERTIES LINKER_LANGUAGE CXX
             OUTPUT_NAME jc2_PathEngine
             BUILD_WITH_INSTALL_RPATH ON
             INSTALL_NAME_DIR "@rpath"
             INSTALL_RPATH "@loader_path"
)
target_link_options(jc2_pathengine PRIVATE -fexperimental-library)
target_link_libraries(jc2_pathengine PRIVATE ${jc2_link_files})

# The bundle.
add_executable(jc2 MACOSX_BUNDLE $<TARGET_OBJECTS:jc2_app> $<TARGET_OBJECTS:jc2_ios_cpu>)
set_target_properties(
  jc2
  PROPERTIES LINKER_LANGUAGE CXX
             MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
             MACOSX_BUNDLE_GUI_IDENTIFIER "${JC2_BUNDLE_IDENTIFIER}"
             BUILD_WITH_INSTALL_RPATH ON
             INSTALL_RPATH "@executable_path/Frameworks"
)
target_link_options(jc2 PRIVATE -fexperimental-library)
target_link_libraries(
  jc2
  PRIVATE ${jc2_link_files}
          objc
          "-framework Foundation"
          "-framework UIKit"
          "-framework CoreGraphics"
          "-framework QuartzCore"
          "-framework GameController"
          "-framework CoreHaptics"
)
add_dependencies(jc2 jc2_remoteio jc2_pathengine)

# What the bundle holds besides the program. The steps run after every link; listing the inputs
# as link dependencies makes a change to any of them link, and so copy, again.
file(GLOB jc2_icons CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/icons/*.png")
file(GLOB_RECURSE jc2_license_files CONFIGURE_DEPENDS "${JC2_RUNTIME_LICENSES}/*"
     "${CMAKE_CURRENT_SOURCE_DIR}/../third-party/*"
)
set_property(
  TARGET jc2
  APPEND
  PROPERTY LINK_DEPENDS ${jc2_bundled_libraries} $<TARGET_FILE:jc2_remoteio>
           $<TARGET_FILE:jc2_pathengine> ${jc2_icons}
           ${jc2_license_files} ${jc2_seed_files}
)
set_property(
  DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Info.plist.in"
)
set(jc2_bundle "$<TARGET_BUNDLE_CONTENT_DIR:jc2>")
add_custom_command(
  TARGET jc2
  POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E rm -rf "${jc2_bundle}/Frameworks" "${jc2_bundle}/Licenses"
          "${jc2_bundle}/Shaders"
  COMMAND ${CMAKE_COMMAND} -E make_directory "${jc2_bundle}/Frameworks"
  COMMAND ${CMAKE_COMMAND} -E copy ${jc2_bundled_libraries} $<TARGET_FILE:jc2_remoteio>
          $<TARGET_FILE:jc2_pathengine>
          "${jc2_bundle}/Frameworks"
  COMMAND ${CMAKE_COMMAND} -E copy ${jc2_icons} "${jc2_bundle}"
  ${jc2_copy_seed}
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${JC2_RUNTIME_LICENSES}" "${jc2_bundle}/Licenses"
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/../third-party"
          "${jc2_bundle}/Licenses"
  COMMENT "Filling jc2.app: libraries, icons, licences"
  VERBATIM
)
