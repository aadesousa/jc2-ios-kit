// Parts of the driver that its shader analysis links against and that the seed tool replaces.
#include <cstdio>
#include <cstdlib>
#include <utility>

#include "xenia/base/cvar.h"
#include "xenia/base/logging.h"
#include "xenia/base/memory.h"

// Defined in the driver's command processor.
DEFINE_bool(occlusion_query_viz, true, "", "GPU");
DEFINE_bool(occlusion_query_full_counters, false, "", "GPU");

namespace xe {

void AssertFailed(const char* text, const char* file, int line) {
  std::fprintf(stderr, "%s:%d: %s\n", file, line, text);
  std::abort();
}

void copy_and_swap_32_aligned(void* to, const void* from, size_t count) {
  copy_and_swap_32_unaligned(to, from, count);
}

void copy_and_swap_32_unaligned(void* to, const void* from, size_t count) {
  for (size_t i = 0; i < count; ++i) {
    static_cast<uint32_t*>(to)[i] = __builtin_bswap32(static_cast<const uint32_t*>(from)[i]);
  }
}

namespace logging {
bool ShouldLog(LogLevel, uint32_t) { return false; }
namespace internal {
std::pair<char*, size_t> GetThreadBuffer() {
  static thread_local char buffer[4096];
  return {buffer, sizeof(buffer)};
}
void AppendLogLine(LogLevel, const char, size_t) {}
}  // namespace internal
}  // namespace logging
}  // namespace xe
