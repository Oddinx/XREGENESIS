#pragma once

#include <citro2d.h>

#include "weapons.h"

namespace sigma4::wolf {

bool load();
void reset();
void exit();
void spawn();
bool active();
bool locksControls();
bool endingReady();
void update(Player& player, float dt, bool worldFrozen);
void damagePlayer(Player& player);
void drawArena(float ox, float oy);
void drawBody(float ox, float oy);
void draw(float ox, float oy);
void drawAttacks(float ox, float oy);
void drawEffects(float ox, float oy);
void drawHud(float x, float y, float width, float height);
void submitLights();
void trace(BusterSweep& sweep);
int hp(int slot);
int shotDamage(int slot, const PlayerShot& shot);
void hit(int slot, int damage, WeaponId weapon);

} // namespace sigma4::wolf
