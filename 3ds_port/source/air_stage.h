#pragma once

#include <citro2d.h>

#include "player.h"

namespace air {

bool load(C3D_Tex* textures);
void exit();
void start();
void reset(Player& player, int checkpoint, int warp);
void afterReset(int checkpoint);
bool reachedCheckpoint(const Player& player, int checkpoint);
bool freezePlayer();
bool doorActive(int* direction, bool* walking);
void updatePrePlayer(Player& player, bool worldFrozen);
void walkThroughDoor(Player& player, int direction, float dt);
void constrainPlayer(Player& player);
void updatePostPlayer(Player& player);
void updateAmbient(const Player& player, float dt);
void enterArena();
void closeArena();
void startBossPlatform();

void drawParallax();
void drawForeground();
void drawWallPanels(float offsetX, float offsetY);
void drawPlatform(float offsetX, float offsetY);
void drawDoors(float offsetX, float offsetY);
void drawPlacedPickups(float offsetX, float offsetY);

} // namespace air
