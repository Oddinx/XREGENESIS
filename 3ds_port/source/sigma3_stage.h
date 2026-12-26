#pragma once

#include <citro2d.h>

#include "player.h"
#include "water.h"

namespace sigma3 {

bool load(C3D_Tex* textures);
void exit();
void start();
void reset(Player& player, int checkpoint, int warp);
void afterReset(int checkpoint, int warp);
bool reachedCheckpoint(const Player& player, int checkpoint);
void overrideInput(PlayerInput& input, const Player& player);
bool locksControls();
bool freezePlayer();
bool doorActive(int* direction, bool* walking);
void openTallDoor();
void closeTallDoor();
void setCameraZoneEnabled(int zoneId, bool enabled);
void setAirBossWalls(bool enabled);
void setVileFallEnabled(bool enabled);
void onStartLargeElevator(Player& player);
void onStartVileFight();
bool vileFightTriggered();
bool instantDeath(float left, float right, float top, float bottom);
void updateDoors(Player& player, bool worldFrozen, int checkpoint);
void walkThroughDoor(Player& player, int direction, float dt);
void constrainPlayer(Player& player);
void damagePlayer(Player* player);
void updateAmbient(const Player& player, float dt, bool duringRespawn);
void updateBridgeFlags();
void updateWaterEffects(const Player& player, const water::Contact& previous, const water::Contact& current);
void drawParallax();
void drawBridgeFlags(int zIndex);
void drawWaterTint();
void drawDoors(float offsetX, float offsetY);
void drawPickups(const C2D_Image* images, float offsetX, float offsetY);
void drawWaterBubbles(float offsetX, float offsetY);
void drawWaterSurface(float offsetX, float offsetY);
void drawAmbientParticles(const Player& player);
void submitLights(const Player& player);
void terrainLightTile(int layer, int tileX, int tileY, u32 (&corners)[4]);
u32 playerLightTint(const Player& player);
u8 playerShade(const Player& player);

} // namespace sigma3
