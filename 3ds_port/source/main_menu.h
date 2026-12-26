#pragma once

#include <citro2d.h>

namespace mainMenu {

enum class Event { None, Play, Options, Slots, Quit };

bool load(bool continuing);
void resume();
void unload();
Event update(u32 down, int dy);
void draw(C3D_RenderTarget* target);

} // namespace mainMenu
