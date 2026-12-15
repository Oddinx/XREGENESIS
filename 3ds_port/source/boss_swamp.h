#pragma once

#include "weapons.h"

namespace swamp::boss {

bool load();
void exit();
void reset();
void update(Player& player, int checkpoint, float dt, bool worldFrozen);
void updateDialogue();
void startTitle();
bool titleActive();
void updateTitle(uint32_t down);
void overrideInput(PlayerInput& input, const Player& player);
bool locksControls();
bool freezesWorld();
void damagePlayer(Player& player);

void trace(BusterSweep& sweep);
int hp(int index);
int shotDamage(int index, const PlayerShot& shot);
void hit(int index, int damage, WeaponId weapon);

void draw(float offsetX, float offsetY);
void drawHud(float viewX, float viewY, float viewWidth, float viewHeight);

} // namespace swamp::boss
