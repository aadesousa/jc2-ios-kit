// view_mod.cpp: a wider field of view for the camera behind Rico and behind vehicles.
#pragma once

namespace jc2 {

// How much wider: 1 is the original. The width and height of what is seen at a given distance are multiplied by it.
// Films, aiming and scopes stay as they are.
void SetViewScale(float scale);

}  // namespace jc2
