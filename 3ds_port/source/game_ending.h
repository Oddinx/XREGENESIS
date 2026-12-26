#pragma once

#include <citro2d.h>

namespace gameEnding {

bool load(bool showZero);
void unload();
void update(u32 down, u32 held);
void draw(C3D_RenderTarget* target);
bool finished();

} // namespace gameEnding
