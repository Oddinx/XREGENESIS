#pragma once

#include <citro2d.h>

#include "player.h"
#include "sigma_lighting.h"

struct SpriteAnim;

namespace sigma1 {

using sigmaLighting::DISPLAY_GAIN;

C2D_Image artImage(int rectIndex);
C2D_Image animImage(const SpriteAnim& anim);
void resetBackground(const Player& player);
void updateBackgroundVisibility(const Player& player);
void advanceBackground(float dt);
float ambientGain();
u32 scaledLightTint(float red, float green, float blue);

} // namespace sigma1
