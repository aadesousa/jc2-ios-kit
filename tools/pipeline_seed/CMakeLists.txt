# pipeline_seed for Linux: the Metal driver's own shader analysis with metal_key.cpp on top.
#   cmake -S tools/pipeline_seed -B BUILD -G Ninja -DXENIOS=/path/to/XeniOS (commit 0761cac)
# XeniOS needs its submodules fmt, xxhash, glslang, SPIRV-Headers and Vulkan-Headers.
cmake_minimum_required(VERSION 3.25)
project(pipeline_seed LANGUAGES C CXX)
set(XENIOS "" CACHE PATH "XeniOS at commit 0761cac")
set(CMAKE_CXX_STANDARD 20)
add_compile_options(-w -fpermissive -mavx -ffunction-sections -fdata-sections)
add_compile_definitions(VULKAN_HPP_NO_TO_STRING NDEBUG)

set(gpu "${XENIOS}/src/xenia/gpu")
set(base "${XENIOS}/src/xenia/base")
set(glslang "${XENIOS}/third_party/glslang")
file(GLOB translator "${gpu}/spirv_*.cc" "${gpu}/shader_translator*.cc")
list(FILTER translator EXCLUDE REGEX "spirv_to_dxil")
add_library(
  xenia STATIC
  ${translator}
  "${gpu}/shader.cc" "${gpu}/ucode.cc" "${gpu}/xenos.cc" "${gpu}/draw_util.cc" "${gpu}/registers.cc"
  "${gpu}/register_file.cc" "${gpu}/gpu_flags.cc" "${gpu}/texture_cache.cc" "${gpu}/texture_util.cc"
  "${gpu}/texture_info.cc" "${gpu}/texture_info_formats.cc" "${gpu}/render_target_cache.cc"
  "${gpu}/shared_memory.cc"
  "${base}/string_buffer.cc" "${base}/arena.cc" "${base}/string.cc" "${base}/clock.cc"
  "${base}/clock_posix.cc" "${base}/clock_x64.cc" "${base}/filesystem.cc"
  "${base}/filesystem_posix.cc" "${base}/cvar.cc" "${base}/utf8.cc"
  "${glslang}/SPIRV/SpvBuilder.cpp" "${glslang}/SPIRV/SpvPostProcess.cpp"
  "${glslang}/SPIRV/Logger.cpp" "${glslang}/SPIRV/doc.cpp" "${glslang}/SPIRV/InReadableOrder.cpp"
  "${XENIOS}/third_party/fmt/src/format.cc" "${XENIOS}/third_party/xxhash/xxhash.c"
)
target_include_directories(
  xenia PUBLIC "${XENIOS}" "${XENIOS}/src" "${XENIOS}/third_party" "${glslang}"
               "${XENIOS}/third_party/fmt/include" "${XENIOS}/third_party/Vulkan-Headers/include"
               "${XENIOS}/third_party/SPIRV-Headers/include"
)
add_executable(pipeline_seed main.cpp metal_key.cpp stand_ins.cpp)
target_link_libraries(pipeline_seed PRIVATE xenia pthread)
target_link_options(pipeline_seed PRIVATE -Wl,--gc-sections)
