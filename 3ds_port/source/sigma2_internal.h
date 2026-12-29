#pragma once

#include <citro2d.h>

#include "sigma_lighting.h"

struct SpriteAnim;

namespace sigma2 {

C2D_Image artImage(int rectIndex);
C2D_Image animImage(const SpriteAnim& anim);
void resetBackground();
void advanceBackground(float dt);
float ambientGain();
u32 scaledLightTint(float red, float green, float blue);

} // namespace sigma2
