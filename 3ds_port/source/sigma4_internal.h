#pragma once

#include <citro2d.h>

#include "sigma_lighting.h"

struct SpriteAnim;

namespace sigma4 {

void resetBackground();
void updateBackground(float dt);
float ambientGain();
u32 scaledTint(float red, float green, float blue);
void drawProp(const SpriteAnim& anim, float x, float y, const C2D_ImageTint* tint = nullptr, float angle = 0.0f);
C2D_Image propImage(const SpriteAnim& anim);

} // namespace sigma4
