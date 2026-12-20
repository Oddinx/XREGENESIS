#pragma once

#include <citro2d.h>

#include "weapons.h"

namespace water::boss {

bool load();
void exit();
void reset();
void overrideInput(PlayerInput& input, const Player& player);
bool locksControls();
bool freezesWorld();
bool newWeaponObtain();
void update(Player& player, int checkpoint, float dt, bool worldFrozen);
void damagePlayer(Player& player);
void playRockImpact();
C2D_Image image(int rect);
void draw(float offsetX, float offsetY);
void drawFlashes(float offsetX, float offsetY);
void drawHud(float x, float y, float width, float height);
void trace(BusterSweep& sweep);
int hp(int index);
int shotDamage(int index, const PlayerShot& shot);
void hit(int index, int damage, WeaponId weapon);
void traceRocks(BusterSweep& sweep);
void hitRock(int index);

} // namespace water::boss
