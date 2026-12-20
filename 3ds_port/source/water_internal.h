#pragma once

#include <citro2d.h>

#include "player.h"

struct SpriteAnim;
struct WorldRect;

namespace waterstage {

struct BusterLightColor
{
	float rgb[3];
	bool visible() const { return rgb[0] > 0.0f || rgb[1] > 0.0f || rgb[2] > 0.0f; }
};

void prepareBusterLights();
const BusterLightColor* busterTerrainVertex(int layer, int tileX, int tileY);
BusterLightColor busterSpriteLight(float x, float y);

C2D_Image animImage(const SpriteAnim& anim);
void resetBackground(const Player& player, bool finalCheckpoint);
void advanceBackground(const Player& player, float dt, bool finalCheckpoint);
void resetWaterEffects(const Player& player);
float enemyAmbientLight(float x, float y);
u8 caveBackgroundShade(float x, float y);
const WorldRect& darknessBounds();

}
