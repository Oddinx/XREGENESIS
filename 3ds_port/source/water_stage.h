#pragma once

#include <citro3d.h>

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
void updateAmbient(const Player& player, float dt);
void updateWaterEffects(const Player&, const water::Contact& previous, const water::Contact& current);
void drawParallax();
void drawDoors(float offsetX, float offsetY);
void drawWaterBubbles(float offsetX, float offsetY);
void drawWaterSurface(float offsetX, float offsetY);
void submitLights(const Player& player, float offsetX, float offsetY);

}
