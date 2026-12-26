#pragma once

#include <citro2d.h>

#include "water.h"

namespace waterstage {

bool load(C3D_Tex* textures);
void exit();
void start();
void reset(Player& player, int checkpoint, int warp);
void afterReset(int checkpoint, int warp);
bool reachedCheckpoint(const Player& player, int checkpoint);
bool freezePlayer();
bool doorActive(int* direction, bool* walking);
void updateDoors(Player& player, bool worldFrozen);
void walkThroughDoor(Player& player, int direction, float dt);
void constrainPlayer(Player& player);
void updateAmbient(const Player& player, float dt, bool duringRespawn);
void updateWaterEffects(const Player&, const water::Contact& previous, const water::Contact& current);
void drawParallax();
void drawPlants(bool front);
C3D_Tex* playerTexture();
void drawWaterTint();
void drawDoors(float offsetX, float offsetY);
void drawWaterBubbles(float offsetX, float offsetY);
void drawWaterSurface(float offsetX, float offsetY);
void drawCollectibles(const C2D_Image* images, float offsetX, float offsetY);
void prepareMovingLights(const Player& player);
bool terrainLightsVisible();
float ambientLight();
// Tile RGB is encoded for lighting's 4x RGB combiner.
bool terrainLightTile(int layer, int tileX, int tileY, u32 (&corners)[4]);
u8 playerShade(const Player& player);
u32 playerLightTint(const Player& player);
void drawLitPlayerPart(C2D_Image image, const C2D_DrawParams& params, const Player& player, bool idle);

}
