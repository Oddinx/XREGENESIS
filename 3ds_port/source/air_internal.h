#pragma once

#include <citro2d.h>

struct SpriteAnim;

namespace air {

void resetBackground();
C2D_Image animImage(const SpriteAnim& anim);

} // namespace air
