// A guard in front of the graphics driver. The driver knows 15 formats for the data a vertex shader fetches. Given
// any other it ends the game, as it did once on the phone in an earlier version. Why there was such a shader is not known.
//
// A shader's code gets its formats while the game runs: before a draw, Direct3D writes those of the vertex
// declaration into the code (sub_821D1820). It does so in the shader's own memory, or, when the GPU may still need
// what is there, in a copy inside the command stream. Then it puts a load packet with the address into the stream
// (sub_821D24F8). Each shader has a list of its fetches, so only those are looked at:
//   - after the formats were written. A good shader is remembered, with a copy of its code. A bad one is made to
//     fetch zeros, so that it draws nothing;
//   - at every load packet. A shader that went bad since then gets its remembered code back;
//   - when the game crashes, all those of the last pictures. If one is bad only then, it was damaged between the
//     load packet and the driver.
// Everything found is logged, a few times at most. Pixel shaders and shaders without fetches are not looked at.

#include "jc2_pch.h"

#include "shader_guard.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace {

constexpr uint32_t kLoadPacket = 0xC0012700, kVertexCodeMost = 16384;  // bytes
constexpr uint32_t kStream = 48;                                       // in the device: the last word written
constexpr uint32_t kVariants = 896, kVariantHead = 872;                // in a shader: where its variants are
constexpr uint32_t kNothing = 38u << 16 | 0x924;                       // four floats, but every result is 0

struct Code {
  uint32_t address = 0, shader = 0, declaration = 0, variant = 0;
  uint32_t set_in = 0, loaded_in = 0;  // pictures
  bool in_stream = false;
  std::vector<uint32_t> fetches;  // word offsets
  std::vector<uint32_t> words;    // the good code, in the game's byte order
};

std::mutex g_lock;
std::unordered_map<uint32_t, Code> g_codes;  // by physical address
std::array<Code, 64> g_streamed;             // the last copies in the command stream
uint32_t g_next_streamed = 0, g_last_loaded = 0;
std::atomic<uint32_t> g_picture{0};
uint8_t* g_base = nullptr;
int g_reports = 0;

bool Known(uint32_t format) {
  constexpr uint64_t kFormats = 1ull << 6 | 1ull << 7 | 1ull << 16 | 1ull << 17 | 1ull << 25 | 1ull << 26 | 0xFFull << 31 | 1ull << 57;
  return kFormats >> format & 1;
}

// Physical memory is seen at three places; the last is shifted by a page.
uint32_t Physical(uint32_t address) {
  return (address & 0x1FFFFFFF) + (address >= 0xE0000000 ? 0x1000 : 0);
}

bool Good(uint8_t* base, uint32_t address, const std::vector<uint32_t>& fetches) {
  for (const uint32_t at : fetches) {
    if ((REX_LOAD_U32(address + 4 * at) & 31) != 0 || !Known(REX_LOAD_U32(address + 4 * at + 4) >> 16 & 63)) {
      return false;
    }
  }
  return true;
}

uint32_t Hash(uint8_t* base, uint32_t address, size_t words) {
  uint32_t hash = 2166136261u;
  for (size_t i = 0; i < words; ++i) {
    hash = (hash ^ REX_LOAD_U32(address + 4 * uint32_t(i))) * 16777619u;
  }
  return hash;
}

uint32_t Hash(const std::vector<uint32_t>& words) {
  uint32_t hash = 2166136261u;
  for (const uint32_t word : words) {
    hash = (hash ^ __builtin_bswap32(word)) * 16777619u;
  }
  return hash;
}

// Copies the code out of the game's memory, as it is there.
void Remember(uint8_t* base, Code& code) {
  std::memcpy(code.words.data(), REX_RAW_ADDR(code.address), code.words.size() * 4);
}

void Describe(uint8_t* base, const char* what, const Code& code) {
  std::string formats, first;
  char text[16];
  for (const uint32_t at : code.fetches) {
    std::snprintf(text, sizeof(text), " %u", static_cast<uint32_t>(REX_LOAD_U32(code.address + 4 * at + 4) >> 16 & 63));
    formats += text;
  }
  size_t changed = 0;
  for (uint32_t i = 0; i < code.words.size(); ++i) {
    const uint32_t word = REX_LOAD_U32(code.address + 4 * i);
    changed += word != __builtin_bswap32(code.words[i]);
    if (i < 16) {
      std::snprintf(text, sizeof(text), " %08x", word);
      first += text;
    }
  }
  std::fprintf(stderr,
               "App: shader guard: %s: code at %08x%s, %zu bytes, hash %08x, was %08x, %zu words differ; shader %08x variant %u, "
               "declaration %08x; formats set in picture %u, loaded in %u, now %u; formats now%s; begins%s\n",
               what, code.address, code.in_stream ? " (command stream)" : "", code.words.size() * 4,
               Hash(base, code.address, code.words.size()), Hash(code.words), changed, code.shader, code.variant,
               code.declaration, code.set_in, code.loaded_in, g_picture.load(), formats.c_str(), first.c_str());
}

}  // namespace

void jc2::shader_guard::NextPicture() {
  g_picture.fetch_add(1, std::memory_order_relaxed);
}

void jc2::shader_guard::Report() {
  std::unique_lock<std::mutex> hold(g_lock, std::defer_lock);
  for (int i = 0; i < 50 && !hold.try_lock(); ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  if (!hold.owns_lock() || !g_base) {
    std::fprintf(stderr, "App: shader guard: nothing to say about this crash\n");
    return;
  }
  // The driver is a few pictures behind at most. Memory of older ones may have another use by now.
  const uint32_t now = g_picture.load();
  uint32_t recent = 0, bad = 0, changed = 0;
  const auto look = [&](const Code& code) {
    if (code.words.empty() || now - code.loaded_in > 4) {
      return;
    }
    ++recent;
    if (!Good(g_base, code.address, code.fetches)) {
      if (++bad <= 8) {
        Describe(g_base, "BAD at the crash, was good when loaded", code);
      }
    } else if (Hash(g_base, code.address, code.words.size()) != Hash(code.words)) {
      if (++changed <= 8) {
        Describe(g_base, "changed at the crash", code);
      }
    }
  };
  for (const auto& [address, code] : g_codes) {
    look(code);
  }
  for (const Code& code : g_streamed) {
    look(code);
  }
  std::fprintf(stderr, "App: shader guard: at the crash, picture %u: %u vertex shaders of the last pictures, %u bad, %u changed; %d found before\n",
               now, recent, bad, changed, g_reports);
  if (const auto last = g_codes.find(g_last_loaded); last != g_codes.end()) {
    Describe(g_base, "loaded last", last->second);
  }
  std::fflush(stderr);
}

// Writes the formats of a vertex declaration (r5) into the code (r4) of a shader's (r3) variant (r7).
REX_EXTERN(__imp__sub_821D1820);
REX_HOOK_RAW(sub_821D1820) {
  const uint32_t shader = ctx.r3.u32, address = ctx.r4.u32, declaration = ctx.r5.u32, variant = ctx.r7.u32;
  __imp__sub_821D1820(ctx, base);

  const uint32_t head = REX_LOAD_U32(shader + kVariants + 8 * variant) + shader + kVariantHead;
  const uint32_t bytes = REX_LOAD_U32(head + 4), count = REX_LOAD_U32(head + 28);
  if (count == 0 || count > 96 || bytes == 0 || bytes > kVertexCodeMost) {
    return;
  }
  // Where the shader itself keeps this variant; any other place is the command stream.
  const bool in_stream = address != REX_LOAD_U32(shader + 32) + REX_LOAD_U32(head);
  const uint32_t list = head + 4 * (REX_LOAD_U32(head + 24) + 9);

  const std::lock_guard<std::mutex> hold(g_lock);
  g_base = base;
  Code& code = in_stream ? g_streamed[g_next_streamed++ % g_streamed.size()] : g_codes[Physical(address)];
  code.address = address;
  code.shader = shader;
  code.declaration = declaration;
  code.variant = variant;
  code.set_in = code.loaded_in = g_picture.load(std::memory_order_relaxed);
  code.in_stream = in_stream;
  code.fetches.clear();
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t at = (REX_LOAD_U32(list + 4 * i) & 0xFFF) * 3;
    if (4 * at + 12 <= bytes) {
      code.fetches.push_back(at);
    }
  }
  code.words.resize(bytes / 4);
  Remember(base, code);
  if (Good(base, address, code.fetches)) {
    return;
  }
  if (++g_reports <= 20) {
    Describe(base, "BAD after its formats were set, left out", code);
  }
  for (const uint32_t at : code.fetches) {
    REX_STORE_U32(address + 4 * at, REX_LOAD_U32(address + 4 * at) & ~31u);
    REX_STORE_U32(address + 4 * at + 4, (REX_LOAD_U32(address + 4 * at + 4) & ~0x3F0FFFu) | kNothing);
  }
  Remember(base, code);
}

// Puts the shaders for the next draw into the command stream of the device (r3). A load packet, if there is one for
// a vertex shader, is the last thing written: its head, the address, the size in words.
REX_EXTERN(__imp__sub_821D24F8);
REX_HOOK_RAW(sub_821D24F8) {
  const uint32_t device = ctx.r3.u32, before = REX_LOAD_U32(device + kStream);
  __imp__sub_821D24F8(ctx, base);
  const uint32_t end = REX_LOAD_U32(device + kStream);
  if (end == before || REX_LOAD_U32(end - 8) != kLoadPacket) {
    return;
  }
  const uint32_t load = REX_LOAD_U32(end - 4);
  if ((load & 3) != 0) {
    return;  // a pixel shader
  }
  const std::lock_guard<std::mutex> hold(g_lock);
  const auto found = g_codes.find(load);
  if (found == g_codes.end()) {
    return;
  }
  Code& code = found->second;
  code.loaded_in = g_picture.load(std::memory_order_relaxed);
  g_last_loaded = load;
  if (Good(base, code.address, code.fetches)) {
    return;
  }
  if (++g_reports <= 20) {
    Describe(base, "BAD at its load, code put back", code);
  }
  std::memcpy(REX_RAW_ADDR(code.address), code.words.data(), code.words.size() * 4);
}
