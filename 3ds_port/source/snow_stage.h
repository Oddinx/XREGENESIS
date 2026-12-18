#pragma once

#include <citro2d.h>

#include "enemy_common.h"

namespace snow {

void start();
void reset(Player& player, int checkpoint);
void closeArena();
void afterReset(int checkpoint);
bool reachedCheckpoint(const Player& player, int checkpoint);
bool freezePlayer();
bool doorActive(int* direction, bool* walking);
void updatePrePlayer(Player& player, float dt, bool worldFrozen);
void constrainPlayer(Player& player);
void updatePostPlayer(Player& player);
void updateAmbient(const Player&, float dt);

void setupDraw();
void drawParallax(bool foreground);
C2D_Image animImage(const SpriteAnim& anim);
void drawDoors(float offsetX, float offsetY);
void drawPlacedPickups(float offsetX, float offsetY);
void drawSnow(const Player& player);
void drawBreath(const Player& player, const char* animName, float offsetX, float offsetY);

} // namespace snow
