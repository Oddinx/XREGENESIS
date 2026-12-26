#pragma once

#include <citro2d.h>

namespace saveSlotsMenu {

bool load();
void unload();
void update(u32 down, int dx, int dy);
bool draw(C3D_RenderTarget* target);
bool finished();
bool continuing();

} // namespace saveSlotsMenu
