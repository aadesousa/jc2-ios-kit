// Writes the name and the reason of an Objective-C exception that nobody caught to the log. The runtime's crash
// report calls it only "of a type not derived from std::exception".
#pragma once

#import <Foundation/Foundation.h>

#include "shader_guard.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <exception>

namespace exception_log {

inline std::terminate_handler g_next = nullptr;

inline void Write(NSException* exception) {
  static std::atomic<bool> written{false};
  if (written.exchange(true)) {
    return;
  }
  std::fprintf(stderr, "App: uncaught exception %s: %s\n", exception.name.UTF8String ?: "without a name",
               exception.reason.UTF8String ?: "no reason given");
  std::fflush(stderr);
}

inline void Terminate() {
  static std::atomic<bool> entered{false};
  if (entered.exchange(true)) {
    std::abort();  // the next handler came back to this one
  }
  if (std::current_exception()) {
    @try {
      throw;
    } @catch (NSException* exception) {
      Write(exception);
    } @catch (...) {
      // the runtime's report names it
    }
  }
  jc2::shader_guard::Report();
  if (g_next) {
    g_next();
  }
  std::abort();
}

// Call at the start, and again after the runtime has started: it sets a handler of its own, which then
// follows this one.
inline void Install() {
  NSSetUncaughtExceptionHandler(&Write);
  const std::terminate_handler before = std::set_terminate(&Terminate);
  if (before != &Terminate) {
    g_next = before;
  }
}

}  // namespace exception_log
