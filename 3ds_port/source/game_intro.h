#pragma once

#include <citro2d.h>

namespace gameIntro {

bool load(C3D_RenderTarget* bottom);
void unload();
void update(u32 down, float dt);
bool draw(C3D_RenderTarget* target);
bool finished();

} // namespace gameIntro
