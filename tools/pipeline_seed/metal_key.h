// The Metal driver's description of one pipeline, worked out on Linux from recorded draws.
//
// The driver (XeniOS, commit 0761cac, BSD-3, see third-party/XeniOS-LICENSE) keeps a pipeline under
// the hash of this description, so a description made here is only of use if every byte is what the
// phone would have made for the same draw. metal_key.cpp therefore follows
// MetalPipelineCache::PopulatePipelineCompileRequest line by line and takes all analysis of the
// shaders from the driver's own sources.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "xenia/gpu/spirv_shader.h"

namespace seed {

#pragma pack(push, 1)
struct Description {
  uint64_t vertex_shader_hash;
  uint64_t vertex_shader_modification;
  uint64_t pixel_shader_hash;
  uint64_t pixel_shader_modification;
  uint32_t color_formats[4];
  uint32_t depth_format;
  uint32_t stencil_format;
  uint32_t blendcontrol[4];
  uint32_t normalized_color_mask;
  uint32_t sample_count;
  uint32_t vertex_finite_multiply_state[2];
  uint32_t pixel_finite_multiply_state[2];
  uint32_t vertex_fetch_endians[8];
  uint32_t vertex_bool_constants[8];
  uint32_t pixel_bool_constants[8];
  uint32_t vertex_loop_constants[32];
  uint32_t pixel_loop_constants[32];
  uint32_t vertex_texture_scale_bits[32];
  uint32_t pixel_texture_scale_bits[32];
  uint32_t vertex_texture_decode_bits[32];
  uint32_t pixel_texture_decode_bits[32];
  uint32_t kind : 2;
  uint32_t tessellation_mode : 2;
  uint32_t host_vertex_shader_type : 4;
  uint32_t vertex_fetch_states_specialized : 1;
  uint32_t fragment_fetch_states_specialized : 1;
  uint32_t finite_multiply_enabled : 1;
  uint32_t shader_blend_mask : 4;
  uint32_t finite_multiply_one_sided : 1;
  uint32_t padding : 16;
};
struct Stored {
  uint64_t hash;
  Description description;
};
#pragma pack(pop)
static_assert(sizeof(Description) == 964);  // read from the driver: 0x3C4, and 0x3CC with the hash

constexpr uint32_t kStoreVersion = 0x20261110 + 31;

// One record of the Linux graphics driver's draw recorder (record_draws.patch).
struct Draw {
  static constexpr uint32_t kMagic = 0x3144434A;
  static constexpr uint32_t kStateRegisters[] = {
      0x2000, 0x2001, 0x2002, 0x2003, 0x2004, 0x2005, 0x2104, 0x2180, 0x2181, 0x2182, 0x2200,
      0x2201, 0x2202, 0x2204, 0x2205, 0x2208, 0x2209, 0x220A, 0x220B, 0x2284, 0x2285};
  static constexpr uint32_t kStateCount = sizeof(kStateRegisters) / sizeof(uint32_t);
  static constexpr uint32_t kWords = 10 + kStateCount + 192 + 8 + 32;
  uint32_t magic, words, vertex_low, vertex_high, pixel_low, pixel_high;
  uint32_t vertex_type_and_color_mask, render_pass, initiator, polygon_offset;
  uint32_t state[kStateCount];
  uint32_t fetch[192], bools[8], loops[32];
  // Set by the generator (relatives.py) in the first of these words: make only the variant that is
  // right for every draw.
  static constexpr uint32_t kGeneralOnly = 0x8000;
  uint64_t vertex() const { return vertex_low | uint64_t(vertex_high) << 32; }
  uint64_t pixel() const { return pixel_low | uint64_t(pixel_high) << 32; }
};
static_assert(sizeof(Draw) == Draw::kWords * 4);

// The game's shaders by the hash of their code.
class Shaders {
 public:
  bool ReadStore(const std::string& path);
  // The code as the game has it, big endian.
  xe::gpu::SpirvShader* Add(bool pixel, const std::vector<uint32_t>& code);
  xe::gpu::SpirvShader* Find(uint64_t hash) const;
  bool WriteStore(const std::string& path, const std::vector<uint64_t>& wanted) const;

 private:
  struct Entry {
    bool pixel;
    std::vector<uint32_t> code;
    std::unique_ptr<xe::gpu::SpirvShader> shader;
  };
  std::map<uint64_t, Entry> entries_;
};

class KeyMaker {
 public:
  KeyMaker();
  ~KeyMaker();
  // False when the driver would not draw this at all or its pipeline is never stored.
  bool Make(const Shaders& shaders, const Draw& draw, Description& out);
  // The variant that is right for every draw of the pair, whatever is in its textures and
  // constants. False when the pair has none.
  bool MakeGeneral(const Shaders& shaders, Description& description);
  // The same pipeline for a target without multisampling.
  Description SingleSampled(const Description& description);
  // Size of the translated shader in bytes, as the driver's log gives it; 0 on failure.
  size_t TranslatedSize(xe::gpu::SpirvShader& shader, uint64_t modification);

 private:
  struct State;
  std::unique_ptr<State> state_;
};

uint64_t Hash(const Description& description);

}  // namespace seed
