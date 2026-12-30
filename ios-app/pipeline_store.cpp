#include "pipeline_store.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <optional>
#include <sstream>
#include <unordered_set>
#include <utility>
#include <vector>

#define XXH_INLINE_ALL
#include "xxhash.h"

namespace pipeline_store {
namespace {

namespace fs = std::filesystem;
using Bytes = std::vector<char>;

// The files' first bytes as the driver (XeniOS 0761cac) writes them.
constexpr unsigned char kShaderHeader[8] = {'X', 'E', 'S', 'H', 0x20, 0x20, 0x12, 0x19};
constexpr unsigned char kPipelineHeader[12] = {'X',  'E',  'P',  'S',  'P',  'L',
                                               'T',  'M',  0x20, 0x26, 0x11, 0x2F};

// The parts of a stored description that are used here; all of it is 8 bytes of hash and 964 of
// description.
constexpr std::size_t kHash = 8;
constexpr std::size_t kDescription = 964;
constexpr std::size_t kEntry = kHash + kDescription;
constexpr std::size_t kVertexShader = 0;
constexpr std::size_t kPixelShader = 16;
constexpr std::size_t kPixelModification = 24;
constexpr std::size_t kSampleCount = 76;
// Pixel modification: which interpolators are taken at the centroid. Without multisampling the
// driver always writes 0 here.
constexpr std::uint64_t kCentroidMask = 0xFFFF0000;

constexpr int kTries = 3;

// The driver keeps up to this many parts of compiled pipelines (kMaxParts in its source).
constexpr std::size_t kPartsAllowed = 64;
constexpr std::size_t kPartsKept = 40;

constexpr char kShaderFile[] = "534307E7.xsh";
constexpr char kPipelineFile[] = "534307E7.metal.xpso";
constexpr char kRecordFile[] = "starting-set.txt";

template <typename T>
T Get(const char* at) {
  T value;
  std::memcpy(&value, at, sizeof(value));
  return value;
}

Bytes Read(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  return Bytes(std::istreambuf_iterator<char>(file), {});
}

template <std::size_t N>
bool StartsWith(const Bytes& bytes, const unsigned char (&header)[N]) {
  return bytes.size() >= N && std::memcmp(bytes.data(), header, N) == 0;
}

// Calls visit(hash, entry, size) for every good shader and returns where they end.
template <typename Visit>
std::size_t ForEachShader(const Bytes& bytes, Visit visit) {
  std::size_t at = sizeof(kShaderHeader);
  while (bytes.size() - at >= 12) {
    const char* entry = bytes.data() + at;
    const std::size_t code = std::size_t(Get<std::uint32_t>(entry + 8) & 0x7FFFFFFF) * 4;
    if (bytes.size() - at - 12 < code || XXH3_64bits(entry + 12, code) != Get<std::uint64_t>(entry)) {
      break;
    }
    visit(Get<std::uint64_t>(entry), entry, 12 + code);
    at += 12 + code;
  }
  return at;
}

template <typename Visit>
std::size_t ForEachDescription(const Bytes& bytes, Visit visit) {
  std::size_t at = sizeof(kPipelineHeader);
  for (; bytes.size() - at >= kEntry; at += kEntry) {
    const char* entry = bytes.data() + at;
    if (XXH3_64bits(entry + kHash, kDescription) != Get<std::uint64_t>(entry)) {
      break;
    }
    visit(Get<std::uint64_t>(entry), entry + kHash);
  }
  return at;
}

// What is known about the shipped set in this store: "<set> <tries> <shader bytes> <pipeline bytes>",
// tries being 0 once it was built, and the sizes those of the files before the set was added.
struct Record {
  std::uint64_t set = 0;
  int tries = 0;
  std::uintmax_t shader_bytes = 0;
  std::uintmax_t pipeline_bytes = 0;
};

fs::path RecordPath(const fs::path& store) { return store / kRecordFile; }

std::optional<Record> ReadRecord(const fs::path& store) {
  std::ifstream file(RecordPath(store));
  Record record;
  if (file >> record.set >> record.tries >> record.shader_bytes >> record.pipeline_bytes) {
    return record;
  }
  return std::nullopt;
}

bool WriteRecord(const fs::path& store, const Record& record) {
  std::ofstream file(RecordPath(store), std::ios::trunc);
  file << record.set << ' ' << record.tries << ' ' << record.shader_bytes << ' '
       << record.pipeline_bytes << '\n';
  return bool(file.flush());
}

// Back to an earlier size; 0 stands for a file that was not there.
void CutTo(const fs::path& path, std::uintmax_t size) {
  std::error_code error;
  if (size == 0) {
    fs::remove(path, error);
  } else if (fs::file_size(path, error) > size && !error) {
    fs::resize_file(path, size, error);
  }
}

bool Append(const fs::path& path, std::size_t good_bytes, const Bytes& more) {
  if (more.empty()) {
    return true;
  }
  std::error_code error;
  if (fs::exists(path, error)) {
    fs::resize_file(path, good_bytes, error);
    if (error) {
      return false;
    }
  }
  std::ofstream file(path, std::ios::binary | std::ios::app);
  file.write(more.data(), std::streamsize(more.size()));
  return bool(file.flush());
}

// The size, 0 for a file that is not there.
std::uintmax_t Size(const fs::path& path) {
  std::error_code error;
  const std::uintmax_t size = fs::file_size(path, error);
  return error ? 0 : size;
}

bool HasEntries(const fs::path& folder) {
  return Size(folder / kShaderFile) > sizeof(kShaderHeader) &&
         Size(folder / kPipelineFile) > sizeof(kPipelineHeader);
}

// The file appears complete or not at all.
bool Copy(const fs::path& from, const fs::path& to) {
  std::error_code error;
  fs::create_directories(to.parent_path(), error);
  fs::path part = to;
  part += ".part";
  fs::copy_file(from, part, fs::copy_options::overwrite_existing, error);
  if (!error) {
    fs::rename(part, to, error);
  }
  if (error) {
    std::error_code ignored;
    fs::remove(part, ignored);
  }
  return !error;
}

bool CopyStore(const fs::path& from, const fs::path& to) {
  return Copy(from / kShaderFile, to / kShaderFile) &&
         Copy(from / kPipelineFile, to / kPipelineFile);
}

// The record belongs to the files next to it.
bool CopyWithRecord(const fs::path& from, const fs::path& to) {
  std::error_code error;
  fs::remove(RecordPath(to), error);
  return CopyStore(from, to) &&
         (!fs::exists(RecordPath(from), error) || Copy(RecordPath(from), RecordPath(to)));
}

}  // namespace

fs::path DriverStore(const fs::path& caches) {
  return caches / "rexgpu-xenos-metal" / "shaders" / "shareable";
}

fs::path DriverParts(const fs::path& caches) {
  return caches / "rexgpu-xenos-metal" / "shaders" / "local" / "metal" / "534307E7" / "pipelines";
}

Parts TrimParts(const fs::path& parts) {
  std::vector<std::pair<std::uintmax_t, fs::path>> files;
  std::error_code error;
  for (fs::directory_iterator it(parts, error), end; !error && it != end; it.increment(error)) {
    if (it->path().extension() == ".metalarchive") {
      files.emplace_back(Size(it->path()), it->path());
    }
  }
  Parts result{files.size(), 0};
  if (error || files.size() <= kPartsAllowed) {
    return result;
  }
  std::sort(files.begin(), files.end());  // the smallest first
  files.resize(files.size() - kPartsKept);
  for (const auto& [size, path] : files) {
    result.removed += fs::remove(path, error) ? 1 : 0;
  }
  return result;
}

bool Restore(const fs::path& store, const fs::path& safe) {
  return !HasEntries(store) && HasEntries(safe) && CopyWithRecord(safe, store);
}

bool Save(const fs::path& store, const fs::path& safe) {
  const std::optional<Record> record = ReadRecord(store);
  if (!HasEntries(store) || (record && record->tries > 0) ||
      (Size(store / kShaderFile) == Size(safe / kShaderFile) &&
       Size(store / kPipelineFile) == Size(safe / kPipelineFile))) {
    return false;
  }
  return CopyWithRecord(store, safe);
}

bool Export(const fs::path& store, const fs::path& folder) {
  if (!HasEntries(store)) {
    return false;
  }
  const fs::path own = folder / "before the starting set";
  if (!ReadRecord(store) && !HasEntries(own)) {
    CopyStore(store, own);
  }
  return CopyStore(store, folder);
}

Result Prepare(const fs::path& store, const fs::path& seed, bool one_piece) {
  Result result;
  std::error_code error;
  fs::create_directories(store, error);
  const fs::path shader_path = store / kShaderFile;
  const fs::path pipeline_path = store / kPipelineFile;

  const Bytes seed_shaders = Read(seed / "seed.xsh");
  const Bytes seed_pipelines = Read(seed / "seed.xpso");
  const bool use_seed =
      StartsWith(seed_shaders, kShaderHeader) && StartsWith(seed_pipelines, kPipelineHeader);
  if (!use_seed) {
    result.note = "no starting set in the app";
  }
  const std::uint64_t set = XXH3_64bits(seed_pipelines.data(), seed_pipelines.size()) >> 1;
  std::optional<Record> record = ReadRecord(store);
  bool add_seed = use_seed && one_piece;  // the set is for the picture in one piece
  if (record && record->set == set) {
    add_seed = false;
    if (record->tries >= kTries) {
      CutTo(shader_path, record->shader_bytes);
      CutTo(pipeline_path, record->pipeline_bytes);
      WriteRecord(store, {set, 0, 0, 0});
      result.note = "the starting set was taken out: the app ended three times while it was built";
    } else if (record->tries > 0) {
      ++record->tries;
      WriteRecord(store, *record);
    }
  }

  Bytes shaders = Read(shader_path);
  Bytes pipelines = Read(pipeline_path);
  // A file of another version is started over by the driver. Do the same.
  Bytes more_shaders, more_pipelines;
  const auto start = [&](Bytes& bytes, Bytes& more, const auto& header, const fs::path& path) {
    if (!StartsWith(bytes, header)) {
      fs::remove(path, error);
      bytes.assign(std::begin(header), std::end(header));
      more = bytes;
    }
  };
  start(shaders, more_shaders, kShaderHeader, shader_path);
  start(pipelines, more_pipelines, kPipelineHeader, pipeline_path);

  std::unordered_set<std::uint64_t> have_shaders, have_pipelines;
  const std::size_t shader_end = ForEachShader(
      shaders, [&](std::uint64_t hash, const char*, std::size_t) { have_shaders.insert(hash); });
  Bytes twins;
  std::vector<std::uint64_t> twin_hashes;
  const std::size_t pipeline_end =
      ForEachDescription(pipelines, [&](std::uint64_t hash, const char* description) {
        have_pipelines.insert(hash);
        if (!one_piece || Get<std::uint32_t>(description + kSampleCount) <= 1) {
          return;
        }
        char twin[kEntry];
        std::memcpy(twin + kHash, description, kDescription);
        const std::uint32_t one = 1;
        std::memcpy(twin + kHash + kSampleCount, &one, sizeof(one));
        if (Get<std::uint64_t>(description + kPixelShader)) {
          const std::uint64_t modification =
              Get<std::uint64_t>(description + kPixelModification) & ~kCentroidMask;
          std::memcpy(twin + kHash + kPixelModification, &modification, sizeof(modification));
        }
        const std::uint64_t twin_hash = XXH3_64bits(twin + kHash, kDescription);
        std::memcpy(twin, &twin_hash, sizeof(twin_hash));
        twins.insert(twins.end(), twin, twin + kEntry);
        twin_hashes.push_back(twin_hash);
      });
  result.before = have_pipelines.size();
  for (std::size_t i = 0; i < twin_hashes.size(); ++i) {
    if (have_pipelines.insert(twin_hashes[i]).second) {
      more_pipelines.insert(more_pipelines.end(), twins.data() + i * kEntry,
                            twins.data() + (i + 1) * kEntry);
      ++result.single_sampled;
    }
  }

  if (add_seed) {
    ForEachShader(seed_shaders, [&](std::uint64_t hash, const char* entry, std::size_t size) {
      if (have_shaders.insert(hash).second) {
        more_shaders.insert(more_shaders.end(), entry, entry + size);
        ++result.shaders_added;
      }
    });
    ForEachDescription(seed_pipelines, [&](std::uint64_t hash, const char* description) {
      const auto pixel = Get<std::uint64_t>(description + kPixelShader);
      if (have_shaders.count(Get<std::uint64_t>(description + kVertexShader)) &&
          (!pixel || have_shaders.count(pixel)) && have_pipelines.insert(hash).second) {
        more_pipelines.insert(more_pipelines.end(), description - kHash,
                              description + kDescription);
        ++result.seeded;
      }
    });
    // On record before the first byte is written, so that a crash from here on is counted.
    const std::size_t shader_bytes = fs::exists(shader_path, error) ? shader_end : 0;
    const std::size_t pipeline_bytes = fs::exists(pipeline_path, error) ? pipeline_end : 0;
    if (!WriteRecord(store, {set, 1, shader_bytes, pipeline_bytes})) {
      result.note = "the store cannot be written";
      return result;
    }
  }
  if (!Append(shader_path, shader_end, more_shaders) ||
      !Append(pipeline_path, pipeline_end, more_pipelines)) {
    result.note = "the store could not be written completely";
  }
  result.descriptions = have_pipelines.size();
  return result;
}

void Built(const fs::path& store) {
  if (std::optional<Record> record = ReadRecord(store); record && record->tries > 0) {
    record->tries = 0;
    WriteRecord(store, *record);
  }
}

}  // namespace pipeline_store
