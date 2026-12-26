#pragma once

#include <citro2d.h>

#include "player.h"
#include "water.h"

namespace sigma2 {

bool load(C3D_Tex* textures);
void exit();
void start();
void reset(Player& player, int checkpoint, int warp);
void afterReset(int checkpoint, int warp);
bool reachedCheckpoint(const Player& player, int checkpoint);
bool freezePlayer();
bool doorActive(int* direction, bool* walking);
void openTallDoor();
void closeTallDoor();
void setCameraZoneEnabled(int zoneId, bool enabled);
void setCameraZoneLimitBottom(int zoneId, float bottom);
void updateDoors(Player& player, bool worldFrozen, int checkpoint);
void walkThroughDoor(Player& player, int direction, float dt);
void constrainPlayer(Player& player);
void damagePlayer(Player* player);
void updateAmbient(const Player& player, float dt, bool duringRespawn);
void updateWaterEffects(const Player& player, const water::Contact& previous, const water::Contact& current);
void drawParallax();
void drawDoors(float offsetX, float offsetY);
void drawPickups(const C2D_Image* images, float offsetX, float offsetY);
void drawBreath(const Player& player, const char* animName, float offsetX, float offsetY);
void drawSnow();
void drawWaterBubbles(float offsetX, float offsetY);
void drawWaterSurface(float offsetX, float offsetY);
void submitLights();
void terrainLightTile(int layer, int tileX, int tileY, u32 (&corners)[4]);
u32 playerLightTint(const Player& player);
u8 playerShade(const Player& player);

} // namespace sigma2
