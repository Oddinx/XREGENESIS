#pragma once

#include <citro2d.h>

#include "player.h"

namespace space {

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
void drawParallax();
void drawDoors(float offsetX, float offsetY);
void drawPickups(const C2D_Image* images, float offsetX, float offsetY);
void drawPodShell(C2D_Image image, const C2D_DrawParams& params, int glowFrame);
void submitLights();
void terrainLightTile(int layer, int tileX, int tileY, u32 (&corners)[4]);
u32 playerLightTint(const Player& player);
u8 playerShade(const Player& player);

}
