// Keeps the log readable when the graphics driver repeats itself: in busy scenes it reports every
// refused draw with two lines, which can make up nearly all of a log. The first of each kind are kept,
// later ones are only counted. The driver's line on GPU waits, one for each picture, is added up.
#pragma once

#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>

namespace log_filter {

// How many stored pipelines the app left for the driver, and whether the driver has said how many
// it found. Its line "Loaded N pipeline descriptions" is answered in the log.
inline std::atomic<long> g_pipelines_expected{-1};
inline std::atomic<bool> g_pipelines_reported{false};
// How often the driver has saved compiled pipelines since the start.
inline std::atomic<unsigned> g_compiled_saves{0};

class Filter {
 public:
  explicit Filter(int file) : file_(file) {}

  // Takes any piece of text. Text goes on to the file as soon as its line is complete.
  void Write(std::string_view text) {
    std::lock_guard lock(mutex_);
    std::string out;
    while (!text.empty()) {
      const size_t end = text.find('\n');
      if (end == text.npos) {
        line_ += text;
        if (line_.size() > 8192) {
          out += std::exchange(line_, {});
        }
        break;
      }
      line_ += text.substr(0, end + 1);
      text.remove_prefix(end + 1);
      if (Keep()) {
        out += line_;
        out += CheckPipelines();
      }
      line_.clear();
    }
    if (!out.empty()) {
      Put(out);
    }
  }

 private:
  using Clock = std::chrono::steady_clock;
  static constexpr unsigned kKept = 20;
  static constexpr unsigned kPictures = 300;    // in one summary of GPU waits
  static constexpr double kSlowPicture = 50;    // milliseconds; such a picture keeps its own line,
  static constexpr unsigned kSlowKept = 5;      // but not more than this many between two summaries
  static constexpr Clock::duration kCountEvery = std::chrono::seconds(60);

  bool Keep() {
    const std::string_view line = line_;
    if (line.find("Metal pipeline archive: saved") != line.npos) {
      ++g_compiled_saves;
    }
    if (line.find(" ms waiting for the GPU") != line.npos) {
      return KeepGpuWaits();
    }
    const bool repeats = line.ends_with(": Failed in backend\n") ||
                         (line.find("Vertex fetch constant") != line.npos && line.ends_with("is invalid.\n"));
    if (!repeats || ++seen_ <= 2 * kKept) {
      return true;
    }
    ++left_out_;
    if (const auto now = Clock::now(); now - counted_ >= kCountEvery) {
      counted_ = now;
      char text[120];
      const int length = std::snprintf(text, sizeof(text),
                                       "App: %u more lines on refused draws (invalid vertex fetch constant) left out\n",
                                       left_out_);
      left_out_ = 0;
      Put({text, size_t(length)});
    }
    return false;
  }

  // "Metal: frame 7: 33.31 ms, 1.20 ms waiting for the GPU uniforms=1.20ms/3; 9 command buffer(s) ..."
  bool KeepGpuWaits() {
    double picture = 0, waited = 0;
    const size_t at = line_.find("Metal: frame ");
    if (at == line_.npos || std::sscanf(line_.c_str() + at, "Metal: frame %*u: %lf ms, %lf ms", &picture, &waited) != 2) {
      return true;
    }
    size_t word = line_.find("the GPU", at) + 7;
    const size_t end = line_.find(';', word);
    while (word < end && line_[word] == ' ') {
      const size_t equals = line_.find('=', ++word);
      double part = 0;
      unsigned times = 0;
      if (equals >= end || std::sscanf(line_.c_str() + equals, "=%lfms/%u", &part, &times) != 2) {
        break;
      }
      Waits& waits = waits_[line_.substr(word, equals - word)];
      waits.milliseconds += part;
      waits.times += times;
      word = line_.find_first_of(" ;", equals);
    }
    waited_ += waited;
    most_waited_ = std::max(most_waited_, waited);
    const bool keep = picture >= kSlowPicture && ++slow_ <= kSlowKept;
    if (++pictures_ == kPictures) {
      char text[160];
      std::snprintf(text, sizeof(text), "App: GPU waits of %u pictures: %.0f ms, at most %.1f in one, %u pictures over %.0f ms;",
                    kPictures, waited_, most_waited_, slow_, kSlowPicture);
      std::string summary = text;
      for (const auto& [reason, waits] : waits_) {
        std::snprintf(text, sizeof(text), " %.40s %.0f ms/%u", reason.c_str(), waits.milliseconds, waits.times);
        summary += text;
      }
      Put(summary + "\n");
      waits_.clear();
      waited_ = most_waited_ = 0;
      pictures_ = slow_ = 0;
    }
    return keep;
  }

  std::string CheckPipelines() const {
    const size_t at = line_.find("Loaded ");
    const long expected = g_pipelines_expected;
    long found = 0;
    int end = 0;
    if (at == line_.npos || expected < 0 ||
        std::sscanf(line_.c_str() + at, "Loaded %ld pipeline descriptions%n", &found, &end) != 1 || !end) {
      return {};
    }
    g_pipelines_reported = true;
    char text[200];
    const int length = std::snprintf(
        text, sizeof(text),
        found < expected
            ? "App: WARNING: the driver found only %ld stored pipelines, the app had left %ld; wrong folder or bad entries\n"
            : "App: shader store: the driver found %ld pipelines, the app had left %ld, good\n",
        found, expected);
    return {text, size_t(length)};
  }

  void Put(std::string_view text) {
    while (!text.empty()) {
      const ssize_t written = write(file_, text.data(), text.size());
      if (written <= 0) {
        return;
      }
      text.remove_prefix(written);
    }
  }

  const int file_;
  std::mutex mutex_;
  std::string line_;
  unsigned seen_ = 0, left_out_ = 0;
  struct Waits {
    double milliseconds = 0;
    unsigned times = 0;
  };
  std::map<std::string, Waits> waits_;
  double waited_ = 0, most_waited_ = 0;
  unsigned pictures_ = 0, slow_ = 0;
  Clock::time_point counted_ = Clock::now();
};

// Puts the filter between stdout and stderr and their files. What writes to the file descriptors
// directly, like the system's own crash messages, is not affected. Call before the first output.
inline void Install() {
  const auto open = [](int file) {
    FILE* stream = funopen(
        new Filter(file), nullptr,
        [](void* filter, const char* text, int length) {
          static_cast<Filter*>(filter)->Write({text, size_t(length)});
          return length;
        },
        nullptr, nullptr);
    if (stream) {
      setvbuf(stream, nullptr, _IOLBF, 0);
    }
    return stream;
  };
  if (FILE* stream = open(STDOUT_FILENO)) {
    stdout = stream;
  }
  if (FILE* stream = open(STDERR_FILENO)) {
    stderr = stream;
  }
}

}  // namespace log_filter
