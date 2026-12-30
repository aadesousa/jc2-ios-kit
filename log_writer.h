// Output of load_log.cpp: whole lines on stderr, which the iPhone app keeps in just-cause-2.log.
// Every topic has a size it cannot exceed. Off unless JC2_LOADLOG=1 is in the environment.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>

namespace jc2::log {

inline bool Wanted() {
  static const bool wanted = [] {
    const char* set = std::getenv("JC2_LOADLOG");
    return set && *set == '1';
  }();
  return wanted;
}

// Seconds since the first line.
inline double Now() {
  static const auto start = std::chrono::steady_clock::now();
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

class Topic {
 public:
  constexpr Topic(const char* name, size_t limit) : name_(name), limit_(limit) {}

  [[gnu::format(printf, 2, 3)]] void Line(const char* format, ...) {
    if (written_.load(std::memory_order_relaxed) > limit_) {
      return;
    }
    char text[700];
    const int head = std::snprintf(text, sizeof(text), "%s %.2f ", name_, Now());
    va_list arguments;
    va_start(arguments, format);
    const int body = std::vsnprintf(text + head, sizeof(text) - head - 1, format, arguments);
    va_end(arguments);
    size_t length = head + (body < 0 ? 0 : body);
    if (length > sizeof(text) - 2) {
      length = sizeof(text) - 2;
    }
    text[length++] = '\n';
    std::fwrite(text, 1, length, stderr);
    const size_t before = written_.fetch_add(length, std::memory_order_relaxed);
    if (before <= limit_ && before + length > limit_) {
      std::fprintf(stderr, "%s: size limit reached, no more lines of this kind\n", name_);
    }
  }

 private:
  const char* name_;
  size_t limit_;
  std::atomic<size_t> written_{0};
};

}  // namespace jc2::log
