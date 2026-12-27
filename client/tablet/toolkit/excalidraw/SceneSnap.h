#pragma once
#include "SceneState.h"

namespace excalidraw {

// An edit as it lands on the scene's grid, if that is on.
Edit snapped(const SceneState &state, const Edit &edit);

} // namespace excalidraw
