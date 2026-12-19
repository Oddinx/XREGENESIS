#pragma once

#include <citro2d.h>

#include "weapons.h"

namespace desert { namespace gimmicks {

bool load();
void exit();
void reset(const Player& player, int checkpoint);
void update(const Player& player, bool worldFrozen);
void damagePlayer(Player* player);

void startCrushers();

void trace(BusterSweep& sweep);
int hp(int index);
int shotDamage(int index, const PlayerShot& shot);
bool hit(int index, int damage, WeaponId weapon);

void drawBack(float ox, float oy, u8 brightness);
void drawArenaSand(float ox, float oy, u8 brightness);
void drawCrusherLights(float ox, float oy);
void drawTerrain(float ox, float oy, u8 brightness);
void drawRacks(float ox, float oy);
void drawFront(float ox, float oy);
C2D_Image image(int rect);

} } // namespace desert::gimmicks
