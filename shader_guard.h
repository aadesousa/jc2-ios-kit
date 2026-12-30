// Looks for damaged vertex shaders before the graphics driver does, which would end the game. See shader_guard.cpp.
#pragma once

namespace jc2::shader_guard {

// Call once for each picture that is shown.
void NextPicture();

// For a crash: writes to stderr whether the shaders loaded last are still what they were.
void Report();

}  // namespace jc2::shader_guard
