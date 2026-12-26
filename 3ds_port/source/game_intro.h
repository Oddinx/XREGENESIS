#pragma once

#include <citro2d.h>

namespace gameIntro {

bool load();
void unload();
void update(u32 down, float dt);
bool draw(C3D_RenderTarget* target);
bool finished();

} // namespace gameIntro
