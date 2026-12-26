#pragma once

#include <citro2d.h>

namespace optionsMenu {

enum class Event { None, Main, Slots };

// The title owns the shared artwork and keeps it loaded while Options is open.
void open();
Event update(u32 down, int dx, int dy);
void draw(C3D_RenderTarget* target);

} // namespace optionsMenu
