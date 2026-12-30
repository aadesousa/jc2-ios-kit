# The translated game code for an iPhone: default.xex as the object library jc2_ios_cpu and
# PathEngine.dll as the object library jc2_pathengine_cpu. Used by
# ../ios-app, and it also configures on its own to compile only this part.
cmake_minimum_required(VERSION 3.25)

# A device build cannot link and run CMake's test programs; a static library is enough for them.
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
project(jc2_ios_cpu LANGUAGES CXX)

set(REXGLUE_SDK "" CACHE PATH "The unpacked ReXGlue 0.13.1 SDK for the Mac (folder mac-arm64)")
set(JC2_GENERATED_DIR "${CMAKE_CURRENT_LIST_DIR}/../local/generated/default"
    CACHE PATH "Output of the code generator for default.xex"
)
set(JC2_PATHENGINE_DIR "${CMAKE_CURRENT_LIST_DIR}/../local/generated/pathengine"
    CACHE PATH "Output of the code generator for PathEngine.dll"
)

string(TOLOWER "${CMAKE_OSX_SYSROOT}" jc2_sysroot)
if (NOT CMAKE_SYSTEM_NAME STREQUAL "iOS" OR NOT jc2_sysroot MATCHES "iphoneos"
    OR NOT CMAKE_OSX_ARCHITECTURES STREQUAL "arm64"
)
  message(FATAL_ERROR "This builds for an iPhone only. Configure with -DCMAKE_SYSTEM_NAME=iOS "
                      "-DCMAKE_OSX_SYSROOT=iphoneos -DCMAKE_OSX_ARCHITECTURES=arm64."
  )
endif ()
if (NOT EXISTS "${REXGLUE_SDK}/include/rex/ppc/context.h")
  message(FATAL_ERROR "REXGLUE_SDK is not a ReXGlue SDK: '${REXGLUE_SDK}'")
endif ()
# Each folder's sources.cmake sets the same two variables, so the lists are taken one by one.
foreach (part IN ITEMS PATHENGINE GENERATED)
  set(folder "${JC2_${part}_DIR}")
  if (NOT EXISTS "${folder}/sources.cmake")
    message(FATAL_ERROR "No generated code in '${folder}'. Run the code generator "
                        "first (stage.py, then rexglue codegen in local/)."
    )
  endif ()
  unset(GENERATED_SOURCES)
  unset(GENERATED_PREFIX)
  include("${folder}/sources.cmake")
  if (NOT GENERATED_PREFIX STREQUAL "jc2" OR NOT GENERATED_SOURCES)
    message(FATAL_ERROR "'${folder}' does not hold the code of project jc2")
  endif ()
  set(jc2_${part}_sources ${GENERATED_SOURCES})
endforeach ()

# jc2_register.cpp is left out. It is one function with a call for each of about 73,000
# translated functions, which takes a compiler many minutes, and nothing calls it: the runtime
# fills its function table from the list in jc2_init.cpp (kPPCFuncMappings). PathEngine.dll's own
# jc2_register.cpp is small and stays: the runtime calls its two exported functions.
list(FILTER jc2_GENERATED_sources EXCLUDE REGEX "/jc2_register\\.cpp$")

# The SDK's own choice of options for generated code. It reads REXGLUE_RECOMP_OPTIMIZATION.
include("${REXGLUE_SDK}/lib/cmake/rexglue/rexglue_recomp_options.cmake")
rexglue_recomp_options(jc2_recomp_options jc2_recomp_optimized)

function (jc2_translated_code target folder)
  add_library(${target} OBJECT ${ARGN})
  set_target_properties(
    ${target}
    PROPERTIES CXX_STANDARD 23
               CXX_STANDARD_REQUIRED ON
               CXX_EXTENSIONS OFF
               POSITION_INDEPENDENT_CODE ON
  )
  target_include_directories(${target} PRIVATE "${REXGLUE_SDK}/include" "${folder}")
  # The runtime libraries for iOS were built with this, and the headers must agree with them.
  target_compile_definitions(${target} PRIVATE REX_PHYSICAL_OFFSET_IN_CODE=1)
  target_compile_options(
    ${target}
    PRIVATE ${jc2_recomp_options}
            -fexperimental-library
            -fno-char8_t
            # The generated code reads guest memory through casts.
            -fno-strict-aliasing
            # Without time stamps the precompiled header is the same file after every rebuild, so a
            # compile cache can reuse what was compiled with it.
            -Xclang
            -fno-pch-timestamp
  )
  target_precompile_headers(${target} PRIVATE "${folder}/jc2_pch.h")
endfunction ()

jc2_translated_code(jc2_ios_cpu "${JC2_GENERATED_DIR}" ${jc2_GENERATED_sources})
jc2_translated_code(jc2_pathengine_cpu "${JC2_PATHENGINE_DIR}" ${jc2_PATHENGINE_sources})
# Both executables have functions named after their addresses. Those of the library stay inside it.
set_target_properties(jc2_pathengine_cpu PROPERTIES CXX_VISIBILITY_PRESET hidden)
