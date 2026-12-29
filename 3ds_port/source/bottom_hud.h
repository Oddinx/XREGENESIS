#pragma once

#include <citro2d.h>
#include "player.h"

namespace bottomHud {

enum class Mode { StageSelect, Gameplay };
enum class Action { None, Escape };

bool load();
void unload();
void draw(C3D_RenderTarget* target, Mode mode);
// The gameplay input gate owns lock checks; this is called only on a new touch.
Action touchGameplay(int x, int y, Player& player);

} // namespace bottomHud
