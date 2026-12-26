#pragma once

#include <citro2d.h>

#include "weapons.h"

namespace sigma2::boss {

bool load();
void exit();
void reset();
void startEncounter();

bool active();
bool warningActive();
bool locksControls();
bool freezesWorld();
bool startedDying();

void update(Player& player, float dt, bool worldFrozen);
void damagePlayer(Player& player);
C2D_Image image(int rect);
void draw(float offsetX, float offsetY);
void drawLights(float offsetX, float offsetY, C2D_Image radialLight);
void drawHud(float viewX, float viewY, float viewWidth, float viewHeight);

void trace(BusterSweep& sweep);
int hp(int index);
int shotDamage(int index, const PlayerShot& shot);
void hit(int index, int damage, WeaponId weapon);

} // namespace sigma2::boss
