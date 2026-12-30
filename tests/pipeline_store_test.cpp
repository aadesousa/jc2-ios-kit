// Checks ios-app/pipeline_store.cpp on a store made here.
//   g++ -std=c++20 -fsanitize=address,undefined -Iios-app tests/pipeline_store_test.cpp ios-app/pipeline_store.cpp -o /tmp/t && /tmp/t
#include "pipeline_store.h"

#include <unistd.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>

#define XXH_INLINE_ALL
#include "xxhash.h"

namespace fs = std::filesystem;

#define CHECK(what)                                         \
  do {                                                      \
    if (!(what)) {                                          \
      std::printf("line %d: %s\n", __LINE__, #what);        \
      std::exit(1);                                         \
    }                                                       \
  } while (false)

namespace {

const std::string kShaderHeader("XESH\x20\x20\x12\x19", 8);
const std::string kPipelineHeader("XEPSPLTM\x20\x26\x11\x2F", 12);

template <typename T>
void Put(std::string& bytes, std::size_t at, T value) {
  std::memcpy(bytes.data() + at, &value, sizeof(value));
}

std::string Hashed(const std::string& body, const std::string& between = "") {
  std::string hash(8, 0);
  Put(hash, 0, XXH3_64bits(body.data(), body.size()));
  return hash + between + body;
}

std::string Shader(char fill, bool pixel, unsigned words) {
  std::string count(4, 0);
  Put(count, 0, std::uint32_t(words | (pixel ? 1u << 31 : 0)));
  return Hashed(std::string(words * 4, fill), count);
}

std::uint64_t HashOf(const std::string& entry) {
  std::uint64_t hash;
  std::memcpy(&hash, entry.data(), 8);
  return hash;
}

std::string Pipeline(std::uint64_t vertex, std::uint64_t pixel, std::uint32_t samples,
                     std::uint64_t modification, std::uint32_t mark = 0) {
  std::string body(964, 0);
  Put(body, 0, vertex);
  Put(body, 16, pixel);
  Put(body, 24, modification);
  Put(body, 72, mark);
  Put(body, 76, samples);
  return Hashed(body);
}

void Write(const fs::path& path, const std::string& bytes) {
  std::ofstream(path, std::ios::binary) << bytes;
}

std::string Read(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(file), {});
}

}  // namespace

int main() {
  const fs::path root = fs::temp_directory_path() / ("pipeline-store-" + std::to_string(::getpid()));
  const fs::path seed = root / "seed", store = root / "a/b/store";
  const fs::path shaders = store / "534307E7.xsh", pipelines = store / "534307E7.metal.xpso";
  fs::create_directories(seed);
  const std::string v = Shader('v', false, 9), p = Shader('p', true, 30), q = Shader('q', true, 6);
  const std::uint64_t vh = HashOf(v), ph = HashOf(p), qh = HashOf(q);
  const std::string one = Pipeline(vh, ph, 1, 0x700000003), general = Pipeline(vh, ph, 1, 3, 9);
  const std::string depth = Pipeline(vh, 0, 1, 0), orphan = Pipeline(vh, 77, 1, 0);

  // No starting set, no store: two empty files, no record.
  auto result = pipeline_store::Prepare(store, seed, true);
  CHECK(result.descriptions == 0 && !result.note.empty());
  CHECK(Read(shaders) == kShaderHeader && Read(pipelines) == kPipelineHeader);
  fs::remove_all(store);

  // First start: all of the set but the description without its shader.
  Write(seed / "seed.xsh", kShaderHeader + v + p);
  Write(seed / "seed.xpso", kPipelineHeader + one + general + depth + orphan);
  result = pipeline_store::Prepare(store, seed, true);
  CHECK(result.seeded == 3 && result.shaders_added == 2 && result.descriptions == 3);
  CHECK(Read(shaders) == kShaderHeader + v + p);
  CHECK(Read(pipelines) == kPipelineHeader + one + general + depth);
  pipeline_store::Built(store);
  // Nothing twice.
  result = pipeline_store::Prepare(store, seed, true);
  CHECK(result.seeded == 0 && result.single_sampled == 0 && result.descriptions == 3);
  CHECK(Read(pipelines) == kPipelineHeader + one + general + depth);

  // An older store with multisampling and a torn end.
  fs::remove_all(store);
  fs::create_directories(store);
  const std::string two = Pipeline(vh, ph, 2, 0x7000F0003), two_q = Pipeline(vh, qh, 2, 0xFFFF0001);
  const std::string two_depth = Pipeline(vh, 0, 2, 0xABCD0000);
  Write(shaders, kShaderHeader + v + q + "torn");
  Write(pipelines, kPipelineHeader + two + two_q + two_depth + "torn");
  result = pipeline_store::Prepare(store, seed, false);  // multisampling kept: nothing to add
  CHECK(result.single_sampled == 0 && result.seeded == 0 && result.descriptions == 3);
  result = pipeline_store::Prepare(store, seed, true);
  CHECK(result.single_sampled == 3 && result.seeded == 2);  // the copy of `two` is `one`
  const std::string grown = Read(pipelines);
  CHECK(grown == kPipelineHeader + two + two_q + two_depth + one + Pipeline(vh, qh, 1, 1) +
                     Pipeline(vh, 0, 1, 0xABCD0000) + general + depth);
  CHECK(Read(shaders) == kShaderHeader + v + q + p);

  // Two more starts without Built go on, the next one takes the set out.
  for (int i = 0; i < 2; ++i) {
    result = pipeline_store::Prepare(store, seed, true);
    CHECK(result.note.empty() && Read(pipelines) == grown);
  }
  result = pipeline_store::Prepare(store, seed, true);
  CHECK(!result.note.empty() && Read(shaders) == kShaderHeader + v + q);
  CHECK(result.descriptions == 6 && result.single_sampled == 3);
  // And it stays out.
  result = pipeline_store::Prepare(store, seed, true);
  CHECK(result.note.empty() && result.seeded == 0 && result.descriptions == 6);

  // iOS empties the caches folder: the store comes back from the safe copy, with its record.
  const fs::path safe = root / "library/safe", support = root / "documents/For support";
  CHECK(pipeline_store::DriverStore("/L/Caches") == "/L/Caches/rexgpu-xenos-metal/shaders/shareable");
  CHECK(!pipeline_store::Restore(store, safe));  // there is no copy yet
  CHECK(pipeline_store::Save(store, safe) && !pipeline_store::Save(store, safe));
  CHECK(!pipeline_store::Restore(store, safe));  // the store is not empty
  const std::string kept = Read(pipelines), kept_shaders = Read(shaders);
  fs::remove_all(root / "a");
  CHECK(!pipeline_store::Save(store, safe));  // an empty store never replaces the copy
  CHECK(pipeline_store::Restore(store, safe));
  CHECK(Read(pipelines) == kept && Read(shaders) == kept_shaders);
  result = pipeline_store::Prepare(store, seed, true);
  CHECK(result.before == 6 && result.descriptions == 6 && result.seeded == 0);  // the record came too

  // The files to send; one more copy from before the starting set. No copy of an unproven set.
  CHECK(pipeline_store::Export(store, support) && Read(support / "534307E7.metal.xpso") == kept);
  CHECK(!fs::exists(support / "before the starting set"));
  fs::remove_all(store);
  CHECK(!pipeline_store::Export(store, support));
  fs::create_directories(store);
  Write(shaders, kShaderHeader + v + q);
  Write(pipelines, kPipelineHeader + two_q);
  CHECK(pipeline_store::Export(store, support));
  result = pipeline_store::Prepare(store, seed, true);
  CHECK(result.before == 1 && result.seeded > 0 && !pipeline_store::Save(store, safe));
  CHECK(pipeline_store::Export(store, support) && Read(support / "534307E7.metal.xpso") == Read(pipelines));
  CHECK(Read(support / "before the starting set/534307E7.metal.xpso") == kPipelineHeader + two_q);
  pipeline_store::Built(store);
  CHECK(pipeline_store::Save(store, safe) && Read(safe / "534307E7.xsh") == Read(shaders));

  // Too many parts of compiled pipelines: the largest 40 stay. Up to 64 the driver keeps them itself.
  const fs::path parts = pipeline_store::DriverParts(root / "Caches");
  CHECK(pipeline_store::DriverParts("/L/Caches") ==
        "/L/Caches/rexgpu-xenos-metal/shaders/local/metal/534307E7/pipelines");
  CHECK(pipeline_store::TrimParts(parts).found == 0);  // no folder yet
  fs::create_directories(parts);
  const auto part = [&](int i) { return parts / (std::to_string(10000 + i) + ".metalarchive"); };
  Write(parts / "archive.id", "id");
  for (int i = 0; i < 64; ++i) {
    Write(part(i), std::string(i % 2 ? 1000 + i : 10 + i, 'x'));
  }
  CHECK(pipeline_store::TrimParts(parts).found == 64 && fs::exists(part(0)));
  Write(part(64), "x");
  const pipeline_store::Parts trimmed = pipeline_store::TrimParts(parts);
  CHECK(trimmed.found == 65 && trimmed.removed == 25);
  CHECK(!fs::exists(part(64)) && !fs::exists(part(0)) && fs::exists(part(1)) && fs::exists(part(62)));
  CHECK(fs::exists(parts / "archive.id") && pipeline_store::TrimParts(parts).found == 40);

  // Another version's files are started over, and a new set is added to a proven one.
  Write(shaders, "XESH....old");
  Write(pipelines, "XEPS........old");
  Write(seed / "seed.xpso", kPipelineHeader + one);
  result = pipeline_store::Prepare(store, seed, true);
  CHECK(result.seeded == 1 && result.shaders_added == 2);
  CHECK(Read(pipelines) == kPipelineHeader + one && Read(shaders) == kShaderHeader + v + p);

  fs::remove_all(root);
  std::printf("pipeline store: all checks passed\n");
}
