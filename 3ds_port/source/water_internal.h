#pragma once

#include <citro2d.h>

#include "player.h"

struct SpriteAnim;

namespace waterstage {

C2D_Image animImage(const SpriteAnim& anim);
void resetBackground(const Player& player, bool finalCheckpoint);
void advanceBackground(const Player& player, float dt, bool finalCheckpoint);
void resetWaterEffects(const Player& player);

}
