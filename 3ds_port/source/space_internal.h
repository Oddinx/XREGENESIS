#pragma once

#include <citro2d.h>

struct SpriteAnim;

namespace space {

C2D_Image animImage(const SpriteAnim& anim);
void resetBackground();
void advanceBackground(float dt);
float ambientGain();
float terrainAmbientGain();
u32 scaledLightTint(float red, float green, float blue);

}
