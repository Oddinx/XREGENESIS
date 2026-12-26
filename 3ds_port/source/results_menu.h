#pragma once

#include <citro3d.h>

#include "stage_manager.h"

namespace resultsMenu {

enum class Event { None, Saved, Retry };

bool load(StageId stage);
void unload();
Event update(u32 down, int verticalMove);
void draw(C3D_RenderTarget* target);

}

namespace saveIndicator {

bool load();
void unload();
void update();
void draw();

}
