#pragma once

#include <atomic>
#include <cstdint>

namespace jc2 {

// More freedom with the grappling hook's tether. See tether_mod.cpp.
void SetFreeTether(bool on);

// For the Linux build's latency_probe.cpp: gets the address of what the first controller said, before the
// tether takes the D-pad out of it.
inline std::atomic<void (*)(uint32_t state, uint8_t* base)> pad_watcher{nullptr};

}  // namespace jc2
