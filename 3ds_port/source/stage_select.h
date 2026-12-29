#pragma once

#include "menu.h"

namespace stageSelect {
bool load();
bool loaded();
void unload();
void open();
MenuEvent update(u32 down, int dx, int dy);
void draw();
}
