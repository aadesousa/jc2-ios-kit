// Follows the source of XeniOS, commit 0761cac (Metal and texture code of its GPU driver). XeniOS is under the
// BSD licence in third-party/XeniOS-LICENSE; that part of this file stays under it.
#include "metal_key.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "third_party/xxhash/xxhash.h"
#include "xenia/base/byte_order.h"
#include "xenia/base/cvar.h"
#include "xenia/base/math.h"
#include "xenia/base/string_buffer.h"
#include "xenia/gpu/draw_util.h"
#include "xenia/gpu/register_file.h"
#include "xenia/gpu/registers.h"
#include "xenia/gpu/shader_storage.h"
#include "xenia/gpu/spirv_shader_translator.h"
#include "xenia/gpu/texture_cache.h"
#include "xenia/gpu/texture_util.h"

DECLARE_bool(alu_round_toward_zero);
DECLARE_bool(alu_rtz_draw_exact);

namespace seed {

using namespace xe;        // NOLINT: this file is a transcription of the driver's
using namespace xe::gpu;   // NOLINT
using Translator = SpirvShaderTranslator;
using Modification = Translator::Modification;

namespace {

// MTLPixelFormat
enum : uint32_t {
  kInvalid = 0,
  kR32Float = 55,
  kRG16Snorm = 62,
  kRG16Float = 65,
  kRGBA8Unorm = 70,
  kRGB10A2Unorm = 90,
  kRG32Float = 105,
  kRGBA16Snorm = 112,
  kRGBA16Float = 115,
  kDepth32Float = 252,
  kStencil8 = 253,
};

// MetalRenderTargetCache::GetColorResourcePixelFormat with gamma targets kept at 8 bits.
uint32_t ColorPixelFormat(xenos::ColorRenderTargetFormat format) {
  switch (format) {
    case xenos::ColorRenderTargetFormat::k_2_10_10_10:
    case xenos::ColorRenderTargetFormat::k_2_10_10_10_AS_10_10_10_10:
      return kRGB10A2Unorm;
    case xenos::ColorRenderTargetFormat::k_2_10_10_10_FLOAT:
    case xenos::ColorRenderTargetFormat::k_2_10_10_10_FLOAT_AS_16_16_16_16:
    case xenos::ColorRenderTargetFormat::k_16_16_16_16_FLOAT:
      return kRGBA16Float;
    case xenos::ColorRenderTargetFormat::k_16_16:
      return kRG16Snorm;
    case xenos::ColorRenderTargetFormat::k_16_16_16_16:
      return kRGBA16Snorm;
    case xenos::ColorRenderTargetFormat::k_16_16_FLOAT:
      return kRG16Float;
    case xenos::ColorRenderTargetFormat::k_32_FLOAT:
      return kR32Float;
    case xenos::ColorRenderTargetFormat::k_32_32_FLOAT:
      return kRG32Float;
    default:
      return kRGBA8Unorm;
  }
}

constexpr uint32_t kBlendControlMask = 0x1FFF1FFF;
constexpr uint32_t kNoBlending = 0x00010001;

bool IsFixed16(xenos::ColorRenderTargetFormat format) {
  return format == xenos::ColorRenderTargetFormat::k_16_16 ||
         format == xenos::ColorRenderTargetFormat::k_16_16_16_16;
}

// MetalPipelineCache::GetShaderBlendControl for the formats this game uses. A 16 bit fixed point
// target that blends is not among them and is refused in Make.
uint32_t ShaderBlendControl(const RegisterFile& regs, uint32_t target, uint32_t color_mask) {
  const uint32_t write_mask = (color_mask >> (target * 4)) & 0xF;
  const auto format =
      regs.Get<reg::RB_COLOR_INFO>(reg::RB_COLOR_INFO::rt_register_indices[target]).color_format;
  const auto blend =
      regs.Get<reg::RB_BLENDCONTROL>(reg::RB_BLENDCONTROL::rt_register_indices[target]);
  if (!(write_mask & 0x7) || format != xenos::ColorRenderTargetFormat::k_8_8_8_8_GAMMA) {
    return kNoBlending;
  }
  const xenos::BlendFactor source = blend.color_srcblend;
  const xenos::BlendFactor destination = blend.color_destblend;
  const xenos::BlendOp op = blend.color_comb_fcn;
  if ((source == xenos::BlendFactor::kOne && destination == xenos::BlendFactor::kZero &&
       (op == xenos::BlendOp::kAdd || op == xenos::BlendOp::kSubtract)) ||
      (source == xenos::BlendFactor::kZero && destination == xenos::BlendFactor::kOne &&
       (op == xenos::BlendOp::kAdd || op == xenos::BlendOp::kRevSubtract))) {
    return kNoBlending;
  }
  return blend.value & kBlendControlMask;
}

// FiniteMultiplyTextureFormat of metal_pipeline_cache.cc.
bool AlwaysFinite(xenos::TextureFormat format) {
  switch (format) {
    case xenos::TextureFormat::k_1_REVERSE:
    case xenos::TextureFormat::k_1:
    case xenos::TextureFormat::k_8:
    case xenos::TextureFormat::k_1_5_5_5:
    case xenos::TextureFormat::k_5_6_5:
    case xenos::TextureFormat::k_6_5_5:
    case xenos::TextureFormat::k_8_8_8_8:
    case xenos::TextureFormat::k_2_10_10_10:
    case xenos::TextureFormat::k_8_A:
    case xenos::TextureFormat::k_8_B:
    case xenos::TextureFormat::k_8_8:
    case xenos::TextureFormat::k_8_8_8_8_A:
    case xenos::TextureFormat::k_4_4_4_4:
    case xenos::TextureFormat::k_DXT1:
    case xenos::TextureFormat::k_DXT2_3:
    case xenos::TextureFormat::k_DXT4_5:
    case xenos::TextureFormat::k_16:
    case xenos::TextureFormat::k_16_16:
    case xenos::TextureFormat::k_16_16_16_16:
    case xenos::TextureFormat::k_DXN:
    case xenos::TextureFormat::k_8_8_8_8_AS_16_16_16_16:
    case xenos::TextureFormat::k_DXT1_AS_16_16_16_16:
    case xenos::TextureFormat::k_DXT2_3_AS_16_16_16_16:
    case xenos::TextureFormat::k_DXT4_5_AS_16_16_16_16:
    case xenos::TextureFormat::k_2_10_10_10_AS_16_16_16_16:
    case xenos::TextureFormat::k_DXT3A:
    case xenos::TextureFormat::k_DXT5A:
    case xenos::TextureFormat::k_CTX1:
    case xenos::TextureFormat::k_DXT3A_AS_1_1_1_1:
      return true;
    default:
      return false;
  }
}

// Opens the one static function that is needed; no object of this class is ever made.
class TextureBits : public TextureCache {
 public:
  using TextureCache::GetIntegerScaleBits;
};

// TextureCache::GetFetchDecode. The recorder leaves addresses and sizes out and marks a texture
// without any data.
void DecodeTexture(const RegisterFile& regs, uint32_t index, uint32_t& scale, uint32_t& decode) {
  const xenos::xe_gpu_texture_fetch_t fetch = regs.GetTextureFetch(index);
  uint8_t signs = uint8_t(xenos::TextureSign::kUnsigned) * 0b01010101;
  scale = 0;
  const bool no_data = fetch.dword_2 != 0;  // the recorder's mark
  if (fetch.type == xenos::FetchConstantType::kTexture &&
      !(no_data && (fetch.swizzle & 0b110110110110) != 0b100100100100)) {
    signs = texture_util::SwizzleSigns(fetch);
    scale = TextureBits::GetIntegerScaleBits(fetch, signs);
  }
  decode = uint32_t(signs) | ((uint32_t(fetch.exp_adjust) & 0x3F) << 8);
}

}  // namespace

uint64_t Hash(const Description& description) {
  return XXH3_64bits(&description, sizeof(description));
}

SpirvShader* Shaders::Add(bool pixel, const std::vector<uint32_t>& code) {
  const uint64_t hash = XXH3_64bits(code.data(), code.size() * sizeof(uint32_t));
  Entry& entry = entries_[hash];
  if (!entry.shader) {
    entry.pixel = pixel;
    entry.code = code;
    entry.shader = std::make_unique<SpirvShader>(
        pixel ? xenos::ShaderType::kPixel : xenos::ShaderType::kVertex, hash, entry.code.data(),
        entry.code.size(), std::endian::big);
    StringBuffer text;
    entry.shader->AnalyzeUcode(text);
  }
  return entry.shader.get();
}

SpirvShader* Shaders::Find(uint64_t hash) const {
  const auto found = entries_.find(hash);
  return found == entries_.end() ? nullptr : found->second.shader.get();
}

bool Shaders::ReadStore(const std::string& path) {
  std::FILE* file = std::fopen(path.c_str(), "rb");
  if (!file) {
    return false;
  }
  ShaderStorageFileHeader header;
  // The Linux runtime writes the same entries under another version number.
  const bool good =
      std::fread(&header, sizeof(header), 1, file) == 1 && header.magic == kShaderStorageMagic;
  if (good) {
    ReadShaderEntries(file, [&](xenos::ShaderType type, const uint32_t* code, uint32_t count,
                                uint64_t) {
      Add(type == xenos::ShaderType::kPixel, {code, code + count});
      return true;
    });
  }
  std::fclose(file);
  return good;
}

bool Shaders::WriteStore(const std::string& path, const std::vector<uint64_t>& wanted) const {
  std::FILE* file = std::fopen(path.c_str(), "wb");
  if (!file) {
    return false;
  }
  bool good = WriteShaderStorageHeader(file);
  for (const uint64_t hash : wanted) {
    const Entry& entry = entries_.at(hash);
    ShaderStoredHeader header;
    std::memset(&header, 0, sizeof(header));
    header.ucode_data_hash = hash;
    header.ucode_dword_count = uint32_t(entry.code.size());
    header.type = entry.pixel ? xenos::ShaderType::kPixel : xenos::ShaderType::kVertex;
    good = good && std::fwrite(&header, sizeof(header), 1, file) == 1 &&
           std::fwrite(entry.code.data(), 4, entry.code.size(), file) == entry.code.size();
  }
  return std::fclose(file) == 0 && good;
}

struct KeyMaker::State {
  Translator::Features features{true};
  std::unique_ptr<Translator> translator;
  RegisterFile regs;
  struct Finite {
    uint64_t required = 0;
    bool draw_flags = false;
  };
  std::map<const Shader*, Finite> finite;

  const Finite& GetFinite(const Shader& shader) {
    auto [place, added] = finite.try_emplace(&shader);
    if (added) {
      Translator::FiniteMultiplyAnalysis analysis;
      Translator::AnalyzeFiniteMultiplications(shader, analysis,
                                               features.finite_multiply_one_sided,
                                               features.finite_multiply_control_flow_join);
      place->second.required = analysis.dynamic_inputs;
      if (shader.type() == xenos::ShaderType::kVertex && cvars::alu_round_toward_zero &&
          !features.rounding_mode_rtz_float32 && cvars::alu_rtz_draw_exact) {
        Translator::DrawExactAnalysis exact;
        Translator::AnalyzeDrawExactness(shader, exact);
        place->second.draw_flags = exact.flag_count != 0;
      }
    }
    return place->second;
  }

  // UsesPixelFetchStateFunctionConstants, which the driver also asks about vertex shaders.
  bool UsesConstants(const Shader& shader, bool feedback) {
    const auto& map = shader.constant_register_map();
    return feedback || GetFinite(shader).required || !shader.texture_bindings().empty() ||
           map.loop_bitmap ||
           std::any_of(std::begin(map.bool_bitmap), std::end(map.bool_bitmap),
                       [](uint32_t bits) { return bits != 0; });
  }

  bool NeedsExactFloatDepthBias(uint32_t polygon_offset) const {
    if (regs.Get<reg::RB_SURFACE_INFO>().msaa_samples != xenos::MsaaSamples::k1X ||
        !draw_util::IsPrimitivePolygonal(regs) || !regs.Get<reg::RB_DEPTHCONTROL>().z_enable ||
        regs.Get<reg::RB_DEPTH_INFO>().depth_format != xenos::DepthRenderTargetFormat::kD24FS8) {
      return false;
    }
    const auto mode = regs.Get<reg::PA_SU_SC_MODE_CNTL>();
    return (mode.poly_offset_front_enable && (polygon_offset & 1)) ||
           (mode.poly_offset_back_enable && (polygon_offset & 2));
  }

  uint64_t VertexModification(const Shader& shader, Shader::HostVertexShaderType type,
                              uint32_t interpolators, bool param_gen) const {
    Modification result(translator->GetDefaultVertexShaderModification(
        shader.GetDynamicAddressableRegisterCount(regs.Get<reg::SQ_PROGRAM_CNTL>().vs_num_reg),
        type));
    result.vertex.interpolator_mask = interpolators;
    const auto clip = regs.Get<reg::PA_CL_CLIP_CNTL>();
    const uint32_t planes = clip.clip_disable ? 0 : clip.ucp_ena;
    result.vertex.user_clip_plane_count = xe::bit_count(planes);
    result.vertex.user_clip_plane_cull = uint32_t(planes && clip.ucp_cull_only_ena);
    result.vertex.vertex_kill_and = uint32_t(
        (shader.writes_point_size_edge_flag_kill_vertex() & 0b100) && !clip.vtx_kill_or);
    if (type == Shader::HostVertexShaderType::kPointListAsTriangleStrip) {
      result.vertex.output_point_parameters = uint32_t(param_gen);
    } else {
      result.vertex.output_point_parameters =
          uint32_t((shader.writes_point_size_edge_flag_kill_vertex() & 0b001) &&
                   regs.Get<reg::VGT_DRAW_INITIATOR>().prim_type ==
                       xenos::PrimitiveType::kPointList);
    }
    return result.value;
  }

  uint64_t PixelModification(const Shader& shader, uint32_t interpolators, uint32_t param_gen_pos,
                             uint32_t color_mask, bool polygon_offset, uint32_t bound_colors) const {
    Modification result(translator->GetDefaultPixelShaderModification(
        shader.GetDynamicAddressableRegisterCount(regs.Get<reg::SQ_PROGRAM_CNTL>().ps_num_reg)));
    result.pixel.interpolator_mask = interpolators;
    result.pixel.interpolators_centroid =
        interpolators & ~xenos::GetInterpolatorSamplingPattern(
                            regs.Get<reg::RB_SURFACE_INFO>().msaa_samples,
                            regs.Get<reg::SQ_CONTEXT_MISC>().sc_sample_cntl,
                            regs.Get<reg::SQ_INTERPOLATOR_CNTL>().sampling_pattern);
    if (param_gen_pos < xenos::kMaxInterpolators) {
      result.pixel.param_gen_enable = 1;
      result.pixel.param_gen_interpolator = param_gen_pos;
      result.pixel.param_gen_point = uint32_t(regs.Get<reg::VGT_DRAW_INITIATOR>().prim_type ==
                                              xenos::PrimitiveType::kPointList);
    } else {
      result.pixel.param_gen_enable = 0;
      result.pixel.param_gen_interpolator = 0;
      result.pixel.param_gen_point = 0;
    }
    using Mode = Modification::DepthStencilMode;
    if (polygon_offset) {
      result.pixel.depth_stencil_mode = Mode::kPolygonOffset;
    } else if (shader.implicit_early_z_write_allowed() &&
               (!shader.writes_color_target(0) ||
                !draw_util::DoesCoverageDependOnAlpha(regs.Get<reg::RB_COLORCONTROL>()))) {
      result.pixel.depth_stencil_mode = Mode::kEarlyHint;
    } else {
      result.pixel.depth_stencil_mode = Mode::kNoModifiers;
    }
    result.pixel.rt0_blend_rgb_factor_for_premult = xenos::BlendFactor::kOne;
    result.pixel.rt0_blend_a_factor_for_premult = xenos::BlendFactor::kOne;
    const auto format0 = regs.Get<reg::RB_COLOR_INFO>().color_format;
    if (shader.writes_color_target(0) &&
        format0 != xenos::ColorRenderTargetFormat::k_8_8_8_8_GAMMA && !IsFixed16(format0)) {
      const auto blend = regs.Get<reg::RB_BLENDCONTROL>(reg::RB_BLENDCONTROL::rt_register_indices[0]);
      const auto min_max = [](xenos::BlendOp op) {
        return op == xenos::BlendOp::kMin || op == xenos::BlendOp::kMax;
      };
      if (min_max(blend.color_comb_fcn) && blend.color_srcblend == xenos::BlendFactor::kSrcAlpha &&
          blend.color_destblend == xenos::BlendFactor::kOne) {
        result.pixel.rt0_blend_rgb_factor_for_premult = xenos::BlendFactor::kSrcAlpha;
      }
      if (min_max(blend.alpha_comb_fcn) && blend.alpha_srcblend == xenos::BlendFactor::kSrcAlpha &&
          blend.alpha_destblend == xenos::BlendFactor::kOne) {
        result.pixel.rt0_blend_a_factor_for_premult = xenos::BlendFactor::kSrcAlpha;
      }
    }
    uint32_t used = 0;
    for (uint32_t i = 0; i < 4; ++i) {
      used |= ((color_mask >> (i * 4)) & 0xF) ? 1u << i : 0u;
    }
    result.pixel.color_targets_used = used;
    uint32_t targets = shader.writes_color_targets() & used & bound_colors;
    uint32_t blended = 0;
    uint32_t target;
    while (xe::bit_scan_forward(targets, &target)) {
      targets &= ~(1u << target);
      if (IsFixed16(regs.Get<reg::RB_COLOR_INFO>(reg::RB_COLOR_INFO::rt_register_indices[target])
                        .color_format)) {
        result.pixel.host_render_target_fixed16 = 1;
      }
      if (ShaderBlendControl(regs, target, color_mask) != kNoBlending) {
        blended |= 1u << target;
      }
    }
    if (blended) {
      result.pixel.host_render_target_feedback = 1;
      result.pixel.color_targets_used = blended;
    }
    return result.value;
  }
};

KeyMaker::KeyMaker() : state_(std::make_unique<State>()) {
  // MetalPipelineCache::InitializeShaderTranslation, for a GPU of the Apple 4 family or later.
  Translator::Features& features = state_->features;
  features.structured_vertex_control_flow = true;
  features.fetch_state_function_constants = true;
  features.host_render_target_feedback = true;
  features.texture_coord_epsilon_constants = true;
  features.predecoded_texture_fetch_lod_gradient = true;
  features.optimize_finite_multiplication = true;
  features.finite_multiply_one_sided = true;
  features.finite_multiply_control_flow_join = true;
  features.fused_float32_fma = true;
  features.fragment_shader_sample_interlock = false;
  features.primitive_fragment_helpers = true;
  features.fragment_shader_barycentric = false;
  features.centroid_from_raster_coverage = true;
  features.signed_zero_inf_nan_preserve_float32 = false;
  features.denorm_flush_to_zero_float32 = true;
  features.rounding_mode_rte_float32 = false;
  state_->translator =
      std::make_unique<Translator>(features, true, true, false, true, 1u, 1u);
}

KeyMaker::~KeyMaker() = default;

size_t KeyMaker::TranslatedSize(SpirvShader& shader, uint64_t modification) {
  Shader::Translation* translation = shader.GetOrCreateTranslation(modification);
  if (!translation->is_translated()) {
    state_->translator->TranslateAnalyzedShader(*translation);
  }
  return translation->is_valid() ? translation->translated_binary().size() : 0;
}

bool KeyMaker::Make(const Shaders& shaders, const Draw& draw, Description& out) {
  State& state = *state_;
  std::memset(&out, 0, sizeof(out));
  RegisterFile& regs = state.regs;
  std::memset(regs.values, 0, sizeof(regs.values));
  for (uint32_t i = 0; i < Draw::kStateCount; ++i) {
    regs.values[Draw::kStateRegisters[i]] = draw.state[i];
  }
  regs.values[XE_GPU_REG_VGT_DRAW_INITIATOR] = draw.initiator;
  std::memcpy(&regs.values[XE_GPU_REG_SHADER_CONSTANT_FETCH_00_0], draw.fetch, sizeof(draw.fetch));
  std::memcpy(&regs.values[XE_GPU_REG_SHADER_CONSTANT_BOOL_000_031], draw.bools,
              sizeof(draw.bools));
  std::memcpy(&regs.values[XE_GPU_REG_SHADER_CONSTANT_LOOP_00], draw.loops, sizeof(draw.loops));

  const Shader* vertex = shaders.Find(draw.vertex());
  const Shader* pixel = draw.pixel() ? shaders.Find(draw.pixel()) : nullptr;
  if (!vertex || (draw.pixel() && !pixel)) {
    return false;
  }
  // The Metal driver has no geometry shaders: rectangles and points are expanded in the vertex
  // shader. Tessellated draws are not made here.
  auto type = Shader::HostVertexShaderType(draw.vertex_type_and_color_mask & 0x7FFF);
  if (Shader::IsHostVertexShaderTypeDomain(type)) {
    return false;
  }
  switch (regs.Get<reg::VGT_DRAW_INITIATOR>().prim_type) {
    case xenos::PrimitiveType::kPointList:
      type = Shader::HostVertexShaderType::kPointListAsTriangleStrip;
      break;
    case xenos::PrimitiveType::kRectangleList:
      type = Shader::HostVertexShaderType::kRectangleListAsTriangleStrip;
      break;
    default:
      type = Shader::HostVertexShaderType::kVertex;
  }
  const uint32_t color_mask =
      pixel ? draw_util::GetNormalizedColorMask(regs, pixel->writes_color_targets()) : 0;
  const uint32_t bound = (draw.render_pass >> 2) & 0x1F;
  uint32_t param_gen_pos = UINT32_MAX;
  uint32_t interpolators = 0;
  if (pixel) {
    interpolators = vertex->writes_interpolators() &
                    pixel->GetInterpolatorInputMask(regs.Get<reg::SQ_PROGRAM_CNTL>(),
                                                    regs.Get<reg::SQ_CONTEXT_MISC>(), param_gen_pos);
  }
  const bool bias = state.NeedsExactFloatDepthBias(draw.polygon_offset);
  if (!pixel && bias) {
    return false;  // built with a fragment function of the driver's own, which is never stored
  }

  out.vertex_shader_hash = draw.vertex();
  out.vertex_shader_modification =
      state.VertexModification(*vertex, type, interpolators, param_gen_pos != UINT32_MAX);
  if (pixel) {
    out.pixel_shader_hash = draw.pixel();
    out.pixel_shader_modification = state.PixelModification(
        *pixel, interpolators, param_gen_pos, color_mask, bias && !pixel->writes_depth(), bound >> 1);
  }

  const uint32_t samples = draw.render_pass & 3;
  if (samples > 2 || !bound) {
    return false;
  }
  out.sample_count = 1u << samples;
  if (bound & 1) {
    out.depth_format = kDepth32Float;
    out.stencil_format = kStencil8;
  } else if (pixel && pixel->writes_depth()) {
    out.depth_format = kDepth32Float;
  }
  for (uint32_t i = 0; i < 4; ++i) {
    if (!(bound & (2u << i))) {
      continue;
    }
    const auto format = xenos::ColorRenderTargetFormat((draw.render_pass >> (8 + 4 * i)) & 0xF);
    out.color_formats[i] = ColorPixelFormat(format);
  }
  out.normalized_color_mask = color_mask;
  const Modification pixel_modification(out.pixel_shader_modification);
  for (uint32_t i = 0; i < 4; ++i) {
    if (!((color_mask >> (i * 4)) & 0xF) || out.color_formats[i] == kInvalid) {
      continue;
    }
    const auto blend = regs.Get<reg::RB_BLENDCONTROL>(reg::RB_BLENDCONTROL::rt_register_indices[i]);
    if (IsFixed16(regs.Get<reg::RB_COLOR_INFO>(reg::RB_COLOR_INFO::rt_register_indices[i])
                      .color_format) &&
        (blend.value & kBlendControlMask) != kNoBlending) {
      return false;  // see ShaderBlendControl
    }
    out.blendcontrol[i] = blend.value;
    if (pixel && pixel_modification.pixel.host_render_target_feedback &&
        (pixel_modification.pixel.color_targets_used & (1u << i))) {
      out.shader_blend_mask |= 1u << i;
    }
  }

  out.vertex_fetch_states_specialized = !vertex->vertex_bindings().empty() ||
                                        state.UsesConstants(*vertex, false) ||
                                        state.GetFinite(*vertex).draw_flags;
  out.fragment_fetch_states_specialized =
      pixel && state.UsesConstants(*pixel, pixel_modification.pixel.host_render_target_feedback);
  out.finite_multiply_enabled = 1;

  const auto constants = [&](const Shader& shader, uint32_t* bools, uint32_t* loops,
                             uint32_t* scale_bits, uint32_t* decode_bits, uint32_t* finite) {
    const auto& map = shader.constant_register_map();
    for (uint32_t i = 0; i < 8; ++i) {
      bools[i] = draw.bools[i] & map.bool_bitmap[i];
    }
    for (uint32_t i = 0; i < 32; ++i) {
      loops[i] = (map.loop_bitmap & (1u << i)) ? draw.loops[i] : 0;
    }
    for (const Shader::TextureBinding& binding : shader.texture_bindings()) {
      const uint32_t i = binding.fetch_constant;
      DecodeTexture(regs, i, scale_bits[i], decode_bits[i]);
    }
    uint32_t textures =
        uint32_t((state.GetFinite(shader).required & Translator::kFiniteMultiplyTextures) >>
                 Translator::kFiniteMultiplyTextureShift);
    uint32_t i;
    while (xe::bit_scan_forward(textures, &i)) {
      textures &= ~(1u << i);
      const uint32_t* fetch = &draw.fetch[i * 6];
      if ((fetch[0] & 3) != uint32_t(xenos::FetchConstantType::kTexture) ||
          !AlwaysFinite(xenos::TextureFormat(fetch[1] & 63))) {
        finite[0] |= 1u << i;
      }
    }
    // finite[1] stays 0: the draw's float constants are taken to be finite numbers.
  };
  if (out.vertex_fetch_states_specialized) {
    for (const Shader::VertexBinding& binding : vertex->vertex_bindings()) {
      const uint32_t i = binding.fetch_constant;
      out.vertex_fetch_endians[i >> 4] |= (draw.fetch[2 * i + 1] & 3) << (2 * (i & 15));
    }
    constants(*vertex, out.vertex_bool_constants, out.vertex_loop_constants,
              out.vertex_texture_scale_bits, out.vertex_texture_decode_bits,
              out.vertex_finite_multiply_state);
  }
  if (out.fragment_fetch_states_specialized) {
    constants(*pixel, out.pixel_bool_constants, out.pixel_loop_constants,
              out.pixel_texture_scale_bits, out.pixel_texture_decode_bits,
              out.pixel_finite_multiply_state);
  }
  out.finite_multiply_one_sided =
      (out.vertex_fetch_states_specialized && state.GetFinite(*vertex).required) ||
      (out.fragment_fetch_states_specialized && state.GetFinite(*pixel).required);
  return true;
}

Description KeyMaker::SingleSampled(const Description& description) {
  Description result = description;
  result.sample_count = 1;
  if (result.pixel_shader_hash) {
    Modification modification(result.pixel_shader_modification);
    modification.pixel.interpolators_centroid = 0;  // every interpolator is at the center then
    result.pixel_shader_modification = modification.value;
  }
  return result;
}

bool KeyMaker::MakeGeneral(const Shaders& shaders, Description& description) {
  if (!description.finite_multiply_one_sided) {
    return false;
  }
  const auto set = [&](uint64_t hash, uint32_t* finite) {
    const uint64_t required = state_->GetFinite(*shaders.Find(hash)).required;
    finite[0] |= uint32_t((required & Translator::kFiniteMultiplyTextures) >>
                          Translator::kFiniteMultiplyTextureShift);
    if (required & Translator::kFiniteMultiplyFloatConstants) {
      finite[1] |= 1;
    }
  };
  if (description.vertex_fetch_states_specialized) {
    set(description.vertex_shader_hash, description.vertex_finite_multiply_state);
    description.vertex_finite_multiply_state[1] &= 1;
  }
  if (description.fragment_fetch_states_specialized) {
    set(description.pixel_shader_hash, description.pixel_finite_multiply_state);
  }
  return true;
}

}  // namespace seed
