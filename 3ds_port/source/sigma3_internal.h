#pragma once

#include <citro2d.h>

#include "player.h"
#include "sigma_lighting.h"

struct SpriteAnim;

namespace sigma3 {

C2D_Image artImage(int rectIndex);
C2D_Image animImage(const SpriteAnim& anim);
void resetBackground(const Player& player);
void updateBackgroundVisibility(const Player& player);
void advanceBackground(float dt);
int starsLightningFrame();
float ambientGain();
float darknessAt(float x, float y, unsigned mask);
u32 scaledLightTint(float red, float green, float blue);

} // namespace sigma3
