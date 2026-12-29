#pragma once

#include <citro2d.h>

#include "enemy_common.h"

namespace swamp {

void start();
void reset(Player& player, int checkpoint);
void afterReset(int checkpoint);
bool reachedCheckpoint(const Player& player, int checkpoint);
bool freezePlayer();
bool doorActive(int* direction, bool* walking);
void updatePrePlayer(Player& player, float dt, bool worldFrozen);
void constrainPlayer(Player& player);
void closeArena();
void updatePostPlayer(Player& player, float dt);
void updateAmbient(const Player&, float dt);

void setupDraw();
u8 ambientBrightness();
void drawParallax(bool foreground);
C2D_Image animImage(const SpriteAnim& anim);
void drawDoors(float offsetX, float offsetY);
void drawPlacedPickups(float offsetX, float offsetY);
void drawRain(const Player& player);

} // namespace swamp
