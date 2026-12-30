// pipeline_seed -o OUTDIR [-s STORE.xsh]... [-d DRAWS]... [-c SIZES.txt]
//
// Writes OUTDIR/seed.xsh and OUTDIR/seed.xpso: the shaders and Metal pipeline descriptions of all
// recorded draws, with their always-right variants and their twins without multisampling.
// -c compares the size of every translated shader with "hash size" lines from a phone log.
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "metal_key.h"
#include "xenia/base/byte_order.h"
#include "xenia/gpu/spirv_shader_translator.h"

namespace {

using Modification = xe::gpu::SpirvShaderTranslator::Modification;

std::vector<seed::Draw> ReadDraws(const char* path) {
  std::vector<seed::Draw> draws;
  if (std::FILE* file = std::fopen(path, "rb")) {
    seed::Draw draw;
    while (std::fread(&draw, sizeof(draw), 1, file) == 1 && draw.magic == seed::Draw::kMagic &&
           draw.words == seed::Draw::kWords) {
      draws.push_back(draw);
    }
    std::fclose(file);
  }
  return draws;
}

// All vertex streams of the game have the same byte order, but a made-up draw has the streams of the
// draw it was made from and may lack one that its own shader reads. A recorded one lacks the dents of
// an undamaged vehicle (stream 2, see sub_828BFD48 in game_fixes.cpp, which gives it this byte order).
constexpr uint32_t kVertexConstant = 3, kBytesReversed = 2;
constexpr uint32_t kDentStream = 93;

void CompleteStreams(const xe::gpu::SpirvShader& vertex, seed::Draw& draw) {
  for (const auto& binding : vertex.vertex_bindings()) {
    uint32_t* constant = &draw.fetch[2 * binding.fetch_constant];
    if ((constant[0] & 3) != kVertexConstant || binding.fetch_constant == kDentStream) {
      constant[0] = kVertexConstant;
      constant[1] = kBytesReversed;
    }
  }
}

// Whether a body has dents is boolean constant 0 of its vertex shader. In a recorded draw the car is
// rarely damaged, so every draw of a body is taken in both states.
bool SwitchesDents(const xe::gpu::SpirvShader& vertex) {
  for (const auto& binding : vertex.vertex_bindings()) {
    if (binding.fetch_constant == kDentStream) {
      return vertex.constant_register_map().bool_bitmap[0] & 1;
    }
  }
  return false;
}

}  // namespace

int main(int argc, char** argv) {
  std::string out;
  seed::Shaders shaders;
  std::vector<seed::Draw> draws;
  std::map<uint64_t, std::set<size_t>> phone_sizes;
  for (int i = 1; i + 1 < argc; i += 2) {
    const std::string option = argv[i];
    const char* value = argv[i + 1];
    if (option == "-o") {
      out = value;
    } else if (option == "-s") {
      if (!shaders.ReadStore(value)) {
        std::fprintf(stderr, "cannot read %s\n", value);
        return 1;
      }
    } else if (option == "-d") {
      const auto more = ReadDraws(value);
      std::printf("%s: %zu draws\n", value, more.size());
      draws.insert(draws.end(), more.begin(), more.end());
    } else if (option == "-c") {
      if (std::FILE* file = std::fopen(value, "r")) {
        uint64_t hash;
        size_t size;
        while (std::fscanf(file, "%" SCNx64 " %zu", &hash, &size) == 2) {
          phone_sizes[hash].insert(size);
        }
        std::fclose(file);
      }
    } else {
      std::fprintf(stderr, "unknown option %s\n", argv[i]);
      return 1;
    }
  }

  seed::KeyMaker maker;
  std::map<uint64_t, seed::Description> result;
  std::set<uint64_t> used;
  size_t refused = 0;
  const auto add = [&](const seed::Description& description) {
    result.emplace(seed::Hash(description), description);
    used.insert(description.vertex_shader_hash);
    if (description.pixel_shader_hash) {
      used.insert(description.pixel_shader_hash);
    }
  };
  const auto add_with_general = [&](const seed::Draw& draw, const seed::Description& description) {
    seed::Description general = description;
    const bool has_general = maker.MakeGeneral(shaders, general);
    if (has_general) {
      add(general);
    }
    if (!has_general || !(draw.vertex_type_and_color_mask & seed::Draw::kGeneralOnly)) {
      add(description);
    }
  };
  size_t dented = 0;
  const auto make = [&](const seed::Draw& draw) {
    seed::Description description;
    if (!maker.Make(shaders, draw, description)) {
      ++refused;
      return;
    }
    if (description.sample_count == 1) {
      add_with_general(draw, description);
    }
    // The app draws the frame in one strip without multisampling, whatever was recorded.
    if (description.sample_count > 1) {
      add_with_general(draw, maker.SingleSampled(description));
    }
  };
  for (seed::Draw draw : draws) {
    const xe::gpu::SpirvShader* vertex = shaders.Find(draw.vertex());
    if (vertex) {
      CompleteStreams(*vertex, draw);
      if (SwitchesDents(*vertex)) {
        draw.bools[0] ^= 1;
        make(draw);
        draw.bools[0] ^= 1;
        ++dented;
      }
    }
    make(draw);
  }
  std::printf("draws of bodies, taken with and without dents: %zu\n", dented);
  std::printf("%zu draws, %zu not storable, %zu pipelines, %zu shaders\n", draws.size(), refused,
              result.size(), used.size());

  if (!phone_sizes.empty()) {
    std::set<std::pair<uint64_t, uint64_t>> translations;
    for (const auto& [hash, d] : result) {
      translations.emplace(d.vertex_shader_hash, d.vertex_shader_modification);
      if (d.pixel_shader_hash) {
        translations.emplace(d.pixel_shader_hash, d.pixel_shader_modification);
      }
    }
    std::map<uint64_t, std::set<size_t>> made;
    for (const auto& [hash, modification] : translations) {
      made[hash].insert(maker.TranslatedSize(*shaders.Find(hash), modification));
    }
    size_t pairs = 0, equal = 0, unknown = 0;
    for (const auto& [hash, sizes] : phone_sizes) {
      for (const size_t size : sizes) {
        ++pairs;
        if (!made.count(hash)) {
          ++unknown;
        } else if (made[hash].count(size)) {
          ++equal;
        } else {
          std::printf("%016" PRIX64 " phone %zu, here", hash, size);
          for (const size_t here : made[hash]) {
            std::printf(" %zu", here);
          }
          std::printf("\n");
        }
      }
    }
    std::printf("phone translations: %zu, same size here %zu, shader not in the set %zu\n", pairs,
                equal, unknown);
  }

  if (!out.empty()) {
    if (!shaders.WriteStore(out + "/seed.xsh", {used.begin(), used.end()})) {
      return 1;
    }
    std::FILE* file = std::fopen((out + "/seed.xpso").c_str(), "wb");
    if (!file) {
      return 1;
    }
    const uint32_t header[3] = {0x53504558, 'MTLP', xe::byte_swap(seed::kStoreVersion)};
    bool good = std::fwrite(header, sizeof(header), 1, file) == 1;
    for (const auto& [hash, description] : result) {
      const seed::Stored stored{hash, description};
      good = good && std::fwrite(&stored, sizeof(stored), 1, file) == 1;
    }
    if (std::fclose(file) || !good) {
      return 1;
    }
  }
  return 0;
}
