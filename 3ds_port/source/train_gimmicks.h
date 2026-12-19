#pragma once

#include <citro2d.h>

#include "weapons.h"

namespace train { namespace gimmicks {

bool load();
void exit();
void reset(const Player& player);
void update(Player& player, bool worldFrozen);
void damagePlayer(Player* player);

// SignalBus.drop_platforms: every junk platform starts to fall (train_boss, phase 3).
void dropPlatforms();

void trace(BusterSweep& sweep);
int hp(int index);
bool hit(int index, int damage, WeaponId weapon);

void drawBack(float ox, float oy);
void draw(float ox, float oy);
void drawFront(float ox, float oy);
C2D_Image debrisImage(int rect);

} } // namespace train::gimmicks
