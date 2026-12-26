#pragma once

#include <citro3d.h>

#include "stage_manager.h"

namespace bossTitle {
bool load(StageId stage);
void unload();
bool update(u32 down);
void draw(C3D_RenderTarget* target);
}
