#pragma once

#include <citro2d.h>

namespace achievementsMenu {

bool load();
void unload();
bool update(u32 down, u32 held, int circleY);
void draw(C3D_RenderTarget* target);

} // namespace achievementsMenu
