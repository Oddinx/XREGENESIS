#pragma once

#include <citro2d.h>

#include "player.h"

namespace sigma4 {

bool load(C3D_Tex* textures);
void exit();
void start();
void reset(Player& player, int checkpoint, int warp);
void afterReset(int checkpoint, int warp);
bool reachedCheckpoint(const Player& player, int checkpoint);

bool doorActive(int* direction, bool* walking);
void updateDoor(Player& player, bool worldFrozen);
void walkThroughDoor(Player& player, int direction, float dt);
void constrainPlayer(Player& player);

void setFinalArena(bool enabled);
void startFinalBoss();
bool finalArena();
void fadeLightsDown();
void fadeLightsUp();
void updateAmbient(const Player& player, float dt);

void drawParallax();
void drawRain();
void drawRainOnGlass();
void drawDoors(float offsetX, float offsetY);
void drawPickups(const C2D_Image* images, float offsetX, float offsetY);
void submitLights(const Player& player);
void terrainLightTile(int layer, int tileX, int tileY, u32 (&corners)[4]);
u32 playerLightTint(const Player& player);
u8 playerShade(const Player& player);

} // namespace sigma4
