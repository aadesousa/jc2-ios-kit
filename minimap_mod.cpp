// The minimap 1.5 times as large. It grows from its own corner and shows the same area of the world.
//
// The displays are scenes run by scripts (Lua 5.0, compiled) that the game loads from the disc. They have a size of
// their own, "gui_size": 1 on this console, more on small televisions. The script of the minimap derives everything
// from it: ring, health, heat, signal strength, the place in the corner, and what it tells the game about the round map
// inside. So the scripts that stand at the minimap are changed while they are loaded, in memory only:
//   - the minimap's own takes the larger size, and keeps the mission's text as it was, at the ring's new edge;
//   - the one for settlements (icon and percentage under the ring) does too, and moves its mission timers down;
//   - the one for messages beside the ring ("Locations discovered") moves aside.
//
// The round map is drawn by the game from tiles and icons, straight into the picture, so it stays sharp. Its radius
// comes from the script; how much of the world one radius covers is set here.

#include "jc2_pch.h"

#include "minimap_mod.h"
#include "wide_mod.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr float kLarger = 1.5f;
std::atomic<bool> g_large{false};
std::atomic<uint32_t> g_left{18};

// The displays' own distance from the middle to their left border, "g_safe_border_x", is 575 on this console. The
// minimap begins this far right of the border.
constexpr float kFirstPart = 2;

float LeftBorder() {
  const uint32_t width = std::max(jc2::PictureWidth(), 1280u);
  return float(width) / 2 + kFirstPart - float(g_left.load(std::memory_order_relaxed));
}

// A compiled script, as far as it is changed here.
struct Constant {
  uint8_t type;       // 0 nothing, 3 a number, 4 a text
  std::string bytes;  // without the text's length
};

struct Function {
  std::string head, names;  // copied as they are
  std::vector<uint32_t> lines;
  std::vector<Constant> constants;
  std::vector<Function> functions;
  std::vector<uint32_t> code;

  uint32_t Find(std::string_view text) const {
    const auto at = std::ranges::find_if(constants, [&](const Constant& constant) {
      return constant.type == 4 && std::string_view(constant.bytes.c_str()) == text;
    });
    return uint32_t(at - constants.begin());
  }
  uint32_t Find(float number) const {
    const auto at = std::ranges::find_if(constants, [&](const Constant& constant) {
      return constant.type == 3 && std::memcmp(constant.bytes.data(), &number, 4) == 0;
    });
    return uint32_t(at - constants.begin());
  }
  bool Has(uint32_t constant) const { return constant < constants.size(); }

  uint32_t Text(std::string_view text) {
    const uint32_t at = Find(text);
    if (!Has(at)) {
      constants.push_back({4, std::string(text) + '\0'});
    }
    return at;
  }
  uint32_t Number(float number) {
    const uint32_t at = Find(number);
    if (!Has(at)) {
      constants.push_back({3, std::string(reinterpret_cast<const char*>(&number), 4)});
    }
    return at;
  }
};

// Reads and writes the format of Lua 5.0 on this console: little endian, all sizes 4 bytes, numbers floats.
constexpr std::string_view kSignature{"\x1bLua\x50\x01\x04\x04\x04\x06\x08\x09\x09\x04", 14};
constexpr size_t kHeader = 18;  // the signature and a test number

struct Reader {
  std::string_view left;
  bool good = true;

  std::string Take(size_t count) {
    if (count > left.size()) {
      good = false;
      return std::string(count < 16 ? count : 0, '\0');
    }
    std::string bytes(left.substr(0, count));
    left.remove_prefix(count);
    return bytes;
  }
  uint32_t Word() {
    uint32_t word;
    std::memcpy(&word, Take(4).data(), 4);
    return good ? word : 0;
  }
  std::string Raw(uint32_t extra_words) {  // a text with its length, and words after it
    const std::string_view start = left;
    Take(Word());
    Take(extra_words * 4);
    return std::string(start.substr(0, start.size() - left.size()));
  }

  Function Read(int depth) {
    Function function;
    function.head = Raw(1);
    function.head += Take(4);
    for (uint32_t count = Word(); good && count; --count) {
      function.lines.push_back(Word());
    }
    const std::string_view start = left;
    for (uint32_t count = Word(); good && count; --count) {
      Raw(2);
    }
    for (uint32_t count = Word(); good && count; --count) {
      Raw(0);
    }
    function.names = std::string(start.substr(0, start.size() - left.size()));
    for (uint32_t count = Word(); good && count; --count) {
      Constant constant{uint8_t(Take(1)[0]), {}};
      if (constant.type == 3) {
        constant.bytes = Take(4);
      } else if (constant.type == 4) {
        constant.bytes = Take(Word());
      } else {
        good = good && constant.type == 0;
      }
      function.constants.push_back(std::move(constant));
    }
    good = good && depth < 8;
    for (uint32_t count = Word(); good && count; --count) {
      function.functions.push_back(Read(depth + 1));
    }
    for (uint32_t count = Word(); good && count; --count) {
      function.code.push_back(Word());
    }
    return function;
  }
};

void Append(std::string& out, uint32_t word) {
  out.append(reinterpret_cast<const char*>(&word), 4);
}

void Append(std::string& out, std::span<const uint32_t> words) {
  Append(out, uint32_t(words.size()));
  for (const uint32_t word : words) {
    Append(out, word);
  }
}

void Append(std::string& out, const Function& function) {
  out += function.head;
  Append(out, function.lines);
  out += function.names;
  Append(out, uint32_t(function.constants.size()));
  for (const Constant& constant : function.constants) {
    out += char(constant.type);
    if (constant.type == 4) {
      Append(out, uint32_t(constant.bytes.size()));
    }
    out += constant.bytes;
  }
  Append(out, uint32_t(function.functions.size()));
  for (const Function& inner : function.functions) {
    Append(out, inner);
  }
  Append(out, function.code);
}

// Instructions: 6 bits operation, 9 bits C, 9 bits B, 8 bits A; or 18 bits for a constant instead of B and C.
enum Operation : uint32_t { kLoadConstant = 1, kGetGlobal = 5, kGetField = 6, kSelf = 11, kMultiply = 14, kCall = 25 };
constexpr uint32_t kConstants = 250;  // operands from here on are constants

constexpr uint32_t Make(Operation operation, uint32_t a, uint32_t b, uint32_t c) {
  return operation | c << 6 | b << 15 | a << 24;
}
constexpr uint32_t Make(Operation operation, uint32_t a, uint32_t constant) {
  return operation | constant << 6 | a << 24;
}
constexpr uint32_t OperationOf(uint32_t code) { return code & 63; }
constexpr uint32_t ConstantOf(uint32_t code) { return code >> 6 & 0x3FFFF; }
constexpr uint32_t C(uint32_t code) { return code >> 6 & 511; }
constexpr uint32_t A(uint32_t code) { return code >> 24; }

// Every use of a common value becomes the minimap's own.
int Replace(Function& function, std::string_view global, float value) {
  int changed = 0;
  if (const uint32_t name = function.Find(global); function.Has(name)) {
    const uint32_t own = function.Number(value);
    for (uint32_t& code : function.code) {
      if (OperationOf(code) == kGetGlobal && ConstantOf(code) == name) {
        code = Make(kLoadConstant, A(code), own);
        ++changed;
      }
    }
  }
  for (Function& inner : function.functions) {
    changed += Replace(inner, global, value);
  }
  return changed;
}

int UseLargeSize(Function& script) { return Replace(script, "gui_size", kLarger); }
bool UseLeftBorder(Function& script) { return Replace(script, "g_safe_border_x", LeftBorder()) >= 1; }

Function* FunctionWith(Function& script, std::string_view text) {
  const auto at = std::ranges::find_if(
      script.functions, [&](const Function& function) { return function.Has(function.Find(text)); });
  return at == script.functions.end() ? nullptr : &*at;
}

// The mission's text hangs on the ring's edge, in "ear"[1]: o.ear[1].scale:set(x / 1.5, x / 1.5, 1) before the
// events are registered. There the registers from 6 on are free, 0 is the script and 2 its table "o".
bool KeepMissionText(Function& script) {
  Function* const start = FunctionWith(script, "ear_objectives");
  if (!start) {
    return false;
  }
  const uint32_t events = start->Find("global_uic");
  const auto at = std::ranges::find_if(start->code, [&](uint32_t code) {
    return OperationOf(code) == kGetGlobal && ConstantOf(code) == events && A(code) == 6;
  });
  if (!start->Has(events) || at == start->code.end()) {
    return false;
  }
  const auto text = [&](std::string_view name) { return kConstants + start->Text(name); };
  const auto number = [&](float value) { return kConstants + start->Number(value); };
  const uint32_t code[] = {
      Make(kGetField, 6, 2, text("ear")),         Make(kGetField, 6, 6, number(1)),
      Make(kGetField, 6, 6, text("scale")),       Make(kGetField, 9, 6, text("x")),
      Make(kSelf, 6, 6, text("set")),             Make(kMultiply, 8, 9, number(1 / kLarger)),
      Make(kMultiply, 9, 9, number(1 / kLarger)), Make(kLoadConstant, 10, start->Number(1)),
      Make(kCall, 6, 5, 1),
  };
  const auto index = at - start->code.begin();
  if (!start->lines.empty()) {
    start->lines.insert(start->lines.begin() + index, std::size(code), start->lines[size_t(index)]);
  }
  start->code.insert(at, std::begin(code), std::end(code));
  return true;
}

// The timers and counters of a mission share the script of the settlements. They keep their size: the first use of the
// size, their distances, and the two after "stack_parent", their scale.
bool KeepCounters(Function& script) {
  Function* const start = FunctionWith(script, "stack_parent");
  if (!start) {
    return false;
  }
  const uint32_t size = start->Find("gui_size"), one = start->Number(1);
  int left = 3;
  for (uint32_t& code : start->code) {
    if (left && OperationOf(code) == kGetField && C(code) == kConstants + size) {
      code = Make(kLoadConstant, A(code), one);
      --left;
    }
  }
  return left == 0;
}

// The messages beside the ring: from the corner 138 to the right and 27 down. They move with the ring's edge to the right
// and stay as far below the mission's text, which is 13 lower than in the original.
bool MoveMessages(Function& script) {
  for (Function& function : script.functions) {
    const uint32_t right = function.Find(138.0f), down = function.Find(27.0f);
    if (function.Has(right) && function.Has(down) && function.Has(function.Find("g_safe_border_x"))) {
      const float places[] = {138 * kLarger, 27 + 26.7f * (kLarger - 1)};
      std::memcpy(function.constants[right].bytes.data(), &places[0], 4);
      std::memcpy(function.constants[down].bytes.data(), &places[1], 4);
      return true;
    }
  }
  return false;
}

// The changed script, or nothing if it is none of the three.
std::string Change(std::string_view script) {
  struct Known {
    const char* name;
    std::string_view one_text, another_text;
    bool (*change)(Function&);
  };
  constexpr Known kScripts[] = {
      {"minimap", "SetMinimapProperties", "ear_objectives",
       [](Function& main) { return UseLargeSize(main) >= 2 && UseLeftBorder(main) && KeepMissionText(main); }},
      {"settlements", "settlement_parent", "stack_parent",
       [](Function& main) { return UseLargeSize(main) >= 1 && UseLeftBorder(main) && KeepCounters(main); }},
      {"messages", "stat_par", "stat_time", [](Function& main) { return MoveMessages(main) && UseLeftBorder(main); }},
  };
  if (!script.starts_with(kSignature)) {
    return {};
  }
  const auto known = std::ranges::find_if(kScripts, [&](const Known& each) {
    return script.contains(each.one_text) && script.contains(each.another_text);
  });
  if (known == std::end(kScripts)) {
    return {};
  }
  Reader reader{script.substr(std::min(kHeader, script.size()))};
  Function main = reader.Read(0);
  const bool good = reader.good && known->change(main);
  std::fprintf(stderr, "App: large minimap: script of the %s %s\n", known->name,
               good ? "changed" : "is not as expected, left alone");
  if (!good) {
    return {};
  }
  std::string changed(script.substr(0, kHeader));
  Append(changed, main);
  return changed;
}

float LoadFloat(uint8_t* base, uint32_t address) {
  return std::bit_cast<float>(static_cast<uint32_t>(REX_LOAD_U32(address)));
}

void StoreFloat(uint8_t* base, uint32_t address, float value) {
  REX_STORE_U32(address, std::bit_cast<uint32_t>(value));
}

}  // namespace

void jc2::SetLargeMinimap(bool on) {
  g_large.store(on);
}

void jc2::SetMinimapLeft(uint32_t left) {
  g_left.store(left);
}

REX_EXTERN(sub_821B02E8);  // memory for an object of r3 bytes
REX_EXTERN(sub_821B0328);  // gives such memory back

// Lua: makes a function of the compiled script in the stream r4, which starts with the bytes left and their address.
REX_EXTERN(__imp__sub_82A3D5E0);
REX_HOOK_RAW(sub_82A3D5E0) {
  const uint32_t stream = ctx.r4.u32;
  const uint32_t size = REX_LOAD_U32(stream), address = REX_LOAD_U32(stream + 4);
  std::string changed;
  if (g_large.load(std::memory_order_relaxed) && size > kHeader && size < 0x100000) {
    changed = Change({reinterpret_cast<const char*>(REX_RAW_ADDR(address)), size});
  }
  if (changed.empty()) {
    __imp__sub_82A3D5E0(ctx, base);
    return;
  }
  PPCContext call = ctx;
  call.r1.u32 -= 256;
  call.r3.u64 = changed.size();
  sub_821B02E8(call, base);
  const uint32_t copy = call.r3.u32;
  if (copy) {
    std::memcpy(REX_RAW_ADDR(copy), changed.data(), changed.size());
    REX_STORE_U32(stream, uint32_t(changed.size()));
    REX_STORE_U32(stream + 4, copy);
  }
  __imp__sub_82A3D5E0(ctx, base);
  if (copy) {
    REX_STORE_U32(stream, 0);  // all read
    REX_STORE_U32(stream + 4, address + size);
    call = ctx;
    call.r1.u32 -= 256;
    call.r3.u64 = copy;
    sub_821B0328(call, base);
  }
}

// The round map (class CGuiMiniMap), once a picture.
REX_EXTERN(__imp__sub_823370F8);
REX_HOOK_RAW(sub_823370F8) {
  constexpr uint32_t kRadius = 0x82F865C8;                             // from the script, in heights of the picture
  constexpr uint32_t kRim = 0x82EEA60C, kOuterRim = 0x82EEA614;        // icons keep this distance from the edge
  constexpr uint32_t kTilesHeight = 232;                               // of all tiles together, in the same measure
  constexpr float kOwnRadius = 61.0f / 720, kOwnRim = 0.01f, kOwnTilesHeight = 0.5f;
  if (g_large.load(std::memory_order_relaxed)) {
    if (const float radius = LoadFloat(base, kRadius); radius > 0) {
      const float larger = radius / kOwnRadius;
      StoreFloat(base, ctx.r3.u32 + kTilesHeight, kOwnTilesHeight * larger);
      StoreFloat(base, kRim, kOwnRim * larger);
      StoreFloat(base, kOuterRim, kOwnRim * larger);
    }
  }
  __imp__sub_823370F8(ctx, base);
}
