#pragma once

#include <citro2d.h>

#include "player.h"

struct SpriteAnim;

namespace train {

bool load(C3D_Tex& mountainTexture);
void exit();
void start();
void reset(Player& player, int checkpoint);
void afterReset(int checkpoint);
bool reachedCheckpoint(const Player& player, int checkpoint);
bool freezePlayer();
bool doorActive(int* direction, bool* walking);
void enterArena();
void closeArena();
void updatePrePlayer(Player& player, bool worldFrozen);
void walkThroughDoor(Player& player, int direction, float dt);
void constrainPlayer(Player& player);
void damagePlayer(Player* player);
void updatePostPlayer(Player& player);
void updateAmbient(const Player& player, float dt);

C2D_Image animImage(const SpriteAnim& anim);
C2D_Image artImage(int rect);
C2D_Image detailImage(int rect);
void drawParallax(bool foreground);
void drawElectricSparks(float offsetX, float offsetY);
void drawLandscapeTower(float offsetX, float offsetY);
void drawDoors(float offsetX, float offsetY);

} // namespace train
